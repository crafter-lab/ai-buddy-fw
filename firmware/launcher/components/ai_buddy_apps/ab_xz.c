#include "ab_sfx.h"
#include "ab_patio_tts.h"
#include "ab_sfx_synth.h"
#include "ab_music.h"
#include "ab_audio_cap.h"
#include "ab_escuchar_abec.h"
#include "ab_xz.h"
#include "ab_pwr_sense.h"
#include "ab_shot.h"
#include "ab_xz_proto.h"
#include "ab_audio_out.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "cJSON.h"

static const char *TAG = "AbXz";
#define EVQ_LEN 16
static QueueHandle_t s_evq;
static volatile ab_xz_state_t s_state = AB_XZ_OFF;
static volatile ab_xz_tts_cb_t s_tts_cb;
static volatile bool s_tts_active;
static void notify_tts(bool speaking)
{
    if (s_tts_active == speaking) return;
    s_tts_active = speaking;
    ab_xz_tts_cb_t cb = s_tts_cb;
    if (cb) cb(speaking);
}
bool ab_xz_is_speaking(void) { return s_state == AB_XZ_SPEAKING; }
void ab_xz_set_tts_cb(ab_xz_tts_cb_t cb) { s_tts_cb = cb; }
static char s_act_code[16];
static char *s_uuid, *s_url, *s_token;   /* PSRAM copies; s_token is secret */
static char *s_hub_ws_url;               /* 0.8.2: PSRAM copy of Mac LAN Voice Gateway URL (ws://<ip>:7434) */
static char s_agent_id[24] = "xiaozhi";  /* 0.8.2: active voice agent id ("xiaozhi" or hub-routed agent) */
static int s_ws_version = 1;

static void *ps_malloc(size_t n) { void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); return p ? p : malloc(n); }
static char *ps_strdup(const char *s) { size_t n = strlen(s) + 1; char *d = ps_malloc(n); if (d) memcpy(d, s, n); return d; }
static void ps_set(char **dst, const char *s) { char *old = *dst; *dst = s ? ps_strdup(s) : NULL; if (old) { memset(old, 0, strlen(old)); free(old); } }

static void post(ab_xz_ev_kind_t k, int state, int err, const char *text)
{
    if (!s_evq) return;
    ab_xz_event_t e = {.kind = k, .state = state, .err = err};
    if (text) snprintf(e.text, sizeof e.text, "%s", text);
    if (xQueueSend(s_evq, &e, 0) != pdTRUE) { ab_xz_event_t drop; xQueueReceive(s_evq, &drop, 0); xQueueSend(s_evq, &e, 0); }
}
static void set_state(ab_xz_state_t st)
{
    if (s_state != st) {
        s_state = st;
        notify_tts(st == AB_XZ_SPEAKING);
        post(AB_XZ_EV_STATE, st, 0, NULL);
        ESP_LOGI(TAG, "state %d", st);
    }
}
static void fail(ab_xz_err_t err)
{
    s_state = AB_XZ_OFF;
    notify_tts(false);
    post(AB_XZ_EV_ERROR, AB_XZ_OFF, err, NULL);
    post(AB_XZ_EV_STATE, AB_XZ_OFF, 0, NULL);
    ESP_LOGW(TAG, "error %d", err);
}

static void *cj_malloc(size_t n) { return ps_malloc(n); }
static void ensure_queue(void)
{
    if (!s_evq) s_evq = xQueueCreateWithCaps(EVQ_LEN, sizeof(ab_xz_event_t), MALLOC_CAP_SPIRAM);
}

static char *nvs_str(const char *ns, const char *key)
{
    nvs_handle_t h; size_t n = 0; char *v = NULL;
    if (nvs_open(ns, NVS_READONLY, &h) != ESP_OK) return NULL;
    if (nvs_get_str(h, key, NULL, &n) == ESP_OK && n > 1 && n < 512 && (v = ps_malloc(n)) && nvs_get_str(h, key, v, &n) != ESP_OK) { free(v); v = NULL; }
    nvs_close(h);
    return v;
}

void ab_xz_boot_load(void)
{
    cJSON_Hooks hk = {.malloc_fn = cj_malloc, .free_fn = free};   /* cJSON trees go to PSRAM (internal RAM is for DMA) */
    cJSON_InitHooks(&hk);
    ensure_queue();
    s_uuid = nvs_str("board", "uuid");
    s_url = nvs_str("websocket", "url");
    s_token = nvs_str("websocket", "token");
    nvs_handle_t h; int32_t v = 0;
    if (nvs_open("websocket", NVS_READONLY, &h) == ESP_OK) { if (nvs_get_i32(h, "version", &v) == ESP_OK && v > 0) s_ws_version = v; nvs_close(h); }
    ESP_LOGI(TAG, "xiaozhi activation: uuid %s, websocket url %s, token %s", s_uuid ? "yes" : "no", s_url ? "yes" : "no", s_token ? "yes" : "no");
}
bool ab_xz_has_activation(void) { return s_uuid != NULL; }
ab_xz_state_t ab_xz_state(void) { return s_state; }
bool ab_xz_poll(ab_xz_event_t *ev) { return s_evq && xQueueReceive(s_evq, ev, 0) == pdTRUE; }
const char *ab_xz_activation_code(void) { return s_act_code; }
void ab_xz_set_volume(int pct) { ab_aout_set_volume(pct); }   /* 0.5.7: one volume for voice, Música and system sounds */
int ab_xz_volume(void) { return ab_aout_volume(); }
void ab_xz_set_hub_gateway(const char *ws_url) { ps_set(&s_hub_ws_url, (ws_url && ws_url[0]) ? ws_url : NULL); }

