#include <string.h>
#include <math.h>
#include "ab_music.h"

#define RATE 16000
#define N(m, u) m, u

/* Himno de la Alegría (Beethoven, 9ª sinfonía; dominio público), C major, unit = 1/16 */
static const uint8_t k_ode[] = {
    N(64,4),N(64,4),N(65,4),N(67,4), N(67,4),N(65,4),N(64,4),N(62,4), N(60,4),N(60,4),N(62,4),N(64,4), N(64,6),N(62,2),N(62,8),
    N(64,4),N(64,4),N(65,4),N(67,4), N(67,4),N(65,4),N(64,4),N(62,4), N(60,4),N(60,4),N(62,4),N(64,4), N(62,6),N(60,2),N(60,8),
    N(62,4),N(62,4),N(64,4),N(60,4), N(62,4),N(64,2),N(65,2),N(64,4),N(60,4), N(62,4),N(64,2),N(65,2),N(64,4),N(62,4), N(60,4),N(62,4),N(55,8),
    N(64,4),N(64,4),N(65,4),N(67,4), N(67,4),N(65,4),N(64,4),N(62,4), N(60,4),N(60,4),N(62,4),N(64,4), N(62,6),N(60,2),N(60,8),
};
/* Para Elisa (Beethoven, WoO 59; dominio público), opening, unit = 1/16 */
static const uint8_t k_elise[] = {
    N(76,1),N(75,1),N(76,1),N(75,1),N(76,1),N(71,1),N(74,1),N(72,1),N(69,2), N(0,1),N(60,1),N(64,1),N(69,1),N(71,2),
    N(0,1),N(64,1),N(68,1),N(71,1),N(72,2), N(0,1),N(64,1),
    N(76,1),N(75,1),N(76,1),N(75,1),N(76,1),N(71,1),N(74,1),N(72,1),N(69,2), N(0,1),N(60,1),N(64,1),N(69,1),N(71,2),
    N(0,1),N(64,1),N(72,1),N(71,1),N(69,4), N(0,2),
};
/* Estrellita (Ah! vous dirai-je, maman; tradicional, dominio público), unit = 1/16 */
static const uint8_t k_star[] = {
    N(60,4),N(60,4),N(67,4),N(67,4),N(69,4),N(69,4),N(67,8), N(65,4),N(65,4),N(64,4),N(64,4),N(62,4),N(62,4),N(60,8),
    N(67,4),N(67,4),N(65,4),N(65,4),N(64,4),N(64,4),N(62,8), N(67,4),N(67,4),N(65,4),N(65,4),N(64,4),N(64,4),N(62,8),
    N(60,4),N(60,4),N(67,4),N(67,4),N(69,4),N(69,4),N(67,8), N(65,4),N(65,4),N(64,4),N(64,4),N(62,4),N(62,4),N(60,8),
};
/* Arpegio (original, AI Buddy OS): Am F C G, twice, unit = 1/16 */
#define ARP(a, b, c, d) N(a,2),N(b,2),N(c,2),N(d,2),N(c,2),N(b,2)
static const uint8_t k_arp[] = {
    ARP(69,72,76,81), ARP(65,69,72,77), ARP(72,76,79,84), ARP(67,71,74,79),
    ARP(69,72,76,81), ARP(65,69,72,77), ARP(72,76,79,84), ARP(67,71,74,79), N(69,8),
};
static const ab_tune_t k_tunes[] = {
    {"Himno de la Alegr\xC3\xAD" "a", "Beethoven", k_ode, sizeof k_ode / 2, 140},
    {"Para Elisa", "Beethoven", k_elise, sizeof k_elise / 2, 120},
    {"Estrellita", "Tradicional", k_star, sizeof k_star / 2, 130},
    {"Arpegio", "AI Buddy OS", k_arp, sizeof k_arp / 2, 115},
};
#define K_N ((int)(sizeof k_tunes / sizeof k_tunes[0]))

