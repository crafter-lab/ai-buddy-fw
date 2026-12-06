/* ai-buddy lock face v2, LVGL 9.x. Geometry and keyframes mirror docs/renders/lockface/render_lockface.py.
 * Clock: lv_line / lv_label objects (no full-screen buffer). Eyes: one 400x260 RGB565 canvas in PSRAM.
 * Clean-room (see ab_lockface.h). Digits: Montserrat SemiBold (SIL OFL 1.1), ab_font_digits_150.c. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_lockface.h"
#include "ab_face_backend.h"
#include "ab_face_fx.h"
#include "ab_petface.h"
#if defined(ESP_PLATFORM)
#include "esp_log.h"
#define AB_WARN(...) ESP_LOGW("ab_lockface", __VA_ARGS__)
#else
#define AB_WARN(...) ((void)0)
#endif
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include "esp_random.h"
#define AB_PSRAM_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define AB_FREE(p) heap_caps_free(p)
#define AB_RAND() esp_random()
#else
#define AB_PSRAM_ALLOC(sz) malloc(sz)
#define AB_FREE(p) free(p)
#define AB_RAND() ((uint32_t)rand())
#endif

LV_FONT_DECLARE(ab_font_digits_150)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_hanken_22)

#define S 466
#define C (S / 2)
#define EYE_CW 400
#define EYE_CH 260
#define EW 118
#define EH 128
#define ER 30
#define GAP 46
#define TICK_MS 40

/* ------------------------------------------------------------------ pose + keyframes */
typedef struct {
    uint8_t mood[2];
    float open[2];
    int16_t lx, ly, dy;
    float sw[2], sh[2];
    uint16_t ms;
} pose_t;

#define P(m0, m1, o0, o1, lx, ly, dy, w0, h0, w1, h1, ms) { {m0, m1}, {o0, o1}, lx, ly, dy, {w0, w1}, {h0, h1}, ms }
#define B AB_MOOD_SOFT                 /* placeholder: replaced by the base mood at play time */
#define CH AB_MOOD_CLOSED_HAPPY
#define J AB_MOOD_JOY
#define H AB_MOOD_HAPPY

static const pose_t k_laugh[] = {
    P(CH, CH, 1, 1, 0, 0,   0, 1, 1, 1, 1, 110), P(CH, CH, 1, 1, 0, 0, -14, 1, 1, 1, 1, 110),
    P(CH, CH, 1, 1, 0, 0,   0, 1, 1, 1, 1, 110), P(CH, CH, 1, 1, 0, 0, -14, 1, 1, 1, 1, 110),
    P(CH, CH, 1, 1, 0, 0,   0, 1, 1, 1, 1, 110), P(CH, CH, 1, 1, 0, 0, -14, 1, 1, 1, 1, 110),
    P(CH, CH, 1, 1, 0, 0,   0, 1, 1, 1, 1, 110), P(H, H, 1, 1, 0, 0, 0, 1, 1, 1, 1, 600),
};
static const pose_t k_wink[] = {
    P(B, B, 1, 1, 0, 0, 0, 1, 1, 1, 1, 120),   P(B, B, 1, 0.4f, 0, 0, 0, 1, 1, 1, 1, 120),
    P(B, CH, 1, 1, 0, 0, 0, 1, 1, 1, 1, 240),  P(B, B, 1, 0.4f, 0, 0, 0, 1, 1, 1, 1, 120),
    P(B, B, 1, 1, 0, 0, 0, 1, 1, 1, 1, 120),
};
static const pose_t k_hop[] = {
    P(J, J, 1, 1, 0, 0,   0, 1.08f, 0.92f, 1.08f, 0.92f, 90), P(J, J, 1, 1, 0, 0, -20, 0.96f, 1.04f, 0.96f, 1.04f, 90),
    P(J, J, 1, 1, 0, 0, -34, 0.94f, 1.06f, 0.94f, 1.06f, 90), P(J, J, 1, 1, 0, 0, -20, 0.96f, 1.04f, 0.96f, 1.04f, 90),
    P(J, J, 1, 1, 0, 0,   0, 1.10f, 0.90f, 1.10f, 0.90f, 90), P(J, J, 1, 1, 0, 0,   0, 1, 1, 1, 1, 400),
};
static const pose_t k_look[] = {
    P(B, B, 1, 1,   0,   0, 0, 1, 1, 1, 1, 180),
    P(B, B, 1, 1, -44, -18, 0, 0.94f, 0.94f, 1.08f, 1, 360),
    P(B, B, 1, 1,   0,   0, 0, 1, 1, 1, 1, 180),
    P(B, B, 1, 1,  44, -18, 0, 1.08f, 1, 0.94f, 0.94f, 360),
    P(B, B, 1, 1,   0,  12, 0, 1, 1, 1, 1, 180),
    P(B, CH, 1, 1,  0,   0, 0, 1, 1, 1, 1, 180),
    P(B, B, 1, 1,   0,   0, 0, 1, 1, 1, 1, 180),
};
static const pose_t k_blink[] = {
    P(B, B, 0.45f, 0.45f, 0, 0, 0, 1, 1, 1, 1, 60), P(B, B, 0.08f, 0.08f, 0, 0, 0, 1, 1, 1, 1, 80),
    P(B, B, 0.45f, 0.45f, 0, 0, 0, 1, 1, 1, 1, 60), P(B, B, 1, 1, 0, 0, 0, 1, 1, 1, 1, 60),
};
static const pose_t k_wander[] = {
    P(B, B, 1, 1, -12,  0, 0, 1, 1, 1, 1, 120), P(B, B, 1, 1, -28, -6, 0, 1, 1, 1, 1, 600),
    P(B, B, 1, 1, -14, -3, 0, 1, 1, 1, 1, 120), P(B, B, 1, 1,   0,  0, 0, 1, 1, 1, 1, 400),
    P(B, B, 1, 1,  18,  8, 0, 1, 1, 1, 1, 120), P(B, B, 1, 1,  30, 10, 0, 1, 1, 1, 1, 600),
    P(B, B, 1, 1,  12,  4, 0, 1, 1, 1, 1, 120), P(B, B, 1, 1,   0,  0, 0, 1, 1, 1, 1, 120),
};
#undef P
#undef B
#undef CH
#undef J
#undef H

