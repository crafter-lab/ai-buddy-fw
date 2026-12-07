/* ai-buddy 0.5.7: Focus + Respiración (see ab_focus_ui.hpp). Project code. */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbFocus"
#include "esp_lib_utils.h"
#include "ab_focus_ui.hpp"
#include "ab_sfx.h"
#include "ab_system.hpp"
#include "ab_i18n.hpp"

LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_digits_150)
LV_FONT_DECLARE(ab_font_digits_64)
LV_FONT_DECLARE(ab_font_hanken_14)

namespace ai_buddy::focus {

enum St : int { SET, PREP, RUN, PAUSE, DONE };
struct Pattern { int name; uint8_t ph[4]; };   /* seconds: inhale, hold, exhale, hold */
static const Pattern kPat[] = { {T_F_P478, {4, 7, 8, 0}}, {T_F_PBOX, {4, 4, 4, 4}}, {T_F_PCOH, {5, 0, 5, 0}} };
static constexpr int kPatN = 3;
static constexpr int kSwipeMin = 70, kTapMax = 20, kStepDeg = 24, kBezelMin = 150;
static constexpr uint32_t kAmber = 0xF59E0B, kText = 0xF5F5F7, kDim = 0x9CA3AF, kTrack = 0x262626;
static constexpr int kR0 = 64, kR1 = 146;      /* breathing circle radius range */

static lv_obj_t *s_root, *s_ring, *s_hd, *s_big, *s_sub, *s_small, *s_minus, *s_plus, *s_go, *s_go_lbl, *s_go2, *s_go2_lbl, *s_chip, *s_chip_lbl, *s_circle;
static lv_timer_t *s_tm;
static int s_mode = FOCUS, s_st = SET, s_min_focus = 25, s_min_breath = 3, s_pat = 0, s_phase = -1, s_breaths;
static uint32_t s_acc_ms, s_since, s_total_ms;
static float s_frac = -1.0f; static uint32_t s_ring_col; static bool s_ticks;
static lv_point_t s_p0; static bool s_drag;
static lv_obj_t *s_foot;                       /* 0.5.9-c: footer line of the sheet-05 screens */
static bool s_wave;                            /* 0.5.9-c: draw the "aviso sonoro" mark on the completed screen */
static float s_ang_last, s_ang_acc, s_ang_total; static bool s_bezel, s_bezel_moved, s_hold_done; static uint32_t s_t0;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
int mode() { return s_mode; }
static uint32_t elapsed() { return s_acc_ms + (s_st == RUN || s_st == PREP ? lv_tick_elaps(s_since) : 0); }
static int cycle_s() { const Pattern &p = kPat[s_pat]; return p.ph[0] + p.ph[1] + p.ph[2] + p.ph[3]; }

static void draw_ring(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    if (s_ticks) {   /* Focus set-up: 60 minute ticks, the chosen minutes lit */
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
        l.width = 4; l.round_start = 1; l.round_end = 1;
        for (int i = 0; i < 60; i++) {
            const int32_t ang = i * 6 - 90;   /* degrees, 12 o'clock first */
            const int32_t s = lv_trigo_sin(ang), c = lv_trigo_cos(ang);
            const int r1 = (i % 5) ? 200 : 192, r2 = 212;
            l.p1.x = 233 + (c * r1 >> LV_TRIGO_SHIFT); l.p1.y = 233 + (s * r1 >> LV_TRIGO_SHIFT);
            l.p2.x = 233 + (c * r2 >> LV_TRIGO_SHIFT); l.p2.y = 233 + (s * r2 >> LV_TRIGO_SHIFT);
            l.color = lv_color_hex(i < s_min_focus ? sys::accent() : 0x333333);
            lv_draw_line(layer, &l);
        }
        return;
    }
    if (s_wave) {   /* sheet 05 "Aviso sonoro": a dot with two arcs on each side, accent */
        lv_draw_arc_dsc_t w; lv_draw_arc_dsc_init(&w);
        w.center.x = 233; w.center.y = 112; w.color = lv_color_hex(sys::accent()); w.rounded = 1;
        w.radius = 4; w.width = 8; w.start_angle = 0; w.end_angle = 360; lv_draw_arc(layer, &w);
        for (int k = 0; k < 2; k++) {
            w.radius = 16 + 11 * k; w.width = 3;
            w.start_angle = 330; w.end_angle = 30; lv_draw_arc(layer, &w);
            w.start_angle = 150; w.end_angle = 210; lv_draw_arc(layer, &w);
        }
    }
    if (s_frac < 0.0f) { return; }
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = 233; d.center.y = 233; d.radius = 212; d.width = 14; d.rounded = 1;
    d.start_angle = 0; d.end_angle = 360; d.color = lv_color_hex(kTrack);
    lv_draw_arc(layer, &d);
    if (s_frac > 0.002f) {
        d.start_angle = 270; d.end_angle = 270 + (int32_t)(s_frac * 360.0f); d.color = lv_color_hex(s_ring_col);
        if (d.end_angle >= 630) { d.end_angle = 629; }
        lv_draw_arc(layer, &d);
    }
}

static lv_obj_t *label(const lv_font_t *f, uint32_t col)
{
    lv_obj_t *l = lv_label_create(s_root);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}
static lv_obj_t *pill(int w, int y, bool filled, lv_obj_t **lbl, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(s_root);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, 52);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(b, 26, 0);
    lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_20, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(filled ? sys::accent() : 0xFFFFFF), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    *lbl = lv_label_create(b);
    lv_obj_set_style_text_font(*lbl, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(*lbl, lv_color_hex(filled ? 0x000000 : kText), 0);
    lv_obj_center(*lbl);
    return b;
}
static lv_obj_t *round_btn(int cx, const char *txt, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(s_root);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 64, 64);
    lv_obj_set_pos(b, cx - 32, 233 - 32 - 10);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0xFFFFFF), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(b, 10);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(b, cb, LV_EVENT_LONG_PRESSED_REPEAT, nullptr);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(kText), 0);
    lv_obj_center(l);
    return b;
}
static void show(lv_obj_t *o, bool on) { if (on) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); } }
static void fmt_mmss(char *b, size_t n, uint32_t ms) { const uint32_t s = (ms + 999) / 1000; snprintf(b, n, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60)); }