#ifdef AB_QEMU
/* ------------------------------------------------------------ QEMU: UI only, the scenario plays the server */
void ab_xz_start(void) { snprintf(s_agent_id, sizeof s_agent_id, "%s", "xiaozhi"); ensure_queue(); if (s_state == AB_XZ_OFF) set_state(AB_XZ_CONNECTING); }
void ab_xz_start_agent(const char *agent_id) { snprintf(s_agent_id, sizeof s_agent_id, "%s", (agent_id && agent_id[0]) ? agent_id : "xiaozhi"); ensure_queue(); if (s_state == AB_XZ_OFF) set_state(AB_XZ_CONNECTING); }
void ab_xz_tap(void) { if (s_state == AB_XZ_LISTENING) set_state(AB_XZ_THINKING); else if (s_state == AB_XZ_SPEAKING) set_state(AB_XZ_LISTENING); }
void ab_xz_stop(void) { set_state(AB_XZ_OFF); }
void ab_xz_debug_hook(void) {}
void ab_xz_sim_state(ab_xz_state_t st) { set_state(st); }
void ab_xz_sim_text(ab_xz_ev_kind_t kind, const char *text) { post(kind, s_state, 0, text); }
int ab_xz_level(void) { return 0; }
int ab_xz_codec_open(void *dev, int sample_rate) { (void)dev; (void)sample_rate; return 0; }
int ab_xz_codec_close(void *dev) { (void)dev; return 0; }
void ab_xz_apply_volume(void *dev) { (void)dev; }
#else
/* ------------------------------------------------------------ device */
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_websocket_client.h"
#include "esp_opus_enc.h"
#include "esp_opus_dec.h"
#include "esp_codec_dev.h"
#include "bsp/esp32_s3_touch_amoled_1_75c.h"
#include "hal/usb_serial_jtag_ll.h"
#include "ab_face_fx.h"
#include "ab_lockface.h"

#define BOARD_NAME "esp32-s3-touch-amoled-1.75c"
#define XZ_VERSION "2.5.2"
#define OTA_URL "https://api.tenclass.net/xiaozhi/ota/"
#define RATE 16000
#define FRAME_SAMPLES (RATE / 1000 * 60)
#define LISTEN_IDLE_US (30 * 1000000LL)   /* 0.8.5: 30 s idle timeout; active speech resets timer for long turns */
#define MIC_SPEECH_PEAK 700
/* 0.4.3: esp_websocket_client aborts the whole connection when a TLS write times out (transport poll_write == 0), so a short
 * send timeout turned any Wi-Fi hiccup into "Conversación cerrada". Writes now wait up to 3 s (xiaozhi itself blocks). */
#define SEND_TIMEOUT_MS 3000

typedef enum { C_START = 1, C_TAP, C_STOP, C_HELLO, C_TTS_START, C_TTS_STOP, C_STT, C_DRAINED, C_CLOSED } cmd_t;
typedef struct { uint16_t len; uint8_t is_text; uint8_t data[]; } pkt_t; /* 0.8.5: in-band subtitle sync with Opus audio */

static QueueHandle_t s_cmd, s_playq;
static SemaphoreHandle_t s_ws_mx;        /* 0.8.5: serialises ws send_bin/send_text against ws_close() destroy */
static esp_websocket_client_handle_t s_ws;
static esp_codec_dev_handle_t s_spk;
static void *s_enc, *s_dec;
static TaskHandle_t s_mic_task, s_play_task;
static volatile bool s_mic_on, s_tts_stopping, s_audio_open;
static char s_session[48];
static char s_mac[18];
static bool s_ota_done;
static char *s_rx; static int s_rx_len, s_rx_cap;   /* websocket fragment reassembly (ws task only) */
static int64_t s_listen_since;
int ab_xz_level(void) { return s_mic_on ? ab_audio_cap_level() : 0; }
static volatile int s_st_frames, s_st_fail, s_st_peak, s_st_rx_audio;   /* diagnostics (no content, only counts) */
static wifi_ps_type_t s_ps_prev = WIFI_PS_MIN_MODEM; static bool s_ps_saved;

static void cmd(cmd_t c) { if (s_cmd) xQueueSend(s_cmd, &c, pdMS_TO_TICKS(50)); }
static void flush_play(void) { pkt_t *p; while (s_playq && xQueueReceive(s_playq, &p, 0) == pdTRUE) free(p); }
static void send_text(const char *s)
{
    if (!s_ws_mx || xSemaphoreTake(s_ws_mx, pdMS_TO_TICKS(500)) != pdTRUE) return;
    if (s_ws && esp_websocket_client_is_connected(s_ws) && esp_websocket_client_send_text(s_ws, s, strlen(s), pdMS_TO_TICKS(SEND_TIMEOUT_MS)) < 0)
        ESP_LOGW(TAG, "send text failed (%d bytes)", (int)strlen(s));
    xSemaphoreGive(s_ws_mx);
}
static const char *msg_name(int t)
{
    static const char *n[] = {"other", "hello", "stt", "llm", "tts start", "tts sentence", "tts stop", "mcp", "goodbye", "bad"};
    return t >= 0 && t < (int)(sizeof n / sizeof n[0]) ? n[t] : "?";
}

