/* ai-buddy faces v4: procedural drawing helpers (see ab_face_fx.h). Project code. */
#include <math.h>
#include "ab_face_fx.h"

#define FX_PI 3.14159265f

void ab_fx_rect(lv_layer_t *l, float x0, float y0, float x1, float y1, int32_t radius, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = lv_color_hex(rgb);
    r.bg_opa = opa;
    r.radius = radius;
    lv_area_t a = { (int32_t)lroundf(x0), (int32_t)lroundf(y0), (int32_t)lroundf(x1) - 1, (int32_t)lroundf(y1) - 1 };
    if (a.x2 < a.x1 || a.y2 < a.y1) { return; }
    lv_draw_rect(l, &r, &a);
}

void ab_fx_ring(lv_layer_t *l, float cx, float cy, float r_out, float width, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_opa = LV_OPA_TRANSP;
    r.border_color = lv_color_hex(rgb);
    r.border_opa = opa;
    r.border_width = (int32_t)lroundf(width);
    r.radius = LV_RADIUS_CIRCLE;
    lv_area_t a = { (int32_t)lroundf(cx - r_out), (int32_t)lroundf(cy - r_out), (int32_t)lroundf(cx + r_out) - 1, (int32_t)lroundf(cy + r_out) - 1 };
    lv_draw_rect(l, &r, &a);
}

void ab_fx_arc(lv_layer_t *l, float cx, float cy, float r, float width, int a0, int a1, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_arc_dsc_t a;
    lv_draw_arc_dsc_init(&a);
    a.color = lv_color_hex(rgb);
    a.opa = opa;
    a.width = (int32_t)lroundf(width);
    a.rounded = 1;
    a.center.x = (int32_t)lroundf(cx);
    a.center.y = (int32_t)lroundf(cy);
    a.radius = (uint16_t)lroundf(r + width / 2);   /* r = middle of the stroke */
    a.start_angle = a0;
    a.end_angle = a1;
    lv_draw_arc(l, &a);
}

void ab_fx_tri(lv_layer_t *l, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2;
    lv_draw_triangle(l, &d);
}

void ab_fx_line(lv_layer_t *l, float x0, float y0, float x1, float y1, float width, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    d.width = (int32_t)lroundf(width);
    d.round_start = 1;
    d.round_end = 1;
    d.p1.x = x0; d.p1.y = y0; d.p2.x = x1; d.p2.y = y1;
    lv_draw_line(l, &d);
}

void ab_fx_dot(lv_layer_t *l, float cx, float cy, float r, uint32_t rgb, lv_opa_t opa)
{
    ab_fx_rect(l, cx - r, cy - r, cx + r, cy + r, LV_RADIUS_CIRCLE, rgb, opa);
}

void ab_fx_heart(lv_layer_t *l, float cx, float cy, float w, float h, uint32_t rgb, lv_opa_t opa)
{
    const float r = w / 4, top = cy - h / 2;
    ab_fx_dot(l, cx - r, top + r, r, rgb, opa);
    ab_fx_dot(l, cx + r, top + r, r, rgb, opa);
    /* lower point: from the outer sides of both lobes down to the tip */
    ab_fx_tri(l, cx - 2 * r + 0.5f, top + r * 1.25f, cx + 2 * r - 0.5f, top + r * 1.25f, cx, cy + h / 2, rgb, opa);
    ab_fx_rect(l, cx - r, top + r, cx + r, top + r * 1.6f, 0, rgb, opa);   /* fills the notch below the lobes */
}

void ab_fx_z(lv_layer_t *l, float cx, float cy, float s, float w, uint32_t rgb, lv_opa_t opa)
{
    const float h = s / 2;
    ab_fx_line(l, cx - h, cy - h, cx + h, cy - h, w, rgb, opa);
    ab_fx_line(l, cx + h, cy - h, cx - h, cy + h, w, rgb, opa);
    ab_fx_line(l, cx - h, cy + h, cx + h, cy + h, w, rgb, opa);
}

