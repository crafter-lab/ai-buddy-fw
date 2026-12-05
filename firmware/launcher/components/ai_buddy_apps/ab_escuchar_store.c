#include "ab_escuchar_store.h"
#include "ab_escuchar_abec.h"
#include "ab_sys_c.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

#ifdef AB_QEMU
static ab_esc_store_stats_t s_qst = { .bridge_health = -1 };
bool ab_escuchar_store_init(void) { s_qst.mounted = true; s_qst.fs_total = AB_ESC_STORAGE_CAP_BYTES; return true; }
bool ab_escuchar_store_set_bridge(const char *url, const char *key_hex64)
{
    uint8_t raw[32];
    if (!url || !key_hex64 || !ab_escuchar_url_allowed(url) || !ab_hex_decode_32(key_hex64, raw)) return false;
    ab_zeroize(raw, sizeof raw);
    s_qst.bridge_set = true;
    s_qst.bridge_health = 1;
    snprintf(s_qst.bridge_url, sizeof s_qst.bridge_url, "%s", url);
    return true;
}
bool ab_escuchar_store_clear_bridge(void) { s_qst.bridge_set = false; s_qst.bridge_health = -1; s_qst.bridge_url[0] = 0; return true; }
bool ab_escuchar_store_has_bridge(char *url_out, size_t url_sz)
{
    if (!s_qst.bridge_set) return false;
    if (url_out && url_sz) snprintf(url_out, url_sz, "%s", s_qst.bridge_url);
    return true;
}
bool ab_escuchar_store_begin_session(const char *session_id, const char *started_at, const char *fw)
{ (void)session_id; (void)started_at; (void)fw; return true; }
void ab_escuchar_store_abort_session(const char *session_id) { (void)session_id; }
bool ab_escuchar_store_write_chunk(const char *session_id, uint32_t seq, const uint8_t *abec, size_t len)
{ (void)session_id; (void)seq; (void)abec; s_qst.pending_chunks++; s_qst.fs_used += (uint32_t)len; return true; }
bool ab_escuchar_store_end_session(const char *session_id, const char *reason, int battery, uint32_t frames_total, uint32_t chunks_total)
{ (void)session_id; (void)reason; (void)battery; (void)frames_total; (void)chunks_total; return true; }
void ab_escuchar_store_kick_sync(void) {}
void ab_escuchar_store_stats(ab_esc_store_stats_t *out) { if (out) *out = s_qst; }
/* 0.5.6 QEMU: fixed sample usage so the Almacenamiento screens can be drawn without LittleFS. */
static ab_esc_usage_t s_qus = { .mounted = true, .gen = 1, .fs_total = 16u * 1024u * 1024u, .fs_used = 96u * 1024u };
void ab_escuchar_store_qemu_usage(uint32_t total, uint32_t used, uint32_t rec, uint32_t queue, uint32_t queue_sessions)
{
    s_qus.fs_total = total; s_qus.fs_used = used; s_qus.rec_bytes = rec; s_qus.queue_bytes = queue;
    s_qus.queue_sessions = queue_sessions; s_qus.gen++;
}
void ab_escuchar_store_request_usage(void) {}
void ab_escuchar_store_usage(ab_esc_usage_t *out)
{
    if (!out) return;
    *out = s_qus;
    out->pending_chunks = s_qst.pending_chunks;
    uint32_t known = s_qus.rec_bytes + s_qus.queue_bytes;
    out->other_bytes = s_qus.fs_used > known ? s_qus.fs_used - known : 0;
}
#else

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_littlefs.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "cJSON.h"

static const char *TAG = "AbEscStore";
static const char *kBase = "/storage";
static const char *kRoot = "/storage/esc";
static const char *kNvsUrl = "esc_url";
static const char *kNvsKey = "esc_hmac";
#define MAX_SESS_LIST 16

static SemaphoreHandle_t s_cfg_mx;
static TaskHandle_t s_sync_task;
static volatile bool s_mounted;
static volatile uint32_t s_synced_chunks;
static volatile uint32_t s_http_errors;
static volatile uint32_t s_pending_chunks;
static volatile uint32_t s_fs_total;
static volatile uint32_t s_fs_used;
static volatile int8_t s_bridge_health = -1;   /* -1=unset, 0=down/no-wifi, 1=OK */
static volatile int64_t s_last_health_ok_us;
static char s_url[64];
static volatile bool s_usage_req;
static ab_esc_usage_t s_usage;   /* guarded by s_cfg_mx */
static uint8_t s_key_raw[32];   /* 32 raw bytes matching hmac_auth.py KEY_BYTES; never logged */
static bool s_key_valid;

static void *ps_malloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

/* Exact match for "cNNNNNN.abec" (12 chars) so "cNNNNNN.tmp" can NEVER match. */
static bool parse_chunk_name(const char *name, uint32_t *seq_out)
{
    if (!name || strlen(name) != 12 || name[0] != 'c' || strcmp(name + 7, ".abec") != 0) return false;
    uint32_t v = 0;
    for (int i = 1; i <= 6; i++) {
        if (name[i] < '0' || name[i] > '9') return false;
        v = v * 10u + (uint32_t)(name[i] - '0');
    }
    if (seq_out) *seq_out = v;
    return true;
}