static void on_json(const char *js, int n)
{
    static xz_msg_t m;   /* ws task only */
    xz_parse(js, n, s_session, ab_aout_volume(), &m);
    ESP_LOGI(TAG, "rx %s (state %d, audio pkts %d)", msg_name(m.type), s_state, s_st_rx_audio);
    switch (m.type) {
    case XZ_MSG_HELLO: snprintf(s_session, sizeof s_session, "%s", m.session_id); cmd(C_HELLO); break;
    case XZ_MSG_STT: post(AB_XZ_EV_USER_TEXT, s_state, 0, m.text); cmd(C_STT); break;
    case XZ_MSG_LLM: post(AB_XZ_EV_EMOTION, s_state, xz_emotion_mood(m.emotion), m.emotion); break;
    case XZ_MSG_TTS_START: cmd(C_TTS_START); break;
    case XZ_MSG_TTS_SENTENCE: {
        /* 0.8.5: queue subtitle in-band with Opus packets so text only appears as it is actually spoken */
        const size_t tl = strlen(m.text);
        if (tl > 0 && s_playq) {
            pkt_t *tp = ps_malloc(sizeof(pkt_t) + tl + 1);
            if (tp) {
                tp->len = (uint16_t)tl;
                tp->is_text = 1;
                memcpy(tp->data, m.text, tl + 1);
                if (xQueueSend(s_playq, &tp, 0) != pdTRUE) { free(tp); }
            }
        }
        break;
    }
    case XZ_MSG_TTS_STOP: cmd(C_TTS_STOP); break;
    case XZ_MSG_MCP: if (m.mcp_reply[0]) send_text(m.mcp_reply); break;
    case XZ_MSG_GOODBYE: cmd(C_CLOSED); break;
    default: break;
    }
}
static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *d = data;
    if (id == WEBSOCKET_EVENT_ERROR) {   /* informative: a fatal error is always followed by DISCONNECTED */
        if (d) ESP_LOGW(TAG, "ws error: type %d, http %d, tls %d/0x%x, sock errno %d", (int)d->error_handle.error_type,
                        d->error_handle.esp_ws_handshake_status_code, (int)d->error_handle.esp_tls_last_esp_err,
                        (unsigned)d->error_handle.esp_tls_stack_err, d->error_handle.esp_transport_sock_errno);
        return;
    }
    if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_CLOSED) {
        ESP_LOGW(TAG, "ws %s in state %d (mic frames %d, send fails %d, audio pkts %d)", id == WEBSOCKET_EVENT_CLOSED ? "closed" : "disconnected",
                 s_state, s_st_frames, s_st_fail, s_st_rx_audio);
        cmd(C_CLOSED); return;
    }
    if (id == WEBSOCKET_EVENT_DATA && d && d->op_code == 8) {
        int code = d->data_len >= 2 ? (((uint8_t)d->data_ptr[0]) << 8 | (uint8_t)d->data_ptr[1]) : 0;
        ESP_LOGW(TAG, "server close frame, code %d", code);
        return;
    }
    if (id != WEBSOCKET_EVENT_DATA || !d || (d->op_code != 1 && d->op_code != 2 && d->op_code != 0)) return;
    /* reassemble one websocket message (payload_offset/payload_len) */
    static uint8_t op;
    int total = d->payload_len > 0 ? d->payload_len : d->data_len;
    if (d->payload_offset == 0) { s_rx_len = 0; op = d->op_code; }
    if (total > 16384) return;
    if (total > s_rx_cap) { free(s_rx); s_rx = ps_malloc(total + 1); s_rx_cap = s_rx ? total : 0; if (!s_rx) return; }
    if (s_rx_len + d->data_len > s_rx_cap) return;
    memcpy(s_rx + s_rx_len, d->data_ptr, d->data_len); s_rx_len += d->data_len;
    if (s_rx_len < total) return;
    if (op == 1 || (op == 0 && s_rx[0] == '{')) { s_rx[s_rx_len] = 0; on_json(s_rx, s_rx_len); }
    else if (s_state != AB_XZ_OFF && s_state != AB_XZ_CONNECTING) {   /* 0.8.5: never drop leading Opus packets before C_TTS_START runs */
        pkt_t *p = ps_malloc(sizeof(pkt_t) + s_rx_len);
        if (p) { p->len = s_rx_len; p->is_text = 0; memcpy(p->data, s_rx, s_rx_len); s_st_rx_audio++; if (xQueueSend(s_playq, &p, 0) != pdTRUE) free(p); }
    }
    s_rx_len = 0;
}

static ab_aout_t s_tts_out;          /* 0.5.7: output stage state of the TTS stream (play_task only) */
static uint32_t s_tts_gen;
static SemaphoreHandle_t s_wr_mx;    /* 0.5.8: serialises speaker writes between play_task (TTS) and the earcons of ctl_task */
/* 0.5.8: listen earcons on the speaker the session already holds open. Called only from ctl_task, never while the mic is on:
 * listen-start plays before s_mic_on, listen-end after it went off, so the mic (and server VAD) never hears them. Blocking (~150 ms). */