int ab_music_count(void) { return K_N; }
const ab_tune_t *ab_music_tune(int i) { return (i >= 0 && i < K_N) ? &k_tunes[i] : NULL; }
int ab_music_tune_ms(int i)
{
    const ab_tune_t *t = ab_music_tune(i); if (!t) { return 0; }
    int u = 0; for (int k = 0; k < t->n; k++) { u += t->notes[2 * k + 1]; }
    return u * t->unit_ms;
}

/* soft voice: 70 % triangle + 30 % square, 6 ms attack, decay to 55 %, 25 ms release, 2nd voice an octave down at 20 % */
bool ab_music_render(int i, uint32_t pos, int16_t *out, int n)
{
    const ab_tune_t *t = ab_music_tune(i);
    if (!t) { memset(out, 0, n * sizeof *out); return false; }
    const uint32_t spu = (uint32_t)t->unit_ms * RATE / 1000;   /* samples per unit */
    int k = 0; uint32_t start = 0;
    while (k < t->n && start + t->notes[2 * k + 1] * spu <= pos) { start += t->notes[2 * k + 1] * spu; k++; }
    bool alive = true;
    for (int s = 0; s < n; s++, pos++) {
        while (k < t->n && pos >= start + t->notes[2 * k + 1] * spu) { start += t->notes[2 * k + 1] * spu; k++; }
        if (k >= t->n) { out[s] = 0; alive = false; continue; }
        const int m = t->notes[2 * k];
        if (!m) { out[s] = 0; continue; }
        const uint32_t len = t->notes[2 * k + 1] * spu, x = pos - start;
        const float f = 440.0f * powf(2.0f, (m - 69) / 12.0f);
        const float ph = fmodf((float)x * f / RATE, 1.0f), ph2 = fmodf((float)x * f * 0.5f / RATE, 1.0f);
        const float tri = 4.0f * fabsf(ph - 0.5f) - 1.0f, sq = ph < 0.5f ? 1.0f : -1.0f, tri2 = 4.0f * fabsf(ph2 - 0.5f) - 1.0f;
        float env; const uint32_t a = RATE * 6 / 1000, r = RATE * 25 / 1000;
        if (x < a) { env = (float)x / a; }
        else { env = 0.55f + 0.45f * expf(-(float)(x - a) / (RATE * 0.12f)); }
        if (x + r > len) { env *= (float)(len - x) / r; }
        const float v = (0.7f * tri + 0.3f * sq) * 0.8f + 0.2f * tri2;
        out[s] = (int16_t)(v * env * 18000.0f);   /* 0.5.7: peak -5.2 dBFS (was 9000, -11.2 dBFS); the output limiter guards the rest */
    }
    return alive;
}

#ifndef AB_MUSIC_HOST
/* ------------------------------------------------------------------ player task */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ab_xz.h"
#include "ab_sfx.h"
#include "ab_patio_tts.h"
#include "ab_sfx_synth.h"
#include "ab_audio_out.h"
#ifndef AB_QEMU
#include "esp_codec_dev.h"
#endif

static volatile int s_cur, s_err; static volatile bool s_play, s_reset, s_want_stop, s_open;
static volatile bool s_voice_pause;   /* 0.5.7: paused because xiaozhi took the speaker; resumes when the conversation ends */
static ab_aout_t s_out; static uint32_t s_out_gen;
static volatile uint32_t s_pos;
static TaskHandle_t s_task;

int ab_music_current(void) { return s_cur; }
bool ab_music_playing(void) { return s_play; }
bool ab_music_speaker_busy(void) { return s_open; }   /* codec still open (closing after a stop) */
int ab_music_pos_ms(void) { return (int)(s_pos / (RATE / 1000)); }
int ab_music_error(void) { return s_err; }
bool ab_music_voice_paused(void) { return s_voice_pause; }

/* 0.5.8: a critical system sound (error, low battery) is mixed over the tune: the tune ducks -9 dB with 20 ms ramps, the sound runs
 * through the same output stage, so it is limited with the music and never clips. Other sounds stay silent while music plays. */
