/* 0.5.8: renders every system/app sound through the device output stage (ab_audio_out at 100 % volume) to 16 kHz mono WAV and
 * writes sounds.md (name, trigger, duration, peak). Used for listening before a flash and to check levels. Build (from firmware/launcher):
 *   cc -O2 -Wall -DAB_MUSIC_HOST -I components/ai_buddy_apps -o /tmp/render_sounds tests/audio/render_sounds.c \
 *      components/ai_buddy_apps/ab_audio_out.c components/ai_buddy_apps/ab_sfx_synth.c components/ai_buddy_apps/ab_sfx_data.c \
 *      components/ai_buddy_apps/ab_sfx_lock.c -lm && /tmp/render_sounds <outdir> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "ab_audio_out.h"
#include "ab_sfx_synth.h"

#define FS 16000
static int16_t ulaw(uint8_t u)
{
    u = ~u; const int sign = u & 0x80, e = (u >> 4) & 7, m = u & 0x0F;
    int s = (((m << 3) + 0x84) << e) - 0x84; return (int16_t)(sign ? -s : s);
}
static const char *const kTrig[AB_SFX_COUNT] = {
    [AB_SFX_TICK] = "Ring rotation / list step (rate-limited to one per 55 ms)",
    [AB_SFX_CATEGORY] = "Enter a ring category (Agentes, Caras, Focus, Desktop, MCP, Juegos...)",
    [AB_SFX_CONFIRM] = "Confirm (face chosen, switch on, Escuchar start, Focus start)",
    [AB_SFX_BACK] = "Back / close",
    [AB_SFX_ERROR] = "Error / not available yet (critical: ducks Música)",
    [AB_SFX_LOCK] = "PWR short press: lock",
    [AB_SFX_UNLOCK] = "Unlock (swipe up / tap on the lock screen)",
    [AB_SFX_BOOT] = "Boot chime, once when the UI is up",
    [AB_SFX_LOW_BATT] = "Battery under 15 % (and again under 5 %), not charging (critical: ducks Música)",
    [AB_SFX_LISTEN_START] = "xiaozhi: mic about to open (plays BEFORE the mic, ring flushed after)",
    [AB_SFX_LISTEN_END] = "xiaozhi: my turn ended (mic already closed)",
    [AB_SFX_FOCUS_END] = "Focus timer reached 00:00",
    [AB_SFX_BREATH_IN] = "Respiración: Inhala",
    [AB_SFX_BREATH_HOLD] = "Respiración: Mantén",
    [AB_SFX_BREATH_OUT] = "Respiración: Exhala",
    [AB_SFX_APP_LISTEN] = "Open Escuchar",
    [AB_SFX_APP_MUSIC] = "Open Música",
    [AB_SFX_APP_FOCUS] = "Open Focus / Respiración",
    [AB_SFX_APP_SETTINGS] = "Open Ajustes",
    [AB_SFX_APP_AGENTS] = "Open Agentes / Oficina",
    [AB_SFX_APP_FACES] = "Open Caras",
    [AB_SFX_APP_GAMES] = "Open Juegos",
    [AB_SFX_APPROVE] = "Aprobar: Aprobar pressed",
};
static void wav(const char *path, const int16_t *s, int n)
{
    FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    const uint32_t db = (uint32_t)n * 2, rate = FS, br = FS * 2; const uint16_t ch = 1, bits = 16, ba = 2, fmt = 1; const uint32_t sixteen = 16, riff = 36 + db;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f); fwrite(&fmt, 2, 1, f);
    fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&db, 4, 1, f); fwrite(s, 2, n, f); fclose(f);
}
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "sounds"; mkdir(dir, 0755);
    char path[512]; ab_aout_set_volume(100);
    int total = 0; int16_t *all = malloc(FS * 60 * 2); memset(all, 0, FS * 60 * 2);
    snprintf(path, sizeof path, "%s/sounds.md", dir); FILE *md = fopen(path, "w");
    fprintf(md, "# 0.5.8 sound pack\n\nAll sounds are our own synthesis (system sounds 0.4.8/0.5.7 clips + the 0.5.8 note-table synth). WAVs are 16 kHz mono 16-bit: the signal at the DAC input\n"
                "at volume 100 %% after the output stage (software gain +6.5 dB, 60 ms limiter at -1 dBFS). At 70 %% the DAC adds -8.5 dB. Peak is that signal's peak.\n\n"
                "| # | name | trigger | duration ms | peak dBFS | rms dBFS |\n|---|---|---|---|---|---|\n");
    int ok = 1;
    for (int id = 0; id < AB_SFX_COUNT; id++) {
        const ab_patch_t *pt = ab_sfx_patch((ab_sfx_t)id);
        int n; int16_t *b;
        if (pt) { n = (int)ab_synth_samples(pt); b = calloc(n + 640, 2); ab_synth_render(pt, 0, b, n); }
        else {
            const uint8_t *u = id == AB_SFX_LOCK ? ab_sfx_lock_ulaw : ab_sfx_clips[id].ulaw; n = id == AB_SFX_LOCK ? (int)ab_sfx_lock_n : (int)ab_sfx_clips[id].n;
            b = calloc(n + 640, 2); for (int i = 0; i < n; i++) b[i] = (int16_t)(ulaw(u[i]) * 620 / 1024);
        }
        double pre = 0; for (int i = 0; i < n; i++) if (abs(b[i]) > pre) pre = abs(b[i]);
        ab_aout_t st; ab_aout_reset(&st); st.fade_in = 0;
        for (int i = 0; i < n + 640; i += 160) ab_aout_process(&st, b + i, n + 640 - i < 160 ? n + 640 - i : 160);
        double pk = 0, acc = 0; for (int i = 0; i < n; i++) { if (abs(b[i]) > pk) pk = abs(b[i]); acc += (double)b[i] * b[i]; }
        const double pdb = 20 * log10(pk / 32768.0 + 1e-9), rdb = 10 * log10(acc / n / (32768.0 * 32768.0) + 1e-12);
        const int ms = n * 1000 / FS;
        if (abs(b[n - 1]) > 400) { printf("WARN %s ends abruptly (%d)\n", ab_sfx_name((ab_sfx_t)id), b[n - 1]); ok = 0; }
        if (pk > 29200) { printf("WARN %s over ceiling\n", ab_sfx_name((ab_sfx_t)id)); ok = 0; }
        const int boot_focus = id == AB_SFX_BOOT || id == AB_SFX_FOCUS_END;
        if (!boot_focus && ms > 300) { printf("WARN %s %d ms > 300\n", ab_sfx_name((ab_sfx_t)id), ms); ok = 0; }
        snprintf(path, sizeof path, "%s/%02d-%s.wav", dir, id + 1, ab_sfx_name((ab_sfx_t)id)); wav(path, b, n + 640);
        fprintf(md, "| %d | %s | %s | %d | %.1f | %.1f |\n", id + 1, ab_sfx_name((ab_sfx_t)id), kTrig[id], ms, pdb, rdb);
        printf("%2d %-14s %5d ms  pre-stage pk %5.1f  out pk %5.1f rms %5.1f\n", id + 1, ab_sfx_name((ab_sfx_t)id), ms, 20 * log10(pre / 32768.0), pdb, rdb);
        if (total + n + 8000 < FS * 60) { memcpy(all + total, b, (n + 640) * 2); total += n + 640 + 6400; }
        free(b);
    }
    snprintf(path, sizeof path, "%s/00-all-sounds.wav", dir); wav(path, all, total);
    fclose(md); free(all);
    printf(ok ? "OK\n" : "ISSUES\n"); return ok ? 0 : 1;
}
