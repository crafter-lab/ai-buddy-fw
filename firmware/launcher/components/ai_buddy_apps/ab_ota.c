/* ESP-IDF A/B Wi-Fi OTA engine implementation.
 * Runs all HTTP + SPI flash OTA writes on an on-demand internal-DRAM FreeRTOS task so LVGL never
 * blocks and SPI flash cache disable during esp_ota_write() is 100% safe on ESP32-S3 with PSRAM. */
#include "ab_ota.h"

#ifdef ESP_PLATFORM
#include "ab_patio_feed.h"
#include "ab_sys_c.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "ab_ota";

#define AB_OTA_TASK_STACK   8192
#define AB_OTA_BUF_BYTES    4096
#define AB_OTA_MANIFEST_CAP 4096
#define AB_OTA_MAX_REDIR    5

typedef enum {
    JOB_NONE = 0,
    JOB_CHECK,
    JOB_INSTALL,
} ota_job_t;

static SemaphoreHandle_t s_mx = NULL;
static ab_ota_status_t s_st;
static ab_ota_manifest_t s_manifest;
static char s_resolved_bin_url[AB_OTA_URL_MAX];
static char s_hub_origin[AB_PATIO_URL_MAX];
static bool s_busy = false;
static char s_slot_label[17] = "unknown";

static void strip_ver_prefix(const char *raw, char *out, size_t out_sz)
{
    const char *p = raw ? raw : "0.0.0";
    const char *pfx = "ai-buddy-launcher-";
    size_t plen = strlen(pfx);
    if (!strncmp(p, pfx, plen)) p += plen;
    snprintf(out, out_sz, "%s", p);
}

static bool load_hub_creds(char *origin, size_t origin_sz, char *tok, size_t tok_sz)
{
    if (!ab_sys_ext_get_str("patio_url", origin, origin_sz) || !ab_patio_url_ok(origin)) {
        return false;
    }
    if (!ab_sys_ext_get_str("patio_tok", tok, tok_sz) || !ab_patio_token_valid(tok)) {
        return false;
    }
    /* Strip trailing slash from origin if present */
    size_t n = strlen(origin);
    while (n > 0 && origin[n - 1] == '/') origin[--n] = '\0';
    return true;
}

static void refresh_hub_flag_locked(void)
{
    char u[AB_PATIO_URL_MAX], t[72];
    bool ok = load_hub_creds(u, sizeof(u), t, sizeof(t));
    memset(t, 0, sizeof(t));
    s_st.has_hub_cfg = ok;
}

const char *ab_ota_running_slot(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running && running->label[0]) {
        snprintf(s_slot_label, sizeof(s_slot_label), "%s", running->label);
    }
    return s_slot_label;
}

void ab_ota_confirm_running_app(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running) {
        ESP_LOGW(TAG, "running partition unavailable");
        return;
    }
    snprintf(s_slot_label, sizeof(s_slot_label), "%s", running->label);
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK) {
        if (state == ESP_OTA_IMG_PENDING_VERIFY) {
            esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "OTA image in %s confirmed valid (rollback cancelled)", running->label);
            } else {
                ESP_LOGE(TAG, "failed to cancel rollback on %s: %s", running->label, esp_err_to_name(err));
            }
        } else {
            ESP_LOGI(TAG, "boot slot %s state=%d", running->label, (int)state);
        }
    }
}

void ab_ota_init(void)
{
    if (s_mx) return;
    s_mx = xSemaphoreCreateMutex();
    memset(&s_st, 0, sizeof(s_st));
    s_st.state = AB_OTA_IDLE;
    const esp_app_desc_t *app = esp_app_get_description();
    strip_ver_prefix(app ? app->version : "0.9.1", s_st.current_ver, sizeof(s_st.current_ver));
    snprintf(s_st.running_slot, sizeof(s_st.running_slot), "%s", ab_ota_running_slot());
    refresh_hub_flag_locked();
    s_st.channel = s_st.has_hub_cfg ? AB_OTA_CH_HUB : AB_OTA_CH_GITHUB;
    s_st.gen = 1;
}

void ab_ota_snapshot(ab_ota_status_t *out)
{
    if (!out) return;
    if (!s_mx) ab_ota_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    *out = s_st;
    xSemaphoreGive(s_mx);
}

