/* ai-buddy 0.4.8: system sounds player (see ab_sfx.h). Project code. */
#include "ab_sfx.h"
#include "ab_sfx_synth.h"
static volatile bool s_enabled = true;
void ab_sfx_set_enabled(bool on) { s_enabled = on; }
bool ab_sfx_enabled(void) { return s_enabled; }
#if defined(AB_QEMU) || defined(AB_HOST_PREVIEW) || !defined(ESP_PLATFORM)
void ab_sfx_play(ab_sfx_t s) { (void)s; }
void ab_sfx_stop(void) {}
bool ab_sfx_busy(void) { return false; }
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_codec_dev.h"
#include "ab_xz.h"
#include "ab_music.h"
#include "ab_audio_out.h"
#include "ab_patio_tts.h"

#define SFX_TICK_GAP_MS 35       /* 0.8.0: below 50 ms gyro_poll so consecutive gyro steps never drop ticks */
#define SFX_RATE 16000
#define SFX_CHUNK 160            /* 10 ms: the voice check runs between chunks */
#define SFX_HOLD_MS 1500
#define SFX_LEVEL 620            /* /1024: about -4 dB under the voice, UI sounds sit under the content */
static const char *TAG = "AbSfx";
static TaskHandle_t s_task;
static SemaphoreHandle_t s_owner;           /* held by the sfx task from codec open to close: ab_sfx_stop() returns only once the speaker is free */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_creating;
static volatile int s_pending = -1;
static volatile bool s_stop, s_open, s_abandon, s_fresh;   /* s_abandon: ab_sfx_stop gave up waiting; the worker must not touch the codec again */
static uint32_t s_gen;                     /* 0.5.7: volume generation applied to the codec */
static ab_ear_t s_ear;                      /* 0.5.9: earcon bus (high-pass, +3 dB max software gain, look-ahead limiter at -6 dBFS) */
static volatile TickType_t s_mute_until;   /* ab_sfx_stop(): no new sound for 5 s, so nothing reopens the codec while xiaozhi is still starting */

static int16_t ulaw_to_pcm(uint8_t u)
{
    u = ~u;
    const int sign = u & 0x80, exp = (u >> 4) & 7, mant = u & 0x0F;
    int s = (((mant << 3) + 0x84) << exp) - 0x84;
    return (int16_t)(sign ? -s : s);
}
static bool voice_or_music(void) { return ab_xz_state() != AB_XZ_OFF || ab_music_playing() || ab_music_speaker_busy() || ab_patio_tts_busy(); }
static void out_close(void)
{
    if (!s_open) { return; }
    if (!s_abandon) { ab_xz_codec_close(ab_xz_speaker()); }
    ab_xz_speaker_release();   /* never close a codec voice/music already took over */
    s_open = false; s_abandon = false;
    xSemaphoreGive(s_owner);
}
static bool out_open(void)
{
    if (s_open) { return true; }
    esp_codec_dev_handle_t spk = (esp_codec_dev_handle_t)ab_xz_speaker();
    if (!spk || xSemaphoreTake(s_owner, 0) != pdTRUE) { return false; }
    if (s_stop || voice_or_music() || (int32_t)(s_mute_until - xTaskGetTickCount()) > 0) { xSemaphoreGive(s_owner); return false; }   /* re-check under ownership: a stop() that ran meanwhile wins */
    if (!ab_xz_speaker_acquire(0)) { xSemaphoreGive(s_owner); return false; }
    int open_ret = ab_xz_codec_open(spk, SFX_RATE);
    if (open_ret != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "speaker open failed (%d)", open_ret);
        ab_xz_codec_close(spk);   /* the codec may have set its opened flags before failing: leave it closed for xiaozhi and music */
        ab_xz_speaker_release();
        xSemaphoreGive(s_owner);
        return false;
    }
    ab_xz_apply_volume(spk);
    s_gen = ab_aout_vol_gen();
    s_open = true; s_fresh = true;
    return true;
}

