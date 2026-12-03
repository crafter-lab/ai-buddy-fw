/* ai-buddy lock face, LVGL 9.x. Geometry mirrors render_lockface.py.
 * Clock: lv_line objects (no full-screen buffer). Eyes: one 300x180 RGB565 canvas in PSRAM (108 KB). */
#include <math.h>
#include <string.h>
#include "ab_lockface.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#define AB_PSRAM_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define AB_FREE(p) heap_caps_free(p)
#else
#include <stdlib.h>
#define AB_PSRAM_ALLOC(sz) malloc(sz)
#define AB_FREE(p) free(p)
#endif

#define S 466
#define C (S / 2)
#define EYE_CW 300
#define EYE_CH 180
#define EW 118
#define EH 128
#define ER 30
#define GAP 46

static lv_obj_t *s_root, *s_clock, *s_face, *s_canvas;
static lv_obj_t *s_hour, *s_min, *s_sec;
static lv_point_precise_t s_pts[3][2];
static void *s_buf;
static ab_mood_t s_mood = AB_MOOD_DEFAULT;
static float s_open = 1.0f;
static int s_lx, s_ly;

static lv_obj_t *mk_line(lv_obj_t *p, int w, lv_color_t c, lv_point_precise_t *pts)
{
    lv_obj_t *l = lv_line_create(p);
    lv_obj_set_style_line_width(l, w, 0);
    lv_obj_set_style_line_color(l, c, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_line_set_points(l, pts, 2);
    return l;
}

static void set_hand(lv_obj_t *l, lv_point_precise_t *pts, float deg, float len, float tail)
{
    float a = (deg - 90.0f) * 3.14159265f / 180.0f;
    pts[0].x = C - tail * cosf(a); pts[0].y = C - tail * sinf(a);
    pts[1].x = C + len * cosf(a);  pts[1].y = C + len * sinf(a);
    lv_line_set_points(l, pts, 2);
}

static void build_clock(lv_obj_t *p)
{
    static lv_point_precise_t ticks[12][2];
    const float r = C - 18;
    for (int i = 0; i < 12; i++) {
        float a = (i * 30 - 90) * 3.14159265f / 180.0f;
        ticks[i][0].x = C + (r - 26) * cosf(a); ticks[i][0].y = C + (r - 26) * sinf(a);
        ticks[i][1].x = C + r * cosf(a);        ticks[i][1].y = C + r * sinf(a);
        mk_line(p, (i % 3 == 0) ? 5 : 3, lv_color_white(), ticks[i]);
    }
    s_hour = mk_line(p, 9, lv_color_white(), s_pts[0]);
    s_min  = mk_line(p, 6, lv_color_white(), s_pts[1]);
    s_sec  = mk_line(p, 2, lv_color_hex(0xC8C8C8), s_pts[2]);
    lv_obj_t *hub = lv_obj_create(p);
    lv_obj_set_size(hub, 18, 18);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, lv_color_white(), 0);
    lv_obj_set_style_border_width(hub, 0, 0);
    lv_obj_center(hub);
}

static void tri(lv_layer_t *layer, float x0, float y0, float x1, float y1, float x2, float y2)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = lv_color_black();
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2;
    lv_draw_triangle(layer, &d);
}

