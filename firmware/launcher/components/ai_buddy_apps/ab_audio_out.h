/* ai-buddy 0.5.7: shared speaker output stage (xiaozhi TTS, Música, system sounds). Project code, pure C (host-testable).
 *
 * Gain staging. The ES8311 DAC digital volume is kept at or below 0 dB so the codec never clips digitally; any gain above
 * that is applied here in software, followed by a peak limiter at -1 dBFS. The electrical ceiling at the NS4150B input is
 * therefore the DAC full scale, the same ceiling the old path already reached (it hard-clipped there): peaks never go higher
 * than before, only the average level rises.
 *
 *   user volume 10..100 % -> total gain T = -36 dB .. +6 dB, linear in dB (0.467 dB per %)
 *   DAC part   = min(T, 0) in 0.5 dB steps (esp_codec_dev default curve, see ab_aout_codec_vol)
 *   software   = T - DAC part (0 .. +6 dB), then a 20 Hz DC blocker and the -1 dBFS limiter (instant attack,
 *                60 ms release: on a steady tone it adds no audible distortion, unlike a clipper)
 *
 * Old path for reference: esp_codec_dev default curve (-50..0 dB) minus the BSP hw_gain 20*log10(3.3/5.0) = -3.61 dB gave
 * DAC +3.6 dB at 100 % (reg 0xC6, hard clip above -3.6 dBFS) and -11.4 dB at 70 % (reg 0xA8). */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float x1, y1;           /* DC blocker state */
    float env;              /* limiter peak envelope (linear, full scale = 1) */
    float g_sw;             /* software gain in use (linear) */
    int vol;                /* volume the gains were computed for (-1 = recompute) */
    uint32_t fade_in;       /* samples of fade-in still to apply */
    uint32_t limited;       /* diagnostics: samples the limiter reduced since reset */
} ab_aout_t;

#define AB_AOUT_RATE 16000
#define AB_AOUT_MIN_DB (-36.0f)
#define AB_AOUT_MAX_DB (6.0f)
#define AB_AOUT_CEIL 0.891f   /* -1 dBFS */

float ab_aout_total_db(int pct);          /* T(pct) */
int ab_aout_codec_vol(int pct);           /* integer for esp_codec_dev_set_out_vol(): DAC = min(T, 0), floored to 0.5 dB */
float ab_aout_dac_db(int pct);            /* the DAC gain that integer produces (<= 0 dB) */
float ab_aout_sw_db(int pct);             /* software part: T - DAC */

void ab_aout_set_volume(int pct);         /* global user volume (10..100); bumps the generation */
int ab_aout_volume(void);
uint32_t ab_aout_vol_gen(void);           /* players re-apply the DAC volume when this changes */

void ab_aout_reset(ab_aout_t *s);         /* start of a stream: clears filters, arms a 10 ms fade-in */
void ab_aout_process(ab_aout_t *s, int16_t *pcm, int n);   /* in place: DC blocker, software gain, limiter */
void ab_aout_fade_out(int16_t *pcm, int n);                /* linear ramp to silence over the buffer (stop/pause without a click) */

#ifdef __cplusplus
}
#endif
