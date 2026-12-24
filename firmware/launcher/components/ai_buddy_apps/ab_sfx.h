/* ai-buddy 0.4.8: short system sounds (ring tick, category, confirm, back, error) on the shared speaker (the voice output path).
 * One speaker: a sound never plays while xiaozhi is on or Música plays, and it is cut at once when a conversation starts
 * (ab_xz_start calls ab_sfx_stop). Player task with a PSRAM stack; the codec stays open 1.5 s after the last sound so a fast
 * scroll does not reopen it on every step. Project code; the clips are our own synthesis (ab_sfx_data.c). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* 0.5.8 sound pack: ids >= AB_SFX_UNLOCK are synthesized at run time from note tables (ab_sfx_synth.c, no sample data);
 * TICK..ERROR are the approved 0.4.8 mu-law clips, LOCK is the 0.5.7 clip. */
typedef enum {
    AB_SFX_TICK = 0, AB_SFX_CATEGORY, AB_SFX_CONFIRM, AB_SFX_BACK, AB_SFX_ERROR, AB_SFX_LOCK,
    AB_SFX_UNLOCK, AB_SFX_BOOT, AB_SFX_LOW_BATT, AB_SFX_LISTEN_START, AB_SFX_LISTEN_END,
    AB_SFX_FOCUS_END, AB_SFX_BREATH_IN, AB_SFX_BREATH_HOLD, AB_SFX_BREATH_OUT,
    AB_SFX_APP_LISTEN, AB_SFX_APP_MUSIC, AB_SFX_APP_FOCUS, AB_SFX_APP_SETTINGS, AB_SFX_APP_AGENTS, AB_SFX_APP_FACES, AB_SFX_APP_GAMES,
    AB_SFX_APPROVE, AB_SFX_ALARM /* 0.5.9-e (#70, #71) */, AB_SFX_RADAR_PING /* 0.8.9 */, AB_SFX_COUNT
} ab_sfx_t;
#define AB_SFX_N_CLIPS 5      /* TICK..ERROR live in ab_sfx_clips[] */
typedef struct { const uint8_t *ulaw; uint32_t n; } ab_sfx_clip_t;   /* 16 kHz mono, G.711 mu-law */
extern const ab_sfx_clip_t ab_sfx_clips[AB_SFX_N_CLIPS];
extern const uint8_t ab_sfx_lock_ulaw[];   /* 0.5.7: ab_sfx_lock.c (tools/sfx_lock_gen.py) */
extern const uint32_t ab_sfx_lock_n;
void ab_sfx_play(ab_sfx_t s);   /* any task; a new sound restarts the player (PSP-style: each ring step is its own tick) */
void ab_sfx_stop(void);         /* cuts the sound and releases the speaker; waits up to 300 ms */
bool ab_sfx_busy(void);         /* the speaker is held by the sound player */
void ab_sfx_set_enabled(bool on);   /* 0.5.7: Ajustes > Sonido > Sonidos del sistema (mute switch); volume follows Ajustes > Sonido */
bool ab_sfx_enabled(void);
const char *ab_sfx_name(ab_sfx_t s);
#ifdef __cplusplus
}
#endif
