/* host test + measurement for the 0.5.7 speaker output stage (ab_audio_out). Models the old path (esp_codec_dev default curve,
 * BSP hw_gain -3.61 dB, ES8311 digital volume with hard clip) next to the new one (DAC <= 0 dB, software gain, 20 Hz DC
 * blocker, -1 dBFS limiter) and prints the level at the DAC (digital full scale = 0 dBFS) for real sources: the four Música tunes, the
 * system sounds, the lock sound, plus a SYNTHETIC speech-like signal standing in for xiaozhi TTS (no recording of the real
 * TTS is used, so treat that row as an estimate). Checks: DAC never above 0 dB, no sample above the -1 dBFS ceiling, monotonic
 * volume curve, DC removed, limiter THD on a steady 1 kHz tone below the old hard clip. Build from firmware/launcher:
 *   cc -O2 -Wall -DAB_MUSIC_HOST -I components/ai_buddy_apps -o /tmp/t_audio_out tests/audio/t_audio_out.c \
 *      components/ai_buddy_apps/ab_audio_out.c components/ai_buddy_apps/ab_music.c components/ai_buddy_apps/ab_sfx_data.c \
 *      components/ai_buddy_apps/ab_sfx_lock.c components/ai_buddy_apps/ab_sfx_synth.c -lm && /tmp/t_audio_out */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_audio_out.h"
#include "ab_music.h"
#include "ab_sfx.h"
#include "ab_sfx_synth.h"

#define FS 16000
static int fail;