static void paint()
{
    if (!s_root) { return; }
    char b[48];
    const bool set = s_st == SET, run = s_st == RUN, pause = s_st == PAUSE, done = s_st == DONE;
    const bool breath = s_mode == BREATH;
    const bool fc = !breath;   /* 0.5.9-c: the Focus screens follow vision sheet 05 (no pills: bezel, tap, hold) */
    show(s_minus, set && breath); show(s_plus, set && breath);
    show(s_go, breath && (set || pause || done)); show(s_go2, breath && pause);
    show(s_foot, fc && done);
    s_wave = fc && done;
    lv_obj_set_style_text_font(s_big, fc ? &ab_font_digits_64 : &ab_font_digits_150, 0);
    lv_obj_set_style_text_color(s_big, lv_color_hex(fc && pause ? 0xD1D5DB : kText), 0);
    lv_obj_set_style_text_font(s_sub, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_sub, lv_color_hex(kText), 0);
    lv_obj_set_style_text_font(s_small, fc ? &ab_font_hanken_14 : &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_small, lv_color_hex(kDim), 0);
    lv_obj_set_style_text_letter_space(s_hd, fc ? 2 : 0, 0);
    show(s_chip, set && breath);
    show(s_circle, breath && (run || pause));
    s_ticks = set && !breath;
    s_frac = -1.0f;
    lv_obj_set_style_text_color(s_hd, lv_color_hex(kDim), 0);
    lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -24);
    lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 58);
    lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 100);
    lv_label_set_text(s_small, "");
    if (set) {
        lv_label_set_text(s_go_lbl, tr(T_F_START));
        lv_obj_align(s_go, LV_ALIGN_TOP_MID, 0, 340);
        if (!breath) {
            lv_label_set_text(s_hd, tr(T_F_ADJ_HD));
            lv_label_set_text_fmt(s_big, "%d:00", s_min_focus);
            lv_label_set_text(s_sub, tr(T_F_RANGE));
            lv_obj_set_style_text_font(s_sub, &ab_font_hanken_16, 0);
            lv_obj_set_style_text_color(s_sub, lv_color_hex(sys::accent()), 0);
            lv_label_set_text(s_small, tr(T_F_ADJ_HINT));
            lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -14);
            lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 44);
            lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 74);
        } else {
            lv_label_set_text(s_hd, tr(T_R_BREATH));
            lv_label_set_text(s_chip_lbl, tr(kPat[s_pat].name));
            lv_label_set_text_fmt(s_big, "%d", s_min_breath);
            lv_label_set_text_fmt(s_sub, tr(T_F_BREATHS_FMT), s_min_breath * 60 / cycle_s());
            lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -10);
            lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 70);
        }
    } else if (s_st == PREP) {
        const uint32_t e = elapsed();
        lv_label_set_text(s_hd, tr(T_R_BREATH));
        lv_label_set_text_fmt(s_big, "%d", 3 - (int)(e / 1000) > 0 ? 3 - (int)(e / 1000) : 1);
        lv_label_set_text(s_sub, tr(T_F_PREP));
        lv_label_set_text(s_small, tr(T_F_PREP_HINT));
    } else if (!breath && (run || pause)) {
        const uint32_t e = elapsed(), left = e < s_total_ms ? s_total_ms - e : 0;
        s_frac = s_total_ms ? (float)left / (float)s_total_ms : 0.0f;
        s_ring_col = pause ? kAmber : sys::accent();
        lv_label_set_text(s_hd, tr(pause ? T_F_PAUSED_HD : T_F_FOCUS_HD));
        lv_obj_set_style_text_color(s_hd, lv_color_hex(pause ? kAmber : sys::accent()), 0);
        fmt_mmss(b, sizeof b, left); lv_label_set_text(s_big, b);
        lv_obj_set_style_text_font(s_sub, &ab_font_hanken_14, 0);
        if (!pause) {
            char t[16]; fmt_mmss(t, sizeof t, s_total_ms);
            lv_label_set_text_fmt(s_sub, tr(T_F_OF_FMT), t);
            lv_obj_set_style_text_color(s_sub, lv_color_hex(kDim), 0);
            lv_label_set_text(s_small, tr(T_F_RUN_HINT));
        } else {
            lv_label_set_text(s_sub, tr(T_F_PAUSE_TAP));
            lv_obj_set_style_text_color(s_sub, lv_color_hex(sys::accent()), 0);
            lv_label_set_text(s_small, tr(T_F_PAUSE_HOLD));
        }
        lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -14);
        lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 46);
        lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 72);
    } else if (breath && (run || pause)) {
        const uint32_t e = elapsed(), left = e < s_total_ms ? s_total_ms - e : 0;
        const Pattern &p = kPat[s_pat];
        const uint32_t cyc = (uint32_t)cycle_s() * 1000u, in = e % cyc;
        int ph = 0; uint32_t t0 = 0;
        while (ph < 3 && in >= t0 + p.ph[ph] * 1000u) { t0 += p.ph[ph] * 1000u; ph++; }
        const uint32_t dur = p.ph[ph] * 1000u, t = in - t0;
        float r = kR0;
        if (ph == 0) { r = kR0 + (kR1 - kR0) * (float)t / (float)dur; }
        else if (ph == 1) { r = kR1; }
        else if (ph == 2) { r = kR1 - (kR1 - kR0) * (float)t / (float)dur; }
        const int d = (int)(2 * r);
        lv_obj_set_size(s_circle, d, d);
        lv_obj_center(s_circle);
        s_frac = s_total_ms ? (float)e / (float)s_total_ms : 0.0f;
        s_ring_col = pause ? kAmber : sys::accent();
        static const int kPh[4] = {T_F_INHALE, T_F_HOLD, T_F_EXHALE, T_F_HOLD};
        fmt_mmss(b, sizeof b, left);
        lv_label_set_text_fmt(s_hd, "%s \xC2\xB7 %s", tr(p.name), b);
        lv_label_set_text_fmt(s_big, "%u", (unsigned)((dur - t + 999) / 1000));
        lv_obj_align(s_big, LV_ALIGN_CENTER, 0, 0);
        lv_label_set_text(s_sub, pause ? tr(T_F_PAUSED) : tr(kPh[ph]));
        lv_obj_align(s_sub, LV_ALIGN_TOP_MID, 0, 396);
        if (pause) {
            lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -44);
            lv_label_set_text(s_go_lbl, tr(T_F_RESUME)); lv_obj_align(s_go, LV_ALIGN_TOP_MID, 0, 298);
            lv_label_set_text(s_go2_lbl, tr(T_F_END)); lv_obj_align(s_go2, LV_ALIGN_TOP_MID, 0, 356);
            lv_label_set_text(s_sub, "");
            lv_label_set_text(s_hd, tr(T_F_PAUSED)); lv_obj_set_style_text_color(s_hd, lv_color_hex(kAmber), 0);
        }
        if (run && ph != s_phase) { ab_sfx_play(ph == 0 ? AB_SFX_BREATH_IN : ph == 2 ? AB_SFX_BREATH_OUT : AB_SFX_BREATH_HOLD); s_phase = ph; }   /* 0.5.8: a soft cue per phase */
        s_breaths = (int)(e / cyc);
    } else if (done) {
        lv_label_set_text(s_go_lbl, tr(T_F_AGAIN));
        lv_obj_align(s_go, LV_ALIGN_TOP_MID, 0, 358);
        lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 92);
        lv_label_set_text(s_hd, tr(T_F_SUMMARY));
        s_frac = 1.0f; s_ring_col = sys::accent();
        if (!breath) {   /* sheet 05 "Aviso sonoro": 00:00, banner, chime note, tap = new session */
            lv_label_set_text(s_hd, "");
            lv_label_set_text(s_big, "00:00");
            lv_label_set_text(s_sub, tr(T_F_DONE_BANG));
            lv_obj_set_style_text_font(s_sub, &ab_font_hanken_16, 0);
            lv_obj_set_style_text_color(s_sub, lv_color_hex(sys::accent()), 0);
            lv_label_set_text(s_small, tr(T_F_DONE_SND));
            lv_label_set_text(s_foot, tr(T_F_NEW_TAP));
            lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -10);
            lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 48);
            lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 76);
            lv_obj_align(s_foot, LV_ALIGN_CENTER, 0, 100);
        } else {
            lv_label_set_text_fmt(s_big, "%d", s_breaths);
            lv_label_set_text(s_sub, tr(T_F_WELL_DONE));
            fmt_mmss(b, sizeof b, s_acc_ms);
            lv_label_set_text_fmt(s_small, tr(T_F_BREATH_SUM_FMT), b, tr(kPat[s_pat].name));
        }
    }
    lv_obj_invalidate(s_ring);
}

