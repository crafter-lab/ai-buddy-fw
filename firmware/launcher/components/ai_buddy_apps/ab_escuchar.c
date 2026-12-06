#include "ab_escuchar.h"
#include "ab_escuchar_abec.h"
#include "ab_escuchar_ble.h"
#include "ab_escuchar_store.h"
#include "ab_audio_cap.h"
#include "ab_xz.h"
#include "ab_sys_c.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef AB_QEMU
#include "esp_timer.h"
#include "esp_log.h"
static const char *TAG = "AbEsc";
static ab_esc_info_t s_qi;
static int64_t s_q_start_us;
void ab_escuchar_init(void)
{
    ab_escuchar_store_init();
    s_qi.storage_cap = AB_ESC_STORAGE_CAP_BYTES;
}
bool ab_escuchar_start(void)
{
    if (s_qi.state == AB_ESC_RECORDING) return true;
    ab_escuchar_format_session_id(2026, 12, 4, 15, 30, 0, 0x1a2b, s_qi.session_id, sizeof s_qi.session_id);
    ab_audio_cap_acquire(AB_CAP_USER_ESCUCHAR);
    ab_escuchar_ble_start();
    ab_escuchar_store_begin_session(s_qi.session_id, "2026-12-04T15:30:00Z", "0.5.0-qemu");
    s_q_start_us = esp_timer_get_time();
    s_qi.state = AB_ESC_RECORDING;
    s_qi.start_seq++;
    s_qi.ble_active = ab_escuchar_ble_is_enabled();
    ESP_LOGI(TAG, "QEMU escuchar start: %s", s_qi.session_id);
    return true;
}
void ab_escuchar_stop(const char *reason)
{
    if (s_qi.state != AB_ESC_RECORDING) return;
    snprintf(s_qi.last_stop_reason, sizeof s_qi.last_stop_reason, "%s", reason ? reason : "user");
    /* 0.5.6: no encoder in QEMU, so synthesize what a 32 kb/s session of this length leaves behind (5 s ABEC chunks). */
    s_qi.elapsed_ms = (uint32_t)((esp_timer_get_time() - s_q_start_us) / 1000LL);
    s_qi.last_seq = s_qi.start_seq;
    s_qi.last_duration_ms = s_qi.elapsed_ms;
    s_qi.last_chunks = (s_qi.elapsed_ms + 4999u) / 5000u;
    s_qi.last_bytes = s_qi.elapsed_ms * 4u;
    ab_escuchar_store_end_session(s_qi.session_id, s_qi.last_stop_reason, 85, s_qi.frames_total, s_qi.chunks_written);
    ab_audio_cap_release(AB_CAP_USER_ESCUCHAR);
    ab_escuchar_ble_stop();
    s_qi.state = AB_ESC_IDLE;
    s_qi.ble_active = false;
    ESP_LOGI(TAG, "QEMU escuchar stop: %s", s_qi.last_stop_reason);
}
bool ab_escuchar_recording(void) { return s_qi.state == AB_ESC_RECORDING; }
static const char *esc_started_at(void) { return "2026-12-04T15:30:00Z"; }
void ab_escuchar_info(ab_esc_info_t *out)
{
    if (!out) return;
    if (s_qi.state == AB_ESC_RECORDING) {
        s_qi.elapsed_ms = (uint32_t)((esp_timer_get_time() - s_q_start_us) / 1000LL);
    }
    ab_esc_store_stats_t st;
    ab_escuchar_store_stats(&st);
    s_qi.pending_chunks = st.pending_chunks;
    s_qi.synced_chunks = st.synced_chunks;
    s_qi.storage_used = st.fs_used;
    s_qi.bridge_set = st.bridge_set;
    *out = s_qi;
}
void ab_escuchar_serial_cmd(const char *arg) { (void)arg; }
#else

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_opus_enc.h"

static const char *TAG = "AbEsc";

static SemaphoreHandle_t s_mx;
static TaskHandle_t s_enc_task;
static volatile ab_esc_state_t s_state = AB_ESC_IDLE;
static volatile bool s_start_req;
static volatile bool s_stop_req;
static char s_stop_reason[24];
static char s_session_id[40];
static char s_started_at[32];
static char s_last_stop_reason[24];
static int64_t s_start_us;
static volatile uint32_t s_start_seq;
static volatile uint32_t s_frames_total;
static volatile uint32_t s_chunks_written;
static volatile uint64_t s_enc_us_sum;
static volatile uint32_t s_enc_us_max;
static volatile bool s_ble_ram_fallback;
static volatile uint32_t s_bytes_written;      /* 0.5.6: ABEC bytes of the current session */
static uint32_t s_last_seq, s_last_dur_ms, s_last_chunks, s_last_bytes;   /* last finished session, under s_mx */

