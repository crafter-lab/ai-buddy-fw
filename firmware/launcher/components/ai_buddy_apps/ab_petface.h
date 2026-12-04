/* ai-buddy faces v4, column B: "Tu mascota" as the Cara (24x24 pet grid drawn by code, 12 expressions + accent extras).
 * No buffers: one draw callback, run-length rects. All calls in the LVGL task. Project code; the art is the pet's. */
#pragma once
#include "lvgl.h"
#include "ab_lockface.h"
#include "ab_pets.h"
#ifdef __cplusplus
extern "C" {
#endif
lv_obj_t *ab_petface_create(lv_obj_t *parent, int diameter, int pet_idx);   /* deletes its timer/state on LV_EVENT_DELETE */
void ab_petface_set_mood(lv_obj_t *face, ab_mood_t mood);
void ab_petface_play(lv_obj_t *face, ab_anim_t anim, ab_mood_t base);
void ab_petface_set_accent(lv_obj_t *face, uint32_t rgb);
ab_pet_expr_t ab_pet_expr_of(ab_mood_t mood);
void ab_petface_debug_at(lv_obj_t *face, uint32_t t_ms, uint32_t mood_ms, int blink_off_ms);   /* blink_off_ms < 0: no blink */   /* QEMU contact sheets */
#ifdef __cplusplus
}
#endif