static void finish()
{
    s_acc_ms = elapsed() < s_total_ms ? elapsed() : s_total_ms;
    if (s_mode == BREATH) { s_breaths = (int)(s_acc_ms / ((uint32_t)cycle_s() * 1000u)); }
    s_st = DONE;
    ab_sfx_play(AB_SFX_FOCUS_END);   /* 0.5.8: the 00:00 chime */
    ESP_UTILS_LOGI("focus: %s done (%u s)", s_mode == BREATH ? "breathing" : "focus", (unsigned)(s_acc_ms / 1000));
    if (!visible()) { open(s_mode); return; }   /* a Focus that ends in the background comes back to say so */
    paint();
}

static void tick_cb(lv_timer_t *)
{
    if (s_drag && !s_hold_done && s_mode == FOCUS && s_st == PAUSE && lv_tick_elaps(s_t0) >= 1000) {   /* sheet 05: hold 1 s while paused = restart at the set time */
        s_hold_done = true; s_st = SET; s_acc_ms = 0; ab_sfx_play(AB_SFX_BACK); paint(); return;
    }
    if (s_st == PREP && elapsed() >= 3000) { s_st = RUN; s_acc_ms = 0; s_since = lv_tick_get(); s_phase = -1; }
    if (s_st == RUN && elapsed() >= s_total_ms) { finish(); return; }
    if (visible() && (s_st == RUN || s_st == PREP)) { paint(); }
}