static void *ps_malloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

static int current_battery_pct(bool *valid_out, bool *chg_out)
{
    int pct = 100;
    bool chg = false;
    bool ok = ab_sys_battery(&pct, &chg);
    if (valid_out) *valid_out = ok;
    if (chg_out) *chg_out = chg;
    return ok ? pct : -1;
}

static uint32_t elapsed_ms_now(void)
{
    if (s_state != AB_ESC_RECORDING || s_start_us <= 0) return 0;
    int64_t dt = (esp_timer_get_time() - s_start_us) / 1000LL;
    return dt > 0 ? (uint32_t)dt : 0;
}

static void send_ble_start_msg(void)
{
    if (s_state != AB_ESC_RECORDING) return;
    int batt = current_battery_pct(NULL, NULL);
    if (batt < 0) batt = 0;
    const char *fw = esp_app_get_description()->version;
    char msg[240];
    snprintf(msg, sizeof msg,
             "{\"cmd\":\"escuchar.start\",\"v\":1,\"id\":\"%s\",\"codec\":21,\"sr\":16000,"
             "\"frame_ms\":20,\"bitrate\":32000,\"t_ms\":%u,\"battery\":%d,\"fw\":\"%s\"}",
             s_session_id, (unsigned)elapsed_ms_now(), batt, fw ? fw : "0.5.0");
    ab_escuchar_ble_send_ctrl(msg);
}

static void send_ble_mark(const char *kind)
{
    if (s_state != AB_ESC_RECORDING || !kind) return;
    char msg[160];
    snprintf(msg, sizeof msg,
             "{\"cmd\":\"escuchar.mark\",\"v\":1,\"id\":\"%s\",\"t_ms\":%u,\"kind\":\"%s\"}",
             s_session_id, (unsigned)elapsed_ms_now(), kind);
    ab_escuchar_ble_send_ctrl(msg);
}

static void send_ble_stop_msg(const char *reason, int batt, uint32_t frames)
{
    char msg[192];
    snprintf(msg, sizeof msg,
             "{\"cmd\":\"escuchar.stop\",\"v\":1,\"id\":\"%s\",\"t_ms\":%u,\"reason\":\"%s\","
             "\"battery\":%d,\"frames_total\":%u}",
             s_session_id, (unsigned)elapsed_ms_now(), reason ? reason : "user",
             batt >= 0 ? batt : 0, (unsigned)frames);
    ab_escuchar_ble_send_ctrl(msg);
}

static void on_xz_tts(bool speaking)
{
    if (s_state != AB_ESC_RECORDING) return;
    send_ble_mark(speaking ? "buddy_tts_start" : "buddy_tts_end");
}

static void on_ble_link(bool connected, bool authenticated, bool nus_ready)
{
    if (s_state != AB_ESC_RECORDING) return;
    if (connected && authenticated && nus_ready) {
        send_ble_start_msg();
    } else if (!connected) {
        ESP_LOGI(TAG, "BLE link dropped while recording; ABEC offline buffer continues");
    }
}

static void on_ble_rx_line(const char *json_line)
{
    if (!json_line || !json_line[0]) return;
    if (strstr(json_line, "escuchar.cursor")) {
        ab_escuchar_store_kick_sync();
    }
    ESP_LOGI(TAG, "BLE ctrl rx (%u B)", (unsigned)strlen(json_line));
}

static void *open_opus_codec21(void)
{
    /* escuchar-if-v1 §3.1: Codec 21 = Opus 16 kHz mono, 20 ms, 32 kbps VBR, comp 3, DTX=off, FEC=off, LOWDELAY */
    esp_opus_enc_config_t ec = {
        .sample_rate = ESP_AUDIO_SAMPLE_RATE_16K,
        .channel = ESP_AUDIO_MONO,
        .bits_per_sample = ESP_AUDIO_BIT16,
        .bitrate = 32000,
        .frame_duration = ESP_OPUS_ENC_FRAME_DURATION_20_MS,
        .application_mode = ESP_OPUS_ENC_APPLICATION_LOWDELAY,
        .complexity = 3,
        .enable_fec = false,
        .enable_dtx = false,
        .enable_vbr = true,
    };
    void *enc = NULL;
    if (esp_opus_enc_open(&ec, sizeof ec, &enc) != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "esp_opus_enc_open (codec 21) failed");
        return NULL;
    }
    return enc;
}

