/* ai-buddy 0.5.8: sound pack synth (see ab_sfx_synth.h). Project code, our own synthesis. */
#include <math.h>
#include <stddef.h>
#include "ab_sfx_synth.h"

#define RATE 16000.0f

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
/* 0.5.9-e alarm (#70): two bright double plucks, repeated by the alarm every 2.2 s */
static const ab_note_t n_alarm[] = {{A5, 0, 150, 200}, {E6, 130, 170, 215}, {A5, 520, 150, 200}, {E6, 650, 210, 215}};
static const ab_note_t n_approve[] = {{C5, 0, 110, 190}, {E5, 60, 110, 200}, {G5, 120, 140, 215}, {C6, 120, 150, 225}};
/* 0.8.9 Dragon Radar crystalline sonar ping (G6 -> C7 chirp) */
static const ab_note_t n_radar_ping[] = {{1568, 0, 55, 195}, {2093, 45, 105, 220}};

#define P(nm, arr, lvl) { nm, arr, (uint8_t)(sizeof(arr) / sizeof((arr)[0])), lvl }
static const ab_patch_t k_patches[AB_SFX_COUNT - AB_SFX_UNLOCK] = {
    P("unlock", n_unlock, 180), P("boot", n_boot, 103), P("low_battery", n_lowbatt, 235),
    P("listen_start", n_lstart, 185), P("listen_end", n_lend, 170), P("focus_end", n_focus_end, 114),
    P("breath_in", n_b_in, 150), P("breath_hold", n_b_hold, 135), P("breath_out", n_b_out, 150),
    P("app_listen", n_app_listen, 175), P("app_music", n_app_music, 175), P("app_focus", n_app_focus, 170),
    P("app_settings", n_app_set, 175), P("app_agents", n_app_agents, 170), P("app_faces", n_app_faces, 170),
    P("app_games", n_app_games, 175), P("approve", n_approve, 131), P("alarm", n_alarm, 175), P("radar_ping", n_radar_ping, 165),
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

/* 0.5.9-b: the on-device render of "boot" took 30.7 ms per 10 ms chunk (per-sample sinf / expf / cosf, up to 10 libm calls per note).
 * Same sound, no libm in the sample loop: a 1024-point sine table with linear interpolation driven by a 32-bit phase (random access:
 * the phase of sample n is n * increment, wrapping), the decay as a running product (one expf per note per chunk), and the 8 ms
 * raised-cosine attack / release read from the same table. */
/* 0.8.9.1: quarter-wave sine table in const flash (.rodata) replaces the 4,100 B internal DRAM s_sin buffer.
 * 257 floats (1,028 B in flash, 0 B SRAM), zero runtime init, exact quarter-wave symmetry for a 1024-point cycle. */
#define TBL 1024
static const float k_sin_q[TBL / 4 + 1] = {
    0.00000000f, 0.00613588f, 0.01227154f, 0.01840673f, 0.02454123f, 0.03067480f, 0.03680722f, 0.04293826f,
    0.04906767f, 0.05519524f, 0.06132074f, 0.06744392f, 0.07356456f, 0.07968244f, 0.08579731f, 0.09190896f,
    0.09801714f, 0.10412163f, 0.11022221f, 0.11631863f, 0.12241068f, 0.12849811f, 0.13458071f, 0.14065824f,
    0.14673047f, 0.15279719f, 0.15885814f, 0.16491312f, 0.17096189f, 0.17700422f, 0.18303989f, 0.18906866f,
    0.19509032f, 0.20110463f, 0.20711138f, 0.21311032f, 0.21910124f, 0.22508391f, 0.23105811f, 0.23702361f,
    0.24298018f, 0.24892761f, 0.25486566f, 0.26079412f, 0.26671276f, 0.27262136f, 0.27851969f, 0.28440754f,
    0.29028468f, 0.29615089f, 0.30200595f, 0.30784964f, 0.31368174f, 0.31950203f, 0.32531029f, 0.33110631f,
    0.33688985f, 0.34266072f, 0.34841868f, 0.35416353f, 0.35989504f, 0.36561300f, 0.37131719f, 0.37700741f,
    0.38268343f, 0.38834505f, 0.39399204f, 0.39962420f, 0.40524131f, 0.41084317f, 0.41642956f, 0.42200027f,
    0.42755509f, 0.43309382f, 0.43861624f, 0.44412214f, 0.44961133f, 0.45508359f, 0.46053871f, 0.46597650f,
    0.47139674f, 0.47679923f, 0.48218377f, 0.48755016f, 0.49289819f, 0.49822767f, 0.50353838f, 0.50883014f,
    0.51410274f, 0.51935599f, 0.52458968f, 0.52980362f, 0.53499762f, 0.54017147f, 0.54532499f, 0.55045797f,
    0.55557023f, 0.56066158f, 0.56573181f, 0.57078075f, 0.57580819f, 0.58081396f, 0.58579786f, 0.59075970f,
    0.59569930f, 0.60061648f, 0.60551104f, 0.61038281f, 0.61523159f, 0.62005721f, 0.62485949f, 0.62963824f,
    0.63439328f, 0.63912444f, 0.64383154f, 0.64851440f, 0.65317284f, 0.65780669f, 0.66241578f, 0.66699992f,
    0.67155895f, 0.67609270f, 0.68060100f, 0.68508367f, 0.68954054f, 0.69397146f, 0.69837625f, 0.70275474f,
    0.70710678f, 0.71143220f, 0.71573083f, 0.72000251f, 0.72424708f, 0.72846439f, 0.73265427f, 0.73681657f,
    0.74095113f, 0.74505779f, 0.74913639f, 0.75318680f, 0.75720885f, 0.76120239f, 0.76516727f, 0.76910334f,
    0.77301045f, 0.77688847f, 0.78073723f, 0.78455660f, 0.78834643f, 0.79210658f, 0.79583690f, 0.79953727f,
    0.80320753f, 0.80684755f, 0.81045720f, 0.81403633f, 0.81758481f, 0.82110251f, 0.82458930f, 0.82804505f,
    0.83146961f, 0.83486287f, 0.83822471f, 0.84155498f, 0.84485357f, 0.84812034f, 0.85135519f, 0.85455799f,
    0.85772861f, 0.86086694f, 0.86397286f, 0.86704625f, 0.87008699f, 0.87309498f, 0.87607009f, 0.87901223f,
    0.88192126f, 0.88479710f, 0.88763962f, 0.89044872f, 0.89322430f, 0.89596625f, 0.89867447f, 0.90134885f,
    0.90398929f, 0.90659570f, 0.90916798f, 0.91170603f, 0.91420976f, 0.91667906f, 0.91911385f, 0.92151404f,
    0.92387953f, 0.92621024f, 0.92850608f, 0.93076696f, 0.93299280f, 0.93518351f, 0.93733901f, 0.93945922f,
    0.94154407f, 0.94359346f, 0.94560733f, 0.94758559f, 0.94952818f, 0.95143502f, 0.95330604f, 0.95514117f,
    0.95694034f, 0.95870347f, 0.96043052f, 0.96212140f, 0.96377607f, 0.96539444f, 0.96697647f, 0.96852209f,
    0.97003125f, 0.97150389f, 0.97293995f, 0.97433938f, 0.97570213f, 0.97702814f, 0.97831737f, 0.97956977f,
    0.98078528f, 0.98196387f, 0.98310549f, 0.98421009f, 0.98527764f, 0.98630810f, 0.98730142f, 0.98825757f,
    0.98917651f, 0.99005821f, 0.99090264f, 0.99170975f, 0.99247953f, 0.99321195f, 0.99390697f, 0.99456457f,
    0.99518473f, 0.99576741f, 0.99631261f, 0.99682030f, 0.99729046f, 0.99772307f, 0.99811811f, 0.99847558f,
    0.99879546f, 0.99907773f, 0.99932238f, 0.99952942f, 0.99969882f, 0.99983058f, 0.99992470f, 0.99998118f,
    1.00000000f,
};
static inline float qsin(uint32_t i)
{
    if (i <= 256u) { return k_sin_q[i]; }
    if (i <= 512u) { return k_sin_q[512u - i]; }
    if (i <= 768u) { return -k_sin_q[i - 512u]; }
    return -k_sin_q[1024u - i];
}
static inline float tsin(uint32_t ph)
{
    const uint32_t i = ph >> 22;                                       /* top 10 bits */
    const float fr = (float)(ph & 0x3FFFFFu) * (1.0f / 4194304.0f);
    const float a = qsin(i);
    return a + (qsin(i + 1u) - a) * fr;
}
float ab_synth_sin_lookup(uint32_t ph) { return tsin(ph); }

/* adds one note into acc[0..m) for the samples [base, base+m) of the patch */
static void note_add(const ab_note_t *nt, uint32_t base, int m, float *acc)
{
    const uint32_t n0 = (uint32_t)nt->t0_ms * 16u, nlen = (uint32_t)nt->len_ms * 16u;
    if (base + (uint32_t)m <= n0 || base >= n0 + nlen) { return; }
    const int a = base > n0 ? 0 : (int)(n0 - base);
    const int b = (base + (uint32_t)m > n0 + nlen) ? (int)(n0 + nlen - base) : m;
    const uint32_t ln = base + (uint32_t)a - n0;                       /* local sample index of acc[a] */
    const float len = (float)nt->len_ms * 0.001f, tau = len * 0.30f;   /* 0.5.9: e^-3.3 left at the end of the note */
    const float dec = expf(-1.0f / (RATE * tau)), dec2 = expf(-1.0f / (RATE * tau * 0.3f));
    float env = expf(-(float)ln / (RATE * tau)), env2 = expf(-(float)ln / (RATE * tau * 0.3f));
    const double cyc = (double)nt->hz * 4294967296.0 / (double)RATE;   /* phase increment per sample, in 1/2^32 cycle */
    const uint32_t inc = (uint32_t)cyc, inc276 = (uint32_t)(cyc * 2.76);
    const float amp = (1.0f / 1.35f) * ((float)nt->amp / 255.0f);
    for (int i = a; i < b; i++) {
        const uint32_t l = ln + (uint32_t)(i - a);
        const uint32_t ph = l * inc;
        float e = env;
        if (l < 128u) { e *= 0.5f - 0.5f * tsin((l << 24) + 0x40000000u); }   /* 0.5 - 0.5 cos(pi l / 128) */
        if (nlen >= 128u && l >= nlen - 128u) { e *= 0.5f + 0.5f * tsin(((l - (nlen - 128u)) << 24) + 0x40000000u); }          /* 0.5 + 0.5 cos(pi r / 128) */
        const float sv = tsin(ph) + 0.22f * tsin(ph * 2u) + 0.07f * tsin(ph * 3u) + 0.10f * tsin(l * inc276) * env2;
        acc[i] += e * sv * amp;
        env *= dec; env2 *= dec2;
    }
}

static void render(const ab_patch_t *p, uint32_t pos, int16_t *out, int n, int add)
{
    const float g = (float)p->level / 256.0f * 14000.0f;   /* full-scale-ish note ~ 0.43 FS; chords sum below that thanks to the amp column */
    for (int done = 0; done < n;) {
        const int m = n - done > 256 ? 256 : n - done;
        float acc[256];
        for (int i = 0; i < m; i++) { acc[i] = 0.0f; }
        for (int k = 0; k < p->n; k++) { note_add(&p->notes[k], pos + (uint32_t)done, m, acc); }
        for (int i = 0; i < m; i++) {
            int v = (int)lrintf(acc[i] * g) + (add ? out[done + i] : 0);
            out[done + i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        done += m;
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
