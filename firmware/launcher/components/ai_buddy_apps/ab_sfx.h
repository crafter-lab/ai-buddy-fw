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
typedef enum { AB_SFX_TICK = 0, AB_SFX_CATEGORY, AB_SFX_CONFIRM, AB_SFX_BACK, AB_SFX_ERROR, AB_SFX_COUNT } ab_sfx_t;
typedef struct { const uint8_t *ulaw; uint32_t n; } ab_sfx_clip_t;   /* 16 kHz mono, G.711 mu-law */
extern const ab_sfx_clip_t ab_sfx_clips[AB_SFX_COUNT];
void ab_sfx_play(ab_sfx_t s);   /* any task; a new sound restarts the player (PSP-style: each ring step is its own tick) */
void ab_sfx_stop(void);         /* cuts the sound and releases the speaker; waits up to 300 ms */
bool ab_sfx_busy(void);         /* the speaker is held by the sound player */
#ifdef __cplusplus
}
#endif