static void earcon(ab_sfx_t id)
{
    const ab_patch_t *p = ab_sfx_patch(id);
    if (!p || !ab_sfx_enabled() || !s_audio_open || !s_spk || s_mic_on) return;
    static int16_t eb[160];
    static ab_ear_t st; ab_ear_reset(&st);   /* 0.5.9: earcon bus (static: ctl_task only, keeps its stack small) */
    if (ab_aout_vol_gen() != s_tts_gen) { s_tts_gen = ab_aout_vol_gen(); ab_xz_apply_volume(s_spk); }
    const uint32_t n = ab_synth_samples(p) + 640;   /* + 40 ms of silence so the I2S buffer drains on zeros */
    if (s_wr_mx) xSemaphoreTake(s_wr_mx, pdMS_TO_TICKS(300));
    for (uint32_t pos = 0; pos < n && s_audio_open; pos += 160) {
        ab_synth_render(p, pos, eb, 160);
        ab_ear_process(&st, eb, 160);
        esp_codec_dev_write(s_spk, eb, 320);
    }
    if (s_wr_mx) xSemaphoreGive(s_wr_mx);
}
static bool audio_open(void)
{
    if (s_audio_open) return true;
    if (!s_spk) s_spk = (esp_codec_dev_handle_t)ab_xz_speaker();
    if (!s_spk) return false;
    if (!ab_xz_speaker_acquire(1100)) { ESP_LOGW(TAG, "speaker busy"); return false; }
    int spk_ret = ab_xz_codec_open(s_spk, RATE);
    if (spk_ret != ESP_CODEC_DEV_OK) { ESP_LOGW(TAG, "speaker open failed (%d)", spk_ret); ab_xz_speaker_release(); return false; }
    if (!ab_audio_cap_acquire(AB_CAP_USER_XIAOZHI)) {
        ESP_LOGW(TAG, "shared mic acquire failed");
        ab_xz_codec_close(s_spk);
        ab_xz_speaker_release();
        return false;
    }
    ab_xz_apply_volume(s_spk);
    ab_aout_reset(&s_tts_out); s_tts_gen = ab_aout_vol_gen();
    if (!s_enc) {
        esp_opus_enc_config_t ec = {.sample_rate = ESP_AUDIO_SAMPLE_RATE_16K, .channel = ESP_AUDIO_MONO, .bits_per_sample = ESP_AUDIO_BIT16,
            .bitrate = ESP_OPUS_BITRATE_AUTO, .frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS, .application_mode = ESP_OPUS_ENC_APPLICATION_AUDIO,
            .complexity = 0, .enable_fec = false, .enable_dtx = true, .enable_vbr = true};
        if (esp_opus_enc_open(&ec, sizeof ec, &s_enc) != ESP_AUDIO_ERR_OK) s_enc = NULL;
    }
    if (!s_dec) {
        esp_opus_dec_cfg_t dc = {.sample_rate = RATE, .channel = ESP_AUDIO_MONO, .frame_duration = ESP_OPUS_DEC_FRAME_DURATION_60_MS, .self_delimited = false};
        if (esp_opus_dec_open(&dc, sizeof dc, &s_dec) != ESP_AUDIO_ERR_OK) s_dec = NULL;
    }
    if (!s_enc || !s_dec) { ESP_LOGW(TAG, "opus open failed (enc %d, dec %d)", s_enc != NULL, s_dec != NULL); ab_audio_cap_release(AB_CAP_USER_XIAOZHI); ab_xz_codec_close(s_spk); ab_xz_speaker_release(); return false; }
    s_audio_open = true;
    return true;
}
static SemaphoreHandle_t s_codec_mx;
static portMUX_TYPE s_codec_init_mux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t s_spk_owner;
static void ensure_spk_owner(void)
{
    if (!s_spk_owner) {
        SemaphoreHandle_t b = xSemaphoreCreateBinary();
        if (b) { xSemaphoreGive(b); }
        taskENTER_CRITICAL(&s_codec_init_mux);
        if (!s_spk_owner) { s_spk_owner = b; b = NULL; }
        taskEXIT_CRITICAL(&s_codec_init_mux);
        if (b) vSemaphoreDelete(b);
    }
}
bool ab_xz_speaker_acquire(uint32_t timeout_ms)
{
    ensure_spk_owner();
    return s_spk_owner && xSemaphoreTake(s_spk_owner, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}
void ab_xz_speaker_release(void)
{
    if (s_spk_owner) { xSemaphoreGive(s_spk_owner); }
}
static void ensure_codec_mx(void)
{
    if (!s_codec_mx) {
        SemaphoreHandle_t m = xSemaphoreCreateMutex();
        taskENTER_CRITICAL(&s_codec_init_mux);
        if (!s_codec_mx) { s_codec_mx = m; m = NULL; }
        taskEXIT_CRITICAL(&s_codec_init_mux);
        if (m) vSemaphoreDelete(m);
    }
}
int ab_xz_codec_open(void *dev, int sample_rate)
{
    if (!dev) return ESP_CODEC_DEV_INVALID_ARG;
    ensure_codec_mx();
    if (s_codec_mx) xSemaphoreTake(s_codec_mx, portMAX_DELAY);
    esp_codec_dev_sample_info_t fs = {.bits_per_sample = 16, .channel = 1, .sample_rate = (uint32_t)sample_rate};
    /* esp_codec_dev_open() unconditionally calls i2s_channel_disable() before set_fmt even after a clean close,
     * emitting a harmless "not enabled yet" line. Suppress only under mutex across open; always restore to ESP_LOG_ERROR. */
    esp_log_level_set("i2s_common", ESP_LOG_NONE);
    int ret = esp_codec_dev_open((esp_codec_dev_handle_t)dev, &fs);
    esp_log_level_set("i2s_common", ESP_LOG_ERROR);
    if (s_codec_mx) xSemaphoreGive(s_codec_mx);
    return ret;
}
int ab_xz_codec_close(void *dev)
{
    if (!dev) return ESP_CODEC_DEV_INVALID_ARG;
    ensure_codec_mx();
    if (s_codec_mx) xSemaphoreTake(s_codec_mx, portMAX_DELAY);
    int ret = esp_codec_dev_close((esp_codec_dev_handle_t)dev);
    if (s_codec_mx) xSemaphoreGive(s_codec_mx);
    return ret;
}
void *ab_xz_speaker(void) { if (!s_spk) s_spk = bsp_audio_codec_speaker_init(); return s_spk; }
/* 0.5.7: DAC part of the volume (<= 0 dB, see ab_audio_out.h); the software part is applied per buffer by ab_aout_process */
void ab_xz_apply_volume(void *dev)
{
    if (dev) esp_codec_dev_set_out_vol((esp_codec_dev_handle_t)dev, ab_aout_codec_vol(ab_aout_volume()));
}

static void audio_close(void)
{
    if (!s_audio_open) return;
    s_audio_open = false;
    ab_audio_cap_release(AB_CAP_USER_XIAOZHI);
    vTaskDelay(pdMS_TO_TICKS(80));   /* let the player loop leave the speaker codec */
    ab_xz_codec_close(s_spk);
    ab_xz_speaker_release();
}

static void mic_task(void *arg)
{
    int in_size = FRAME_SAMPLES * 2, out_size = 1024;
    if (s_enc) esp_opus_enc_get_frame_size(s_enc, &in_size, &out_size);
    int16_t *pcm = ps_malloc(in_size); uint8_t *opus = ps_malloc(out_size);
    for (;;) {
        if (!s_mic_on || !s_audio_open) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200)); continue; }
        /* Gather 3 x 20 ms = 60 ms from the unified capture ring (dual mode safe with Modo Escuchar) */
        int got_samps = 0, need_samps = in_size / 2, max_pk = 0;
        while (got_samps + AB_CAP_FRAME_SAMPS <= need_samps && s_mic_on && s_audio_open) {
            int pk = 0;
            if (!ab_audio_cap_read(AB_CAP_USER_XIAOZHI, pcm + got_samps, 100, &pk)) break;
            if (pk > max_pk) max_pk = pk;
            got_samps += AB_CAP_FRAME_SAMPS;
        }
        if (got_samps < need_samps || !s_mic_on) continue;
        if (max_pk > s_st_peak) s_st_peak = max_pk;
        if (max_pk > MIC_SPEECH_PEAK) s_listen_since = esp_timer_get_time(); /* 0.8.5: keep long turns alive while user is speaking */
        esp_audio_enc_in_frame_t in = {.buffer = (uint8_t *)pcm, .len = in_size};
        esp_audio_enc_out_frame_t out = {.buffer = opus, .len = out_size};
        if (esp_opus_enc_process(s_enc, &in, &out) == ESP_AUDIO_ERR_OK && out.encoded_bytes > 0) {
            if (s_ws_mx && xSemaphoreTake(s_ws_mx, pdMS_TO_TICKS(200)) == pdTRUE) {
                if (s_mic_on && s_ws && esp_websocket_client_is_connected(s_ws)) {
                    if (esp_websocket_client_send_bin(s_ws, (const char *)opus, out.encoded_bytes, pdMS_TO_TICKS(1500)) < 0) s_st_fail++;
                    else s_st_frames++;
                }
                xSemaphoreGive(s_ws_mx);
            }
        }
    }
}
static void play_task(void *arg)
{
    int16_t *pcm = ps_malloc(FRAME_SAMPLES * 2 * 2);   /* room for a 120 ms frame */
    for (;;) {
        pkt_t *p = NULL;
        if (xQueueReceive(s_playq, &p, pdMS_TO_TICKS(250)) != pdTRUE) {
            if (s_tts_stopping) { s_tts_stopping = false; cmd(C_DRAINED); }
            continue;
        }
        if (p->is_text) {
            post(AB_XZ_EV_BOT_TEXT, s_state, 0, (const char *)p->data);
            free(p);
            continue;
        }
        if (s_audio_open && s_dec) {
            esp_audio_dec_in_raw_t raw = {.buffer = p->data, .len = p->len};
            esp_audio_dec_out_frame_t of = {.buffer = (uint8_t *)pcm, .len = FRAME_SAMPLES * 2 * 2};
            esp_audio_dec_info_t info;
            if (esp_opus_dec_decode(s_dec, &raw, &of, &info) == ESP_AUDIO_ERR_OK && of.decoded_size > 0) {
                const uint32_t gen = ab_aout_vol_gen();
                if (gen != s_tts_gen) { s_tts_gen = gen; ab_xz_apply_volume(s_spk); }   /* volume changed mid-conversation */
                ab_aout_process(&s_tts_out, pcm, (int)(of.decoded_size / 2));
                if (s_wr_mx) xSemaphoreTake(s_wr_mx, pdMS_TO_TICKS(300));
                esp_codec_dev_write(s_spk, pcm, of.decoded_size);
                if (s_wr_mx) xSemaphoreGive(s_wr_mx);
            }
        }
        free(p);
    }
}