static void enc_task(void *arg)
{
    (void)arg;
    int16_t *pcm = (int16_t *)ps_malloc(AB_CAP_FRAME_BYTES);
    /* 0.5.1: esp_opus_enc_process() checks out.len >= get_frame_size() (180 B @ 32 kb/s 20 ms); allocate >= 256 B
     * and enforce encoded_bytes <= AB_ABEC_MAX_OPUS_BYTES (160 B) without truncation. */
    size_t opus_buf_cap = 256;
    uint8_t *opus = (uint8_t *)ps_malloc(opus_buf_cap);
    uint8_t *abec_buf = (uint8_t *)ps_malloc(AB_ABEC_MAX_CHUNK_LEN);
    if (!pcm || !opus || !abec_buf) {
        ESP_LOGE(TAG, "no PSRAM for Escuchar buffers");
        free(pcm); free(opus); free(abec_buf);
        vTaskDelete(NULL);
        return;
    }

    ab_abec_builder_t builder;
    ab_abec_init(&builder, abec_buf, AB_ABEC_MAX_CHUNK_LEN);

    for (;;) {
        if (!s_start_req) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
            continue;
        }

        /* ---- Async session startup (off LVGL thread) ---- */
        bool bvalid = false, bchg = false;
        int bpct = current_battery_pct(&bvalid, &bchg);
        if (bvalid && !bchg && bpct <= AB_ESC_MIN_BATT_PCT) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            snprintf(s_last_stop_reason, sizeof s_last_stop_reason, "battery");
            s_start_req = false;
            xSemaphoreGive(s_mx);
            ESP_LOGW(TAG, "refusing start: battery %d%% <= %d%%", bpct, AB_ESC_MIN_BATT_PCT);
            continue;
        }

        void *enc = open_opus_codec21();
        if (!enc) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            snprintf(s_last_stop_reason, sizeof s_last_stop_reason, "error");
            s_start_req = false;
            xSemaphoreGive(s_mx);
            continue;
        }
        int enc_in_sz = AB_CAP_FRAME_BYTES, enc_out_sz = 180;
        if (esp_opus_enc_get_frame_size(enc, &enc_in_sz, &enc_out_sz) == ESP_AUDIO_ERR_OK && enc_out_sz > (int)opus_buf_cap) {
            uint8_t *nb = (uint8_t *)ps_malloc((size_t)enc_out_sz);
            if (nb) { free(opus); opus = nb; opus_buf_cap = (size_t)enc_out_sz; }
        }
        ESP_LOGI(TAG, "opus codec 21 ready: in_sz=%d out_req=%d buf_cap=%u", enc_in_sz, enc_out_sz, (unsigned)opus_buf_cap);

        /* Single evaluation of time validity (no torn timestamp) */
        time_t now = time(NULL);
        struct tm g = {0};
        gmtime_r(&now, &g);
        bool tvalid = ab_sys_time_synced() || g.tm_year >= 126;
        int yr = tvalid ? (g.tm_year + 1900) : 1970;
        int mo = tvalid ? (g.tm_mon + 1) : 1;
        int md = tvalid ? g.tm_mday : 1;
        int hr = tvalid ? g.tm_hour : 0;
        int mn = tvalid ? g.tm_min : 0;
        int sc = tvalid ? g.tm_sec : 0;
        uint16_t r16 = (uint16_t)(esp_random() & 0xFFFFu);

        char sid[40], sa[32];
        ab_escuchar_format_session_id(yr, mo, md, hr, mn, sc, r16, sid, sizeof sid);
        snprintf(sa, sizeof sa, "%04u-%02u-%02uT%02u:%02u:%02uZ",
                 (unsigned)yr % 10000u, (unsigned)mo % 100u, (unsigned)md % 100u,
                 (unsigned)hr % 100u, (unsigned)mn % 100u, (unsigned)sc % 100u);

        if (!ab_audio_cap_acquire(AB_CAP_USER_ESCUCHAR)) {
            esp_opus_enc_close(enc);
            xSemaphoreTake(s_mx, portMAX_DELAY);
            snprintf(s_last_stop_reason, sizeof s_last_stop_reason, "error");
            s_start_req = false;
            xSemaphoreGive(s_mx);
            continue;
        }

        const char *fw = esp_app_get_description()->version;
        if (!ab_escuchar_store_begin_session(sid, sa, fw ? fw : "0.5.0")) {
            ESP_LOGW(TAG, "storage begin_session failed; continuing (BLE-only if active)");
        }

        /* Start NimBLE on demand; if EITHER live internal RAM or transient startup min dips below 40 KB floor,
         * tear down BLE automatically (Option B fallback) and keep LittleFS + HTTP LAN running cleanly. */
        bool ram_fb = false;
        if (ab_escuchar_ble_is_enabled()) {
            if (ab_escuchar_ble_start()) {
                size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                size_t int_min  = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                if (int_free < AB_ESC_RAM_FLOOR_BYTES || int_min < AB_ESC_RAM_FLOOR_BYTES) {
                    ESP_LOGW(TAG, "BLE start RAM floor breach (int=%u min=%u < 40 KB); auto-fallback to LittleFS+LAN",
                             (unsigned)int_free, (unsigned)int_min);
                    ram_fb = true;
                    ab_escuchar_ble_teardown();
                }
            }
        }

        xSemaphoreTake(s_mx, portMAX_DELAY);
        snprintf(s_session_id, sizeof s_session_id, "%s", sid);
        snprintf(s_started_at, sizeof s_started_at, "%s", sa);
        s_start_us = esp_timer_get_time();
        s_frames_total = 0;
        s_chunks_written = 0;
        s_bytes_written = 0;
        s_enc_us_sum = 0;
        s_enc_us_max = 0;
        s_ble_ram_fallback = ram_fb;
        s_last_stop_reason[0] = 0;
        s_start_req = false;
        s_state = AB_ESC_RECORDING;
        s_start_seq++;
        xSemaphoreGive(s_mx);

        ESP_LOGI(TAG, "session started: %s (ble=%d fallback=%d)",
                 s_session_id, ab_escuchar_ble_is_enabled() && !ram_fb, ram_fb);

        /* ---- Recording loop ---- */
        ab_abec_reset(&builder);
        uint16_t pkt_num = 0;
        uint32_t seq = 0;
        int low_batt_hits = 0;
        int64_t last_guard_us = esp_timer_get_time();
        char reason[24] = "user";

        while (!s_stop_req) {
            int pk = 0;
            if (ab_audio_cap_read(AB_CAP_USER_ESCUCHAR, pcm, 100, &pk)) {
                esp_audio_enc_in_frame_t in = { .buffer = (uint8_t *)pcm, .len = AB_CAP_FRAME_BYTES };
                /* Pass full buffer (>= esp_opus_enc_get_frame_size() = 180 B); filter >160 B without truncating */
                esp_audio_enc_out_frame_t out = { .buffer = opus, .len = (uint32_t)opus_buf_cap };
                int64_t t0 = esp_timer_get_time();
                esp_audio_err_t er = esp_opus_enc_process(enc, &in, &out);
                uint32_t dt_us = (uint32_t)(esp_timer_get_time() - t0);

                if (er == ESP_AUDIO_ERR_OK && out.encoded_bytes > AB_ABEC_MAX_OPUS_BYTES) {
                    ESP_LOGW(TAG, "opus frame %u B > 160 B cap; dropped (not truncated)", (unsigned)out.encoded_bytes);
                } else if (er == ESP_AUDIO_ERR_OK && out.encoded_bytes > 0) {
                    if (dt_us > s_enc_us_max) s_enc_us_max = dt_us;
                    s_enc_us_sum += dt_us;
                    uint16_t olen = (uint16_t)out.encoded_bytes;
                    uint8_t flags = ab_xz_is_speaking() ? AB_ABEC_FLAG_BUDDY_TTS : 0;

                    ab_escuchar_ble_send_opus(pkt_num, opus, olen);
                    ab_abec_append(&builder, pkt_num, flags, opus, olen);
                    pkt_num++;
                    s_frames_total++;

                    if (builder.frame_count >= AB_ABEC_MAX_FRAMES) {
                        size_t clen = ab_abec_finalize(&builder);
                        if (clen > 0) {
                            if (ab_escuchar_store_write_chunk(s_session_id, seq, builder.buf, clen)) {
                                seq++;
                                s_chunks_written = seq;
                                s_bytes_written += (uint32_t)clen;
                            } else {
                                /* Never silently splice timeline if LittleFS hits 14 MiB cap */
                                ESP_LOGW(TAG, "storage cap/write failed at seq=%u; stopping cleanly", (unsigned)seq);
                                snprintf(reason, sizeof reason, "error");
                                s_stop_req = true;
                            }
                        }
                        ab_abec_reset(&builder);
                    }
                }
            }

            /* 1-second autonomous guardrails: 4 h max duration, <= 10% battery, 40 KB RAM floor */
            int64_t now_us = esp_timer_get_time();
            if (now_us - last_guard_us >= 1000000LL) {
                last_guard_us = now_us;
                if (elapsed_ms_now() >= AB_ESC_MAX_DURATION_MS) {
                    ESP_LOGW(TAG, "4 h max duration reached; stopping");
                    snprintf(reason, sizeof reason, "max_duration");
                    s_stop_req = true;
                }
                bool bv = false, bc = false;
                int bp = current_battery_pct(&bv, &bc);
                if (bv && !bc && bp <= AB_ESC_MIN_BATT_PCT) {
                    low_batt_hits++;
                    if (low_batt_hits >= 3) {
                        ESP_LOGW(TAG, "battery <= %d%% (%d%%); stopping", AB_ESC_MIN_BATT_PCT, bp);
                        snprintf(reason, sizeof reason, "battery");
                        s_stop_req = true;
                    }
                } else {
                    low_batt_hits = 0;
                }
                ab_esc_ble_status_t bst;
                ab_escuchar_ble_status(&bst);
                if (bst.running) {
                    size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                    if (int_free < AB_ESC_RAM_FLOOR_BYTES) {
                        ESP_LOGW(TAG, "internal RAM %u B < 40 KB with BLE; tearing down BLE, keeping LittleFS+LAN",
                                 (unsigned)int_free);
                        s_ble_ram_fallback = true;
                        ab_escuchar_ble_teardown();
                    }
                }
            }
        }

        /* ---- Clean shutdown ---- */
        xSemaphoreTake(s_mx, portMAX_DELAY);
        if (s_stop_reason[0]) snprintf(reason, sizeof reason, "%s", s_stop_reason);
        xSemaphoreGive(s_mx);

        if (builder.frame_count > 0) {
            size_t clen = ab_abec_finalize(&builder);
            if (clen > 0 && ab_escuchar_store_write_chunk(s_session_id, seq, builder.buf, clen)) {
                seq++;
                s_chunks_written = seq;
                s_bytes_written += (uint32_t)clen;
            }
            ab_abec_reset(&builder);
        }
        int end_batt = current_battery_pct(NULL, NULL);
        send_ble_stop_msg(reason, end_batt, s_frames_total);
        if (seq > 0) {
            ab_escuchar_store_end_session(s_session_id, reason, end_batt >= 0 ? end_batt : 0, s_frames_total, seq);
        } else {
            ab_escuchar_store_abort_session(s_session_id);
        }
        ab_audio_cap_release(AB_CAP_USER_ESCUCHAR);
        ab_escuchar_ble_stop();
        esp_opus_enc_close(enc);

        xSemaphoreTake(s_mx, portMAX_DELAY);
        snprintf(s_last_stop_reason, sizeof s_last_stop_reason, "%s", reason);
        s_last_seq = s_start_seq;
        s_last_dur_ms = elapsed_ms_now();
        s_last_chunks = seq;
        s_last_bytes = s_bytes_written;
        s_stop_reason[0] = 0;
        s_stop_req = false;
        s_state = AB_ESC_IDLE;
        xSemaphoreGive(s_mx);

        ESP_LOGI(TAG, "session %s ended (%s): frames=%u chunks=%u enc_us_max=%u",
                 s_session_id, s_last_stop_reason, (unsigned)s_frames_total,
                 (unsigned)s_chunks_written, (unsigned)s_enc_us_max);
    }
}