static void draw_eyes(void)
{
    if (!s_canvas) return;
    lv_canvas_fill_bg(s_canvas, lv_color_black(), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(s_canvas, &layer);
    const float h = fmaxf(6.0f, EH * s_open);
    const float cx = EYE_CW / 2.0f, cy = EYE_CH / 2.0f;
    const float y0 = cy - h / 2 + s_ly;
    const float xs[2] = { cx - GAP / 2.0f - EW + s_lx, cx + GAP / 2.0f + s_lx };
    for (int i = 0; i < 2; i++) {
        const float x = xs[i];
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.bg_color = lv_color_white();
        r.radius = (int32_t)fminf(ER, h / 2);
        lv_area_t a = { (int32_t)x, (int32_t)y0, (int32_t)(x + EW - 1), (int32_t)(y0 + h - 1) };
        lv_draw_rect(&layer, &r, &a);
        const float inner = i == 0 ? x + EW : x, outer = i == 0 ? x : x + EW;
        if (s_mood == AB_MOOD_TIRED) tri(&layer, outer, y0 - 1, inner, y0 - 1, outer, y0 + h * 0.5f);
        if (s_mood == AB_MOOD_ANGRY) tri(&layer, inner, y0 - 1, outer, y0 - 1, inner, y0 + h * 0.5f);
        if (s_mood == AB_MOOD_HAPPY) {          /* black ellipse from below leaves an upside-down U */
            lv_draw_rect_dsc_t e;
            lv_draw_rect_dsc_init(&e);
            e.bg_color = lv_color_black();
            e.radius = LV_RADIUS_CIRCLE;
            const float top = y0 + h * 0.48f;
            lv_area_t ea = { (int32_t)(x - EW * 0.35f), (int32_t)top, (int32_t)(x + EW * 1.35f), (int32_t)(top + h * 1.6f) };
            lv_draw_rect(&layer, &e, &ea);
        }
    }
    lv_canvas_finish_layer(s_canvas, &layer);
}

static void on_tap(lv_event_t *e)
{
    (void)e;
    ab_lockface_set_view(lv_obj_has_flag(s_face, LV_OBJ_FLAG_HIDDEN) ? AB_LOCK_FACE : AB_LOCK_CLOCK);
}

lv_obj_t *ab_lockface_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, S, S);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_root, on_tap, LV_EVENT_SHORT_CLICKED, NULL);

    s_clock = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_clock);
    lv_obj_set_size(s_clock, S, S);
    lv_obj_remove_flag(s_clock, LV_OBJ_FLAG_CLICKABLE);
    build_clock(s_clock);

    s_face = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_face);
    lv_obj_set_size(s_face, S, S);
    lv_obj_remove_flag(s_face, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_face, LV_OBJ_FLAG_HIDDEN);
    const uint32_t stride = lv_draw_buf_width_to_stride(EYE_CW, LV_COLOR_FORMAT_RGB565);
    s_buf = AB_PSRAM_ALLOC(stride * EYE_CH);
    if (s_buf) {
        s_canvas = lv_canvas_create(s_face);
        lv_canvas_set_buffer(s_canvas, s_buf, EYE_CW, EYE_CH, LV_COLOR_FORMAT_RGB565);
        lv_obj_align(s_canvas, LV_ALIGN_CENTER, 0, -6);
        draw_eyes();
    }
    ab_lockface_set_time(10, 9, 0, false);
    return s_root;
}

void ab_lockface_set_view(ab_lock_view_t v)
{
    if (v == AB_LOCK_FACE) { lv_obj_add_flag(s_clock, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_face, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_face, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_clock, LV_OBJ_FLAG_HIDDEN); }
}

void ab_lockface_set_time(int hh, int mm, int ss, bool show_seconds)
{
    set_hand(s_hour, s_pts[0], (hh % 12) * 30.0f + mm * 0.5f, 112, 18);
    set_hand(s_min, s_pts[1], mm * 6.0f, 170, 18);
    set_hand(s_sec, s_pts[2], ss * 6.0f, 182, 30);
    if (show_seconds) lv_obj_remove_flag(s_sec, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_sec, LV_OBJ_FLAG_HIDDEN);
}

void ab_lockface_set_mood(ab_mood_t m) { s_mood = m; draw_eyes(); }
void ab_lockface_set_open(float o) { s_open = o; draw_eyes(); }
void ab_lockface_set_look(int dx, int dy) { s_lx = dx; s_ly = dy; draw_eyes(); }

void ab_lockface_destroy(void)
{
    if (s_root) lv_obj_delete(s_root);
    s_root = s_clock = s_face = s_canvas = NULL;
    if (s_buf) { AB_FREE(s_buf); s_buf = NULL; }
}