static bool has_suffix(const char *name, const char *suf)
{
    size_t nl = strlen(name), sl = strlen(suf);
    return nl >= sl && strcmp(name + nl - sl, suf) == 0;
}

/* ---- Flash-worker callbacks (run on ab_flash 8 KB internal DRAM stack) ---- */
static void refresh_usage_locked(void)
{
    size_t tot = 0, used = 0;
    if (s_mounted && esp_littlefs_info("storage", &tot, &used) == ESP_OK) {
        s_fs_total = (uint32_t)tot;
        s_fs_used = (uint32_t)used;
    }
}

/* At boot (before any new recording starts): clean stale *.tmp files and mark orphaned done:false sessions done:true */
static void recover_orphans_locked(void)
{
    DIR *d = opendir(kRoot);
    if (!d) return;
    struct dirent *de;
    uint32_t total_pend = 0;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char sd[96];
        snprintf(sd, sizeof sd, "%s/%.36s", kRoot, de->d_name);
        DIR *sub = opendir(sd);
        if (!sub) continue;
        uint32_t max_seq = 0, chunks = 0;
        struct dirent *fe;
        while ((fe = readdir(sub)) != NULL) {
            if (has_suffix(fe->d_name, ".tmp")) {
                char tp[128];
                snprintf(tp, sizeof tp, "%s/%.24s", sd, fe->d_name);
                unlink(tp);
                continue;
            }
            uint32_t sq = 0;
            if (parse_chunk_name(fe->d_name, &sq)) {
                chunks++;
                if (sq + 1 > max_seq) max_seq = sq + 1;
            }
        }
        closedir(sub);
        total_pend += chunks;

        char mp[128];
        snprintf(mp, sizeof mp, "%s/meta.json", sd);
        FILE *f = fopen(mp, "rb");
        if (!f) {
            if (chunks == 0) rmdir(sd);
            continue;
        }
        char buf[512];
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[n] = 0;
        cJSON *m = cJSON_Parse(buf);
        if (m) {
            if (!cJSON_IsTrue(cJSON_GetObjectItem(m, "done"))) {
                if (chunks == 0) {
                    unlink(mp);
                    rmdir(sd);
                    ESP_LOGI(TAG, "removed empty orphan session %s", de->d_name);
                } else {
                    const char *sa = cJSON_GetStringValue(cJSON_GetObjectItem(m, "started_at"));
                    const char *fw = cJSON_GetStringValue(cJSON_GetObjectItem(m, "fw"));
                    char out[384];
                    snprintf(out, sizeof out,
                             "{\"session_id\":\"%.36s\",\"started_at\":\"%.28s\",\"fw\":\"%.28s\",\"done\":true,"
                             "\"reason\":\"error\",\"battery\":0,\"frames_total\":%u,\"chunks_total\":%u}",
                             de->d_name, sa ? sa : "1970-01-01T00:00:00Z", fw ? fw : "0.5.0",
                             (unsigned)(chunks * 250u), (unsigned)max_seq);
                    FILE *wf = fopen(mp, "wb");
                    if (wf) { fwrite(out, 1, strlen(out), wf); fclose(wf); }
                    ESP_LOGW(TAG, "recovered orphan session %s (%u chunks)", de->d_name, (unsigned)chunks);
                }
            }
            cJSON_Delete(m);
        }
    }
    closedir(d);
    s_pending_chunks = total_pend;
}

static void do_mount(void *arg)
{
    bool *ok = (bool *)arg;
    if (s_mounted) { *ok = true; return; }
    esp_vfs_littlefs_conf_t conf = {
        .base_path = kBase,
        .partition_label = "storage",
        .format_if_mount_failed = true,
        .dont_mount = false,
    };
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "littlefs mount failed (%s)", esp_err_to_name(err));
        *ok = false;
        return;
    }
    mkdir(kRoot, 0755);
    s_mounted = true;
    recover_orphans_locked();
    refresh_usage_locked();
    ESP_LOGI(TAG, "storage mounted (LittleFS): %u / %u B, pending=%u",
             (unsigned)s_fs_used, (unsigned)s_fs_total, (unsigned)s_pending_chunks);
    *ok = true;
}

typedef struct {
    const char *path;
    const char *tmp_path;
    const uint8_t *data;
    size_t len;
    bool check_cap;
    bool ok;
} write_req_t;