static void start()
{
    s_total_ms = (uint32_t)(s_mode == BREATH ? s_min_breath : s_min_focus) * 60000u;
    s_acc_ms = 0; s_since = lv_tick_get(); s_phase = -1; s_breaths = 0;
    s_st = s_mode == BREATH ? PREP : RUN;
    ab_sfx_play(AB_SFX_CONFIRM);
    ESP_UTILS_LOGI("focus: start %s %u min", s_mode == BREATH ? "breathing" : "focus", (unsigned)(s_total_ms / 60000));
    paint();
}
static void toggle_pause()
{
    if (s_st == RUN) { s_acc_ms = elapsed(); s_st = PAUSE; ab_sfx_play(AB_SFX_TICK); paint(); }
    else if (s_st == PAUSE) { s_since = lv_tick_get(); s_st = RUN; ab_sfx_play(AB_SFX_TICK); paint(); }
}
static void step(int d)
{
    if (s_mode == FOCUS) { s_min_focus = s_min_focus + d < 1 ? 1 : s_min_focus + d > 60 ? 60 : s_min_focus + d; }
    else { s_min_breath = s_min_breath + d < 1 ? 1 : s_min_breath + d > 5 ? 5 : s_min_breath + d; }
    ab_sfx_play(AB_SFX_TICK);
    paint();
}