typedef struct { const pose_t *f; uint8_t n; } seq_t;
#define SEQ(a) { a, (uint8_t)(sizeof(a) / sizeof(a[0])) }
static const seq_t k_seq[AB_ANIM_COUNT] = { {NULL, 0}, SEQ(k_laugh), SEQ(k_wink), SEQ(k_hop), SEQ(k_look) };
static const seq_t k_idle_blink = SEQ(k_blink), k_idle_wander = SEQ(k_wander);

/* ------------------------------------------------------------------ state */
static lv_obj_t *s_root, *s_analog, *s_digital, *s_face, *s_canvas;
static lv_obj_t *s_hour, *s_min, *s_sec;
static lv_obj_t *s_dh, *s_dm, *s_date, *s_temp, *s_dsec, *s_wx, *s_wx_cloud;
static lv_point_precise_t s_pts[3][2];
static void *s_buf;
static lv_timer_t *s_timer;
static ab_mood_t s_base = AB_MOOD_SOFT;
static int s_ulx, s_uly;                       /* user look offset */
static ab_clock_style_t s_style = AB_CLOCK_ANALOG;
static bool s_show_sec, s_aod;
static uint32_t s_accent = 0x2EE6A6;

static int s_hh = 10, s_mm = 9, s_ss;
static bool s_time_ok;                         /* false: placeholder instead of a time */
static uint32_t s_last_tick;
static int s_dmon = -1, s_dday;
static ab_weather_t s_wx_kind = AB_WX_NONE;
static int s_temp_c;
static const seq_t *s_cur;                     /* running sequence or NULL (holding) */
static int s_frame, s_frame_left_ms, s_hold_ms = 1500, s_idle_n;
static pose_t s_pose;

static pose_t rest_pose(void)
{
    pose_t p = { {s_base, s_base}, {1, 1}, 0, 0, 0, {1, 1}, {1, 1}, 0 };
    return p;
}

/* ------------------------------------------------------------------ analog clock */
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

static lv_obj_t *mk_circle(lv_obj_t *p, int cx, int cy, int r, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);   /* taps must reach s_root (view toggle / long press) */
    lv_obj_set_size(o, 2 * r, 2 * r);
    lv_obj_set_pos(o, cx - r, cy - r);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

/* 0.5.9-c: dial proportions from the v6 sheet 04 (frozen look): 60 ticks (12 bold), white hour and minute hands with a short tail,
 * accent second hand with a tail, small centre pivot. Sheet radii scaled to the 466 px panel (x1.3). */