static void task(void *arg)
{
    (void)arg;
    static int16_t buf[SFX_CHUNK];
    TickType_t idle_since = xTaskGetTickCount();
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
        if (s_stop || voice_or_music()) { s_pending = -1; out_close(); s_stop = false; continue; }
        if (s_pending < 0) {
            if (s_open && (xTaskGetTickCount() - idle_since) >= pdMS_TO_TICKS(SFX_HOLD_MS)) { out_close(); }
            continue;
        }
    restart:;
        const int id = __atomic_exchange_n(&s_pending, -1, __ATOMIC_ACQ_REL);   /* a request written meanwhile is never erased */
        if (id < 0 || id >= AB_SFX_COUNT || !out_open()) { continue; }
        const int gain = SFX_LEVEL * (970 + (int)(esp_random() % 61)) / 1000;   /* +-3 % per step, so a fast scroll never sounds like a machine gun of identical clicks */
        const ab_sfx_clip_t lock = { ab_sfx_lock_ulaw, ab_sfx_lock_n };
        const ab_patch_t *pt = ab_sfx_patch((ab_sfx_t)id);   /* 0.5.8: ids >= UNLOCK are synthesized */
        const ab_sfx_clip_t *c = pt ? NULL : (id == AB_SFX_LOCK ? &lock : &ab_sfx_clips[id]);
        const uint32_t total = pt ? ab_synth_samples(pt) : c->n;
        if (ab_aout_vol_gen() != s_gen) { s_gen = ab_aout_vol_gen(); ab_xz_apply_volume(ab_xz_speaker()); }
        ab_ear_reset(&s_ear);   /* the clips start on silence: no fade-in needed */
        if (pt && s_fresh) {   /* the codec was just opened: 30 ms of silence so its start-up never eats the first note */
            memset(buf, 0, sizeof buf);
            for (int z = 0; z < 3; z++) { esp_codec_dev_write((esp_codec_dev_handle_t)ab_xz_speaker(), buf, SFX_CHUNK * 2); }
        }
        s_fresh = false;
        int64_t worst_us = 0;   /* 0.5.9: longest render + stage time of one 10 ms chunk (real-time margin of the synth), logged (WARN, so it shows at the default level) for sounds of 0.5 s or more */
        for (uint32_t i = 0; i < total; i += SFX_CHUNK) {
            if (s_stop || ab_xz_state() != AB_XZ_OFF) { break; }      /* voice wins at once */
            if (__atomic_load_n(&s_pending, __ATOMIC_ACQUIRE) >= 0) { goto restart; }
            const uint32_t n = (total - i) < SFX_CHUNK ? (total - i) : SFX_CHUNK;
            const int64_t t_us = esp_timer_get_time();
            if (pt) { ab_synth_render(pt, i, buf, (int)n); }
            else { for (uint32_t k = 0; k < n; k++) { buf[k] = (int16_t)((int32_t)ulaw_to_pcm(c->ulaw[i + k]) * gain / 1024); } }
            ab_ear_process(&s_ear, buf, (int)n);
            { const int64_t d = esp_timer_get_time() - t_us; if (d > worst_us) { worst_us = d; } }
            esp_codec_dev_write((esp_codec_dev_handle_t)ab_xz_speaker(), buf, (int)(n * 2));
        }
        if (pt && total >= 8000 && worst_us > 0) { ESP_LOGW(TAG, "%s: worst chunk render %lld us of 10000", pt->name, (long long)worst_us); }
        if (s_stop || ab_xz_state() != AB_XZ_OFF) { out_close(); s_stop = false; }
        idle_since = xTaskGetTickCount();
    }
}

void ab_sfx_play(ab_sfx_t s)
{
    if ((int)s < 0 || s >= AB_SFX_COUNT || (!s_enabled && s != AB_SFX_ALARM)) { return; }   /* 0.5.9-e: the alarm rings even with "Clics y tonos" off */
    if (s == AB_SFX_ERROR || s == AB_SFX_LOW_BATT || s == AB_SFX_ALARM) {   /* 0.5.8: critical sounds go over Música (ducked in its own task); never over a conversation */
        if (ab_xz_state() == AB_XZ_OFF && ab_music_playing()) { ab_music_overlay(s); return; }
    }
    if (voice_or_music()) { return; }
    if (s == AB_SFX_TICK || s == AB_SFX_CATEGORY) {
        static TickType_t last_tick;
        const TickType_t now = xTaskGetTickCount();
        if ((TickType_t)(now - last_tick) < pdMS_TO_TICKS(SFX_TICK_GAP_MS)) { return; }
        last_tick = now;
    }
    if ((int32_t)(s_mute_until - xTaskGetTickCount()) > 0) { return; }
    if (!s_task) {   /* first call creates the worker; a concurrent first caller just skips its sound */
        taskENTER_CRITICAL(&s_mux);
        const bool mine = !s_creating; s_creating = true;
        taskEXIT_CRITICAL(&s_mux);
        if (!mine) { return; }
        (void)ab_xz_speaker();   /* create the shared handle once */
        if (!s_owner) { s_owner = xSemaphoreCreateBinary(); if (s_owner) { xSemaphoreGive(s_owner); } }
        TaskHandle_t t = NULL;
        if (!s_owner || xTaskCreatePinnedToCoreWithCaps(task, "ab_sfx", 3072, NULL, 4, &t, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
            taskENTER_CRITICAL(&s_mux); s_creating = false; taskEXIT_CRITICAL(&s_mux);   /* allow a later retry (the semaphore is kept and reused) */
            return;
        }
        s_task = t;
    }
    s_pending = (int)s;
    xTaskNotifyGive(s_task);
}
void ab_sfx_stop(void)
{
    s_mute_until = xTaskGetTickCount() + pdMS_TO_TICKS(5000);
    if (!s_task) { return; }
    s_stop = true; s_pending = -1; xTaskNotifyGive(s_task);
    /* wait until the speaker is released (normally < 15 ms: one 10 ms chunk + close). Taking the owner proves it is closed. */
    /* normally < 15 ms. Up to 1.1 s only if I2S stalls (its write timeout is 1 s): correctness over a frozen frame in that rare case. */
    if (xSemaphoreTake(s_owner, pdMS_TO_TICKS(1100)) == pdTRUE) { xSemaphoreGive(s_owner); }
    else { s_abandon = true; ESP_LOGW(TAG, "speaker still busy after 1.1 s: handing it over without closing"); }
}
bool ab_sfx_busy(void) { return s_open; }
#endif