static bool wifi_up(void) { wifi_ap_record_t ap; return esp_wifi_sta_get_ap_info(&ap) == ESP_OK; }

/* xiaozhi's OTA/activation check: refreshes the websocket url/token in RAM (nvs is left as xiaozhi wrote it). */
static int ota_check(void)
{
    char *body = ps_malloc(512), *resp = ps_malloc(4096); int ret = -1;
    if (!body || !resp) goto out;
    xz_ota_body(body, 512, s_mac, s_uuid, BOARD_NAME, XZ_VERSION);
    esp_http_client_config_t c = {.url = OTA_URL, .method = HTTP_METHOD_POST, .timeout_ms = 8000, .crt_bundle_attach = esp_crt_bundle_attach, .buffer_size = 2048};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) goto out;
    esp_http_client_set_header(h, "Activation-Version", "1");
    esp_http_client_set_header(h, "Device-Id", s_mac);
    esp_http_client_set_header(h, "Client-Id", s_uuid);
    esp_http_client_set_header(h, "User-Agent", BOARD_NAME "/" XZ_VERSION);
    esp_http_client_set_header(h, "Accept-Language", "es-ES");
    esp_http_client_set_header(h, "Content-Type", "application/json");
    int n = strlen(body), got = 0;
    if (esp_http_client_open(h, n) == ESP_OK && esp_http_client_write(h, body, n) == n && esp_http_client_fetch_headers(h) >= 0 &&
        esp_http_client_get_status_code(h) == 200) {
        int r; while (got < 4095 && (r = esp_http_client_read(h, resp + got, 4095 - got)) > 0) got += r;
        resp[got] = 0;
        xz_ota_t *o = ps_malloc(sizeof *o);
        if (o && xz_parse_ota(resp, got, o)) {
            snprintf(s_act_code, sizeof s_act_code, "%s", o->activation_code);
            if (o->ws_url[0]) ps_set(&s_url, o->ws_url);
            if (o->ws_token[0]) ps_set(&s_token, o->ws_token);
            if (o->ws_version > 0) s_ws_version = o->ws_version;
            ret = o->activation_code[0] ? 1 : 0;
            memset(o, 0, sizeof *o);
        }
        free(o);
        ESP_LOGI(TAG, "ota check: http 200, %s", ret == 1 ? "needs activation" : ret == 0 ? "activated" : "unparsed");
    } else ESP_LOGW(TAG, "ota check failed (status %d)", esp_http_client_get_status_code(h));
    esp_http_client_cleanup(h);