void ab_ota_set_channel(ab_ota_channel_t ch)
{
    if (!s_mx) ab_ota_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_busy) {
        refresh_hub_flag_locked();
        s_st.channel = ch;
        if (s_st.state != AB_OTA_READY_REBOOT) {
            s_st.state = AB_OTA_IDLE;
            s_st.err_msg[0] = '\0';
        }
        s_st.gen++;
    }
    xSemaphoreGive(s_mx);
}

static void set_error(const char *msg)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_st.state = AB_OTA_ERROR;
    snprintf(s_st.err_msg, sizeof(s_st.err_msg), "%s", msg ? msg : "Error OTA");
    s_st.gen++;
    xSemaphoreGive(s_mx);
}

typedef struct {
    char location[AB_OTA_URL_MAX];
    bool got_location;
} redir_ctx_t;

static esp_err_t ota_http_event_cb(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->user_data && evt->header_key && evt->header_value) {
        if (!strcasecmp(evt->header_key, "Location")) {
            redir_ctx_t *rc = (redir_ctx_t *)evt->user_data;
            snprintf(rc->location, sizeof(rc->location), "%s", evt->header_value);
            rc->got_location = true;
        }
    }
    return ESP_OK;
}

/* Open an HTTP(S) GET request with manual redirect handling so we:
 * 1) Validate every redirect URL via ab_ota_resolve_url().
 * 2) NEVER leak Hub Bearer token to a different origin on redirect! */
static esp_http_client_handle_t open_get_with_redirects(
    const char *initial_url,
    const char *hub_origin,
    const char *bearer_tok,
    const char *accept_hdr,
    int *out_status,
    int64_t *out_content_len,
    char *err_buf,
    size_t err_sz)
{
    char cur_url[AB_OTA_URL_MAX];
    snprintf(cur_url, sizeof(cur_url), "%s", initial_url);

    for (int hop = 0; hop <= AB_OTA_MAX_REDIR; hop++) {
        if (!ab_ota_url_valid(cur_url)) {
            snprintf(err_buf, err_sz, "URL invalida");
            return NULL;
        }
        redir_ctx_t rc;
        memset(&rc, 0, sizeof(rc));

        esp_http_client_config_t cfg = {
            .url = cur_url,
            .method = HTTP_METHOD_GET,
            .timeout_ms = 20000,
            .buffer_size = 2048,
            .buffer_size_tx = 1024,
            .disable_auto_redirect = true,
            .crt_bundle_attach = !strncmp(cur_url, "https://", 8) ? esp_crt_bundle_attach : NULL,
            .event_handler = ota_http_event_cb,
            .user_data = &rc,
        };
        esp_http_client_handle_t h = esp_http_client_init(&cfg);
        if (!h) {
            snprintf(err_buf, err_sz, "Sin memoria HTTP");
            return NULL;
        }

        esp_http_client_set_header(h, "Accept-Encoding", "identity");
        esp_http_client_set_header(h, "User-Agent", "AI-Buddy-OTA/0.9.1");
        if (accept_hdr) {
            esp_http_client_set_header(h, "Accept", accept_hdr);
        }
        /* Strictly attach Bearer token ONLY when hitting the configured Hub origin! */
        if (bearer_tok && bearer_tok[0] && hub_origin && hub_origin[0] &&
            ab_ota_same_origin(cur_url, hub_origin)) {
            char auth[80];
            snprintf(auth, sizeof(auth), "Bearer %s", bearer_tok);
            esp_http_client_set_header(h, "Authorization", auth);
            memset(auth, 0, sizeof(auth));
        }

        esp_err_t err = esp_http_client_open(h, 0);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "http open failed (%s): %s", cur_url, esp_err_to_name(err));
            esp_http_client_cleanup(h);
            snprintf(err_buf, err_sz, "Error de conexion");
            return NULL;
        }

        int64_t clen = esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h);

        if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) &&
            rc.got_location && hop < AB_OTA_MAX_REDIR) {
            char next_url[AB_OTA_URL_MAX];
            esp_http_client_close(h);
            esp_http_client_cleanup(h);
            if (!ab_ota_resolve_url(cur_url, rc.location, next_url, sizeof(next_url))) {
                snprintf(err_buf, err_sz, "Redireccion invalida");
                return NULL;
            }
            snprintf(cur_url, sizeof(cur_url), "%s", next_url);
            continue;
        }

        if (out_status) *out_status = status;
        if (out_content_len) *out_content_len = clen;
        return h;
    }

    snprintf(err_buf, err_sz, "Demasiadas redirecciones");
    return NULL;
}