static volatile int s_ovl = -1; static volatile uint32_t s_ovl_pos; static float s_duck = 1.0f;
void ab_music_overlay(ab_sfx_t s) { s_ovl_pos = 0; s_ovl = (int)s; }
static int16_t ovl_ulaw(uint8_t u)
{
    u = ~u; const int sign = u & 0x80, e = (u >> 4) & 7, m = u & 0x0F;
    const int v = (((m << 3) + 0x84) << e) - 0x84; return (int16_t)(sign ? -v : v);
}
static void overlay_mix(int16_t *b, int n)
{
    const int id = s_ovl;
    const ab_patch_t *pt = id >= 0 ? ab_sfx_patch((ab_sfx_t)id) : NULL;
    const uint32_t total = id < 0 ? 0 : pt ? ab_synth_samples(pt) : (id == AB_SFX_LOCK ? ab_sfx_lock_n : ab_sfx_clips[id].n);
    const uint32_t pos = s_ovl_pos;
    const bool active = id >= 0 && pos < total;
    if (id >= 0 && !active) { s_ovl = -1; }
    const float tgt = active ? 0.35f : 1.0f, step = (tgt - s_duck) / (float)n;
    float g = s_duck;
    for (int k = 0; k < n; k++) { g += step; b[k] = (int16_t)((float)b[k] * g); }
    s_duck = tgt;
    if (!active) { return; }
    const int cnt = (total - pos) < (uint32_t)n ? (int)(total - pos) : n;
    if (pt) { ab_synth_mix(pt, pos, b, cnt); }
    else {
        const uint8_t *u = id == AB_SFX_LOCK ? ab_sfx_lock_ulaw : ab_sfx_clips[id].ulaw;
        for (int k = 0; k < cnt; k++) { const int v = b[k] + ovl_ulaw(u[pos + (uint32_t)k]) * 620 / 1024; b[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
    }
    s_ovl_pos = pos + (uint32_t)n;
}
static bool out_open(void)
{
#ifdef AB_QEMU
    return true;
#else
    if (ab_patio_tts_busy()) { return false; }
    esp_codec_dev_handle_t spk = (esp_codec_dev_handle_t)ab_xz_speaker();
    if (!spk || !ab_xz_speaker_acquire(200)) { return false; }
    int open_ret = ab_xz_codec_open(spk, RATE);
    if (open_ret != ESP_CODEC_DEV_OK) { ESP_LOGW("AbMusic", "speaker open failed (%d)", open_ret); ab_xz_speaker_release(); return false; }
    ab_xz_apply_volume(spk);
    return true;
#endif
}
static void out_close(void)
{
#ifndef AB_QEMU
    ab_xz_codec_close(ab_xz_speaker());
    ab_xz_speaker_release();
#endif
}
static void out_write(int16_t *b, int n)
{
#ifdef AB_QEMU
    (void)b; vTaskDelay(pdMS_TO_TICKS(n * 1000 / RATE));
#else
    esp_codec_dev_write((esp_codec_dev_handle_t)ab_xz_speaker(), b, n * 2);
#endif
}

/* 0.5.7: 20 ms ramp of the next block before the codec closes, so a pause or stop never cuts a note mid-wave (click) */
static void fade_tail(int16_t *buf)
{
    ab_music_render(s_cur, s_pos, buf, 320);
    ab_aout_process(&s_out, buf, 320);
    ab_aout_fade_out(buf, 320);
    out_write(buf, 320);
}
static void task(void *arg)
{
    (void)arg;
    static int16_t buf[320];   /* 20 ms */
    TickType_t voice_off_since = 0;
    for (;;) {
        /* 0.5.7: xiaozhi speaking (or any conversation state) pauses the music instead of killing it */
        if (s_play && (ab_xz_state() != AB_XZ_OFF || ab_patio_tts_busy())) { s_voice_pause = true; s_play = false; ESP_LOGI("AbMusic", "paused for voice/tts"); }
        if (s_voice_pause && !s_want_stop) {
            if (ab_xz_state() != AB_XZ_OFF || ab_patio_tts_busy()) { voice_off_since = 0; }
            else if (!voice_off_since) { voice_off_since = xTaskGetTickCount(); }
            else if (xTaskGetTickCount() - voice_off_since >= pdMS_TO_TICKS(800)) {   /* conversation over: resume where it was */
                s_voice_pause = false; voice_off_since = 0; s_err = 0; s_play = true; ESP_LOGI("AbMusic", "resumed after xiaozhi");
            }
        }
        if (s_want_stop || !s_play) {
            if (s_open) { if (ab_xz_state() == AB_XZ_OFF && !ab_patio_tts_busy()) { fade_tail(buf); } out_close(); s_open = false; ESP_LOGI("AbMusic", "speaker released"); }
            if (s_want_stop) { s_want_stop = false; s_play = false; s_voice_pause = false; }
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(s_voice_pause ? 100 : 200));
            continue;
        }
        if (!s_open) {
            if (ab_xz_state() != AB_XZ_OFF || ab_patio_tts_busy()) { s_err = 1; s_play = false; continue; }
            if (!out_open()) { s_err = 2; s_play = false; ESP_LOGW("AbMusic", "speaker open failed"); continue; }
            s_open = true; s_err = 0;
            ab_aout_reset(&s_out); s_out_gen = ab_aout_vol_gen();
        }
        if (s_reset) { s_reset = false; s_pos = 0; }
        const uint32_t gen = ab_aout_vol_gen();
#ifndef AB_QEMU
        if (gen != s_out_gen) { ab_xz_apply_volume(ab_xz_speaker()); }   /* volume changed from the player or Ajustes */
#endif
        s_out_gen = gen;
        const bool more = ab_music_render(s_cur, s_pos, buf, 320);
        overlay_mix(buf, 320);
        ab_aout_process(&s_out, buf, 320);
        if (ab_xz_state() != AB_XZ_OFF || ab_patio_tts_busy()) { continue; }
        out_write(buf, 320);
        s_pos += 320;
        if (!more) { s_cur = (s_cur + 1) % K_N; s_pos = 0; }   /* autoplay the next tune */
    }
}
static void ensure(void)
{
    if (s_task) { return; }
    xTaskCreatePinnedToCoreWithCaps(task, "ab_music", 4096, NULL, 5, &s_task, 1, MALLOC_CAP_SPIRAM);
}
static void kick(void) { if (s_task) { xTaskNotifyGive(s_task); } }

void ab_music_play(int i) { ab_patio_tts_stop(); ab_sfx_stop(); ensure(); s_voice_pause = false; s_cur = (i % K_N + K_N) % K_N; s_reset = true; s_err = 0; s_play = true; kick(); ESP_LOGI("AbMusic", "play %d", s_cur); }
void ab_music_toggle(void)
{
    ab_patio_tts_stop(); ab_sfx_stop(); ensure(); s_err = 0;
    if (s_voice_pause) { s_voice_pause = false; s_play = false; kick(); return; }   /* paused by xiaozhi: a tap makes the pause permanent */
    s_play = !s_play; kick();
}
void ab_music_next(int dir) { ab_music_play(s_cur + (dir < 0 ? -1 : 1)); }
/* 0.5.7: xiaozhi takes the speaker: pause (resumed by the task once the conversation is over) and wait for the release */
void ab_music_yield_to_voice(void)
{
    if (!s_task) { return; }
    if (s_play) { s_voice_pause = true; s_play = false; kick(); }
    for (int i = 0; i < 15 && s_open; i++) { vTaskDelay(pdMS_TO_TICKS(20)); }
}
void ab_music_stop(void)
{
    if (!s_task) { return; }
    s_want_stop = true; s_play = false; kick();
    for (int i = 0; i < 15 && s_open; i++) { vTaskDelay(pdMS_TO_TICKS(20)); }
}
#endif