void on_gesture(int dx, int dy, int dt_ms)
{
    (void)dt_ms;
    if (!visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (dy >= kSwipeMin && ay > ax) { hide(); }
    else if (ax < kTapMax && ay < kTapMax) {   /* tap on the dial */
        if (s_mode == FOCUS) {
            if (s_st == SET) { start(); } else if (s_st == DONE) { s_st = SET; paint(); } else { toggle_pause(); }
        } else { toggle_pause(); }
    }
}
static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - 233), (float)(p.x - 233)) * 180.0f / 3.14159265f; }
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; step(+1); }    /* clockwise = longer */
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; step(-1); }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_drag = true; s_t0 = lv_tick_get(); s_hold_done = false;
        const int rx = p.x - 233, ry = p.y - 233;
        s_bezel = s_st == SET && s_mode == FOCUS && (rx * rx + ry * ry) >= kBezelMin * kBezelMin;   /* sheet 05: 24 degrees of the bezel = 1 min */
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
        return;
    }
    if (!s_drag) { return; }
    if (code == LV_EVENT_PRESSING) { if (s_bezel) { bezel_track(p); } return; }
    s_drag = false;
    if (s_hold_done) { return; }
    if (s_bezel) {
        bezel_track(p);
        const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
        if (s_bezel_moved || std::fabs(s_ang_total) >= kStepDeg * 0.5f || dx * dx + dy * dy >= kTapMax * kTapMax) { return; }
    }
    on_gesture(p.x - s_p0.x, p.y - s_p0.y, 0);
}

void init()
{
    if (s_root) { return; }
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_ring = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_ring);
    lv_obj_set_size(s_ring, 466, 466);
    lv_obj_remove_flag(s_ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_ring, draw_ring, LV_EVENT_DRAW_MAIN_END, nullptr);

    s_circle = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_circle);
    lv_obj_remove_flag(s_circle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_circle, LV_OPA_30, 0);
    lv_obj_set_style_border_width(s_circle, 3, 0);
    lv_obj_set_size(s_circle, 2 * kR0, 2 * kR0);
    lv_obj_center(s_circle);

    s_hd = label(&ab_font_hanken_16, kDim);
    lv_obj_align(s_hd, LV_ALIGN_TOP_MID, 0, 62);
    s_big = label(&ab_font_digits_150, kText);
    s_sub = label(&ab_font_hanken_30, kText);
    s_small = label(&ab_font_hanken_16, kDim);
    s_foot = label(&ab_font_hanken_14, kText);

    s_minus = round_btn(92, "-", [](lv_event_t *) { step(-1); });
    s_plus = round_btn(374, "+", [](lv_event_t *) { step(1); });
    s_go = pill(200, 340, true, &s_go_lbl, [](lv_event_t *) {
        if (s_st == SET) { start(); } else if (s_st == PAUSE) { toggle_pause(); } else if (s_st == DONE) { s_st = SET; paint(); }
    });
    s_go2 = pill(160, 378, false, &s_go2_lbl, [](lv_event_t *) { if (s_st == PAUSE) { finish(); } });
    s_chip = pill(220, 100, false, &s_chip_lbl, [](lv_event_t *) { s_pat = (s_pat + 1) % kPatN; ab_sfx_play(AB_SFX_TICK); paint(); });
    lv_obj_set_height(s_chip, 44);
    lv_obj_set_style_text_font(s_chip_lbl, &ab_font_hanken_16, 0);

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_tm = lv_timer_create(tick_cb, 100, nullptr);
}

