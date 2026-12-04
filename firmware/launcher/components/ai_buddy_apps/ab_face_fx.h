/* ai-buddy faces v4: small procedural drawing helpers shared by the face renderers (eyes backend, pet face).
 * Everything is drawn by code on an lv_layer_t (no bitmaps, no buffers). Colours are 0xRRGGBB. Project code. */
#pragma once
#include <stdint.h>
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif
void ab_fx_rect(lv_layer_t *l, float x0, float y0, float x1, float y1, int32_t radius, uint32_t rgb, lv_opa_t opa);
void ab_fx_ring(lv_layer_t *l, float cx, float cy, float r_out, float width, uint32_t rgb, lv_opa_t opa);   /* "o" */
void ab_fx_arc(lv_layer_t *l, float cx, float cy, float r, float width, int a0, int a1, uint32_t rgb, lv_opa_t opa);
void ab_fx_tri(lv_layer_t *l, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgb, lv_opa_t opa);
void ab_fx_line(lv_layer_t *l, float x0, float y0, float x1, float y1, float width, uint32_t rgb, lv_opa_t opa);
void ab_fx_dot(lv_layer_t *l, float cx, float cy, float r, uint32_t rgb, lv_opa_t opa);
void ab_fx_heart(lv_layer_t *l, float cx, float cy, float w, float h, uint32_t rgb, lv_opa_t opa);
void ab_fx_z(lv_layer_t *l, float cx, float cy, float size, float width, uint32_t rgb, lv_opa_t opa);
void ab_fx_question(lv_layer_t *l, float cx, float cy, float size, uint32_t rgb, lv_opa_t opa);
void ab_fx_sparkle(lv_layer_t *l, float cx, float cy, float size, uint32_t rgb, lv_opa_t opa);   /* 4-point star */
/* Escuchando ring, measured on sheet v4 (466 px units, k = diameter / 466): 72 ticks (5 deg pitch, ~4 px wide) that start at
 * r = 198 and reach 208..230 depending on the mic level of that tick; brightness follows the same level. `phase` (turns)
 * rotates the pattern; the caller advances it faster when `level` (0..1) is higher, so the ring is scrubbed by the voice. */
void ab_fx_audio_ring(lv_layer_t *l, float cx, float cy, float k, float phase, float level, uint32_t rgb);
/* Soft halo around a bright shape, measured on sheet v4: 50 % at the edge, 25 % at 4 px, 12 % at 12 px, 6 % at 20 px,
 * gone by ~26 px (466 units). Six translucent rounded layers; `scale` 0..256 fades the whole halo. Draw it BEFORE the shape. */
void ab_fx_halo(lv_layer_t *l, float x0, float y0, float x1, float y1, float radius, float k, int scale);
float ab_fx_ease_out(float t);     /* cubic, t clamped to 0..1 */
float ab_fx_ease_in(float t);      /* quad */
#ifdef __cplusplus
}
#endif
