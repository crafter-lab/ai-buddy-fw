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
    /* faces v4 (sheet "caras y expresiones"): a face backend draws them all; the built-in canvas maps them to the
     * nearest mood above. ANGRY doubles as "decidido" (Focus), CLOSED_HAPPY as "feliz". */
    AB_MOOD_BLINK,        /* parpadeo: closed dashes */
    AB_MOOD_THINKING,     /* pensando: waiting for an answer */
    AB_MOOD_SPEAKING,     /* hablando: TTS */
    AB_MOOD_SAD,          /* triste: error or no network */
    AB_MOOD_WINK,         /* guino: welcome */
    AB_MOOD_CONFUSED,     /* confundido: not understood */
    AB_MOOD_FOCUSED,      /* concentrado: an agent is working */
    AB_MOOD_CELEBRATE,    /* celebrando: paired, achievement */
    AB_MOOD_COUNT,
} ab_mood_t;

/* What the Cara view shows (Ajustes > Pantalla de bloqueo > Mascota): A = eyes, B = "Tu mascota" pixel pet. */
typedef enum { AB_FACE_EYES = 0, AB_FACE_PET = 1 } ab_face_kind_t;
/* Face style (Caras ring stop): V4 = our own eyes (default); GROK = eyes inspired by the Grok Bot app (3/4 rest, calm ovals, three dots);
 * MINE = "Mascota propia"; SKIN = the pixel pet of an agent from the Agentes roster (`skin` = index in ab_pets). */
typedef enum { AB_STYLE_V4 = 0, AB_STYLE_GROK = 1, AB_STYLE_MINE = 2, AB_STYLE_SKIN = 3 } ab_face_style_t;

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
void ab_lockface_set_kind(ab_face_kind_t kind);      /* re-creates the face if it is shown (V4 <-> MINE; a Grok/skin style is kept when the kind already matches) */
void ab_lockface_set_style(ab_face_style_t style, int skin);   /* re-creates the face if it is shown; skin only for AB_STYLE_SKIN */
ab_face_style_t ab_lockface_style(void);
ab_face_kind_t ab_lockface_kind(void);
/* Mic level 0..100 (fast attack, slow release) that scrubs the Escuchando ring; 0 = silence. Called by the voice screen. */
void ab_lockface_set_level(int pct);
int ab_lockface_level(void);
void ab_lockface_hold_level(int pct);   /* QEMU/test: pin the level (the mic poll cannot move it); -1 releases */
/* Test hook (QEMU): freeze the face animation at t_ms (idle clock), mood_ms (time since the last expression change), level. */
void ab_lockface_debug_at(uint32_t t_ms, uint32_t mood_ms, int level);

/* UI accent (Ajustes > Color, 0xRRGGBB). Only face extras may use it; eyes stay white. */
void ab_lockface_set_accent(uint32_t rgb);
uint32_t ab_lockface_accent(void);

#ifdef __cplusplus
}
#endif