out:
    if (resp) { memset(resp, 0, 4096); free(resp); }
    free(body);
    return ret;
}

static bool is_hub_agent(void) { return s_agent_id[0] && strcmp(s_agent_id, "xiaozhi") != 0; }

static bool ws_connect(void)
{
    char *hdr = ps_malloc(512);
    char *uri = ps_malloc(256);
    if (!hdr || !uri) { free(hdr); free(uri); return false; }
    const bool hub = is_hub_agent();
    if (hub) {
        snprintf(uri, 256, "%s/voice?agent=%s", s_hub_ws_url ? s_hub_ws_url : "", s_agent_id);
        snprintf(hdr, 512, "Agent-Id: %s\r\nProtocol-Version: 1\r\nDevice-Id: %s\r\n", s_agent_id, s_mac);
    } else {
        snprintf(uri, 256, "%s", s_url ? s_url : "");
        const char *bearer = strchr(s_token ? s_token : "", ' ') ? "" : "Bearer ";
        snprintf(hdr, 512, "Authorization: %s%s\r\nProtocol-Version: %d\r\nDevice-Id: %s\r\nClient-Id: %s\r\n", bearer, s_token ? s_token : "", s_ws_version, s_mac, s_uuid);
    }
    const bool use_tls = strncmp(uri, "wss://", 6) == 0;
    esp_websocket_client_config_t c = {.uri = uri, .headers = hdr, .task_stack = 6144, .buffer_size = 2048, .network_timeout_ms = 10000,
        .disable_auto_reconnect = true, .crt_bundle_attach = use_tls ? esp_crt_bundle_attach : NULL, .ping_interval_sec = 30};
    s_ws = esp_websocket_client_init(&c);
    memset(hdr, 0, 512); free(hdr); free(uri);
    if (!s_ws) return false;
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event, NULL);
    if (esp_websocket_client_start(s_ws) != ESP_OK) return false;
    for (int i = 0; i < 100 && !esp_websocket_client_is_connected(s_ws); i++) vTaskDelay(pdMS_TO_TICKS(100));
    return esp_websocket_client_is_connected(s_ws);
}
static void ws_close(void)
{
    if (!s_ws_mx) return;
    xSemaphoreTake(s_ws_mx, portMAX_DELAY);
    esp_websocket_client_handle_t w = s_ws;
    s_ws = NULL;
    if (w) {
        if (esp_websocket_client_is_connected(w)) esp_websocket_client_close(w, pdMS_TO_TICKS(1000));
        esp_websocket_client_destroy(w);
    }
    xSemaphoreGive(s_ws_mx);
}

static void ps_off(void)
{
    if (!s_ps_saved && esp_wifi_get_ps(&s_ps_prev) == ESP_OK) s_ps_saved = true;
    esp_wifi_set_ps(WIFI_PS_NONE);   /* modem sleep adds 100-300 ms per round trip; off only while talking */
}
static void ps_restore(void) { if (s_ps_saved) { esp_wifi_set_ps(s_ps_prev); s_ps_saved = false; } }

static void end_session(ab_xz_err_t err)
{
    ESP_LOGI(TAG, "end session (err %d): mic frames %d, send fails %d, peak %d, audio pkts %d", err, s_st_frames, s_st_fail, s_st_peak, s_st_rx_audio);
    s_mic_on = false; s_tts_stopping = false;
    ws_close(); flush_play(); audio_close(); s_session[0] = 0; ps_restore();
    if (err) fail(err); else set_state(AB_XZ_OFF);
}
static void listen_again(void)
{
    char b[160]; xz_listen(b, sizeof b, s_session, true); send_text(b);
    earcon(AB_SFX_LISTEN_START);                       /* 0.5.8: before the mic opens... */
    if (ab_sfx_enabled()) vTaskDelay(pdMS_TO_TICKS(60));   /* ...let the speaker tail die out, then drop whatever the ring picked up */
    ab_audio_cap_flush(AB_CAP_USER_XIAOZHI);
    s_listen_since = esp_timer_get_time(); s_mic_on = true; xTaskNotifyGive(s_mic_task);
    set_state(AB_XZ_LISTENING);
}