static void do_write_file(void *arg)
{
    write_req_t *r = (write_req_t *)arg;
    r->ok = false;
    if (!s_mounted) return;
    if (r->check_cap) {
        /* Incremental usage estimate avoids scanning all LittleFS blocks on every chunk write */
        if (s_fs_used + r->len + 16384u > AB_ESC_STORAGE_CAP_BYTES) {
            refresh_usage_locked();
            if (s_fs_used + r->len + 16384u > AB_ESC_STORAGE_CAP_BYTES) {
                ESP_LOGW(TAG, "storage cap reached (%u / %u B)", (unsigned)s_fs_used, (unsigned)AB_ESC_STORAGE_CAP_BYTES);
                return;
            }
        }
    }
    const char *dst = r->tmp_path ? r->tmp_path : r->path;
    FILE *f = fopen(dst, "wb");
    if (!f) { ESP_LOGW(TAG, "fopen write failed (%d)", errno); return; }
    size_t w = fwrite(r->data, 1, r->len, f);
    int fl = fflush(f);
    int cl = fclose(f);
    if (w != r->len || fl != 0 || cl != 0) {
        unlink(dst);
        ESP_LOGW(TAG, "fwrite short (%u/%u)", (unsigned)w, (unsigned)r->len);
        return;
    }
    if (r->tmp_path) {
        unlink(r->path);
        if (rename(r->tmp_path, r->path) != 0) {
            unlink(r->tmp_path);
            ESP_LOGW(TAG, "rename failed (%d)", errno);
            return;
        }
    }
    if (r->check_cap) {
        s_fs_used += (uint32_t)((r->len + 4095u) & ~4095u);
        s_pending_chunks++;
    }
    r->ok = true;
}

typedef struct { const char *dir; bool ok; } mkdir_req_t;
static void do_mkdir(void *arg)
{
    mkdir_req_t *r = (mkdir_req_t *)arg;
    r->ok = false;
    if (!s_mounted) return;
    mkdir(kRoot, 0755);
    if (mkdir(r->dir, 0755) == 0 || errno == EEXIST) r->ok = true;
}

typedef struct {
    const char *path;
    uint8_t *out;
    size_t cap;
    size_t len;
    bool ok;
} read_req_t;

static void do_read_file(void *arg)
{
    read_req_t *r = (read_req_t *)arg;
    r->ok = false; r->len = 0;
    if (!s_mounted) return;
    FILE *f = fopen(r->path, "rb");
    if (!f) return;
    size_t n = fread(r->out, 1, r->cap, f);
    fclose(f);
    r->len = n;
    r->ok = (n > 0);
}

typedef struct { const char *path; uint32_t freed_bytes; bool is_dir; bool refresh; } rm_req_t;
static void do_remove(void *arg)
{
    rm_req_t *r = (rm_req_t *)arg;
    if (!s_mounted) return;
    if (r->is_dir) rmdir(r->path);
    else unlink(r->path);
    if (r->freed_bytes > 0) {
        uint32_t blk = (r->freed_bytes + 4095u) & ~4095u;
        s_fs_used = s_fs_used > blk ? s_fs_used - blk : 0;
        if (s_pending_chunks > 0) s_pending_chunks--;
    }
    if (r->refresh) refresh_usage_locked();
}

typedef struct { const char *session_id; } purge_sess_t;
static void do_purge_session(void *arg)
{
    purge_sess_t *p = (purge_sess_t *)arg;
    if (!s_mounted || !p->session_id) return;
    char sd[96];
    snprintf(sd, sizeof sd, "%s/%.36s", kRoot, p->session_id);
    DIR *sub = opendir(sd);
    if (sub) {
        struct dirent *fe;
        while ((fe = readdir(sub)) != NULL) {
            if (fe->d_name[0] == '.') continue;
            char fp[128];
            snprintf(fp, sizeof fp, "%s/%.24s", sd, fe->d_name);
            unlink(fp);
        }
        closedir(sub);
    }
    rmdir(sd);
    refresh_usage_locked();
}

typedef struct {
    char ids[MAX_SESS_LIST][40];
    int count;
    uint32_t total_pending;
} list_sess_t;

static void do_list_sessions(void *arg)
{
    list_sess_t *ls = (list_sess_t *)arg;
    ls->count = 0;
    ls->total_pending = 0;
    if (!s_mounted) return;
    DIR *d = opendir(kRoot);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char sd[96];
        snprintf(sd, sizeof sd, "%s/%.36s", kRoot, de->d_name);
        DIR *sub = opendir(sd);
        if (!sub) continue;
        uint32_t chunks = 0;
        bool has_meta = false;
        struct dirent *fe;
        while ((fe = readdir(sub)) != NULL) {
            if (!strcmp(fe->d_name, "meta.json")) has_meta = true;
            else if (parse_chunk_name(fe->d_name, NULL)) chunks++;
        }
        closedir(sub);
        ls->total_pending += chunks;
        if ((has_meta || chunks > 0) && ls->count < MAX_SESS_LIST) {
            snprintf(ls->ids[ls->count++], 40, "%.39s", de->d_name);
        }
    }
    closedir(d);
    s_pending_chunks = ls->total_pending;
}

typedef struct {
    const char *session_id;
    uint32_t min_seq;
    bool found;
    uint32_t seq;
    bool prune_below;
} next_chunk_t;

