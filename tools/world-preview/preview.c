/* Host preview of the 0.6.0-a world screens (Patio, office, PokePET): LVGL 9 headless, RGB565 + PARTIAL(50 rows) like the device,
 * 466x466 round -> PNG. Usage: world-preview <out-dir>. Frames: patio-*.png, office-*.png, pokepet-*.png */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <zlib.h>
#include "lvgl.h"
#include "ab_pets.h"
#include "ab_world.h"
#include "ab_world_ui.h"
#include "ab_pokepet.h"
#define W 466
#define H 466
#define STRIP 50
static uint32_t s_ms = 1;
static uint32_t tick_cb(void) { return s_ms; }
static uint16_t *s_fb;
static void rounder(lv_event_t *e)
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
static int shot(const char *dir, const char *name)
{
    char p[512]; snprintf(p, sizeof p, "%s/%s.png", dir, name);
    lv_obj_invalidate(lv_screen_active()); step(40);
    printf("%s\n", p);
    return write_png(p);
}
int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : ".";
    s_fb = calloc((size_t)W * H, 2);
    lv_init(); lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    static uint8_t b1[W * STRIP * 2], b2[W * STRIP * 2];
    lv_display_set_buffers(d, b1, b2, sizeof(b1), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_display_add_event_cb(d, rounder, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_obj_t *scr = lv_screen_active(); lv_obj_set_style_bg_color(scr, lv_color_black(), 0); lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    ab_wui_init(scr);
    ab_wui_set_accent(0x2EE6A6);
    /* Patio: door 15 (Meta Muse) selected as on sheet 10, then the left end and the middle */
    ab_wui_show_patio(14, "8. PATIO", "toca puerta %d o mascota", "Pta %d"); step(1500); shot(out, "patio-door15");
    ab_wui_show_patio(2, "8. PATIO", "toca puerta %d o mascota", "Pta %d"); step(1500); shot(out, "patio-door3");
    ab_wui_patio_step(5); step(1500); shot(out, "patio-door8");
    int arg; ab_wui_act_t a = ab_wui_tap(233, 200, &arg); printf("patio tap -> act %d pet %d\n", a, arg);
    /* office: Claude Code, sheet 10 sample values */
    const int st[4] = {72, 64, 81, 45};
    const int cl = ab_wui_pet_index("claude");
    ab_wui_show_office(cl, "Claude Code \xC2\xB7 Taller terracota", "2 encargos \xC2\xB7 Ejemplo", st, true, "C"); step(400); shot(out, "office-claude");
    ab_wui_office_stats_toggle(); step(100); shot(out, "office-claude-stats");
    const int mm = ab_wui_pet_index("metamuse");
    ab_wui_show_office(mm, "Meta Muse \xC2\xB7 Refugio de nieve", NULL, st, false, "M"); step(400); shot(out, "office-metamuse");
    /* every office, for the sheet 11 comparison */
    for (int i = 0; i < ab_pets_count(); i++) {
        const ab_pet_t *p = ab_pet(i); char pill[96], nm[64];
        snprintf(pill, sizeof pill, "%s \xC2\xB7 %s", p->name, ab_world_office_name(p->id) ? ab_world_office_name(p->id) : "?");
        ab_wui_show_office(i, pill, NULL, st, false, ""); step(200); snprintf(nm, sizeof nm, "office-all-%02d-%s", i, p->id); shot(out, nm);
    }
    /* PokePET wearing Meta Muse (sheet 18 entry 9), then hungry, then asleep */
    static ab_pokepet_t pp; ab_pp_init(&pp, mm);
    ab_wui_show_pokepet(&pp, "POKEPET \xC2\xB7 SKINS", "toca: caricia \xC2\xB7 cuenco: comer \xC2\xB7 gira: skin");
    ab_wui_pokepet_refresh("Contento", "Meta Muse"); step(300); shot(out, "pokepet-metamuse");
    ab_pp_tick(&pp, 4 * 3600000u, false, 12); ab_wui_pokepet_refresh("Tiene hambre", "Meta Muse"); step(300); shot(out, "pokepet-hungry");
    pp.skin = cl; ab_pp_tick(&pp, 1000, true, 12); ab_wui_pokepet_refresh("Durmiendo", "Claude Code"); step(300); shot(out, "pokepet-sleep");
    a = ab_wui_tap(233 + 106, 267, &arg); printf("pokepet bowl tap -> act %d\n", a);
    return 0;
}
