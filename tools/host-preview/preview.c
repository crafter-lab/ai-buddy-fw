/* Host preview of the faces and skins: LVGL 9 headless, RGB565 + PARTIAL(50 rows) like the device, 466x466 round -> PNG.
 *   preview <style> <mood|all> [t_ms] [-m mood_ms] [-b blink_ms] [-o dir] [-l level] [-w live_ms]
 *   style: v4 | grok | mine | skin:<id> (an agent of the roster, e.g. skin:codex)
 *   no t_ms: live run, -w ms (default 900) of virtual time after the mood change
 *   t_ms:    FROZEN clocks (ab_lockface_debug_at): t_ms = animation clock, -m = ms since the mood change (default 2000), -b = ms since a blink started (default: none) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <zlib.h>
#include <time.h>
#include "ab_face_fx.h"
#include "lvgl.h"
#include "ab_lockface.h"
#include "ab_pets.h"
#define W 466
#define H 466
#define STRIP 50

static uint32_t s_ms;
static uint32_t tick_cb(void) { return s_ms; }
static uint16_t *s_fb;

static void rounder(lv_event_t *e)   /* same as the Waveshare BSP rounder */
{
    lv_area_t *a = (lv_area_t *)lv_event_get_param(e);
    a->x1 = (a->x1 >> 1) << 1; a->y1 = (a->y1 >> 1) << 1; a->x2 = ((a->x2 >> 1) << 1) + 1; a->y2 = ((a->y2 >> 1) << 1) + 1;
}
static uint64_t s_flush_px;   /* perf mode: pixels flushed in the current refresh */
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const int w = a->x2 - a->x1 + 1;
    s_flush_px += (uint64_t)w * (a->y2 - a->y1 + 1);
    for (int y = a->y1; y <= a->y2; y++) { memcpy(s_fb + y * W + a->x1, px + (size_t)(y - a->y1) * w * 2, (size_t)w * 2); }
    lv_display_flush_ready(d);
}
static void step(uint32_t ms) { for (uint32_t i = 0; i < ms; i += 5) { s_ms += 5; lv_timer_handler(); } }