static void ctl_task(void *arg)
{
    for (;;) {
        cmd_t c;
        if (xQueueReceive(s_cmd, &c, pdMS_TO_TICKS(500)) != pdTRUE) {
            if (s_state == AB_XZ_LISTENING) {
                static int64_t last; int64_t now = esp_timer_get_time();
                if (now - last > 3000000LL) { last = now; ESP_LOGI(TAG, "listening: mic frames %d, send fails %d, peak %d", s_st_frames, s_st_fail, s_st_peak); s_st_peak = 0; }
                if (now - s_listen_since > LISTEN_IDLE_US) { ESP_LOGI(TAG, "no words, closing"); end_session(AB_XZ_OK); }
            }
            continue;
        }
        switch (c) {
        case C_START: {
            if (s_state != AB_XZ_OFF) break;
            set_state(AB_XZ_CONNECTING);
            const bool hub = is_hub_agent();
            if (!wifi_up()) { fail(AB_XZ_ERR_NO_WIFI); break; }
            uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_STA);
            snprintf(s_mac, sizeof s_mac, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            if (hub) {
                if (!s_hub_ws_url || !s_hub_ws_url[0]) { fail(AB_XZ_ERR_CONNECT); break; }
            } else {
                if (!s_uuid) { fail(AB_XZ_ERR_NO_ACTIVATION); break; }
                if (!s_ota_done) { int r = ota_check(); if (r == 1) { fail(AB_XZ_ERR_ACTIVATE); break; } if (r == 0) s_ota_done = true; }
                if (!s_url) { fail(AB_XZ_ERR_CONNECT); break; }
            }
            ab_patio_tts_stop();
            if (ab_patio_tts_busy() || !audio_open()) { fail(AB_XZ_ERR_AUDIO); break; }
            s_session[0] = 0; s_st_frames = s_st_fail = s_st_peak = s_st_rx_audio = 0;
            ps_off();
            /* 0.4.5: up to 3 tries (backoff 1.5 s, 3 s), only inside a conversation the user opened; never on its own */
            bool ok = false, stopped = false; ab_xz_err_t why = AB_XZ_ERR_CONNECT;
            for (int attempt = 0; attempt < 3 && !ok && !stopped; attempt++) {
                if (attempt) {
                    ESP_LOGW(TAG, "retry %d (%s)", attempt, why == AB_XZ_ERR_HELLO ? "no hello" : "connect");
                    post(AB_XZ_EV_RETRY, AB_XZ_CONNECTING, attempt, NULL);
                    int64_t w0 = esp_timer_get_time(), wait_us = attempt == 1 ? 1500000LL : 3000000LL;
                    while (esp_timer_get_time() - w0 < wait_us) { if (xQueueReceive(s_cmd, &c, pdMS_TO_TICKS(200)) == pdTRUE && c == C_STOP) { stopped = true; break; } }
                    if (stopped) break;
                    if (!wifi_up()) { why = AB_XZ_ERR_NO_WIFI; break; }
                    if (!hub && attempt == 2) { int r = ota_check(); if (r == 1) { why = AB_XZ_ERR_ACTIVATE; break; } }   /* token / url refresh */
                }
                s_session[0] = 0;
                if (!ws_connect()) { ESP_LOGW(TAG, "websocket connect failed (try %d)", attempt + 1); ws_close(); why = AB_XZ_ERR_CONNECT; continue; }
                char b[200]; xz_hello(b, sizeof b); send_text(b);
                /* the server hello arrives as C_HELLO; 8 s per try */
                int64_t t0 = esp_timer_get_time();
                while (esp_timer_get_time() - t0 < 8000000LL) {
                    if (xQueueReceive(s_cmd, &c, pdMS_TO_TICKS(200)) == pdTRUE) { if (c == C_HELLO) { ok = true; break; } if (c == C_STOP) { stopped = true; break; } if (c == C_CLOSED) break; }
                }
                if (!ok && !stopped) { ESP_LOGW(TAG, "no server hello (try %d, last cmd %d)", attempt + 1, c); ws_close(); why = AB_XZ_ERR_HELLO; }
            }
            if (!ok) { if (!stopped) s_ota_done = false; end_session(stopped ? AB_XZ_OK : why); break; }
            listen_again();
            break;
        }
        case C_TAP:
            if (s_state == AB_XZ_LISTENING) { char b[120]; xz_listen(b, sizeof b, s_session, false); send_text(b); s_mic_on = false; set_state(AB_XZ_THINKING); earcon(AB_SFX_LISTEN_END); }
            else if (s_state == AB_XZ_SPEAKING) { char b[120]; xz_abort(b, sizeof b, s_session); send_text(b); flush_play(); s_tts_stopping = false; listen_again(); }
            break;
        case C_STOP: if (s_state != AB_XZ_OFF) end_session(AB_XZ_OK); break;
        case C_STT: if (s_state == AB_XZ_LISTENING) { s_mic_on = false; set_state(AB_XZ_THINKING); earcon(AB_SFX_LISTEN_END); } break;
        case C_TTS_START: if (s_state != AB_XZ_OFF) { s_mic_on = false; s_tts_stopping = false; set_state(AB_XZ_SPEAKING); if (ab_fx_perf_on()) ab_fx_perf_mem_log("xz_tts"); } break;
        case C_TTS_STOP: if (s_state == AB_XZ_SPEAKING) s_tts_stopping = true; break;
        case C_DRAINED: if (s_state == AB_XZ_SPEAKING) listen_again(); break;
        case C_CLOSED: if (s_state != AB_XZ_OFF && s_state != AB_XZ_CONNECTING) { ESP_LOGW(TAG, "connection lost in state %d", s_state); end_session(AB_XZ_ERR_CLOSED); } break;
        default: break;
        }
    }
}

static bool ensure_tasks(void)
{
    if (s_cmd) return true;
    s_cmd = xQueueCreateWithCaps(16, sizeof(cmd_t), MALLOC_CAP_SPIRAM);
    s_playq = xQueueCreateWithCaps(320, sizeof(pkt_t *), MALLOC_CAP_SPIRAM); /* 0.8.5: 19.2 s PSRAM Opus + subtitle queue */
    s_wr_mx = xSemaphoreCreateMutex();
    s_ws_mx = xSemaphoreCreateMutex();
    if (!s_cmd || !s_playq || !s_ws_mx) return false;
    /* PSRAM stacks: these tasks never write flash. The Opus encoder needs a deep stack. */
    if (xTaskCreatePinnedToCoreWithCaps(ctl_task, "xz_ctl", 8192, NULL, 4, NULL, 1, MALLOC_CAP_SPIRAM) != pdPASS) return false;
    if (xTaskCreatePinnedToCoreWithCaps(mic_task, "xz_mic", 32768, NULL, 5, &s_mic_task, 1, MALLOC_CAP_SPIRAM) != pdPASS) return false;
    if (xTaskCreatePinnedToCoreWithCaps(play_task, "xz_play", 16384, NULL, 5, &s_play_task, 1, MALLOC_CAP_SPIRAM) != pdPASS) return false;
    return true;
}

