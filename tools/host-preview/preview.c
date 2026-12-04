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
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const int w = a->x2 - a->x1 + 1;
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
    const char *style = NULL, *mood = NULL, *out = "."; long t_ms = -1, mood_ms = 2000, blink = 0; int level = 55, pos = 0, wait_ms = 900;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) { out = argv[++i]; }
        else if (!strcmp(argv[i], "-l") && i + 1 < argc) { level = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) { wait_ms = atoi(argv[++i]); }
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