static void build_analog(lv_obj_t *p)
{
    static lv_point_precise_t ticks[60][2];
    const float r = C - 48;
    for (int i = 0; i < 60; i++) {
        const bool hr = (i % 5) == 0;
        const float a = (i * 6 - 90) * 3.14159265f / 180.0f, r0 = hr ? r - 28 : r - 10;
        ticks[i][0].x = C + r0 * cosf(a); ticks[i][0].y = C + r0 * sinf(a);
        ticks[i][1].x = C + r * cosf(a);  ticks[i][1].y = C + r * sinf(a);
        mk_line(p, hr ? 6 : 2, hr ? lv_color_white() : lv_color_hex(0x6B7280), ticks[i]);
    }
    s_hour = mk_line(p, 9, lv_color_white(), s_pts[0]);
    s_min  = mk_line(p, 6, lv_color_white(), s_pts[1]);
    s_sec  = mk_line(p, 3, lv_color_hex(0x2EE6A6), s_pts[2]);
    mk_circle(p, C, C, 9, 0xFFFFFF);
}

/* ------------------------------------------------------------------ digital clock */
#define DIG_CX 176
#define HOUR_Y 82
#define MIN_Y 232
#define RCX 336
#define WX_Y 146      /* voice-wx: weather (icon, then temperature) above the date */

static lv_obj_t *mk_label(lv_obj_t *p, const lv_font_t *f, uint32_t color)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

/* place label so that its centre-x is cx and its top (or middle) is y; alignment is re-applied on every
 * layout pass, so it stays right when the text changes or the layer was hidden when the text was set */
static void place(lv_obj_t *l, int cx, int y, bool middle)
{
    if (middle) { lv_obj_align(l, LV_ALIGN_CENTER, cx - C, y - C); }
    else { lv_obj_align(l, LV_ALIGN_TOP_MID, cx - C, y); }
}

