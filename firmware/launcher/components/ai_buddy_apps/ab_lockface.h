/* ai-buddy lock face v2 (LVGL 9.x): B/W analog or digital clock + white playful robot eyes.
 * Clean-room: the eye idea is inspired by FluxGarage RoboEyes (GPL-3.0); no RoboEyes code was read or used.
 * Geometry mirrors docs/renders/lockface/render_lockface.py. */
#pragma once
#include <stdbool.h>
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AB_MOOD_SOFT = 0,     /* default: soft smile (happy-leaning) */
    AB_MOOD_NEUTRAL,
    AB_MOOD_HAPPY,
    AB_MOOD_JOY,
    AB_MOOD_CLOSED_HAPPY, /* ^ arc, used by laugh and wink */
    AB_MOOD_HEART,
    AB_MOOD_SURPRISED,
    AB_MOOD_TIRED,        /* secondary */
    AB_MOOD_ANGRY,        /* secondary */
    AB_MOOD_LISTENING,    /* lock3: listening (built-in canvas draws it as NEUTRAL) */
} ab_mood_t;

typedef enum {
    AB_ANIM_IDLE = 0,     /* blink + wander loop (default) */
    AB_ANIM_LAUGH,
    AB_ANIM_WINK,
    AB_ANIM_JOY_HOP,
    AB_ANIM_LOOK_AROUND,
    AB_ANIM_COUNT,
} ab_anim_t;

typedef enum { AB_LOCK_CLOCK, AB_LOCK_FACE } ab_lock_view_t;
typedef enum { AB_CLOCK_ANALOG = 0, AB_CLOCK_DIGITAL = 1 } ab_clock_style_t;
typedef enum { AB_WX_NONE = 0, AB_WX_SUN, AB_WX_PARTLY } ab_weather_t;

/* Creates the lock face on `parent` (466x466). The eye canvas (400x260 RGB565, 208 KB, PSRAM) and its timer exist
 * only while the face view is shown (allocated on entering it, freed on leaving, pause or destroy). */
lv_obj_t *ab_lockface_create(lv_obj_t *parent);
void ab_lockface_destroy(void);

void ab_lockface_set_view(ab_lock_view_t view);      /* tap toggles clock <-> face */
ab_lock_view_t ab_lockface_get_view(void);
/* aod: no colour, no temperature, dimmer digits (digital) / no seconds hand (analog) */
void ab_lockface_set_clock_style(ab_clock_style_t style, bool show_seconds, bool aod);
void ab_lockface_set_time(int hh, int mm, int ss);
void ab_lockface_set_time_valid(bool valid);         /* false (default): show "--:--" / hide the hands, no fake time */
void ab_lockface_set_date(int month, int day);       /* month <= 0 hides the date */
void ab_lockface_set_weather(ab_weather_t kind, int temp_c);   /* from the bridge only; AB_WX_NONE hides it */

void ab_lockface_set_mood(ab_mood_t mood);           /* base mood used by the idle loop */
void ab_lockface_play(ab_anim_t anim);               /* one-shot, then back to IDLE */
void ab_lockface_set_look(int dx, int dy);

/* UI accent (Ajustes > Color, 0xRRGGBB). Only face extras may use it; eyes stay white. */
void ab_lockface_set_accent(uint32_t rgb);
uint32_t ab_lockface_accent(void);

#ifdef __cplusplus
}
#endif