static void run_check_job(void)
{
    if (!ab_sys_wifi_connected()) {
        set_error("Sin Wi-Fi conectado");
        return;
    }

    ab_ota_channel_t ch;
    char cur_ver[AB_OTA_VER_MAX];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ch = s_st.channel;
    snprintf(cur_ver, sizeof(cur_ver), "%s", s_st.current_ver);
    xSemaphoreGive(s_mx);

    char origin[AB_PATIO_URL_MAX] = {0};
    char tok[72] = {0};
    char url[AB_OTA_URL_MAX] = {0};

    if (ch == AB_OTA_CH_HUB) {
        if (!load_hub_creds(origin, sizeof(origin), tok, sizeof(tok))) {
            set_error("Hub no configurado");
            return;
        }
        snprintf(url, sizeof(url), "%s/api/device/ota/manifest", origin);
    } else {
        snprintf(url, sizeof(url), "%s", AB_OTA_GITHUB_MANIFEST_URL);
    }

    int status = 0;
    int64_t clen = 0;
    char err_buf[96] = {0};
    esp_http_client_handle_t h = open_get_with_redirects(
        url,
        ch == AB_OTA_CH_HUB ? origin : NULL,
        ch == AB_OTA_CH_HUB ? tok : NULL,
        "application/json",
        &status, &clen, err_buf, sizeof(err_buf));
    memset(tok, 0, sizeof(tok));

    if (!h) {
        set_error(err_buf[0] ? err_buf : "No se pudo conectar");
        return;
    }

    if (status == 401 || status == 403) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error("Token Hub rechazado (401)");
        return;
    }
    if (status == 404) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error(ch == AB_OTA_CH_HUB ? "Sin .bin preparado en Hub" : "Sin release publicada");
        return;
    }
    if (status != 200) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        snprintf(err_buf, sizeof(err_buf), "HTTP %d al consultar", status);
        set_error(err_buf);
        return;
    }

    char *body = (char *)heap_caps_malloc(AB_OTA_MANIFEST_CAP + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!body) body = (char *)malloc(AB_OTA_MANIFEST_CAP + 1);
    if (!body) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error("Sin memoria para manifest");
        return;
    }

    size_t got = 0;
    bool overflow = false;
    for (;;) {
        int n = esp_http_client_read(h, body + got, (int)(AB_OTA_MANIFEST_CAP - got));
        if (n < 0) {
            got = 0;
            overflow = true;
            break;
        }
        if (n == 0) break;
        got += (size_t)n;
        if (got >= AB_OTA_MANIFEST_CAP) {
            char extra;
            if (esp_http_client_read(h, &extra, 1) > 0) overflow = true;
            break;
        }
    }
    body[got] = '\0';
    esp_http_client_close(h);
    esp_http_client_cleanup(h);

    if (overflow || got == 0) {
        free(body);
        set_error("Manifest vacio o muy grande");
        return;
    }

    const esp_partition_t *next_part = esp_ota_get_next_update_partition(NULL);
    uint32_t part_sz = next_part ? (uint32_t)next_part->size : AB_OTA_SLOT_MAX_BYTES;

    ab_ota_manifest_t mf;
    bool ok = ab_ota_manifest_parse(body, got, part_sz, &mf);
    free(body);
    if (!ok) {
        set_error("Manifest JSON invalido");
        return;
    }

    char resolved[AB_OTA_URL_MAX];
    const char *base = (ch == AB_OTA_CH_HUB) ? origin : AB_OTA_GITHUB_MANIFEST_URL;
    if (!ab_ota_resolve_url(base, mf.url, resolved, sizeof(resolved))) {
        set_error("URL de descarga invalida");
        return;
    }

    int cmp = 0;
    if (!ab_ota_ver_cmp_str(mf.version, cur_ver, &cmp)) {
        set_error("Version invalida");
        return;
    }

    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_manifest = mf;
    snprintf(s_resolved_bin_url, sizeof(s_resolved_bin_url), "%s", resolved);
    snprintf(s_hub_origin, sizeof(s_hub_origin), "%s", origin);
    snprintf(s_st.avail_ver, sizeof(s_st.avail_ver), "%s", mf.version);
    snprintf(s_st.avail_variant, sizeof(s_st.avail_variant), "%s", mf.build_variant);
    snprintf(s_st.avail_notes, sizeof(s_st.avail_notes), "%s", mf.notes);
    s_st.avail_size = mf.size;
    s_st.bytes_done = 0;
    s_st.bytes_total = mf.size;
    s_st.progress_pct = 0;
    s_st.err_msg[0] = '\0';
    s_st.state = (cmp > 0) ? AB_OTA_AVAILABLE : AB_OTA_UP_TO_DATE;
    s_st.gen++;
    xSemaphoreGive(s_mx);

    ESP_LOGI(TAG, "manifest ok: v%s (%u B, variant=%s) vs current v%s -> %s",
             mf.version, (unsigned)mf.size, mf.build_variant, cur_ver,
             cmp > 0 ? "AVAILABLE" : "UP_TO_DATE");
}