static float old_dac_db(int v)   /* 0.5.6: esp_codec_dev_set_out_vol(v): dB = v/2 - 50, es8311_set_vol subtracts hw_gain -3.6124 */
{
    float db = v * 0.5f - 50.0f + 3.6124f;
    int reg = (int)((db + 95.5f) * 2.0f);
    if (reg > 255) reg = 255;
    return reg * 0.5f - 95.5f;
}
static int16_t ulaw(uint8_t u)
{
    u = ~u; const int sign = u & 0x80, e = (u >> 4) & 7, m = u & 0x0F;
    int s = (((m << 3) + 0x84) << e) - 0x84; return (int16_t)(sign ? -s : s);
}
typedef struct { double rms_db, peak_db, clip_pct, lim_pct; } meas_t;
static meas_t measure_old(const int16_t *x, int n, int vol)
{
    const float g = powf(10.0f, old_dac_db(vol) / 20.0f);
    double acc = 0, pk = 0; int clip = 0;
    for (int i = 0; i < n; i++) {
        float y = x[i] * g;
        if (y > 32767.0f) { y = 32767.0f; clip++; } else if (y < -32768.0f) { y = -32768.0f; clip++; }
        acc += (double)y * y; if (fabs(y) > pk) pk = fabs(y);
    }
    meas_t m = { 10 * log10(acc / n / (32768.0 * 32768.0) + 1e-20), 20 * log10(pk / 32768.0 + 1e-20), 100.0 * clip / n, 0 };
    return m;
}
static meas_t measure_new(const int16_t *x, int n, int vol, int fade)
{
    int16_t *b = malloc(n * 2); memcpy(b, x, n * 2);
    ab_aout_set_volume(vol);
    ab_aout_t st; ab_aout_reset(&st); if (!fade) st.fade_in = 0;
    for (int i = 0; i < n; i += 320) ab_aout_process(&st, b + i, (n - i) < 320 ? n - i : 320);
    const float g = powf(10.0f, ab_aout_dac_db(vol) / 20.0f);
    double acc = 0, pk = 0;
    for (int i = 0; i < n; i++) {
        if (abs(b[i]) > (int)(AB_AOUT_CEIL * 32767.0f) + 1) { printf("  ceiling exceeded at %d: %d\n", i, b[i]); fail = 1; break; }
        float y = b[i] * g; acc += (double)y * y; if (fabs(y) > pk) pk = fabs(y);
    }
    meas_t m = { 10 * log10(acc / n / (32768.0 * 32768.0) + 1e-20), 20 * log10(pk / 32768.0 + 1e-20), 0, 100.0 * st.limited / n };
    free(b);
    return m;
}
static void row(const char *name, const int16_t *x, int n, int fade)
{
    static const int vols[] = {100, 70, 50};
    for (int k = 0; k < 3; k++) {
        meas_t o = measure_old(x, n, vols[k]), w = measure_new(x, n, vols[k], fade);
        printf("%-24s %3d%%  old rms %6.1f pk %6.1f clip %5.2f%%  | new rms %6.1f pk %6.1f lim %5.2f%%  | rms %+5.1f dB\n",
               name, vols[k], o.rms_db, o.peak_db, o.clip_pct, w.rms_db, w.peak_db, w.lim_pct, w.rms_db - o.rms_db);
    }
}
static double goertzel(const float *x, int n, double f)
{
    const double w = 2 * M_PI * f / FS, c = 2 * cos(w); double s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) { const double s0 = x[i] * (0.5 - 0.5 * cos(2 * M_PI * i / (n - 1))) + c * s1 - s2; s2 = s1; s1 = s0; }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2);
}
static double thd_db(const float *x, int n)   /* harmonics 2..7 of 1 kHz vs the fundamental */
{
    double h = 0; for (int k = 2; k <= 7; k++) { const double a = goertzel(x, n, 1000.0 * k); h += a * a; }
    return 10 * log10(h / pow(goertzel(x, n, 1000.0), 2) + 1e-30);
}
static void tone_check(void)   /* steady 1 kHz at -1 dBFS (a full-scale beep / sung note), 100 % volume */
{
    const int n = FS; int16_t *b = malloc(n * 2); float *o = malloc(n * sizeof(float)), *w = malloc(n * sizeof(float));
    for (int i = 0; i < n; i++) b[i] = (int16_t)lrintf(29204.0f * sinf(2 * (float)M_PI * 1000.0f * i / FS));
    const float go = powf(10.0f, old_dac_db(100) / 20.0f);
    for (int i = 0; i < n; i++) { float y = b[i] * go; o[i] = y > 32767.0f ? 32767.0f : y < -32768.0f ? -32768.0f : y; }
    ab_aout_set_volume(100); ab_aout_t st; ab_aout_reset(&st);
    for (int i = 0; i < n; i += 320) ab_aout_process(&st, b + i, 320);
    const float gn = powf(10.0f, ab_aout_dac_db(100) / 20.0f);
    for (int i = 0; i < n; i++) w[i] = b[i] * gn;
    const double to = thd_db(o + n / 2, n / 2), tn = thd_db(w + n / 2, n / 2);
    printf("\n1 kHz tone at -1 dBFS, 100 %%: THD old (hard clip) %.1f dB, new (limiter) %.1f dB\n", to, tn);
    if (tn > to - 20.0) fail = 1;
    free(b); free(o); free(w);
}
static double dc_after(const int16_t *x, int n)
{
    int16_t *b = malloc(n * 2); for (int i = 0; i < n; i++) b[i] = (int16_t)(x[i] / 2 + 3000);   /* add a +9 % FS DC step */
    ab_aout_set_volume(50); ab_aout_t st; ab_aout_reset(&st);
    for (int i = 0; i < n; i += 320) ab_aout_process(&st, b + i, (n - i) < 320 ? n - i : 320);
    double s = 0; for (int i = n / 2; i < n; i++) s += b[i];
    free(b); return s / (n - n / 2);
}


/* 0.5.9 earcon bus checks: (1) a full-scale burst never leaves the -6 dBFS ceiling and has no step in the gain,
 * (2) every system sound at volumes 50/70/85/100 stays under the ceiling and its 100 ms RMS at the DAC stays <= -20 dBFS at 100 %,
 * (3) a 350 Hz high-pass: 100 Hz is cut by > 15 dB, 1 kHz passes within 0.5 dB, (4) silence in = silence out. */