static void build_weather(lv_obj_t *p)
{
    /* partly-cloudy icon centred at (RCX, 168): sun (#FFC43D) + cloud (#E1E7F0) outlined in black */
    s_wx = lv_obj_create(p);
    lv_obj_remove_style_all(s_wx);
    lv_obj_remove_flag(s_wx, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_wx, 120, 100);
    lv_obj_set_pos(s_wx, RCX - 60, WX_Y - 50);
    const int ox = 60, oy = 50, sx = ox - 10, sy = oy - 12, r = 22;
    static lv_point_precise_t rays[8][2];
    for (int k = 0; k < 8; k++) {
        float a = k * 3.14159265f / 4;
        rays[k][0].x = sx + (r + 7) * cosf(a);  rays[k][0].y = sy + (r + 7) * sinf(a);
        rays[k][1].x = sx + (r + 15) * cosf(a); rays[k][1].y = sy + (r + 15) * sinf(a);
        mk_line(s_wx, 5, lv_color_hex(0xFFC43D), rays[k]);
    }
    mk_circle(s_wx, sx, sy, r, 0xFFC43D);
    /* cloud lives in its own transparent container so AB_WX_SUN can hide it (SWE review #14 item 2) */
    s_wx_cloud = lv_obj_create(s_wx);
    lv_obj_t *cloud = s_wx_cloud;
    lv_obj_remove_style_all(cloud);
    lv_obj_remove_flag(cloud, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(cloud, 120, 100);
    lv_obj_set_pos(cloud, 0, 0);
    const int bx = ox + 6, by = oy + 14;
    const int parts[3][3] = { {bx - 20, by, 17}, {bx + 2, by - 10, 22}, {bx + 24, by + 2, 15} };
    for (int i = 0; i < 3; i++) { mk_circle(cloud, parts[i][0], parts[i][1], parts[i][2] + 4, 0x000000); }
    lv_obj_t *base_k = lv_obj_create(cloud);
    lv_obj_remove_style_all(base_k);
    lv_obj_remove_flag(base_k, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(base_k, bx - 40, by - 2); lv_obj_set_size(base_k, 83, 21);
    lv_obj_set_style_radius(base_k, 10, 0); lv_obj_set_style_bg_opa(base_k, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(base_k, lv_color_black(), 0);
    for (int i = 0; i < 3; i++) { mk_circle(cloud, parts[i][0], parts[i][1], parts[i][2], 0xE1E7F0); }
    lv_obj_t *base = lv_obj_create(cloud);
    lv_obj_remove_style_all(base);
    lv_obj_remove_flag(base, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(base, bx - 36, by); lv_obj_set_size(base, 75, 17);
    lv_obj_set_style_radius(base, 8, 0); lv_obj_set_style_bg_opa(base, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(base, lv_color_hex(0xE1E7F0), 0);
}

static void build_digital(lv_obj_t *p)
{
    s_dh = mk_label(p, &ab_font_digits_150, 0xFFFFFF);
    s_dm = mk_label(p, &ab_font_digits_150, 0xFFFFFF);
    build_weather(p);
    s_date = mk_label(p, &ab_font_hanken_30, 0xFFFFFF);
    s_temp = mk_label(p, &ab_font_hanken_30, 0xAAAAAA);
    s_dsec = mk_label(p, &ab_font_hanken_22, 0x787878);
}

static bool hidden(lv_obj_t *o) { return !o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

static void apply_digital(void)
{
    if (!s_dh || hidden(s_digital)) { return; }   /* only the visible dial is redrawn */
    char b[8];
    if (s_time_ok) { snprintf(b, sizeof b, "%02d", s_hh % 24); } else { snprintf(b, sizeof b, "--"); }
    lv_label_set_text(s_dh, b); place(s_dh, DIG_CX, HOUR_Y, false);
    if (s_time_ok) { snprintf(b, sizeof b, "%02d", s_mm % 60); } else { snprintf(b, sizeof b, "--"); }
    lv_label_set_text(s_dm, b); place(s_dm, DIG_CX, MIN_Y, false);
    const uint32_t dig = s_aod ? 0xC8C8C8 : 0xFFFFFF;
    lv_obj_set_style_text_color(s_dh, lv_color_hex(dig), 0);
    lv_obj_set_style_text_color(s_dm, lv_color_hex(dig), 0);
    lv_obj_set_style_text_color(s_date, lv_color_hex(s_aod ? 0x969696 : 0xFFFFFF), 0);
    const bool wx = !s_aod && s_wx_kind != AB_WX_NONE;
    place(s_date, RCX, wx ? 290 : 258, true);
    if (wx) { lv_obj_remove_flag(s_wx, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_temp, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_wx, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_temp, LV_OBJ_FLAG_HIDDEN); }
    if (wx) {
        if (s_wx_kind == AB_WX_SUN) { lv_obj_add_flag(s_wx_cloud, LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_remove_flag(s_wx_cloud, LV_OBJ_FLAG_HIDDEN); }
    }
    if (wx) { lv_label_set_text_fmt(s_temp, "%d\xC2\xB0", s_temp_c); place(s_temp, RCX, 228, true); }
    if (s_show_sec && !s_aod && s_time_ok) {
        lv_label_set_text_fmt(s_dsec, ":%02d", s_ss % 60); place(s_dsec, RCX, 350, true);
        lv_obj_remove_flag(s_dsec, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_dsec, LV_OBJ_FLAG_HIDDEN);
    }
}

static void apply_analog(void)
{
    if (!s_hour || hidden(s_analog)) { return; }
    if (!s_time_ok) {   /* no hands until the time is real */
        lv_obj_add_flag(s_hour, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_min, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_sec, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_hour, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_min, LV_OBJ_FLAG_HIDDEN);
    set_hand(s_hour, s_pts[0], (s_hh % 12) * 30.0f + s_mm * 0.5f, 96, 22);
    set_hand(s_min, s_pts[1], s_mm * 6.0f, 146, 22);
    lv_obj_set_style_line_color(s_sec, lv_color_hex(s_accent), 0);
    set_hand(s_sec, s_pts[2], s_ss * 6.0f, 152, 30);
    if (s_show_sec && !s_aod) { lv_obj_remove_flag(s_sec, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_sec, LV_OBJ_FLAG_HIDDEN); }
}

/* ------------------------------------------------------------------ eyes */
static void fill_rect(lv_layer_t *layer, float x0, float y0, float x1, float y1, int32_t radius, lv_color_t c)
{
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = c;
    r.radius = radius;
    lv_area_t a = { (int32_t)x0, (int32_t)y0, (int32_t)x1 - 1, (int32_t)y1 - 1 };
    lv_draw_rect(layer, &r, &a);
}

static void tri(lv_layer_t *layer, float x0, float y0, float x1, float y1, float x2, float y2, lv_color_t c)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = c;
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2;
    lv_draw_triangle(layer, &d);
}

static void heart(lv_layer_t *layer, float cx, float cy, float w, float h)
{
    const float r = w / 4, top = cy - h / 2;
    fill_rect(layer, cx - 2 * r, top, cx, top + 2 * r, LV_RADIUS_CIRCLE, lv_color_white());
    fill_rect(layer, cx, top, cx + 2 * r, top + 2 * r, LV_RADIUS_CIRCLE, lv_color_white());
    tri(layer, cx - 2 * r + 1, top + r * 1.15f, cx + 2 * r - 1, top + r * 1.15f, cx, cy + h / 2, lv_color_white());
}

static void one_eye(lv_layer_t *layer, int i, float x, float y0, float w, float h, ab_mood_t mood, float open)
{
    const float inner = i == 0 ? x + w : x, outer = i == 0 ? x : x + w;
    if (mood == AB_MOOD_HEART) { heart(layer, x + w / 2, y0 + h / 2, w * 1.05f, h * 0.95f); return; }
    if (mood == AB_MOOD_CLOSED_HAPPY) {
        lv_draw_arc_dsc_t a;
        lv_draw_arc_dsc_init(&a);
        a.color = lv_color_white();
        a.width = 16;
        a.rounded = 1;
        a.center.x = (int32_t)(x + w / 2);
        a.center.y = (int32_t)(y0 + h * 0.20f + w / 2);   /* same top as the 0.42h ellipse in the renderer */
        a.radius = (uint16_t)(w / 2);
        a.start_angle = 200;
        a.end_angle = 340;
        lv_draw_arc(layer, &a);
        return;
    }
    const float hh = fmaxf(6.0f, h * open), yy = y0 + (h - hh) / 2;
    float r = mood == AB_MOOD_SURPRISED ? w / 2 : fminf(ER, hh / 2);
    fill_rect(layer, x, yy, x + w, yy + hh, (int32_t)fminf(r, hh / 2), lv_color_white());
    if (mood == AB_MOOD_TIRED) { tri(layer, outer, yy - 1, inner, yy - 1, outer, yy + hh * 0.5f, lv_color_black()); }
    if (mood == AB_MOOD_ANGRY) { tri(layer, inner, yy - 1, outer, yy - 1, inner, yy + hh * 0.5f, lv_color_black()); }
    if (mood == AB_MOOD_HAPPY || mood == AB_MOOD_SOFT || mood == AB_MOOD_JOY) {   /* cheeks push up from below */
        const float k = mood == AB_MOOD_HAPPY ? 0.48f : mood == AB_MOOD_SOFT ? 0.74f : 0.40f;
        const float top = yy + hh * k;
        fill_rect(layer, x - w * 0.35f, top, x + w * 1.35f, top + hh * 1.6f, LV_RADIUS_CIRCLE, lv_color_black());
    }
}

static ab_face_kind_t s_kind = AB_FACE_EYES;
static bool s_is_pet;                   /* s_canvas is a pet face (ab_petface) */
static ab_face_style_t s_fstyle = AB_STYLE_V4;
static int s_skin = -1;                 /* pet index of AB_STYLE_SKIN */
static const ab_face_backend_t *s_be;   /* optional replacement for the built-in eye canvas (private art, see ab_face_backend.h) */
void ab_lockface_set_backend(const ab_face_backend_t *be) { s_be = be; }
void ab_lockface_set_accent(uint32_t rgb) { s_accent = rgb; if (s_is_pet && s_canvas) { ab_petface_set_accent(s_canvas, rgb); } }
uint32_t ab_lockface_accent(void) { return s_accent; }

static void draw_eyes(void)
{
    if (!s_canvas || s_be || s_is_pet) { return; }
    lv_canvas_fill_bg(s_canvas, lv_color_black(), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(s_canvas, &layer);
    const pose_t *p = &s_pose;
    for (int i = 0; i < 2; i++) {
        const float w = EW * p->sw[i], h = EH * p->sh[i];
        const float cx = (i == 0 ? EYE_CW / 2.0f - GAP / 2.0f - EW / 2.0f : EYE_CW / 2.0f + GAP / 2.0f + EW / 2.0f) + p->lx + s_ulx;
        const float cy = EYE_CH / 2.0f + p->ly + p->dy + s_uly;
        one_eye(&layer, i, cx - w / 2, cy - h / 2, w, h, (ab_mood_t)p->mood[i], p->open[i]);
    }
    lv_canvas_finish_layer(s_canvas, &layer);
}

static void set_pose_from(const pose_t *f)
{
    s_pose = *f;
    for (int i = 0; i < 2; i++) { if (s_pose.mood[i] == AB_MOOD_SOFT) { s_pose.mood[i] = s_base; } }
    draw_eyes();
}

static void start_seq(const seq_t *q)
{
    s_cur = q; s_frame = 0; s_frame_left_ms = q->f[0].ms;
    set_pose_from(&q->f[0]);
}

/* The eye timer is elapsed-time driven and sleeps for exactly the time to the next keyframe (60 to 600 ms in a
 * sequence, 2.2 to 4.8 s between idle blinks) instead of waking every 40 ms (SWE review item 4). */
static void tick_cb(lv_timer_t *t)
{
    if (!s_face || hidden(s_face)) { lv_timer_pause(t); return; }
    int dt = (int)lv_tick_elaps(s_last_tick);
    s_last_tick = lv_tick_get();
    if (dt < 1) { dt = 1; }
    if (s_cur) {
        s_frame_left_ms -= dt;
        if (s_frame_left_ms <= 0) {
            if (++s_frame < s_cur->n) { s_frame_left_ms = s_cur->f[s_frame].ms; set_pose_from(&s_cur->f[s_frame]); }
            else {
                s_cur = NULL;
                s_hold_ms = 2200 + (int)(AB_RAND() % 2600);
                s_pose = rest_pose(); draw_eyes();
            }
        }
    } else {
        s_hold_ms -= dt;
        if (s_hold_ms <= 0) {
            /* idle loop: mostly blinks, every third a wander */
            start_seq((++s_idle_n % 3 == 0) ? &k_idle_wander : &k_idle_blink);
        }
    }
    int next = s_cur ? s_frame_left_ms : s_hold_ms;
    if (next < 15) { next = 15; }
    if (next > 5000) { next = 5000; }
    lv_timer_set_period(t, (uint32_t)next);
}

/* eye canvas + timer exist only while the face view is up */
static void eyes_stop(bool delete_canvas)
{
    if (s_timer) { lv_timer_delete(s_timer); s_timer = NULL; }
    if (delete_canvas && s_canvas && lv_obj_is_valid(s_canvas)) { lv_obj_delete(s_canvas); }
    s_canvas = NULL; s_is_pet = false;
    if (s_buf) { AB_FREE(s_buf); s_buf = NULL; }
    s_cur = NULL;
}

static void eyes_start(void)
{
    if (s_canvas || !s_face) { return; }
    if (s_kind == AB_FACE_PET) {   /* faces v4 B: the pet, drawn by code, no buffer */
        s_canvas = ab_petface_create(s_face, S, (s_fstyle == AB_STYLE_SKIN && s_skin >= 0) ? s_skin : ab_pet_mine());
        if (s_canvas) { ab_fx_track_face(s_canvas); s_is_pet = true; ab_petface_set_accent(s_canvas, s_accent); ab_petface_set_mood(s_canvas, s_base); }
        return;
    }
    if (s_be) {   /* backend face: its own widgets and timer, no eye canvas buffer */
        s_canvas = s_be->create(s_face, S);
        if (s_canvas) { ab_fx_track_face(s_canvas); }
        if (s_canvas && s_be->set_style) { s_be->set_style(s_canvas, s_fstyle == AB_STYLE_GROK ? 1 : 0); }
        if (s_canvas) { s_be->set_mood(s_canvas, s_base); }
        return;
    }
    const uint32_t stride = lv_draw_buf_width_to_stride(EYE_CW, LV_COLOR_FORMAT_RGB565);
    s_buf = AB_PSRAM_ALLOC(stride * EYE_CH);
    if (!s_buf) { AB_WARN("eye canvas alloc failed (%u B), face stays black", (unsigned)(stride * EYE_CH)); return; }
    s_canvas = lv_canvas_create(s_face);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_canvas_set_buffer(s_canvas, s_buf, EYE_CW, EYE_CH, LV_COLOR_FORMAT_RGB565);
    lv_obj_align(s_canvas, LV_ALIGN_CENTER, 0, -6);
    s_cur = NULL; s_hold_ms = 1500;
    s_pose = rest_pose();
    draw_eyes();
    s_last_tick = lv_tick_get();
    s_timer = lv_timer_create(tick_cb, (uint32_t)s_hold_ms, NULL);
}

static void state_reset(void)
{
    eyes_stop(false);   /* the canvas is a child of s_root and goes with it */
    s_root = s_analog = s_digital = s_face = s_canvas = NULL;
    s_hour = s_min = s_sec = s_dh = s_dm = s_date = s_temp = s_dsec = s_wx = s_wx_cloud = NULL;
    s_hold_ms = 1500; s_idle_n = 0; s_frame = 0; s_frame_left_ms = 0; s_ulx = s_uly = 0; s_dmon = -1;
}

static void on_root_delete(lv_event_t *e)
{
    if (lv_event_get_target(e) == s_root) { state_reset(); }   /* parent screen deleted without destroy(): no UAF */
}

/* ------------------------------------------------------------------ public */
static void on_tap(lv_event_t *e)
{
    (void)e;
    ab_lockface_set_view(ab_lockface_get_view() == AB_LOCK_CLOCK ? AB_LOCK_FACE : AB_LOCK_CLOCK);
}

static lv_obj_t *mk_layer(lv_obj_t *p)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, S, S);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *ab_lockface_create(lv_obj_t *parent)
{
    if (s_root || s_buf || s_timer) { ab_lockface_destroy(); }   /* never leak a previous instance */
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, S, S);
    lv_obj_center(s_root);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(s_root, on_tap, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(s_root, on_root_delete, LV_EVENT_DELETE, NULL);

    s_analog = mk_layer(s_root);
    build_analog(s_analog);
    s_digital = mk_layer(s_root);
    build_digital(s_digital);
    s_face = mk_layer(s_root);
    lv_obj_add_flag(s_face, LV_OBJ_FLAG_HIDDEN);

    ab_lockface_set_clock_style(s_style, s_show_sec, s_aod);
    return s_root;
}

void ab_lockface_set_view(ab_lock_view_t v)
{
    if (!s_root) { return; }
    const bool face = v == AB_LOCK_FACE;
    if (face) { lv_obj_remove_flag(s_face, LV_OBJ_FLAG_HIDDEN); eyes_start(); }
    else { lv_obj_add_flag(s_face, LV_OBJ_FLAG_HIDDEN); eyes_stop(true); }
    const bool dig = !face && s_style == AB_CLOCK_DIGITAL, ana = !face && s_style == AB_CLOCK_ANALOG;
    if (dig) { lv_obj_remove_flag(s_digital, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_digital, LV_OBJ_FLAG_HIDDEN); }
    if (ana) { lv_obj_remove_flag(s_analog, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_analog, LV_OBJ_FLAG_HIDDEN); }
    apply_analog();
    apply_digital();
}

ab_lock_view_t ab_lockface_get_view(void)
{
    return (s_face && !lv_obj_has_flag(s_face, LV_OBJ_FLAG_HIDDEN)) ? AB_LOCK_FACE : AB_LOCK_CLOCK;
}

void ab_lockface_set_clock_style(ab_clock_style_t style, bool show_seconds, bool aod)
{
    s_style = style; s_show_sec = show_seconds; s_aod = aod;
    if (!s_root) { return; }
    ab_lockface_set_view(ab_lockface_get_view());
    apply_analog();
    apply_digital();
}

void ab_lockface_set_time(int hh, int mm, int ss)
{
    const bool sec_vis = s_show_sec && !s_aod;
    const bool same = hh == s_hh && mm == s_mm && (!sec_vis || ss == s_ss);
    s_hh = hh; s_mm = mm; s_ss = ss;
    if (same) { return; }   /* redraw only on a visible change: once a minute when seconds are off */
    apply_analog();
    apply_digital();
}

void ab_lockface_set_time_valid(bool valid)
{
    if (valid == s_time_ok) { return; }
    s_time_ok = valid;
    apply_analog();
    apply_digital();
}

void ab_lockface_set_date(int month, int day)
{
    if (!s_date) { return; }
    if (month == s_dmon && day == s_dday) { return; }
    s_dmon = month; s_dday = day;
    if (month <= 0) { lv_label_set_text(s_date, ""); return; }
    lv_label_set_text_fmt(s_date, "%02d\xC2\xB7%02d", month, day);
    apply_digital();
}

void ab_lockface_set_weather(ab_weather_t kind, int temp_c)
{
    s_wx_kind = kind; s_temp_c = temp_c;
    apply_digital();
}

/* built-in canvas: the v4 moods map to the nearest one it can draw */
static ab_mood_t builtin_mood(ab_mood_t m)
{
    switch (m) {
    case AB_MOOD_LISTENING: case AB_MOOD_BLINK: case AB_MOOD_THINKING: case AB_MOOD_SPEAKING:
    case AB_MOOD_CONFUSED: case AB_MOOD_FOCUSED: return AB_MOOD_NEUTRAL;
    case AB_MOOD_SAD: return AB_MOOD_TIRED;
    case AB_MOOD_WINK: case AB_MOOD_CELEBRATE: return AB_MOOD_CLOSED_HAPPY;
    default: return (m >= 0 && m < AB_MOOD_COUNT) ? m : AB_MOOD_SOFT;
    }
}

void ab_lockface_set_mood(ab_mood_t m)
{
    if (m < 0 || m >= AB_MOOD_COUNT) { m = AB_MOOD_SOFT; }
    s_base = m;
    if (s_is_pet) { ab_petface_set_mood(s_canvas, m); return; }
    if (s_be) { if (s_canvas) { s_be->set_mood(s_canvas, m); } return; }
    s_base = builtin_mood(m);
    if (!s_cur) { s_pose = rest_pose(); draw_eyes(); }
}

void ab_lockface_set_style(ab_face_style_t st, int skin)
{
    if ((int)st < 0 || (int)st > (int)AB_STYLE_SKIN) { st = AB_STYLE_V4; }
    if (st == AB_STYLE_SKIN && skin < 0) { st = AB_STYLE_V4; }
    if (st != AB_STYLE_SKIN) { skin = -1; }
    if (st == s_fstyle && skin == s_skin) { return; }
    s_fstyle = st; s_skin = skin;
    s_kind = (st == AB_STYLE_MINE || st == AB_STYLE_SKIN) ? AB_FACE_PET : AB_FACE_EYES;
    if (s_root && ab_lockface_get_view() == AB_LOCK_FACE) { eyes_stop(true); eyes_start(); }
}
ab_face_style_t ab_lockface_style(void) { return s_fstyle; }

void ab_lockface_set_kind(ab_face_kind_t k)
{
    if (k != AB_FACE_PET) { k = AB_FACE_EYES; }
    if (k == s_kind) { return; }
    ab_lockface_set_style(k == AB_FACE_PET ? AB_STYLE_MINE : AB_STYLE_V4, -1);
}

ab_face_kind_t ab_lockface_kind(void) { return s_kind; }

static int s_level, s_hold = -1;
void ab_lockface_set_level(int pct) { s_level = s_hold >= 0 ? s_hold : (pct < 0 ? 0 : (pct > 100 ? 100 : pct)); }
void ab_lockface_hold_level(int pct) { s_hold = pct; if (pct >= 0) { s_level = pct; } }
int ab_lockface_level(void) { return s_level; }
void ab_lockface_debug_at(uint32_t t_ms, uint32_t mood_ms, int level)
{
    s_level = s_hold = level < 0 ? 0 : level;   /* level < 0: no mic, and -level = ms since a blink started */
    if (!s_canvas) { return; }
    if (s_is_pet) { ab_petface_debug_at(s_canvas, t_ms, mood_ms, level < 0 ? -level : -1); return; }
    if (s_be && s_be->debug_at) { s_be->debug_at(s_canvas, t_ms, mood_ms, level); }
}

void ab_lockface_play(ab_anim_t a)
{
    if (!s_canvas) { return; }   /* only while the face view is shown */
    if (s_is_pet) { ab_petface_play(s_canvas, a, s_base); return; }
    if (s_be) { s_be->play(s_canvas, a, s_base); return; }
    if (a <= AB_ANIM_IDLE || a >= AB_ANIM_COUNT) { s_cur = NULL; s_hold_ms = 0; }
    else { start_seq(&k_seq[a]); }
    if (s_timer) { s_last_tick = lv_tick_get(); lv_timer_set_period(s_timer, (uint32_t)(s_cur ? s_frame_left_ms : 15)); lv_timer_reset(s_timer); lv_timer_resume(s_timer); }
}

void ab_lockface_set_look(int dx, int dy)
{
    s_ulx = dx; s_uly = dy;
    if (s_is_pet) { return; }   /* the pet does not follow the gaze */
    if (s_be) { if (s_canvas) { s_be->look(s_canvas, dx, dy); } return; }
    draw_eyes();
}

void ab_lockface_destroy(void)
{
    if (s_root && lv_obj_is_valid(s_root)) { lv_obj_delete(s_root); }   /* LV_EVENT_DELETE runs state_reset() */
    else { state_reset(); }
}
