/* ai-buddy 0.5.8: tiny additive "glass pluck" synth for the sound pack. Pure C, host-testable, no sample data: each sound is a
 * handful of notes (frequency, start, length, level). One timbre for the whole family: fundamental + soft 2nd and 3rd
 * harmonics + a short inharmonic partial for the pluck, 4 ms raised-cosine attack, exponential decay, 8 ms release to zero. */
#pragma once
#include <stdint.h>
#include "ab_sfx.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint16_t hz; uint16_t t0_ms; uint16_t len_ms; uint8_t amp; } ab_note_t;   /* amp 0..255 */
typedef struct { const char *name; const ab_note_t *notes; uint8_t n; uint16_t level; /* Q8 gain of the sum */ } ab_patch_t;

const ab_patch_t *ab_sfx_patch(ab_sfx_t id);                 /* NULL for the mu-law clips */
uint32_t ab_synth_samples(const ab_patch_t *p);              /* length at 16 kHz */
void ab_synth_render(const ab_patch_t *p, uint32_t pos, int16_t *out, int n);   /* samples [pos, pos+n); zero past the end */
void ab_synth_mix(const ab_patch_t *p, uint32_t pos, int16_t *io, int n);       /* adds the same samples into io (music overlay) */
float ab_synth_sin_lookup(uint32_t ph);                                         /* 0.8.9.1: quarter-wave const flash sine table lookup */
#ifdef __cplusplus
}
#endif