static void run_install_job(void)
{
    ab_ota_manifest_t mf;
    ab_ota_channel_t ch;
    char bin_url[AB_OTA_URL_MAX];
    char hub_origin[AB_PATIO_URL_MAX];

    xSemaphoreTake(s_mx, portMAX_DELAY);
    mf = s_manifest;
    ch = s_st.channel;
    snprintf(bin_url, sizeof(bin_url), "%s", s_resolved_bin_url);
    snprintf(hub_origin, sizeof(hub_origin), "%s", s_hub_origin);
    xSemaphoreGive(s_mx);

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) {
        set_error("Sin particion OTA destino");
        return;
    }

    int batt_pct = -1;
    bool charging = false;
    (void)ab_sys_battery(&batt_pct, &charging);

    char err_buf[96] = {0};
    if (!ab_ota_can_install(ab_sys_wifi_connected(), batt_pct, charging,
                            mf.size, (uint32_t)part->size, mf.sha256,
                            err_buf, sizeof(err_buf))) {
        set_error(err_buf);
        return;
    }

    char tok[72] = {0};
    if (ch == AB_OTA_CH_HUB) {
        char tmp_origin[AB_PATIO_URL_MAX] = {0};
        if (!load_hub_creds(tmp_origin, sizeof(tmp_origin), tok, sizeof(tok))) {
            set_error("Hub no configurado");
            return;
        }
        snprintf(hub_origin, sizeof(hub_origin), "%s", tmp_origin);
    }

    int status = 0;
    int64_t clen = 0;
    esp_http_client_handle_t h = open_get_with_redirects(
        bin_url,
        ch == AB_OTA_CH_HUB ? hub_origin : NULL,
        ch == AB_OTA_CH_HUB ? tok : NULL,
        "application/octet-stream",
        &status, &clen, err_buf, sizeof(err_buf));
    memset(tok, 0, sizeof(tok));

    if (!h) {
        set_error(err_buf[0] ? err_buf : "Error de red al descargar");
        return;
    }
    if (status != 200) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        snprintf(err_buf, sizeof(err_buf), "HTTP %d al descargar", status);
        set_error(err_buf);
        return;
    }
    if (clen > 0 && (uint64_t)clen != (uint64_t)mf.size) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error("Tamano HTTP no coincide");
        return;
    }

    /* Internal DRAM buffer for flash write safety on ESP32-S3 with PSRAM */
    uint8_t *buf = (uint8_t *)heap_caps_malloc(AB_OTA_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) {
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error("Sin SRAM interna para OTA");
        return;
    }

    esp_ota_handle_t ota_handle = 0;
    esp_err_t err = esp_ota_begin(part, mf.size, &ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        free(buf);
        esp_http_client_close(h);
        esp_http_client_cleanup(h);
        set_error("Error al abrir particion OTA");
        return;
    }

    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);

    uint32_t done = 0;
    uint8_t last_pct = 0;
    bool write_ok = true;
    while (done < mf.size) {
        size_t want = mf.size - done;
        if (want > AB_OTA_BUF_BYTES) want = AB_OTA_BUF_BYTES;
        int n = esp_http_client_read(h, (char *)buf, (int)want);
        if (n < 0) {
            snprintf(err_buf, sizeof(err_buf), "Descarga interrumpida");
            write_ok = false;
            break;
        }
        if (n == 0) {
            snprintf(err_buf, sizeof(err_buf), "Descarga incompleta");
            write_ok = false;
            break;
        }
        mbedtls_sha256_update(&sha, buf, (size_t)n);
        err = esp_ota_write(ota_handle, buf, (size_t)n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed at %u: %s", (unsigned)done, esp_err_to_name(err));
            snprintf(err_buf, sizeof(err_buf), "Error escribiendo flash");
            write_ok = false;
            break;
        }
        done += (uint32_t)n;
        uint8_t pct = (uint8_t)(((uint64_t)done * 100u) / mf.size);
        if (pct != last_pct || done == mf.size) {
            last_pct = pct;
            xSemaphoreTake(s_mx, portMAX_DELAY);
            s_st.bytes_done = done;
            s_st.progress_pct = pct;
            s_st.gen++;
            xSemaphoreGive(s_mx);
        }
        vTaskDelay(1);
    }

    free(buf);
    esp_http_client_close(h);
    esp_http_client_cleanup(h);

    if (!write_ok || done != mf.size) {
        mbedtls_sha256_free(&sha);
        esp_ota_abort(ota_handle);
        set_error(err_buf[0] ? err_buf : "Descarga incompleta");
        return;
    }

    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_st.state = AB_OTA_VERIFYING;
    s_st.progress_pct = 100;
    s_st.gen++;
    xSemaphoreGive(s_mx);

    uint8_t digest[32];
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);

    char got_hex[AB_OTA_SHA256_HEX_LEN + 1];
    ab_ota_hex_encode(digest, got_hex, sizeof(got_hex));
    if (!ab_ota_sha256_eq(got_hex, mf.sha256)) {
        ESP_LOGE(TAG, "SHA-256 mismatch! expected=%s got=%s", mf.sha256, got_hex);
        esp_ota_abort(ota_handle);
        set_error("SHA-256 no coincide");
        return;
    }

    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        set_error("Imagen OTA invalida");
        return;
    }

    err = esp_ota_set_boot_partition(part);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        set_error("No se pudo activar slot OTA");
        return;
    }

    ESP_LOGI(TAG, "OTA v%s (%u B) verified and staged in %s! Ready to reboot.",
             mf.version, (unsigned)mf.size, part->label);

    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_st.state = AB_OTA_READY_REBOOT;
    s_st.progress_pct = 100;
    s_st.err_msg[0] = '\0';
    s_st.gen++;
    xSemaphoreGive(s_mx);
}

