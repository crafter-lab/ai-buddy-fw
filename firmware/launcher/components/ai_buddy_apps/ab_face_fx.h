/* ai-buddy faces v4: small procedural drawing helpers shared by the face renderers (eyes backend, pet face).
 * Everything is drawn by code on an lv_layer_t (no bitmaps, no buffers). Colours are 0xRRGGBB. Project code. */
#pragma once
#include <stdbool.h>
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
/* Soft halo around a bright shape, measured on sheet v4 (white vs distance from the core edge, of 255): 111 @3 px, 57 @6, 40 @10,
 * 28 @15, 16 @20, 7 @30, 4 @40 (466 units). Six translucent layers fitted to the RGB565 mix of LVGL (see ab_face_fx.c); `scale` 0..256
 * fades the whole halo. Draw it BEFORE the shape. */
void ab_fx_halo(lv_layer_t *l, float x0, float y0, float x1, float y1, float radius, float k, int scale);
/* The same halo as data, for shapes that are not rounded rects: layer i (outer to inner) grows the shape by `pad` px at opacity `opa`. */
bool ab_fx_halo_layer(int i, float *pad, int *opa);
/* Capsule (pill) of width w and height h, tilted `tilt_deg` (top leans left), with the halo. If h < w it becomes the flat dash of a blink.
 * `k` scales the halo pads, `halo_scale` 0..256 (0 = no halo). Coordinates are final screen px. */
void ab_fx_capsule(lv_layer_t *l, float cx, float cy, float w, float h, float tilt_deg, float k, int halo_scale, uint32_t rgb, lv_opa_t opa);
/* ---- 0.4.8 smoothness (t1199u) ----
 * Dirty boxes: every primitive above accepts l == NULL and then only grows the box started by ab_fx_bbox_begin() (a dry run of a
 * face's draw function gives the exact area of the next frame, halos included). Faces invalidate prev | next instead of the whole
 * 466 px object, so the QSPI flush and the software blend only touch the eyes. */
void ab_fx_bbox_begin(void);
bool ab_fx_bbox_end(lv_area_t *out);   /* false: nothing would be drawn */
/* Invalidates the union of *prev (what is on screen; x2 < x1 = nothing) and *next (both screen px from ab_fx_bbox_end), clipped to `obj`.
 * Faces set *prev from a dry run in their draw callback, so it always matches the pixels on the panel. */
void ab_fx_invalidate_diff(lv_obj_t *obj, const lv_area_t *prev, const lv_area_t *next, bool has_next);
/* Call in the draw callback right after a dry run. *fresh (set by the face's own invalidation) means this refresh repaints the whole
 * invalidated union, so *drawn becomes the box; otherwise (a foreign partial exposure, e.g. a toast) the box is merged into *drawn, never
 * shrinking it, so a later invalidation still covers older pixels. */
void ab_fx_drawn_note(lv_area_t *drawn, bool *fresh);
/* Register the active animated face root so LV_EVENT_REFR_START can catch clock steps that skipped ab_fx_invalidate_diff(). */
void ab_fx_track_face(lv_obj_t *obj);
/* Animation clock: real elapsed ms since *last (lv_tick), clamped to 1..100 ms so a slow frame never makes the animation jump or slow down. */
uint32_t ab_fx_clock_step(uint32_t *last, uint32_t nominal_ms);
/* Face tick period: 30 ms = 2 x the LVGL refresh period (15 ms), so every face frame lands on a refresh (33 ms beat with 15 ms gave 30/45 ms judder). */
#define AB_FX_TICK_MS 30u
/* A/B switch for the bench (USB "fx legacy 1"): faces go back to the 0.4.7 path (whole-object invalidate, fixed 33 ms steps). */
extern volatile bool ab_fx_legacy;
/* Frame monitor (USB "fx perf 1"): faces call ab_fx_perf_mark() from their draw callback; at every display refresh that drew a face
 * the interval since the previous face frame plus separate draw/flush ms and heap/DMA/PSRAM stats are recorded every 3 s. */
void ab_fx_perf_mark(void);
void ab_fx_perf_enable(bool on);
bool ab_fx_perf_on(void);
void ab_fx_perf_mem_log(const char *tag);   /* instant heap/DMA/PSRAM snapshot ("fx mem") */
/* A soft aura around any silhouette (pets): distance-field glow with the measured v4 halo curve, cached once per pet in PSRAM. */
typedef struct ab_fx_aura ab_fx_aura_t;
/* mask(x, y) != 0 inside the silhouette, for x < w, y < h, scaled by `px` screen px per mask cell. NULL when out of memory. */
ab_fx_aura_t *ab_fx_aura_new(int w, int h, float px, float k, bool (*mask)(void *ctx, int x, int y), void *ctx);
void ab_fx_aura_draw(lv_layer_t *l, const ab_fx_aura_t *a, float ox, float oy);   /* ox, oy = screen px of mask cell (0, 0) */
void ab_fx_aura_dims(const ab_fx_aura_t *a, int *w, int *h, int32_t *x0, int32_t *y0);
void ab_fx_aura_fill_rgb565(const ab_fx_aura_t *a, uint16_t *dst);   /* renders aura over black into a w*h RGB565 buffer */
void ab_fx_aura_free(ab_fx_aura_t *a);
float ab_fx_ease_out(float t);     /* cubic, t clamped to 0..1 */
float ab_fx_ease_in(float t);      /* quad */
#ifdef __cplusplus
}
#endif