void open(int mode)
{
    if (!s_root) { return; }
    if (mode != s_mode && (s_st == RUN || s_st == PAUSE || s_st == PREP)) {
        mode = s_mode;   /* one session at a time: reopening shows the running one */
    } else if (mode != s_mode || s_st == DONE) {
        if (s_st != DONE || mode != s_mode) { s_st = SET; }
    }
    s_mode = mode;
    lv_obj_set_style_bg_color(s_go, lv_color_hex(sys::accent()), 0);
    lv_obj_set_style_bg_color(s_circle, lv_color_hex(sys::accent()), 0);
    lv_obj_set_style_border_color(s_circle, lv_color_hex(sys::accent()), 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
    ESP_UTILS_LOGI("focus: open %s", mode == BREATH ? "breathing" : "focus");
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    if (s_mode == BREATH && (s_st == RUN || s_st == PREP || s_st == PAUSE)) { s_st = SET; }   /* breathing needs the screen */
    if (s_st == DONE) { s_st = SET; }
}

bool quick_info(int *st, uint32_t *left_ms, uint32_t *total_ms)
{
    if (s_mode == BREATH && s_st != SET) { *st = 0; *left_ms = (uint32_t)s_min_focus * 60000u; *total_ms = *left_ms; return false; }   /* a breathing session owns the module */
    if (s_st == RUN || s_st == PAUSE) {
        const uint32_t e = elapsed();
        *st = s_st == RUN ? 1 : 2; *total_ms = s_total_ms; *left_ms = e < s_total_ms ? s_total_ms - e : 0;
        return true;
    }
    *st = s_st == DONE && s_mode == FOCUS ? 3 : 0;
    *total_ms = (uint32_t)s_min_focus * 60000u; *left_ms = *st == 3 ? 0 : *total_ms;
    return s_st == DONE && s_mode == FOCUS;
}
void quick_toggle()
{
    if (s_mode == BREATH && s_st != SET) { return; }
    if (s_st == RUN || s_st == PAUSE) { toggle_pause(); return; }
    if (s_st == DONE) { s_st = SET; return; }
    s_mode = FOCUS; start();
}

void on_boot() { if (s_st == RUN || s_st == PAUSE) { toggle_pause(); } else if (s_st == SET) { start(); } }

void apply_remote(int mins, bool active)
{
    if (mins >= 1 && mins <= 60) { s_min_focus = mins; }
    s_mode = FOCUS;
    if (active) {
        if (s_st != RUN) { start(); }
    } else if (s_st == RUN || s_st == PAUSE || s_st == DONE) {
        s_st = SET; s_acc_ms = 0;
        if (visible()) { paint(); }
    } else if (visible()) {
        paint();
    }
}
void get_state(int *mins, bool *active)
{
    if (mins) { *mins = s_min_focus; }
    if (active) { *active = (s_mode == FOCUS && s_st == RUN); }
}

void sim_minutes(int m) { if (s_mode == FOCUS) { s_min_focus = m; } else { s_min_breath = m; } paint(); }
void sim_start() { if (s_st == SET) { start(); } }
void sim_skip(uint32_t ms)
{
    if (s_st == RUN || s_st == PREP) { s_since -= ms; }   /* lv_tick arithmetic wraps cleanly */
    else if (s_st == PAUSE) { s_acc_ms += ms; }
    paint();
}
void sim_pattern(int p) { s_pat = ((p % kPatN) + kPatN) % kPatN; paint(); }

} // namespace ai_buddy::focus