void ab_escuchar_init(void)
{
    if (!s_mx) s_mx = xSemaphoreCreateMutex();
    ab_escuchar_store_init();
    ab_xz_set_tts_cb(on_xz_tts);
    ab_escuchar_ble_set_callbacks(on_ble_rx_line, on_ble_link);
    if (!s_enc_task) {
        if (xTaskCreatePinnedToCoreWithCaps(enc_task, "esc_enc", 32768, NULL, 5, &s_enc_task, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
            s_enc_task = NULL;
            ESP_LOGE(TAG, "failed creating esc_enc task");
        }
    }
}

bool ab_escuchar_start(void)
{
    if (!s_mx || !s_enc_task) ab_escuchar_init();
    if (!s_mx || !s_enc_task) return false;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_state == AB_ESC_RECORDING || s_start_req) {
        xSemaphoreGive(s_mx);
        return true;
    }
    s_stop_req = false;
    s_stop_reason[0] = 0;
    s_start_req = true;
    xSemaphoreGive(s_mx);
    xTaskNotifyGive(s_enc_task);
    return true;
}

void ab_escuchar_stop(const char *reason)
{
    if (!s_mx) return;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_state == AB_ESC_RECORDING && !s_stop_req) {
        snprintf(s_stop_reason, sizeof s_stop_reason, "%s", (reason && reason[0]) ? reason : "user");
        s_stop_req = true;
    } else if (s_start_req) {
        s_start_req = false;
    }
    xSemaphoreGive(s_mx);
}

