/* Música v1: a tiny local player. Built-in tunes are note lists rendered by a small synth (no files, ~2 KB of data),
 * played through the board speaker (ES8311, the same handle xiaozhi uses; never both at once).
 * Pure C engine; the UI lives in ab_music_ui.cpp. Public-domain melodies only. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "ab_sfx.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { const char *title; const char *by; const uint8_t *notes; int n; int unit_ms; } ab_tune_t;   /* notes: (midi, units) pairs; midi 0 = rest */

int ab_music_count(void);
const ab_tune_t *ab_music_tune(int i);
int ab_music_tune_ms(int i);                       /* total length */

/* synth, host-testable: render `n` samples of tune i from sample position `pos` (16 kHz mono s16); returns false at the end */
bool ab_music_render(int i, uint32_t pos, int16_t *out, int n);

/* player (device): one task, created on first use */
void ab_music_play(int i);         /* start tune i from 0 */
void ab_music_toggle(void);        /* pause / resume */
void ab_music_next(int dir);       /* +1 / -1, keeps playing state */
void ab_music_stop(void);          /* stop and release the speaker (waits up to 300 ms) */
bool ab_music_playing(void);
bool ab_music_speaker_busy(void);
int ab_music_current(void);
int ab_music_pos_ms(void);
int ab_music_error(void);          /* 0 ok, 1 speaker busy (voice), 2 audio open failed */
bool ab_music_voice_paused(void);  /* 0.5.7: paused while xiaozhi talks; resumes on its own afterwards */
void ab_music_overlay(ab_sfx_t s);   /* 0.5.8: critical system sound mixed over the playing tune (tune ducked -9 dB meanwhile) */
void ab_music_yield_to_voice(void);/* 0.5.7: pause for a conversation (instead of stop) and wait until the speaker is free */

#ifdef __cplusplus
}
#endif