static void ota_worker_task(void *arg)
{
    ota_job_t job = (ota_job_t)(intptr_t)arg;
    if (job == JOB_CHECK) {
        run_check_job();
    } else if (job == JOB_INSTALL) {
        run_install_job();
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_busy = false;
    s_st.gen++;
    xSemaphoreGive(s_mx);
    vTaskDelete(NULL);
}

static bool spawn_job(ota_job_t job, ab_ota_state_t next_state)
{
    if (!s_mx) ab_ota_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_busy) {
        xSemaphoreGive(s_mx);
        return false;
    }
    s_busy = true;
    s_st.state = next_state;
    s_st.err_msg[0] = '\0';
    if (job == JOB_INSTALL) {
        s_st.bytes_done = 0;
        s_st.progress_pct = 0;
    }
    s_st.gen++;
    xSemaphoreGive(s_mx);

    /* Internal DRAM stack (xTaskCreatePinnedToCore, NOT SPIRAM) for safe SPI flash writes */
    BaseType_t ok = xTaskCreatePinnedToCore(
        ota_worker_task, "ab_ota", AB_OTA_TASK_STACK,
        (void *)(intptr_t)job, 2, NULL, 0);
    if (ok != pdPASS) {
        xSemaphoreTake(s_mx, portMAX_DELAY);
        s_busy = false;
        s_st.state = AB_OTA_ERROR;
        snprintf(s_st.err_msg, sizeof(s_st.err_msg), "Sin SRAM para tarea OTA");
        s_st.gen++;
        xSemaphoreGive(s_mx);
        return false;
    }
    return true;
}

bool ab_ota_check(ab_ota_channel_t ch)
{
    if (!s_mx) ab_ota_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_busy) {
        s_st.channel = ch;
        refresh_hub_flag_locked();
    }
    xSemaphoreGive(s_mx);
    return spawn_job(JOB_CHECK, AB_OTA_CHECKING);
}

bool ab_ota_install(void)
{
    if (!s_mx) ab_ota_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool ready = !s_busy && s_st.state == AB_OTA_AVAILABLE &&
                 s_manifest.size > 0 && s_resolved_bin_url[0] != '\0';
    xSemaphoreGive(s_mx);
    if (!ready) return false;
    return spawn_job(JOB_INSTALL, AB_OTA_DOWNLOADING);
}

void ab_ota_reboot(void)
{
    if (!s_mx) return;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool can = !s_busy && s_st.state == AB_OTA_READY_REBOOT;
    xSemaphoreGive(s_mx);
    if (can) {
        ESP_LOGI(TAG, "Rebooting into updated OTA slot...");
        vTaskDelay(pdMS_TO_TICKS(150));
        esp_restart();
    }
}
#endif