/* PNG without libpng: same RGB565 -> RGB888 expansion and round mask as qemu-run/fbdecode.py */
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *t, const uint8_t *d, uint32_t n)
{
    uint8_t h[8]; put32(h, n); memcpy(h + 4, t, 4); fwrite(h, 1, 8, f);
    uint32_t c = crc32(0, (const Bytef *)t, 4); if (n) { fwrite(d, 1, n, f); c = crc32(c, d, n); }
    uint8_t e[4]; put32(e, c); fwrite(e, 1, 4, f);
}
static int write_png(const char *path)
{
    uint8_t *raw = malloc((size_t)H * (W * 3 + 1)); const double cx = W / 2.0, r2 = (W / 2.0) * (W / 2.0);
    for (int y = 0; y < H; y++) {
        uint8_t *r = raw + (size_t)y * (W * 3 + 1); *r++ = 0;
        for (int x = 0; x < W; x++, r += 3) {
            const uint16_t v = s_fb[y * W + x]; r[0] = r[1] = r[2] = 0;
            if ((x - cx) * (x - cx) + (y - cx) * (y - cx) > r2) { continue; }
            r[0] = ((v >> 11) & 31) * 255 / 31; r[1] = ((v >> 5) & 63) * 255 / 63; r[2] = (v & 31) * 255 / 31;
        }
    }
    uLongf zl = compressBound((uLong)H * (W * 3 + 1)); uint8_t *z = malloc(zl); compress2(z, &zl, raw, (uLong)H * (W * 3 + 1), 6);
    FILE *f = fopen(path, "wb"); if (!f) { return -1; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ih[13]; put32(ih, W); put32(ih + 4, H); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    chunk(f, "IHDR", ih, 13); chunk(f, "IDAT", z, (uint32_t)zl); chunk(f, "IEND", NULL, 0); fclose(f); free(raw); free(z); return 0;
}

/* ---- perf mode (-P ms): proxy metrics of the smoothness work (0.4.8). Per refresh that redrew pixels: flushed px, the QSPI time
 * they cost on the device (466x466 RGB565 over QSPI 40 MHz x 4 lines = 20 MB/s) and the host CPU time of the render. */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
typedef struct { int n; double px, px_max, cpu, cpu_max; } perf_t;
static int s_verify = 1, s_stale, s_stale_max; static uint16_t s_snap[W * H];
static void perf_run(uint32_t ms, perf_t *p)
{
    memset(p, 0, sizeof(*p));
    for (uint32_t i = 0; i < ms; i += 5) {
        s_ms += 5; s_flush_px = 0;
        const double t0 = now_ms(); lv_timer_handler(); const double dt = now_ms() - t0;
        const uint64_t fpx = s_flush_px;
        if (s_flush_px && s_verify && (p->n % 7) == 3) {   /* partial redraw must equal a full redraw of the same state */
            memcpy(s_snap, s_fb, (size_t)W * H * 2);
            lv_obj_invalidate(lv_screen_active()); lv_refr_now(NULL);
            int bad = 0; for (int k = 0; k < W * H; k++) { if (s_snap[k] != s_fb[k]) { bad++; } }
            s_stale += bad; if (bad > s_stale_max) { s_stale_max = bad; }
            if (bad && getenv("PV_DUMP")) { static int dn; char pth[64]; snprintf(pth, sizeof pth, "/Users/nuevousuario/build/gb-xfer/stale%d_a.png", dn); uint16_t *keep = s_fb; s_fb = s_snap; write_png(pth); s_fb = keep; snprintf(pth, sizeof pth, "/Users/nuevousuario/build/gb-xfer/stale%d_b.png", dn++); write_png(pth); }
        }
        s_flush_px = fpx;
        if (s_flush_px) { p->n++; p->px += (double)s_flush_px; if (s_flush_px > p->px_max) { p->px_max = (double)s_flush_px; } p->cpu += dt; if (dt > p->cpu_max) { p->cpu_max = dt; } }
    }
}
static void perf_print(const char *style, const char *mood, const char *mode, const perf_t *p, uint32_t ms)
{
    const double f = 2.0 / 20e6 * 1e3;   /* ms per px on the panel bus */
    printf("%-14s %-12s %-6s frames %4d (%5.1f/s)  px/frame avg %6.0f max %6.0f (%3.0f%%)  flush est avg %5.1f max %5.1f ms  host cpu avg %5.2f max %5.2f ms\n",
           style, mood, mode, p->n, p->n * 1000.0 / ms, p->n ? p->px / p->n : 0, p->px_max, p->px_max * 100.0 / (W * H),
           p->n ? p->px / p->n * f : 0, p->px_max * f, p->n ? p->cpu / p->n : 0, p->cpu_max);
}

static const struct { const char *n; ab_mood_t m; } kMoods[] = {
    {"reposo", AB_MOOD_SOFT}, {"parpadeo", AB_MOOD_BLINK}, {"feliz", AB_MOOD_HAPPY}, {"risa", AB_MOOD_JOY}, {"escuchando", AB_MOOD_LISTENING},
    {"pensando", AB_MOOD_THINKING}, {"hablando", AB_MOOD_SPEAKING}, {"sueno", AB_MOOD_TIRED}, {"sorpresa", AB_MOOD_SURPRISED}, {"triste", AB_MOOD_SAD},
    {"guino", AB_MOOD_WINK}, {"amor", AB_MOOD_HEART}, {"decidido", AB_MOOD_ANGRY}, {"confundido", AB_MOOD_CONFUSED}, {"concentrado", AB_MOOD_FOCUSED},
    {"celebrando", AB_MOOD_CELEBRATE}, {"enojado", AB_MOOD_ANGRY},
};
#define NMOOD ((int)(sizeof(kMoods) / sizeof(kMoods[0])))

static void apply_style(const char *s)
{
    if (!strcmp(s, "v4")) { ab_lockface_set_style(AB_STYLE_V4, -1); return; }
    if (!strcmp(s, "grok")) { ab_lockface_set_style(AB_STYLE_GROK, -1); return; }
    if (!strcmp(s, "mine")) { ab_lockface_set_style(AB_STYLE_MINE, -1); return; }
    if (!strncmp(s, "skin:", 5)) {
        for (int i = 0; i < ab_pets_count() - 1; i++) { if (!strcmp(ab_pet(i)->id, s + 5)) { ab_lockface_set_style(AB_STYLE_SKIN, i); return; } }
        fprintf(stderr, "unknown skin '%s'; roster:", s + 5); for (int i = 0; i < ab_pets_count() - 1; i++) { fprintf(stderr, " %s", ab_pet(i)->id); }
        fprintf(stderr, "\n"); exit(2);
    }
    fprintf(stderr, "style: v4 | grok | mine | skin:<id>\n"); exit(2);
}

int main(int argc, char **argv)
{
    const char *style = NULL, *mood = NULL, *out = "."; long t_ms = -1, mood_ms = 2000, blink = 0; int level = 55, pos = 0, wait_ms = 900, perf_ms = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) { out = argv[++i]; }
        else if (!strcmp(argv[i], "-l") && i + 1 < argc) { level = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) { wait_ms = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "-P") && i + 1 < argc) { perf_ms = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "-m") && i + 1 < argc) { mood_ms = atol(argv[++i]); }
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) { blink = atol(argv[++i]); }
        else if (pos == 0) { style = argv[i]; pos++; } else if (pos == 1) { mood = argv[i]; pos++; }
        else if (pos == 2) { t_ms = atol(argv[i]); pos++; }
    }
    if (!style || !mood) { fprintf(stderr, "usage: preview <v4|grok|mine|skin:id> <mood|all> [t_ms [-m mood_ms] [-b blink_ms]] [-o dir] [-l level] [-w live_ms]\n"); return 2; }
    s_fb = calloc((size_t)W * H, 2);
    lv_init(); lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    static uint8_t b1[W * STRIP * 2], b2[W * STRIP * 2];
    lv_display_set_buffers(d, b1, b2, sizeof(b1), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_display_add_event_cb(d, rounder, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_obj_t *scr = lv_screen_active(); lv_obj_set_style_bg_color(scr, lv_color_black(), 0); lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    ab_lockface_create(scr);
    ab_lockface_set_view(AB_LOCK_FACE);
    ab_lockface_hold_level(level);
    apply_style(style);
    step(300);
    if (perf_ms > 0) {   /* each mood live for perf_ms (includes the change into it = the transition), legacy (0.4.7 path) then new */
        for (int i = 0; i < NMOOD; i++) {
            if (strcmp(mood, "all") && strcmp(mood, kMoods[i].n)) { continue; }
            if (!strcmp(mood, "all") && !strcmp(kMoods[i].n, "enojado")) { continue; }
            for (int lg = 1; lg >= 0; lg--) {
                ab_fx_legacy = lg; perf_t p;
                ab_lockface_set_mood(AB_MOOD_SOFT); step(600);
                ab_lockface_set_mood(kMoods[i].m); perf_run((uint32_t)perf_ms, &p);
                perf_print(style, kMoods[i].n, lg ? "0.4.7" : "0.4.8", &p, (uint32_t)perf_ms);
                if (s_stale_max) { printf("  STALE PIXELS vs full redraw: total %d, worst frame %d\n", s_stale, s_stale_max); }
                s_stale = s_stale_max = 0;
            }
        }
        return 0;
    }
    char path[512]; int n = 0;
    for (int i = 0; i < NMOOD; i++) {
        if (strcmp(mood, "all") && strcmp(mood, kMoods[i].n)) { continue; }
        if (!strcmp(mood, "all") && !strcmp(kMoods[i].n, "enojado")) { continue; }
        ab_lockface_set_mood(kMoods[i].m);
        if (t_ms >= 0) { step(150); ab_lockface_debug_at((uint32_t)t_ms, (uint32_t)mood_ms, (int)(blink > 0 ? -blink : 0)); step(500); }
        else { step((uint32_t)wait_ms); }
        lv_obj_invalidate(scr); step(30);
        char sn[64]; snprintf(sn, sizeof sn, "%s", style); for (char *p = sn; *p; p++) { if (*p == ':') { *p = '-'; } }
        if (t_ms >= 0) { snprintf(path, sizeof path, "%s/%s-%s-t%ld-m%ld-b%ld.png", out, sn, kMoods[i].n, t_ms, mood_ms, blink); }
        else { snprintf(path, sizeof path, "%s/%s-%s.png", out, sn, kMoods[i].n); }
        if (write_png(path)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
        puts(path); n++;
    }
    if (!n) { fprintf(stderr, "unknown mood '%s'\n", mood); return 2; }
    return 0;
}