void ab_fx_question(lv_layer_t *l, float cx, float cy, float s, uint32_t rgb, lv_opa_t opa)
{
    const float w = fmaxf(2.0f, s * 0.12f), r = s * 0.2f, top = cy - s / 2;
    ab_fx_arc(l, cx, top + r + w / 2, r, w, 180, 45, rgb, opa);                          /* hook */
    const float ex = cx + r * 0.7071f, ey = top + r + w / 2 + r * 0.7071f;
    ab_fx_line(l, ex, ey, cx, cy + s * 0.12f, w, rgb, opa);                                /* stem */
    ab_fx_dot(l, cx, cy + s * 0.42f, w * 0.65f, rgb, opa);                                 /* dot */
}

void ab_fx_sparkle(lv_layer_t *l, float cx, float cy, float s, uint32_t rgb, lv_opa_t opa)
{
    const float a = s / 2, b = s * 0.13f;
    ab_fx_tri(l, cx - b, cy, cx + b, cy, cx, cy - a, rgb, opa);
    ab_fx_tri(l, cx - b, cy, cx + b, cy, cx, cy + a, rgb, opa);
    ab_fx_tri(l, cx, cy - b, cx, cy + b, cx - a, cy, rgb, opa);
    ab_fx_tri(l, cx, cy - b, cx, cy + b, cx + a, cy, rgb, opa);
}

float ab_fx_ease_out(float t) { t = t < 0 ? 0 : (t > 1 ? 1 : t); const float u = 1.0f - t; return 1.0f - u * u * u; }
float ab_fx_ease_in(float t) { t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t; }

/* Measured on the sheet at 466 px (white vs distance from the core edge): 111 @3, 57 @6, 40 @10, 28 @15, 16 @20, 7 @30, 4 @40 (of 255, neutral).
 * The panel path is RGB565 and LVGL mixes with mix=(opa+4)>>3 (0..31) and floors per channel, so layers under opa 12 vanish on R/B
 * and a plain white halo turns green. Layer opacities are therefore multiples of 8 and the halo colour has G6=56 (0xE3) so the 5-bit R/B and
 * 6-bit G climb together; fitted offline with a bit-exact model of lv_color_16_16_mix (model and QEMU agreed on the old layers: 82/97/82 at 3 px). */
void ab_fx_halo(lv_layer_t *l, float x0, float y0, float x1, float y1, float radius, float k, int scale)
{
    static const struct { float pad; int opa; } kH[6] = { {40, 16}, {26, 16}, {16, 24}, {10, 32}, {6, 56}, {3.5f, 56} };   /* outer to inner */
    for (int i = 0; i < 6; i++) {
        const float g = kH[i].pad * k;
        const int o = kH[i].opa * scale / 256;
        if (o < 1) { continue; }
        ab_fx_rect(l, x0 - g, y0 - g, x1 + g, y1 + g, (int32_t)(radius + g), 0xFFE3FF, (lv_opa_t)o);
    }
}

void ab_fx_audio_ring(lv_layer_t *l, float cx, float cy, float k, float phase, float level, uint32_t rgb)
{
    const int n = 72;
    const float w = fmaxf(2.0f, 4.0f * k);
    for (int i = 0; i < n; i++) {
        const float a = (float)i / n, TP = 2.0f * FX_PI;
        float p = 0.5f + 0.5f * (0.55f * sinf(TP * (3 * a + phase)) + 0.30f * sinf(TP * (7 * a - phase * 1.7f) + 1.0f) + 0.15f * sinf(TP * (13 * a + phase * 2.3f) + 2.0f));
        float e = 0.10f + level * (0.18f + 0.82f * p);
        if (e > 1.0f) { e = 1.0f; }
        const float rc = 209.0f * k, len = (8.0f + 33.0f * e) * k, r0 = rc - len / 2;   /* ticks centred on r=209 (sheet: 188..230 at the longest) */
        const lv_opa_t opa = (lv_opa_t)(55 + 200 * e);
        const float ang = (a * 2.0f - 0.5f) * FX_PI, ca = cosf(ang), sa = sinf(ang);
        ab_fx_line(l, cx + ca * r0, cy + sa * r0, cx + ca * (r0 + len), cy + sa * (r0 + len), w, rgb, opa);
    }
}
