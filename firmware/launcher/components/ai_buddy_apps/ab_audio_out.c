/* ai-buddy 0.5.7: shared speaker output stage (see ab_audio_out.h). Project code. */
#include "ab_audio_out.h"
#include <math.h>

/* 2nd-order Butterworth high-pass, fc 150 Hz at 16 kHz (RBJ cookbook, Q = 0.7071). The 2030-class cavity speaker reproduces
 * little below ~300 Hz; removing < 150 Hz content (and any DC) keeps that energy out of the limiter and the cone. */
#define HP_B0 0.95920315f
#define HP_B1 (-1.91840630f)
#define HP_B2 0.95920315f
#define HP_A1 (-1.91674122f)
#define HP_A2 0.92007138f
#define REL 0.99895888f          /* limiter release, 60 ms time constant at 16 kHz */
#define FADE_IN 160u             /* 10 ms */

static volatile int s_vol = 70;
static volatile uint32_t s_gen = 1;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

float ab_aout_total_db(int pct)
{
    pct = clampi(pct, 10, 100);
    return AB_AOUT_MIN_DB + (float)(pct - 10) * (AB_AOUT_MAX_DB - AB_AOUT_MIN_DB) / 90.0f;
}
/* esp_codec_dev default volume curve: dB = vol * 0.5 - 50 (vol 0..100). es8311_set_vol() then subtracts the BSP hw_gain
 * (-3.6124 dB), so DAC dB = vol * 0.5 - 46.3876. For a target DAC gain d <= 0: vol = 2 * d + 92.775, floored. */
int ab_aout_codec_vol(int pct)
{
    float t = ab_aout_total_db(pct);
    float d = t < 0.0f ? t : 0.0f;
    int v = (int)floorf(2.0f * d + 92.7752f);
    return clampi(v, 0, 92);   /* 92 -> DAC -0.39 dB in the formula, register 0xBE (-0.5 dB): never above 0 dB */
}
float ab_aout_dac_db(int pct)
{
    /* register actually written: (int)((dB + 95.5) * 2), i.e. 0.5 dB steps floored */
    float db = (float)ab_aout_codec_vol(pct) * 0.5f - 46.3876f;
    float reg = floorf((db + 95.5f) * 2.0f);
    return reg * 0.5f - 95.5f;
}
float ab_aout_sw_db(int pct)
{
    float s = ab_aout_total_db(pct) - ab_aout_dac_db(pct);
    return s > 0.0f ? s : 0.0f;
}

void ab_aout_set_volume(int pct) { s_vol = clampi(pct, 10, 100); s_gen++; }
int ab_aout_volume(void) { return s_vol; }
uint32_t ab_aout_vol_gen(void) { return s_gen; }

void ab_aout_reset(ab_aout_t *s)
{
    s->x1 = s->x2 = s->y1 = s->y2 = 0.0f;
    s->env = 0.0f;
    s->vol = -1;
    s->g_sw = 1.0f;
    s->fade_in = FADE_IN;
    s->limited = 0;
}

void ab_aout_process(ab_aout_t *s, int16_t *pcm, int n)
{
    const int v = s_vol;
    if (v != s->vol) { s->vol = v; s->g_sw = powf(10.0f, ab_aout_sw_db(v) / 20.0f); }
    const float g = s->g_sw / 32768.0f;
    for (int i = 0; i < n; i++) {
        const float x = (float)pcm[i];
        float y = HP_B0 * x + HP_B1 * s->x1 + HP_B2 * s->x2 - HP_A1 * s->y1 - HP_A2 * s->y2;
        s->x2 = s->x1; s->x1 = x; s->y2 = s->y1; s->y1 = y;
        y *= g;
        if (s->fade_in) { y *= (float)(FADE_IN - s->fade_in) / (float)FADE_IN; s->fade_in--; }
        const float a = fabsf(y);
        s->env = a > s->env ? a : s->env * REL + a * (1.0f - REL);   /* instant attack: the output never passes the ceiling */
        if (s->env > AB_AOUT_CEIL) { y *= AB_AOUT_CEIL / s->env; s->limited++; }
        int o = (int)lrintf(y * 32767.0f);
        pcm[i] = (int16_t)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
    }
}

void ab_aout_fade_out(int16_t *pcm, int n)
{
    for (int i = 0; i < n; i++) { pcm[i] = (int16_t)((int32_t)pcm[i] * (n - 1 - i) / (n > 1 ? n - 1 : 1)); }
}