bool ab_escuchar_recording(void) { return s_state == AB_ESC_RECORDING; }
static const char *esc_started_at(void) { return s_started_at; }

void ab_escuchar_info(ab_esc_info_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (s_mx) xSemaphoreTake(s_mx, portMAX_DELAY);
    out->state = s_state;
    snprintf(out->session_id, sizeof out->session_id, "%s", s_session_id);
    snprintf(out->last_stop_reason, sizeof out->last_stop_reason, "%s", s_last_stop_reason);
    out->elapsed_ms = elapsed_ms_now();
    out->frames_total = s_frames_total;
    out->chunks_written = s_chunks_written;
    out->enc_us_avg = s_frames_total ? (uint32_t)(s_enc_us_sum / s_frames_total) : 0;
    out->enc_us_max = s_enc_us_max;
    out->start_seq = s_start_seq;
    out->ble_ram_fallback = s_ble_ram_fallback;
    out->last_seq = s_last_seq;
    out->last_duration_ms = s_last_dur_ms;
    out->last_chunks = s_last_chunks;
    out->last_bytes = s_last_bytes;
    if (s_mx) xSemaphoreGive(s_mx);

    ab_esc_ble_status_t bst;
    ab_escuchar_ble_status(&bst);
    out->ble_active = bst.running && (bst.advertising || bst.connected);
    out->ble_connected = bst.connected;
    out->ble_encrypted = bst.encrypted;
    out->passkey_active = bst.passkey_active;
    out->passkey = bst.passkey;

    ab_esc_store_stats_t st;
    ab_escuchar_store_stats(&st);
    out->pending_chunks = st.pending_chunks;
    out->synced_chunks = st.synced_chunks;
    out->storage_used = st.fs_used;
    out->storage_cap = AB_ESC_STORAGE_CAP_BYTES;
    out->bridge_set = st.bridge_set;
    out->bridge_health = st.bridge_health;
}

