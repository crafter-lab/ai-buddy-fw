/* ai-buddy lock face: always-on B/W analog clock + white robot eyes (clean-room, Apache-2.0 intent).
 * Visual idea inspired by FluxGarage RoboEyes (GPL-3.0). No RoboEyes code is used here. */
#pragma once
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { AB_MOOD_DEFAULT, AB_MOOD_HAPPY, AB_MOOD_TIRED, AB_MOOD_ANGRY } ab_mood_t;
typedef enum { AB_LOCK_CLOCK, AB_LOCK_FACE } ab_lock_view_t;

/* Creates the lock screen on `parent` (a 466x466 screen). Returns the root object. */
lv_obj_t *ab_lockface_create(lv_obj_t *parent);
void ab_lockface_set_view(ab_lock_view_t view);          /* tap toggles; swipe-up is handled by the shell */
void ab_lockface_set_time(int hh, int mm, int ss, bool show_seconds);
void ab_lockface_set_mood(ab_mood_t mood);
void ab_lockface_set_open(float open_0_1);               /* 1 open, ~0.08 blink */
void ab_lockface_set_look(int dx, int dy);
void ab_lockface_destroy(void);                          /* frees the eye canvas buffer (PSRAM) */
#ifdef __cplusplus
}
#endif
