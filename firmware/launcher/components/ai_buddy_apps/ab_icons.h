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

void ab_icons_init(void);

#ifdef __cplusplus
}
#endif
