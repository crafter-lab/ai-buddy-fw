/* ai-buddy procedural icons (project rule: code over assets). Every icon is drawn once at boot with LVGL
 * primitives into a small ARGB8888 buffer (PSRAM when available), replacing bitmap C arrays.
 * Call ab_icons_init() once, with the LVGL lock held, before the phone/stylesheet is created. */
#pragma once
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif

/* 112x112 launcher icons */
extern lv_image_dsc_t ab_icon_asistente_112, ab_icon_ajustes_112, ab_icon_reloj_112;
/* 36x36 white-on-transparent status bar icons (Brookesia recolors them) */
extern lv_image_dsc_t ab_img_wifi[4];   /* 0 off, 1..3 levels */
extern lv_image_dsc_t ab_img_batt[5];   /* 0..3 = levels 1..4 by quarter (index = Brookesia level-1), 4 = charging */
extern lv_image_dsc_t ab_img_blank;     /* 1x1 transparent, for slots we never show (nav bar, recents, default app icon) */

/* ring v4: 96x96 white glyphs for the ring selector preview */
enum { AB_GLYPH_GEAR, AB_GLYPH_CLOCK, AB_GLYPH_USAGE, AB_GLYPH_FACE, AB_GLYPH_FOCUS, AB_GLYPH_BREATH, AB_GLYPH_ECHO, AB_GLYPH_PONG,
       AB_GLYPH_TRACKPAD, AB_GLYPH_COMPOSIO, AB_GLYPH_NETWORK, AB_GLYPH_AGENTS, AB_GLYPH_MUSIC, AB_GLYPH_ESCUCHAR,
       AB_GLYPH_PATIO, AB_GLYPH_DESKTOP, AB_GLYPH_MCP, AB_GLYPH_STORE, AB_GLYPH_GAMES, AB_GLYPH_APPROVE, AB_GLYPH_HUB,
       AB_GLYPH_SLOT,
       AB_GLYPH_GAUGE, AB_GLYPH_PAIR, AB_GLYPH_TERMINAL, AB_GLYPH_BOOK, AB_GLYPH_CHAT, AB_GLYPH_HOME, AB_GLYPH_CHIP,   /* 0.5.8 Desktop: drawn on first use */
       AB_GLYPH_CALC, AB_GLYPH_RADAR,   /* 0.8.9: Calculator & Dragon Radar */
       AB_GLYPH_COUNT };
#define AB_GLYPH_LAZY_FIRST AB_GLYPH_GAUGE
void ab_glyph_ensure(int g);   /* draws a lazy glyph the first time it is needed (LVGL lock held); no-op for the boot glyphs */
extern lv_image_dsc_t ab_glyph[AB_GLYPH_COUNT];

void ab_icons_init(void);

#ifdef __cplusplus
}
#endif
