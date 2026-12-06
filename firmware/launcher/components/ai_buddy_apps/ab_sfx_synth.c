/* ai-buddy 0.5.8: sound pack synth (see ab_sfx_synth.h). Project code, our own synthesis. */
#include <math.h>
#include <stddef.h>
#include "ab_sfx_synth.h"

#define RATE 16000.0f
#define TWO_PI 6.28318531f

/* Pentatonic palette around C5 so every sound belongs to one family (Hz, rounded). */
#define A4 440
#define C5 523
#define D5 587
#define E5 659
#define G5 784
#define A5 880
#define C6 1047
#define E6 1319

static const ab_note_t n_unlock[] = {{G5, 0, 90, 200}, {C6, 70, 110, 230}};
static const ab_note_t n_boot[] = {{C5, 0, 380, 190}, {E5, 130, 380, 200}, {G5, 260, 400, 210}, {C6, 400, 420, 235}};
static const ab_note_t n_lowbatt[] = {{E5, 0, 100, 230}, {C5, 85, 100, 230}, {A4, 170, 120, 240}};
static const ab_note_t n_lstart[] = {{G5, 0, 60, 190}, {C6, 45, 75, 220}};
static const ab_note_t n_lend[] = {{C6, 0, 60, 170}, {G5, 45, 75, 190}};
static const ab_note_t n_focus_end[] = {{C5, 0, 1100, 150}, {E5, 200, 1000, 155}, {G5, 400, 950, 160}, {C6, 650, 800, 150}};
static const ab_note_t n_b_in[] = {{C5, 0, 190, 170}, {E5, 90, 190, 190}};
static const ab_note_t n_b_hold[] = {{G5, 0, 210, 150}};
static const ab_note_t n_b_out[] = {{E5, 0, 190, 180}, {C5, 90, 190, 170}};
static const ab_note_t n_app_listen[] = {{E5, 0, 90, 200}, {A5, 65, 105, 220}};
static const ab_note_t n_app_music[] = {{C5, 0, 90, 190}, {E5, 55, 90, 205}, {G5, 110, 120, 225}};
static const ab_note_t n_app_focus[] = {{D5, 0, 100, 190}, {A5, 80, 120, 220}};
static const ab_note_t n_app_set[] = {{A4, 0, 90, 200}, {D5, 65, 105, 220}};
static const ab_note_t n_app_agents[] = {{C5, 0, 80, 190}, {G5, 60, 80, 205}, {E6, 120, 110, 190}};
static const ab_note_t n_app_faces[] = {{E5, 0, 80, 195}, {G5, 55, 80, 205}, {E5, 110, 110, 215}};
static const ab_note_t n_app_games[] = {{C5, 0, 90, 180}, {E5, 50, 90, 190}, {G5, 100, 90, 200}, {C6, 150, 120, 225}};
static const ab_note_t n_approve[] = {{C5, 0, 110, 190}, {E5, 60, 110, 200}, {G5, 120, 140, 215}, {C6, 120, 150, 225}};

#define P(nm, arr, lvl) { nm, arr, (uint8_t)(sizeof(arr) / sizeof((arr)[0])), lvl }
static const ab_patch_t k_patches[AB_SFX_COUNT - AB_SFX_UNLOCK] = {
    P("unlock", n_unlock, 180), P("boot", n_boot, 103), P("low_battery", n_lowbatt, 235),
    P("listen_start", n_lstart, 185), P("listen_end", n_lend, 170), P("focus_end", n_focus_end, 114),
    P("breath_in", n_b_in, 150), P("breath_hold", n_b_hold, 135), P("breath_out", n_b_out, 150),
    P("app_listen", n_app_listen, 175), P("app_music", n_app_music, 175), P("app_focus", n_app_focus, 170),
    P("app_settings", n_app_set, 175), P("app_agents", n_app_agents, 170), P("app_faces", n_app_faces, 170),
    P("app_games", n_app_games, 175), P("approve", n_approve, 131),
};
const ab_patch_t *ab_sfx_patch(ab_sfx_t id)
{
    return (id >= AB_SFX_UNLOCK && id < AB_SFX_COUNT) ? &k_patches[id - AB_SFX_UNLOCK] : NULL;
}
uint32_t ab_synth_samples(const ab_patch_t *p)
{
    uint32_t end = 0;
    for (int i = 0; i < p->n; i++) { const uint32_t e = (uint32_t)p->notes[i].t0_ms + p->notes[i].len_ms; if (e > end) { end = e; } }
    return end * 16u;
}

/* one note at local time t (seconds) */
static float voice(const ab_note_t *nt, float t)
{
    const float len = nt->len_ms * 0.001f;
    if (t < 0.0f || t >= len) { return 0.0f; }
    const float f = (float)nt->hz;
    const float tau = len * 0.30f;                    /* 0.5.9: e^-3.3 left at the end of the note (0.5.8: 0.36, denser tails) */
    float env = expf(-t / tau);
    if (t < 0.008f) { env *= 0.5f - 0.5f * cosf(3.14159265f * t / 0.008f); }              /* 0.5.9: 8 ms attack (0.5.8: 4 ms) */
    if (t > len - 0.008f) { env *= 0.5f + 0.5f * cosf(3.14159265f * (t - (len - 0.008f)) / 0.008f); }   /* 8 ms release to zero */
    const float ph = TWO_PI * f * t;
    const float s = sinf(ph) + 0.22f * sinf(2.0f * ph) + 0.07f * sinf(3.0f * ph)
                  + 0.10f * sinf(2.76f * ph) * expf(-t / (tau * 0.3f));   /* short inharmonic "pluck" partial */
    return env * s * (1.0f / 1.35f) * ((float)nt->amp / 255.0f);
}

static void render(const ab_patch_t *p, uint32_t pos, int16_t *out, int n, int add)
{
    const float g = (float)p->level / 256.0f * 14000.0f;   /* full-scale-ish note ~ 0.43 FS; chords sum below that thanks to the amp column */
    for (int i = 0; i < n; i++) {
        const float ts = (float)(pos + (uint32_t)i) / RATE;
        float acc = 0.0f;
        for (int k = 0; k < p->n; k++) { acc += voice(&p->notes[k], ts - p->notes[k].t0_ms * 0.001f); }
        int v = (int)lrintf(acc * g) + (add ? out[i] : 0);
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}
void ab_synth_render(const ab_patch_t *p, uint32_t pos, int16_t *out, int n) { render(p, pos, out, n, 0); }
void ab_synth_mix(const ab_patch_t *p, uint32_t pos, int16_t *io, int n) { render(p, pos, io, n, 1); }
const char *ab_sfx_name(ab_sfx_t s)
{
    static const char *const k[] = {"tick", "category", "confirm", "back", "error", "lock"};
    const ab_patch_t *p = ab_sfx_patch(s);
    return p ? p->name : ((int)s >= 0 && (int)s < 6 ? k[s] : "?");
}
