/* ai-buddy 0.9.4: automatic watch face when the user talks to an agent.
 * Pure mapping (no LVGL, no NVS) so it is host-testable: an agent id -> the persisted face_style code
 * (0 v4 eyes, 1 Grok Bot style, 2 Mascota propia, 3 + n = pixel skin of roster pet n). */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#define AB_AUTO_FACE_NONE (-1)
#define AB_AUTO_FACE_MINE 2

/* Face style code for the agent `id` (canonical ids, plus the "theveller" alias of "mascota").
 * Every roster agent except the last one maps to its own pixel skin (3 + roster index); "Tu mascota" maps to
 * AB_STYLE_MINE (2), which is how the Caras ring shows the user's own pet. Unknown or empty ids return
 * AB_AUTO_FACE_NONE and the caller leaves the current face untouched. */
int ab_auto_face_style_for_agent(const char *id);
/* Roster index of the agent `id`, or -1. Accepts the "theveller" <-> "mascota" alias. */
int ab_auto_face_pet_index(const char *id);

#ifdef __cplusplus
}
#endif