void ab_escuchar_serial_cmd(const char *arg)
{
    if (!arg || !arg[0]) return;
    if (!strcmp(arg, "start")) {
        ESP_LOGI(TAG, "serial: esc start -> %s", ab_escuchar_start() ? "queued" : "fail");
    } else if (!strcmp(arg, "stop")) {
        ESP_LOGI(TAG, "serial: esc stop");
        ab_escuchar_stop("user");
    } else if (!strcmp(arg, "sync")) {
        ESP_LOGI(TAG, "serial: esc sync");
        ab_escuchar_store_kick_sync();
    } else if (!strcmp(arg, "ble 0")) {
        ab_escuchar_ble_set_enabled(false);
        ESP_LOGI(TAG, "serial: esc ble 0");
    } else if (!strcmp(arg, "ble 1")) {
        ab_escuchar_ble_set_enabled(true);
        ESP_LOGI(TAG, "serial: esc ble 1");
    } else if (!strcmp(arg, "bridge clear")) {
        ab_escuchar_store_clear_bridge();
    } else if (!strcmp(arg, "bridge status")) {
        char u[64] = {0};
        bool ok = ab_escuchar_store_has_bridge(u, sizeof u);
        ESP_LOGI(TAG, "esc bridge: %s (hmac=%s)", ok ? u : "unset", ok ? "set" : "unset");
    } else if (!strncmp(arg, "bridge ", 7)) {
        /* Provision LAN bridge URL and 64-hex HMAC key into nvs_ext:
         * "esc bridge http://192.168.x.x:7420 <64-hex-chars>". Key is NEVER logged. */
        const char *p = arg + 7;
        const char *sp = strchr(p, ' ');
        if (!sp || sp == p || !sp[1]) {
            ESP_LOGW(TAG, "usage: esc bridge <http://LAN_IP:PORT> <64-hex-key>");
            return;
        }
        char url[64];
        size_t ulen = (size_t)(sp - p);
        if (ulen >= sizeof url) { ESP_LOGW(TAG, "bridge url too long"); return; }
        memcpy(url, p, ulen); url[ulen] = 0;
        const char *key = sp + 1;
        while (*key == ' ') key++;
        bool ok = ab_escuchar_store_set_bridge(url, key);
        ESP_LOGI(TAG, "esc bridge provision: %s", ok ? "ok" : "rejected");
    } else if (!strcmp(arg, "notion")) {
        /* DRY-RUN preview only: printed locally, never sent to Notion. No secrets in the payload. */
        char buf[640];
        if (ab_escuchar_notion_dry_run(buf, sizeof buf)) ESP_LOGI(TAG, "notion dry-run (not written): %s", buf);
        else ESP_LOGI(TAG, "notion dry-run: no finished session yet");
    } else if (!strcmp(arg, "status")) {
        ab_esc_info_t info;
        ab_escuchar_info(&info);
        ab_esc_store_stats_t st;
        ab_escuchar_store_stats(&st);
        size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        size_t int_min  = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        size_t dma_max  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
        size_t ps_free  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        bool bv = false, bc = false;
        int bp = current_battery_pct(&bv, &bc);
        ESP_LOGI(TAG,
                 "status: state=%d id=%s ms=%u frames=%u chunks=%u enc_us=%u/%u ble=%d(conn=%d,auth=%d,fb=%d) "
                 "br=%d batt=%d(chg=%d) fs=%u/%u pend=%u sync=%u err=%u int=%u min=%u dma=%u psram=%u",
                 (int)info.state, info.session_id[0] ? info.session_id : "-",
                 (unsigned)info.elapsed_ms, (unsigned)info.frames_total, (unsigned)info.chunks_written,
                 (unsigned)info.enc_us_avg, (unsigned)info.enc_us_max,
                 (int)info.ble_active, (int)info.ble_connected, (int)info.ble_encrypted, (int)info.ble_ram_fallback,
                 (int)st.bridge_health, bp, bc ? 1 : 0,
                 (unsigned)st.fs_used, (unsigned)st.fs_total, (unsigned)st.pending_chunks,
                 (unsigned)st.synced_chunks, (unsigned)st.http_errors,
                 (unsigned)int_free, (unsigned)int_min, (unsigned)dma_max, (unsigned)ps_free);
    }
}
#endif

