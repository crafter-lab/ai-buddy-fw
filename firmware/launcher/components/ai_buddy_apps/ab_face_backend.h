/* Optional replacement for the built-in eye canvas of the lock face. The public repo ships no backend; a private
 * overlay may register one at start-up (static constructor) with ab_lockface_set_backend(). All callbacks run in the
 * LVGL task. create() must return an object that deletes its own timers/state on LV_EVENT_DELETE. */
#pragma once
#include "lvgl.h"
#include "ab_lockface.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    lv_obj_t *(*create)(lv_obj_t *parent, int diameter);
    void (*set_mood)(lv_obj_t *face, ab_mood_t base);
    void (*look)(lv_obj_t *face, int dx, int dy);
    void (*play)(lv_obj_t *face, ab_anim_t anim, ab_mood_t base);   /* one-shot, must return to `base` by itself */
    void (*debug_at)(lv_obj_t *face, uint32_t t_ms, uint32_t mood_ms, int level);   /* optional (QEMU contact sheets): freeze the animation clocks at exact values */
    void (*set_style)(lv_obj_t *face, int style);   /* optional: 0 = v4 (own, default), 1 = Grok Bot style; called right after create() */
} ab_face_backend_t;
void ab_lockface_set_backend(const ab_face_backend_t *be);
#ifdef __cplusplus
}
#endif