static void do_find_next_chunk(void *arg)
{
    next_chunk_t *q = (next_chunk_t *)arg;
    q->found = false;
    q->seq = 0xFFFFFFFFu;
    if (!s_mounted) return;
    char sd[96];
    snprintf(sd, sizeof sd, "%s/%.36s", kRoot, q->session_id);
    DIR *sub = opendir(sd);
    if (!sub) return;
    struct dirent *fe;
    bool pruned = false;
    while ((fe = readdir(sub)) != NULL) {
        uint32_t sq = 0;
        if (parse_chunk_name(fe->d_name, &sq)) {
            if (q->prune_below && sq < q->min_seq) {
                char fp[128];
                snprintf(fp, sizeof fp, "%s/c%06u.abec", sd, (unsigned)sq);
                unlink(fp);
                pruned = true;
                continue;
            }
            if (sq >= q->min_seq && sq < q->seq) {
                q->seq = sq;
                q->found = true;
            }
        }
    }
    closedir(sub);
    if (pruned) refresh_usage_locked();
}

/* ---- 0.5.6 read-only usage breakdown (Ajustes > Almacenamiento) ---- */
typedef struct { const char *session_id; uint32_t bytes; bool done; } sess_usage_t;
static void do_session_usage(void *arg)
{
    sess_usage_t *u = (sess_usage_t *)arg;
    u->bytes = 0;
    u->done = false;
    if (!s_mounted || !u->session_id) return;
    char sd[96];
    snprintf(sd, sizeof sd, "%s/%.36s", kRoot, u->session_id);
    DIR *sub = opendir(sd);
    if (!sub) return;
    struct dirent *fe;
    while ((fe = readdir(sub)) != NULL) {
        if (fe->d_name[0] == '.') continue;
        char fp[128];
        struct stat st;
        snprintf(fp, sizeof fp, "%s/%.24s", sd, fe->d_name);
        if (stat(fp, &st) == 0 && S_ISREG(st.st_mode)) u->bytes += (uint32_t)st.st_size;
    }
    closedir(sub);
    char mp[128], buf[256];
    snprintf(mp, sizeof mp, "%s/meta.json", sd);
    FILE *f = fopen(mp, "rb");
    if (f) {
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        u->done = strstr(buf, "\"done\":true") != NULL;
    }
}

static void do_refresh_usage(void *arg) { (void)arg; refresh_usage_locked(); }

/* Runs on the esc_net task: one ab_flash call per session so Escuchar chunk writes can interleave. */
static void usage_scan(void)
{
    ab_esc_usage_t u = { .mounted = s_mounted };
    list_sess_t *ls = (list_sess_t *)ps_malloc(sizeof *ls);
    if (ls) {
        memset(ls, 0, sizeof *ls);
        ab_sys_flash_call_c(do_list_sessions, ls);
        for (int i = 0; i < ls->count; i++) {
            sess_usage_t su = { .session_id = ls->ids[i] };
            ab_sys_flash_call_c(do_session_usage, &su);
            if (su.done) { u.queue_bytes += su.bytes; u.queue_sessions++; }
            else { u.rec_bytes += su.bytes; }
        }
        u.pending_chunks = ls->total_pending;
        free(ls);
    }
    ab_sys_flash_call_c(do_refresh_usage, NULL);
    u.fs_total = s_fs_total;
    u.fs_used = s_fs_used;
    uint32_t known = u.rec_bytes + u.queue_bytes;
    u.other_bytes = u.fs_used > known ? u.fs_used - known : 0;
    xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
    u.gen = s_usage.gen + 1;
    s_usage = u;
    xSemaphoreGive(s_cfg_mx);
}

/* ---- HTTP LAN client (PSRAM-stack esc_net task, never calls flash directly) ---- */
static bool load_bridge_cfg(char *url_out, size_t url_sz, uint8_t key_out[32])
{
    if (!s_cfg_mx) return false;
    xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
    bool ok = s_key_valid && s_url[0] && ab_escuchar_url_allowed(s_url);
    if (ok) {
        snprintf(url_out, url_sz, "%s", s_url);
        memcpy(key_out, s_key_raw, 32);
    }
    xSemaphoreGive(s_cfg_mx);
    return ok;
}