static void earcon_checks(void)
{
    const int16_t lim = (int16_t)(AB_EAR_CEIL * 32767.0f) + 2;
    ab_aout_set_volume(100);
    { /* burst: 0.2 s of a full-scale 1 kHz tone after 0.1 s of silence */
        static int16_t b[16000]; memset(b, 0, sizeof b);
        for (int i = 1600; i < 4800; i++) b[i] = (int16_t)(32000.0f * sinf(6.2831853f * 1000.0f * (float)i / FS));
        ab_ear_t e; ab_ear_reset(&e); for (int i = 0; i < 16000; i += 160) ab_ear_process(&e, b + i, 160);
        int pk = 0, jump = 0; for (int i = 0; i < 16000; i++) { if (abs(b[i]) > pk) pk = abs(b[i]); if (i && abs(b[i] - b[i - 1]) > 20000) jump++; }
        printf("earcon burst: peak %d (ceiling %d), big steps %d\n", pk, lim, jump);
        if (pk > lim || jump) fail = 1;
    }
    { /* high-pass response */
        const float fr[2] = {100.0f, 1000.0f}; float lvl[2];
        for (int k = 0; k < 2; k++) {
            static int16_t b[16000]; for (int i = 0; i < 16000; i++) b[i] = (int16_t)(6000.0f * sinf(6.2831853f * fr[k] * (float)i / FS));
            ab_aout_set_volume(10);   /* DAC only: software part 0.5 dB, never limited at this level */
            ab_ear_t e; ab_ear_reset(&e); for (int i = 0; i < 16000; i += 160) ab_ear_process(&e, b + i, 160);
            double acc = 0; for (int i = 8000; i < 16000; i++) acc += (double)b[i] * b[i]; lvl[k] = 10 * log10f((float)(acc / 8000.0) / (6000.0f * 6000.0f / 2.0f));
        }
        printf("earcon high-pass: 100 Hz %.1f dB, 1 kHz %.1f dB (software gain 0.5 dB included)\n", lvl[0], lvl[1]);
        if (lvl[0] > -15.0f || fabsf(lvl[1] - 0.5f) > 0.5f) fail = 1;
        ab_aout_set_volume(100);
    }
    { /* silence */
        static int16_t b[1600]; memset(b, 0, sizeof b); ab_ear_t e; ab_ear_reset(&e); ab_ear_process(&e, b, 1600);
        for (int i = 0; i < 1600; i++) if (b[i]) { fail = 1; printf("earcon silence not silent\n"); break; }
    }
    static const int vols[4] = {50, 70, 85, 100};
    printf("\nearcon bus: every sound (peak / worst 100 ms RMS at the DAC, volume 100 %%)\n");
    for (int id = 0; id < AB_SFX_COUNT; id++) {
        const ab_patch_t *pt = ab_sfx_patch((ab_sfx_t)id);
        int n; int16_t *b0;
        if (pt) { n = (int)ab_synth_samples(pt) + 640; b0 = calloc(n, 2); ab_synth_render(pt, 0, b0, n - 640); }
        else {
            const uint8_t *u = id == AB_SFX_LOCK ? ab_sfx_lock_ulaw : ab_sfx_clips[id].ulaw; const int m = id == AB_SFX_LOCK ? (int)ab_sfx_lock_n : (int)ab_sfx_clips[id].n;
            n = m + 640; b0 = calloc(n, 2); for (int i = 0; i < m; i++) b0[i] = (int16_t)(ulaw(u[i]) * 620 / 1024);
        }
        for (int k = 0; k < 4; k++) {
            int16_t *b = malloc(n * 2); memcpy(b, b0, n * 2); ab_aout_set_volume(vols[k]);
            ab_ear_t e; ab_ear_reset(&e); for (int i = 0; i < n; i += 160) ab_ear_process(&e, b + i, n - i < 160 ? n - i : 160);
            int pk = 0; double worst = 0;
            for (int i = 0; i < n; i++) if (abs(b[i]) > pk) pk = abs(b[i]);
            for (int i = 0; i + 1600 <= n; i += 800) { double acc = 0; for (int j = 0; j < 1600; j++) acc += (double)b[i + j] * b[i + j]; if (acc > worst) worst = acc; }
            const float dac = ab_aout_dac_db(vols[k]);
            const double rdb = 10 * log10(worst / 1600.0 / (32768.0 * 32768.0) + 1e-20) + dac;
            if (pk > lim) { printf("  %s v%d peak %d over the ceiling\n", ab_sfx_name((ab_sfx_t)id), vols[k], pk); fail = 1; }
            if (vols[k] == 100) {
                printf("  %-13s peak %6.1f  rms100 %6.1f\n", ab_sfx_name((ab_sfx_t)id), 20 * log10(pk / 32768.0 + 1e-9) + dac, rdb);
                if (rdb > -20.0) { printf("  %s too hot (%.1f dBFS)\n", ab_sfx_name((ab_sfx_t)id), rdb); fail = 1; }
            }
            free(b);
        }
        free(b0);
    }
}