/* 0.5.6: Notion DRY-RUN payload for the last finished session. Shared by device and QEMU builds.
 * Preview only: no network, no Notion token, nothing is written anywhere. */
size_t ab_escuchar_notion_dry_run(char *out, size_t cap)
{
    if (!out || cap < 96) return 0;
    ab_esc_info_t in;
    ab_escuchar_info(&in);
    if (!in.last_seq) { out[0] = 0; return 0; }
    const char *sa = esc_started_at();
    int n = snprintf(out, cap,
                     "{\"dry_run\":true,\"write\":false,\"target\":\"notion\",\"page\":{"
                     "\"title\":\"Escuchar %.20s\",\"session_id\":\"%.39s\",\"started_at\":\"%.31s\","
                     "\"duration_s\":%u,\"chunks\":%u,\"bytes\":%u,\"pending_chunks\":%u,\"stop_reason\":\"%.23s\"},"
                     "\"note\":\"preview only; the first summary needs Ignacio's approval before any write\"}",
                     sa, in.session_id, sa, (unsigned)(in.last_duration_ms / 1000u), (unsigned)in.last_chunks,
                     (unsigned)in.last_bytes, (unsigned)in.pending_chunks, in.last_stop_reason);
    if (n < 0) { out[0] = 0; return 0; }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