static int http_lan_req(const char *base_url, const uint8_t key_raw[32],
                        const char *method, const char *path,
                        const char *content_type, const uint8_t *body, size_t body_len,
                        int timeout_ms, char *resp_out, size_t resp_cap)
{
    /* Hard safety gate on EVERY request: RFC1918 LAN only, no redirects, never xiaozhi.me or internet */
    if (!ab_escuchar_url_allowed(base_url) || !key_raw) return -1;
    if (resp_out && resp_cap) resp_out[0] = 0;

    char full_url[192];
    snprintf(full_url, sizeof full_url, "%s%s", base_url, path);

    char mac_hex[65];
    ab_escuchar_hmac_hex(key_raw, 32, method, path, body, body_len, mac_hex);

    esp_http_client_method_t m = HTTP_METHOD_GET;
    if (!strcmp(method, "POST")) m = HTTP_METHOD_POST;
    else if (!strcmp(method, "PUT")) m = HTTP_METHOD_PUT;

    esp_http_client_config_t cfg = {
        .url = full_url,
        .method = m,
        .timeout_ms = timeout_ms,
        .disable_auto_redirect = true,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return -1;
    esp_http_client_set_header(h, "X-AB-Mac", mac_hex);
    if (content_type) esp_http_client_set_header(h, "Content-Type", content_type);

    int status = -1;
    if (esp_http_client_open(h, (int)body_len) == ESP_OK) {
        bool wr_ok = true;
        if (body_len > 0 && body) {
            size_t off = 0;
            while (off < body_len) {
                int n = esp_http_client_write(h, (const char *)(body + off), (int)(body_len - off));
                if (n <= 0) { wr_ok = false; break; }
                off += (size_t)n;
            }
        }
        if (wr_ok && esp_http_client_fetch_headers(h) >= 0) {
            status = esp_http_client_get_status_code(h);
            if (resp_out && resp_cap > 1) {
                size_t got = 0;
                int r;
                while (got + 1 < resp_cap && (r = esp_http_client_read(h, resp_out + got, (int)(resp_cap - 1 - got))) > 0) {
                    got += (size_t)r;
                }
                resp_out[got] = 0;
            }
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}

/* Unauthenticated LAN-only GET /v1/health probe (still gated by ab_escuchar_url_allowed, no redirects). */
static bool probe_bridge_health(const char *base_url)
{
    if (!ab_escuchar_url_allowed(base_url)) return false;
    char full_url[128];
    snprintf(full_url, sizeof full_url, "%s/v1/health", base_url);
    esp_http_client_config_t cfg = {
        .url = full_url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 2500,
        .disable_auto_redirect = true,
        .buffer_size = 512,
        .buffer_size_tx = 256,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) return false;
    bool ok = false;
    if (esp_http_client_open(h, 0) == ESP_OK) {
        if (esp_http_client_fetch_headers(h) >= 0) {
            int st = esp_http_client_get_status_code(h);
            char resp[128] = {0};
            int r = esp_http_client_read(h, resp, (int)sizeof(resp) - 1);
            if (r > 0) resp[r] = 0;
            if (st == 200 && (strstr(resp, "\"ok\": true") || strstr(resp, "\"ok\":true"))) {
                ok = true;
            }
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return ok;
}

/* Returns true if any progress (chunk uploaded or session completed/cleaned) was made. */
static bool sync_one_session(const char *session_id, const char *base_url, const uint8_t key_raw[32], uint8_t *chunk_buf)
{
    char meta_path[128];
    snprintf(meta_path, sizeof meta_path, "%s/%.36s/meta.json", kRoot, session_id);
    char meta_buf[512];
    read_req_t rr = { .path = meta_path, .out = (uint8_t *)meta_buf, .cap = sizeof(meta_buf) - 1 };
    ab_sys_flash_call_c(do_read_file, &rr);
    if (!rr.ok) return false;
    meta_buf[rr.len] = 0;

    cJSON *meta = cJSON_Parse(meta_buf);
    if (!meta) return false;
    const char *started_at = cJSON_GetStringValue(cJSON_GetObjectItem(meta, "started_at"));
    const char *fw = cJSON_GetStringValue(cJSON_GetObjectItem(meta, "fw"));
    const char *reason = cJSON_GetStringValue(cJSON_GetObjectItem(meta, "reason"));
    int done = cJSON_IsTrue(cJSON_GetObjectItem(meta, "done")) ? 1 : 0;
    int battery = cJSON_GetObjectItem(meta, "battery") ? cJSON_GetObjectItem(meta, "battery")->valueint : 0;
    uint32_t frames_total = cJSON_GetObjectItem(meta, "frames_total") ? (uint32_t)cJSON_GetObjectItem(meta, "frames_total")->valuedouble : 0;
    uint32_t chunks_total = cJSON_GetObjectItem(meta, "chunks_total") ? (uint32_t)cJSON_GetObjectItem(meta, "chunks_total")->valuedouble : 0;

    /* Skip active recording session if it has no chunks ready yet (avoid needless HTTP traffic) */
    if (!done) {
        next_chunk_t chk = { .session_id = session_id, .min_seq = 0, .prune_below = false };
        ab_sys_flash_call_c(do_find_next_chunk, &chk);
        if (!chk.found) { cJSON_Delete(meta); return false; }
    }

    bool progress = false;
    char resp[384];
    char sbody[320];
    snprintf(sbody, sizeof sbody,
             "{\"session_id\":\"%s\",\"codec\":21,\"sample_rate\":16000,\"frame_ms\":20,\"bitrate\":32000,"
             "\"started_at\":\"%s\",\"fw\":\"%s\"}",
             session_id, started_at ? started_at : "1970-01-01T00:00:00Z", fw ? fw : "0.5.0");
    int st = http_lan_req(base_url, key_raw, "POST", "/v1/escuchar/sessions", "application/json",
                          (const uint8_t *)sbody, strlen(sbody), 6000, resp, sizeof resp);
    if (st != 200 && st != 201 && st != 409) {
        if (st < 0) s_bridge_health = 0;
        s_http_errors++;
        cJSON_Delete(meta);
        return false;
    }
    s_bridge_health = 1;
    s_last_health_ok_us = esp_timer_get_time();

    char cpath[128];
    snprintf(cpath, sizeof cpath, "/v1/escuchar/sessions/%s/cursor", session_id);
    st = http_lan_req(base_url, key_raw, "GET", cpath, NULL, NULL, 0, 6000, resp, sizeof resp);
    if (st != 200) {
        s_http_errors++;
        cJSON_Delete(meta);
        return false;
    }
    uint32_t next_seq = 0;
    bool remote_complete = false;
    cJSON *cj = cJSON_Parse(resp);
    if (cj) {
        cJSON *ns = cJSON_GetObjectItem(cj, "next_seq");
        if (ns) next_seq = (uint32_t)ns->valuedouble;
        remote_complete = cJSON_IsTrue(cJSON_GetObjectItem(cj, "complete"));
        cJSON_Delete(cj);
    }

    /* If bridge already completed this session (e.g. after a previous /complete timeout), purge locally now */
    if (remote_complete && done) {
        purge_sess_t ps = { .session_id = session_id };
        ab_sys_flash_call_c(do_purge_session, &ps);
        ESP_LOGI(TAG, "session %s already complete on bridge; cleaned local files", session_id);
        cJSON_Delete(meta);
        return true;
    }

    for (int burst = 0; burst < 32; burst++) {
        next_chunk_t q = { .session_id = session_id, .min_seq = next_seq, .prune_below = (burst == 0) };
        ab_sys_flash_call_c(do_find_next_chunk, &q);
        if (!q.found) break;

        char fp[128];
        snprintf(fp, sizeof fp, "%s/%.36s/c%06u.abec", kRoot, session_id, (unsigned)q.seq);
        read_req_t cr = { .path = fp, .out = chunk_buf, .cap = AB_ABEC_MAX_CHUNK_LEN };
        ab_sys_flash_call_c(do_read_file, &cr);
        if (!cr.ok) break;

        char upath[128];
        snprintf(upath, sizeof upath, "/v1/escuchar/sessions/%s/chunks/%u", session_id, (unsigned)q.seq);
        st = http_lan_req(base_url, key_raw, "PUT", upath, "application/octet-stream",
                          chunk_buf, cr.len, 15000, resp, sizeof resp);
        if (st == 200 || st == 201) {
            s_bridge_health = 1;
            s_last_health_ok_us = esp_timer_get_time();
            rm_req_t rm = { .path = fp, .freed_bytes = (uint32_t)cr.len, .is_dir = false, .refresh = false };
            ab_sys_flash_call_c(do_remove, &rm);
            s_synced_chunks++;
            next_seq = q.seq + 1;
            progress = true;
        } else {
            if (st < 0) s_bridge_health = 0;
            ESP_LOGW(TAG, "PUT chunk %u failed (http %d)", (unsigned)q.seq, st);
            s_http_errors++;
            cJSON_Delete(meta);
            return progress;
        }
    }

    if (done) {
        next_chunk_t rem = { .session_id = session_id, .min_seq = 0, .prune_below = false };
        ab_sys_flash_call_c(do_find_next_chunk, &rem);
        if (!rem.found) {
            char comp_path[128], comp_body[192];
            snprintf(comp_path, sizeof comp_path, "/v1/escuchar/sessions/%s/complete", session_id);
            snprintf(comp_body, sizeof comp_body,
                     "{\"reason\":\"%s\",\"battery\":%d,\"frames_total\":%u,\"chunks_total\":%u}",
                     reason ? reason : "user", battery, (unsigned)frames_total, (unsigned)chunks_total);
            /* bridge.py runs Opus->WAV + Whisper synchronously on /complete -> allow 60 s */
            st = http_lan_req(base_url, key_raw, "POST", comp_path, "application/json",
                              (const uint8_t *)comp_body, strlen(comp_body), 60000, resp, sizeof resp);
            if (st == 200 || st == 201) {
                purge_sess_t ps = { .session_id = session_id };
                ab_sys_flash_call_c(do_purge_session, &ps);
                ESP_LOGI(TAG, "session %s synced & cleaned", session_id);
                progress = true;
            } else {
                s_http_errors++;
            }
        }
    }

    cJSON_Delete(meta);
    return progress;
}

static void sync_task(void *arg)
{
    (void)arg;
    uint8_t *chunk_buf = (uint8_t *)ps_malloc(AB_ABEC_MAX_CHUNK_LEN);
    if (!chunk_buf) {
        ESP_LOGE(TAG, "no PSRAM for HTTP chunk buffer");
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10000));
        if (!s_mounted) continue;
        if (s_usage_req) { s_usage_req = false; usage_scan(); }
        char url[64];
        uint8_t key_raw[32];
        if (!load_bridge_cfg(url, sizeof url, key_raw)) {
            s_bridge_health = -1;
            continue;
        }
        if (!ab_sys_wifi_connected()) {
            s_bridge_health = 0;
            ab_zeroize(key_raw, sizeof key_raw);
            continue;
        }

        /* Loop immediately while making progress; iterate ALL sessions to prevent HoL starvation */
        bool any_progress;
        do {
            any_progress = false;
            list_sess_t ls = {0};
            ab_sys_flash_call_c(do_list_sessions, &ls);
            for (int i = 0; i < ls.count && ab_sys_wifi_connected(); i++) {
                if (sync_one_session(ls.ids[i], url, key_raw, chunk_buf)) {
                    any_progress = true;
                }
            }
        } while (any_progress && ab_sys_wifi_connected());

        /* Refresh /v1/health probe if we have not seen a healthy HTTP response in the last 10 s */
        int64_t now_us = esp_timer_get_time();
        if (ab_sys_wifi_connected() && (s_bridge_health <= 0 || (now_us - s_last_health_ok_us) >= 10000000LL)) {
            bool hok = probe_bridge_health(url);
            s_bridge_health = hok ? 1 : 0;
            if (hok) s_last_health_ok_us = esp_timer_get_time();
        }

        list_sess_t after = {0};
        ab_sys_flash_call_c(do_list_sessions, &after);
        ab_zeroize(key_raw, sizeof key_raw);
    }
}

bool ab_escuchar_store_init(void)
{
    if (!s_cfg_mx) s_cfg_mx = xSemaphoreCreateMutex();
    if (!s_cfg_mx) return false;

    char u[64] = {0}, kh[68] = {0};
    uint8_t raw[32];
    if (ab_sys_ext_get_str(kNvsUrl, u, sizeof u) && ab_sys_ext_get_str(kNvsKey, kh, sizeof kh)) {
        if (ab_escuchar_url_allowed(u) && ab_hex_decode_32(kh, raw)) {
            xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
            snprintf(s_url, sizeof s_url, "%s", u);
            memcpy(s_key_raw, raw, 32);
            s_key_valid = true;
            xSemaphoreGive(s_cfg_mx);
            ESP_LOGI(TAG, "LAN bridge configured: %s (hmac=set)", s_url);
        }
    }
    ab_zeroize(kh, sizeof kh);
    ab_zeroize(raw, sizeof raw);

    bool ok = false;
    ab_sys_flash_call_c(do_mount, &ok);
    if (!ok) return false;

    if (!s_sync_task) {
        if (xTaskCreatePinnedToCoreWithCaps(sync_task, "esc_net", 6144, NULL, 3, &s_sync_task, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
            s_sync_task = NULL;
        }
    }
    return true;
}

bool ab_escuchar_store_set_bridge(const char *url, const char *key_hex64)
{
    uint8_t raw[32];
    if (!url || !key_hex64) return false;
    if (!ab_escuchar_url_allowed(url)) {
        ESP_LOGW(TAG, "rejected bridge URL (must be RFC1918 http://a.b.c.d[:port], never xiaozhi.me)");
        return false;
    }
    if (!ab_hex_decode_32(key_hex64, raw)) {
        ESP_LOGW(TAG, "rejected bridge key (must be 64 hex chars = 32 raw bytes)");
        return false;
    }
    if (!ab_sys_ext_set_str(kNvsUrl, url) || !ab_sys_ext_set_str(kNvsKey, key_hex64)) {
        ab_zeroize(raw, sizeof raw);
        ESP_LOGW(TAG, "failed saving bridge config to nvs_ext");
        return false;
    }
    if (!s_cfg_mx) s_cfg_mx = xSemaphoreCreateMutex();
    if (s_cfg_mx) {
        xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
        snprintf(s_url, sizeof s_url, "%s", url);
        memcpy(s_key_raw, raw, 32);
        s_key_valid = true;
        xSemaphoreGive(s_cfg_mx);
    }
    ab_zeroize(raw, sizeof raw);
    ESP_LOGI(TAG, "LAN bridge saved: %s (hmac=set)", url);
    ab_escuchar_store_kick_sync();
    return true;
}

bool ab_escuchar_store_clear_bridge(void)
{
    ab_sys_ext_erase(kNvsUrl);
    ab_sys_ext_erase(kNvsKey);
    if (s_cfg_mx) {
        xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
        s_url[0] = 0;
        ab_zeroize(s_key_raw, sizeof s_key_raw);
        s_key_valid = false;
        xSemaphoreGive(s_cfg_mx);
    }
    ESP_LOGI(TAG, "LAN bridge cleared");
    return true;
}

bool ab_escuchar_store_has_bridge(char *url_out, size_t url_sz)
{
    if (!s_cfg_mx) return false;
    xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
    bool ok = s_key_valid && s_url[0] && ab_escuchar_url_allowed(s_url);
    if (ok && url_out && url_sz) snprintf(url_out, url_sz, "%s", s_url);
    xSemaphoreGive(s_cfg_mx);
    return ok;
}

bool ab_escuchar_store_begin_session(const char *session_id, const char *started_at, const char *fw)
{
    if (!s_mounted && !ab_escuchar_store_init()) return false;
    char sd[96];
    snprintf(sd, sizeof sd, "%s/%.36s", kRoot, session_id);
    mkdir_req_t mr = { .dir = sd };
    ab_sys_flash_call_c(do_mkdir, &mr);
    if (!mr.ok) return false;

    char mp[128], mt[128], body[320];
    snprintf(mp, sizeof mp, "%s/meta.json", sd);
    snprintf(mt, sizeof mt, "%s/meta.tmp", sd);
    snprintf(body, sizeof body,
             "{\"session_id\":\"%s\",\"started_at\":\"%s\",\"fw\":\"%s\",\"done\":false,"
             "\"reason\":\"\",\"battery\":0,\"frames_total\":0,\"chunks_total\":0}",
             session_id, started_at ? started_at : "1970-01-01T00:00:00Z", fw ? fw : "0.5.0");
    write_req_t wr = { .path = mp, .tmp_path = mt, .data = (const uint8_t *)body, .len = strlen(body), .check_cap = false };
    ab_sys_flash_call_c(do_write_file, &wr);
    return wr.ok;
}

void ab_escuchar_store_abort_session(const char *session_id)
{
    if (!s_mounted || !session_id || !session_id[0]) return;
    purge_sess_t ps = { .session_id = session_id };
    ab_sys_flash_call_c(do_purge_session, &ps);
}

bool ab_escuchar_store_write_chunk(const char *session_id, uint32_t seq, const uint8_t *abec, size_t len)
{
    if (!s_mounted || !session_id || !abec || len == 0) return false;
    char fp[128], tp[128];
    snprintf(fp, sizeof fp, "%s/%.36s/c%06u.abec", kRoot, session_id, (unsigned)seq);
    snprintf(tp, sizeof tp, "%s/%.36s/c%06u.tmp", kRoot, session_id, (unsigned)seq);
    write_req_t wr = { .path = fp, .tmp_path = tp, .data = abec, .len = len, .check_cap = true };
    ab_sys_flash_call_c(do_write_file, &wr);
    if (wr.ok) ab_escuchar_store_kick_sync();
    return wr.ok;
}

bool ab_escuchar_store_end_session(const char *session_id, const char *reason, int battery,
                                   uint32_t frames_total, uint32_t chunks_total)
{
    if (!s_mounted || !session_id) return false;
    char mp[128], mt[128], old_buf[512];
    snprintf(mp, sizeof mp, "%s/%.36s/meta.json", kRoot, session_id);
    snprintf(mt, sizeof mt, "%s/%.36s/meta.tmp", kRoot, session_id);

    char started_at[32] = "1970-01-01T00:00:00Z";
    char fw[32] = "0.5.0";
    read_req_t rr = { .path = mp, .out = (uint8_t *)old_buf, .cap = sizeof(old_buf) - 1 };
    ab_sys_flash_call_c(do_read_file, &rr);
    if (rr.ok) {
        old_buf[rr.len] = 0;
        cJSON *m = cJSON_Parse(old_buf);
        if (m) {
            const char *sa = cJSON_GetStringValue(cJSON_GetObjectItem(m, "started_at"));
            const char *f = cJSON_GetStringValue(cJSON_GetObjectItem(m, "fw"));
            if (sa) snprintf(started_at, sizeof started_at, "%s", sa);
            if (f) snprintf(fw, sizeof fw, "%s", f);
            cJSON_Delete(m);
        }
    }

    char body[360];
    snprintf(body, sizeof body,
             "{\"session_id\":\"%s\",\"started_at\":\"%s\",\"fw\":\"%s\",\"done\":true,"
             "\"reason\":\"%s\",\"battery\":%d,\"frames_total\":%u,\"chunks_total\":%u}",
             session_id, started_at, fw, reason ? reason : "user", battery,
             (unsigned)frames_total, (unsigned)chunks_total);
    write_req_t wr = { .path = mp, .tmp_path = mt, .data = (const uint8_t *)body, .len = strlen(body), .check_cap = false };
    ab_sys_flash_call_c(do_write_file, &wr);
    if (wr.ok) ab_escuchar_store_kick_sync();
    return wr.ok;
}

void ab_escuchar_store_kick_sync(void)
{
    if (s_sync_task) xTaskNotifyGive(s_sync_task);
}

void ab_escuchar_store_stats(ab_esc_store_stats_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->mounted = s_mounted;
    out->fs_total = s_fs_total;
    out->fs_used = s_fs_used;
    out->pending_chunks = s_pending_chunks;
    out->synced_chunks = s_synced_chunks;
    out->http_errors = s_http_errors;
    out->bridge_set = ab_escuchar_store_has_bridge(out->bridge_url, sizeof out->bridge_url);
    out->bridge_health = out->bridge_set ? s_bridge_health : -1;
}

void ab_escuchar_store_request_usage(void)
{
    s_usage_req = true;
    ab_escuchar_store_kick_sync();
}

void ab_escuchar_store_usage(ab_esc_usage_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!s_cfg_mx) return;
    xSemaphoreTake(s_cfg_mx, portMAX_DELAY);
    *out = s_usage;
    xSemaphoreGive(s_cfg_mx);
    out->mounted = s_mounted;
}
#endif