int main(void)
{
    printf("volume  T(dB)  DAC new (dB)  sw (dB)  codec vol  | DAC old (dB)\n");
    float prev = -1e9f;
    for (int v = 10; v <= 100; v += 10) {
        const float t = ab_aout_total_db(v), d = ab_aout_dac_db(v), s = ab_aout_sw_db(v);
        printf("%4d%%  %6.1f  %8.1f     %6.1f   %4d       | %6.1f\n", v, t, d, s, ab_aout_codec_vol(v), old_dac_db(v));
        if (d > 0.0f || t < prev || fabsf(d + s - t) > 0.01f) { printf("  curve check failed at %d\n", v); fail = 1; }
        prev = t;
    }
    /* Música: all four tunes back to back. The new render is 18000 peak; the old synth was exactly half (9000). */
    int n = 0; for (int i = 0; i < ab_music_count(); i++) n += ab_music_tune_ms(i) * 16;
    int16_t *mn = malloc(n * 2), *mo = malloc(n * 2); int o = 0;
    for (int i = 0; i < ab_music_count(); i++) { const int len = ab_music_tune_ms(i) * 16; for (int p = 0; p < len; p += 320) ab_music_render(i, p, mn + o + p, (len - p) < 320 ? len - p : 320); o += len; }
    for (int i = 0; i < n; i++) mo[i] = (int16_t)(mn[i] / 2);
    printf("\nlevels at the DAC (dBFS). old = 0.5.6 path, new = 0.5.7 path\n");
    {   /* old source through old path vs new source through new path */
        static const int vols[] = {100, 70, 50};
        for (int k = 0; k < 3; k++) {
            meas_t a = measure_old(mo, n, vols[k]), b = measure_new(mn, n, vols[k], 1);
            printf("%-24s %3d%%  old rms %6.1f pk %6.1f clip %5.2f%%  | new rms %6.1f pk %6.1f lim %5.2f%%  | rms %+5.1f dB\n",
                   "musica (4 tunes)", vols[k], a.rms_db, a.peak_db, a.clip_pct, b.rms_db, b.peak_db, b.lim_pct, b.rms_db - a.rms_db);
        }
    }
    /* system sounds at SFX_LEVEL 620/1024 */
    for (int id = 0; id < AB_SFX_COUNT; id++) {   /* 0.5.8: clips + the synthesized sound pack (levels baked into the patches) */
        const ab_patch_t *pt = ab_sfx_patch((ab_sfx_t)id);
        int m; int16_t *b;
        if (pt) { m = (int)ab_synth_samples(pt); b = malloc(m * 2); ab_synth_render(pt, 0, b, m); }
        else {
            const uint8_t *u = id == AB_SFX_LOCK ? ab_sfx_lock_ulaw : ab_sfx_clips[id].ulaw;
            m = id == AB_SFX_LOCK ? (int)ab_sfx_lock_n : (int)ab_sfx_clips[id].n;
            b = malloc(m * 2); for (int i = 0; i < m; i++) b[i] = (int16_t)(ulaw(u[i]) * 620 / 1024);
        }
        char nm[40]; snprintf(nm, sizeof nm, "sfx %s", ab_sfx_name((ab_sfx_t)id));
        row(nm, b, m, 0); free(b);
    }
    /* SYNTHETIC speech-like proxy for TTS: 140 Hz voiced harmonics with two formant bumps, 4 Hz syllables, peak -1 dBFS */
    const int sn = FS * 6; int16_t *sp = malloc(sn * 2); float pk = 0; float *tmp = malloc(sn * sizeof(float));
    for (int i = 0; i < sn; i++) {
        const float t = (float)i / FS, f0 = 140.0f * (1.0f + 0.08f * sinf(2 * 3.14159f * 0.7f * t));
        float v = 0; for (int h = 1; h <= 24; h++) { const float f = f0 * h; const float a = expf(-powf((f - 600) / 250, 2)) + 0.6f * expf(-powf((f - 1700) / 400, 2)) + 0.05f; v += a / h * sinf(2 * 3.14159f * f * t + h); }
        const float env = powf(fmaxf(0.0f, sinf(2 * 3.14159f * 4.0f * t)), 0.6f);
        tmp[i] = v * env; if (fabsf(tmp[i]) > pk) pk = fabsf(tmp[i]);
    }
    for (int i = 0; i < sn; i++) sp[i] = (int16_t)(tmp[i] / pk * 29204.0f);
    row("tts proxy (synthetic)", sp, sn, 1);
    printf("\nDC: +9 %% FS offset in, %.1f LSB left after the DC blocker (0.5 s settle)\n", dc_after(sp, sn));
    if (fabs(dc_after(sp, sn)) > 30) fail = 1;
    tone_check();
    earcon_checks();
    free(sp); free(tmp); free(mn); free(mo);
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
