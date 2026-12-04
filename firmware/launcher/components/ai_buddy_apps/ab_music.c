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
        out[s] = (int16_t)(v * env * 9000.0f);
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
#ifndef AB_QEMU
#include "esp_codec_dev.h"
#endif

static volatile int s_cur, s_err; static volatile bool s_play, s_reset, s_want_stop, s_open;
static volatile uint32_t s_pos;
static TaskHandle_t s_task;

int ab_music_current(void) { return s_cur; }
bool ab_music_playing(void) { return s_play; }
bool ab_music_speaker_busy(void) { return s_open; }   /* codec still open (closing after a stop) */
int ab_music_pos_ms(void) { return (int)(s_pos / (RATE / 1000)); }
int ab_music_error(void) { return s_err; }

static bool out_open(void)
{
#ifdef AB_QEMU
    return true;
#else
    esp_codec_dev_handle_t spk = (esp_codec_dev_handle_t)ab_xz_speaker();
    if (!spk) { return false; }
    esp_codec_dev_sample_info_t fs = {.bits_per_sample = 16, .channel = 1, .sample_rate = RATE};
    if (esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) { return false; }
    esp_codec_dev_set_out_vol(spk, ab_xz_volume());
    return true;
#endif
}
static void out_close(void)
{
#ifndef AB_QEMU
    esp_codec_dev_close((esp_codec_dev_handle_t)ab_xz_speaker());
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

static void task(void *arg)
{
    (void)arg;
    static int16_t buf[320];   /* 20 ms */
    for (;;) {
        if (s_want_stop || !s_play) {
            if (s_open) { out_close(); s_open = false; ESP_LOGI("AbMusic", "speaker released"); }
            if (s_want_stop) { s_want_stop = false; s_play = false; }
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
            continue;
        }
        if (!s_open) {
            if (ab_xz_state() != AB_XZ_OFF) { s_err = 1; s_play = false; continue; }
            if (!out_open()) { s_err = 2; s_play = false; ESP_LOGW("AbMusic", "speaker open failed"); continue; }
            s_open = true; s_err = 0;
        }
        if (s_reset) { s_reset = false; s_pos = 0; }
        const bool more = ab_music_render(s_cur, s_pos, buf, 320);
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

void ab_music_play(int i) { ab_sfx_stop(); ensure(); s_cur = (i % K_N + K_N) % K_N; s_reset = true; s_err = 0; s_play = true; kick(); ESP_LOGI("AbMusic", "play %d", s_cur); }
void ab_music_toggle(void) { ab_sfx_stop(); ensure(); s_err = 0; s_play = !s_play; kick(); }
void ab_music_next(int dir) { ab_music_play(s_cur + (dir < 0 ? -1 : 1)); }
void ab_music_stop(void)
{
    if (!s_task) { return; }
    s_want_stop = true; s_play = false; kick();
    for (int i = 0; i < 15 && s_open; i++) { vTaskDelay(pdMS_TO_TICKS(20)); }
}
#endif