/* USB-serial debug hook (0.4.3): "xz start" / "xz stop" / "xz tap" typed on the USB console drive a conversation without
 * touching the screen, for bench tests from the Mac. Reads the RX FIFO directly; the log console only uses TX. */
/* 0.4.8 bench commands (smoothness, sounds), USB console only, nothing persisted (a reset restores the saved face):
 *   fx perf 0|1     frame monitor (AbPerf lines every 3 s)      fx legacy 0|1   0.4.7 redraw path for A/B
 *   fx style N      0 v4, 1 Grok Bot, 2 own pet, 3+ agent skin   fx mood N       ab_mood_t     fx anim N   ab_anim_t
 *   fx sfx N        play system sound N */
static void fx_cmd(const char *a)
{
    int v = 0;
    if (!strcmp(a, "mem")) { ab_fx_perf_mem_log("serial"); return; }
    if (!strncmp(a, "sfx ", 4)) { ab_sfx_play((ab_sfx_t)atoi(a + 4)); ESP_LOGI(TAG, "serial: sfx %d", atoi(a + 4)); return; }
    if (bsp_display_lock(500) != ESP_OK) { ESP_LOGW(TAG, "serial: fx busy"); return; }
    if (sscanf(a, "perf %d", &v) == 1) { ab_fx_perf_enable(v != 0); }
    else if (sscanf(a, "legacy %d", &v) == 1) { ab_fx_legacy = v != 0; }
    else if (sscanf(a, "style %d", &v) == 1) { if (v >= 3) { ab_lockface_set_style(AB_STYLE_SKIN, v - 3); } else { ab_lockface_set_style((ab_face_style_t)v, -1); } }
    else if (sscanf(a, "mood %d", &v) == 1) { ab_lockface_set_mood((ab_mood_t)v); }
    else if (!strcmp(a, "pwr")) { ab_pwr_sense_bench_short(); }
    else if (sscanf(a, "anim %d", &v) == 1) { ab_lockface_play((ab_anim_t)v); }
    bsp_display_unlock();
    ESP_LOGI(TAG, "serial: fx %s", a);
}
extern void ab_escuchar_serial_cmd(const char *arg);
extern void ab_radar_serial_cmd(const char *arg);
#if defined(AB_PATIO_FEED)
extern void ab_patio_feed_serial_cmd(const char *arg);
#endif
static void dbg_task(void *arg)
{
    char line[256]; int n = 0; bool discard = false;
    for (;;) {
        uint8_t b[32];
        int got = usb_serial_jtag_ll_rxfifo_data_available() ? usb_serial_jtag_ll_read_rxfifo(b, sizeof b) : 0;
        for (int i = 0; i < got; i++) {
            if (b[i] == '\n' || b[i] == '\r') {
                line[n] = 0;
                if (discard) { discard = false; }
                else if (!strcmp(line, "xz start")) { ESP_LOGI(TAG, "serial: start"); ab_xz_start(); }
                else if (!strncmp(line, "xz agent ", 9)) { ESP_LOGI(TAG, "serial: start agent %s", line + 9); ab_xz_start_agent(line + 9); }
                else if (!strcmp(line, "xz stop")) { ESP_LOGI(TAG, "serial: stop"); ab_xz_stop(); }
                else if (!strcmp(line, "xz tap")) { ESP_LOGI(TAG, "serial: tap"); ab_xz_tap(); }
#if CONFIG_AB_SERIAL_SHOT
                else if (ab_shot_command(line)) { /* handled */ }
#endif
                else if (!strncmp(line, "fx ", 3)) { fx_cmd(line + 3); }
                else if (!strncmp(line, "esc ", 4)) { ab_escuchar_serial_cmd(line + 4); }
                else if (!strncmp(line, "radar ", 6)) { ab_radar_serial_cmd(line + 6); }
#if defined(AB_PATIO_FEED)
                else if (!strncmp(line, "patio ", 6)) { ab_patio_feed_serial_cmd(line + 6); }
#endif
                ab_zeroize(line, sizeof line);   /* scrub any provisioned secret from RAM */
                n = 0;
            } else if (!b[i] || n >= (int)sizeof line - 1) { discard = true; }
            else if (!discard) { line[n++] = (char)b[i]; }
        }
        ab_zeroize(b, sizeof b);   /* consume trailing CRLF / commands before scrubbing */
        vTaskDelay(pdMS_TO_TICKS(got ? 10 : 150));
    }
}
void ab_xz_debug_hook(void)
{
    static bool on; if (on) return; on = true;
    xTaskCreatePinnedToCoreWithCaps(dbg_task, "xz_dbg", 4096, NULL, 2, NULL, 1, MALLOC_CAP_SPIRAM);
}

void ab_xz_start_agent(const char *agent_id)
{
    snprintf(s_agent_id, sizeof s_agent_id, "%s", (agent_id && agent_id[0]) ? agent_id : "xiaozhi");
    ab_music_yield_to_voice();   /* 0.5.7: pause (resumes after the conversation); 0.4.9: USB "xz start" also yields the speaker */
    ab_patio_tts_stop(); /* 0.9.2: one speaker, cut any Patio TTS before voice session */
    ab_sfx_stop();     /* 0.4.8: one speaker, the conversation cuts any system sound at once */
    ensure_queue();
    if (!ensure_tasks()) { fail(AB_XZ_ERR_MEMORY); return; }
    cmd(C_START);
}
void ab_xz_start(void) { ab_xz_start_agent("xiaozhi"); }
void ab_xz_tap(void) { cmd(C_TAP); }
void ab_xz_stop(void) { cmd(C_STOP); }
#endif
