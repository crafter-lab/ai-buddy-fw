/* ai-buddy 0.5.7: PWR long-press menu (see ab_power_menu.hpp). Project code. */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbPower"
#include "esp_lib_utils.h"
#include "ab_power_menu.hpp"
#include "ab_music.h"
#include "ab_music_ui.hpp"
#include "ab_escuchar.h"
#include "ab_voice.hpp"
#include "ab_pwr_sense.h"
#include "ab_sfx.h"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#ifndef AB_QEMU
#include "esp_sleep.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "bsp/esp-bsp.h"
#endif

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::power {

static constexpr uint32_t kRed = 0xF87171, kText = 0xF5F5F7, kDim = 0x9CA3AF, kAmber = 0xF59E0B, kTrack = 0x262626;
static constexpr int kStepDeg = 24, kCx = 233, kCy = 215, kRingMin = 150, kStops = 3;
static lv_obj_t *s_root, *s_menu, *s_busy, *s_busy_lbl, *s_busy_hint, *s_busy_cut, *s_busy_ic, *s_busy_arc;
static lv_obj_t *s_circle, *s_icon, *s_dots[kStops], *s_hd, *s_label, *s_hint;
static lv_timer_t *s_idle_tm, *s_step_tm;
static int s_action = -1, s_wait_ms, s_sel;
static int s_spin;
static lv_point_t s_p0; static bool s_drag, s_bezel, s_moved; static float s_acc, s_last, s_total;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
static uint32_t stop_col(int i) { return i == 0 ? kRed : i == 1 ? sys::accent() : kDim; }

/* icons drawn with primitives (no Montserrat POWER glyph in the subset): 0 power (open ring + bar), 1 restart (arc + arrow head), 2 cancel (X) */
static void draw_icon_at(lv_layer_t *layer, int kind, int cx, int cy, int r, uint32_t col, int w)
{
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = cx; d.center.y = cy; d.radius = r; d.width = w; d.rounded = 1; d.color = lv_color_hex(col);
    lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
    l.color = lv_color_hex(col); l.width = w; l.round_start = 1; l.round_end = 1;
    if (kind == 0) {
        d.start_angle = 300; d.end_angle = 240; lv_draw_arc(layer, &d);
        l.p1.x = cx; l.p1.y = cy - r - 4; l.p2.x = cx; l.p2.y = cy - r / 4;
        lv_draw_line(layer, &l);
    } else if (kind == 1) {
        d.start_angle = 40; d.end_angle = 330; lv_draw_arc(layer, &d);
        lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t);
        t.color = lv_color_hex(col); t.opa = LV_OPA_COVER;
        const int ax = cx + (r * 77) / 100, ay = cy + (r * 64) / 100;   /* arc end at 40 deg */
        t.p[0].x = ax + 2; t.p[0].y = ay - 14; t.p[1].x = ax - 14; t.p[1].y = ay + 8; t.p[2].x = ax + 14; t.p[2].y = ay + 12;
        lv_draw_triangle(layer, &t);
    } else {
        const int k = r * 7 / 10;
        l.p1.x = cx - k; l.p1.y = cy - k; l.p2.x = cx + k; l.p2.y = cy + k; lv_draw_line(layer, &l);
        l.p1.x = cx + k; l.p1.y = cy - k; l.p2.x = cx - k; l.p2.y = cy + k; lv_draw_line(layer, &l);
    }
}
static void draw_sel_icon(lv_event_t *e)
{
    lv_area_t a; lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    draw_icon_at(lv_event_get_layer(e), s_sel, (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2 + 2, 30, stop_col(s_sel), 6);
}
static void draw_busy_icon(lv_event_t *e)
{
    lv_area_t a; lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    draw_icon_at(lv_event_get_layer(e), s_action == 1 ? 1 : 0, (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2 + 2, 22, s_action == 1 ? sys::accent() : kRed, 5);
}
static void draw_busy_arc(lv_event_t *e)   /* sheet 04 "Apagando limpio" / "Reiniciando": a 3/4 ring that turns */
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = 233; d.center.y = 233; d.radius = 210; d.width = 10; d.rounded = 1;
    d.start_angle = 0; d.end_angle = 360; d.color = lv_color_hex(kTrack);
    lv_draw_arc(layer, &d);
    d.start_angle = (s_spin) % 360; d.end_angle = (s_spin + 250) % 360; d.color = lv_color_hex(s_action == 1 ? sys::accent() : kRed);
    lv_draw_arc(layer, &d);
}

static lv_obj_t *mk_label(lv_obj_t *p, const lv_font_t *f, uint32_t col)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

static void paint()
{
    if (!s_menu) { return; }
    const uint32_t col = stop_col(s_sel);
    lv_obj_set_style_border_color(s_circle, lv_color_hex(col), 0);
    lv_obj_invalidate(s_icon);
    lv_label_set_text(s_label, tr(s_sel == 0 ? T_PW_OFF : s_sel == 1 ? T_PW_RESTART : T_CANCEL));
    lv_label_set_text_fmt(s_hint, tr(T_PW_SEL_FMT), s_sel + 1, kStops);
    lv_obj_align(s_label, LV_ALIGN_TOP_MID, 0, 322);
    lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 358);
    for (int i = 0; i < kStops; i++) {   /* the three stops sit on the upper rim, 24 degrees apart; the selected one is lit */
        const float ang = (-90.0f + (i - 1) * kStepDeg) * 3.14159265f / 180.0f;
        const int sz = i == s_sel ? 10 : 6;
        lv_obj_set_size(s_dots[i], sz, sz);
        lv_obj_set_pos(s_dots[i], 233 + (int)(206 * cosf(ang)) - sz / 2, 233 + (int)(206 * sinf(ang)) - sz / 2);
        lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == s_sel ? col : 0x4B5563), 0);
    }
}

static void select(int d)
{
    const int n = s_sel + d;
    if (n < 0 || n >= kStops) { return; }   /* stop at the ends (tope) */
    s_sel = n;
    ab_sfx_play(AB_SFX_TICK);
    lv_display_trigger_activity(nullptr);
    paint();
}
static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - 233), (float)(p.x - 233)) * 180.0f / 3.14159265f; }
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_last = a; s_acc += d; s_total += d;
    while (s_acc >= kStepDeg) { s_acc -= kStepDeg; s_moved = true; select(+1); }     /* clockwise = next */
    while (s_acc <= -kStepDeg) { s_acc += kStepDeg; s_moved = true; select(-1); }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in || s_action >= 0) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_drag = true; s_moved = false; s_acc = s_total = 0; s_last = angle_of(p);
        const int rx = p.x - 233, ry = p.y - 233;
        s_bezel = (rx * rx + ry * ry) >= kRingMin * kRingMin;
    } else if (code == LV_EVENT_PRESSING && s_bezel && s_drag) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED && s_drag) {
        s_drag = false;
        if (s_bezel) { bezel_track(p); }
        const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
        if (s_moved || std::abs(s_total) >= kStepDeg * 0.5f || dx * dx + dy * dy >= 20 * 20) { return; }   /* a turn or a swipe, not a tap */
        choose(s_sel);                                                                                      /* tap = the selected stop */
    }
}

static void build()
{
    lv_obj_clean(s_root);
    s_menu = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_menu);
    lv_obj_set_size(s_menu, 466, 466);
    lv_obj_remove_flag(s_menu, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_menu, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < kStops; i++) {
        s_dots[i] = lv_obj_create(s_menu);
        lv_obj_remove_style_all(s_dots[i]);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_dots[i], LV_OBJ_FLAG_CLICKABLE);
    }
    s_hd = mk_label(s_menu, &ab_font_hanken_14, kAmber);
    lv_obj_set_style_text_letter_space(s_hd, 2, 0);
    lv_label_set_text(s_hd, tr(T_PW_HD));
    lv_obj_align(s_hd, LV_ALIGN_TOP_MID, 0, 92);
    s_circle = lv_obj_create(s_menu);
    lv_obj_remove_style_all(s_circle);
    lv_obj_set_size(s_circle, 190, 190);
    lv_obj_set_pos(s_circle, kCx - 95, kCy - 95 + 8);
    lv_obj_set_style_radius(s_circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_circle, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(s_circle, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_circle, 4, 0);
    lv_obj_remove_flag(s_circle, LV_OBJ_FLAG_CLICKABLE);
    s_icon = lv_obj_create(s_circle);
    lv_obj_remove_style_all(s_icon);
    lv_obj_set_size(s_icon, 100, 100);
    lv_obj_center(s_icon);
    lv_obj_remove_flag(s_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_icon, draw_sel_icon, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_label = mk_label(s_menu, &ab_font_hanken_22, kText);
    s_hint = mk_label(s_menu, &ab_font_hanken_14, kDim);

    s_busy = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_busy);
    lv_obj_set_size(s_busy, 466, 466);
    lv_obj_remove_flag(s_busy, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_busy, LV_OBJ_FLAG_HIDDEN);
    s_busy_arc = lv_obj_create(s_busy);
    lv_obj_remove_style_all(s_busy_arc);
    lv_obj_set_size(s_busy_arc, 466, 466);
    lv_obj_remove_flag(s_busy_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_busy_arc, draw_busy_arc, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_busy_ic = lv_obj_create(s_busy);
    lv_obj_remove_style_all(s_busy_ic);
    lv_obj_set_size(s_busy_ic, 80, 80);
    lv_obj_align(s_busy_ic, LV_ALIGN_TOP_MID, 0, 104);
    lv_obj_remove_flag(s_busy_ic, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_busy_ic, draw_busy_icon, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_busy_lbl = mk_label(s_busy, &ab_font_hanken_30, kText);
    lv_obj_align(s_busy_lbl, LV_ALIGN_CENTER, 0, 10);
    s_busy_hint = mk_label(s_busy, &ab_font_hanken_14, kDim);
    lv_obj_set_width(s_busy_hint, 280);
    lv_label_set_long_mode(s_busy_hint, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_busy_hint, LV_ALIGN_CENTER, 0, 62);
    s_busy_cut = mk_label(s_busy, &ab_font_hanken_14, kRed);
    lv_label_set_text(s_busy_cut, tr(T_PW_CUT));
    lv_obj_align(s_busy_cut, LV_ALIGN_CENTER, 0, 96);
    paint();
}

void init()
{
    if (s_root) { return; }
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);   /* swallow touches under the menu */
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

void close()
{
    if (!visible() || s_action >= 0) { return; }   /* a shutdown in progress cannot be cancelled */
    if (s_idle_tm) { lv_timer_delete(s_idle_tm); s_idle_tm = nullptr; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    ESP_UTILS_LOGI("power menu: closed");
}

void open()
{
    if (!s_root || s_action >= 0) { return; }
    s_sel = 0;
    build();   /* rebuilt each time: language and accent follow Ajustes */
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    if (s_idle_tm) { lv_timer_delete(s_idle_tm); }
    s_idle_tm = lv_timer_create([](lv_timer_t *t) {
        if (lv_display_get_inactive_time(nullptr) >= 8000) { lv_timer_delete(t); s_idle_tm = nullptr; close(); }
    }, 500, nullptr);
    lv_display_trigger_activity(nullptr);
    ESP_UTILS_LOGI("power menu: open");
}

static void finish()
{
    const bool off = s_action == 0;
    ESP_UTILS_LOGW("power: %s now", off ? "deep sleep" : "restart");
#ifdef AB_QEMU
    (void)off;   /* the simulator has nothing to power off: the frame was shown, close the menu */
    s_action = -1;
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
#else
    if (!off) { esp_restart(); }
    const int idle = ab_pwr_sense_idle();
    if (idle < 0) {   /* polarity never learned: sleeping could not be woken by PWR, stay on and say so */
        lv_label_set_text(s_busy_hint, tr(T_PW_NO_SLEEP));
        s_action = -1;
        return;
    }
    bsp_display_brightness_set(0);
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_3, idle ? 0 : 1);
    esp_deep_sleep_start();
#endif
}

static void step_cb(lv_timer_t *t)
{
    /* wait (max 6 s) for Escuchar to close its session so the queue on LittleFS is consistent */
    ab_esc_info_t in; ab_escuchar_info(&in);
    s_wait_ms += 200;
    s_spin = (s_spin + 36) % 360;
    lv_obj_invalidate(s_busy_arc);
    if (in.state != AB_ESC_IDLE && s_wait_ms < 6000) { return; }
    if (s_wait_ms < 1200) { return; }   /* keep the frame up long enough to be read */
    lv_timer_delete(t); s_step_tm = nullptr;
    finish();
}

void sim_select(int sel) { if (visible() && sel >= 0 && sel < kStops) { s_sel = sel; paint(); } }

void choose(int i)
{
    if (!visible() || s_action >= 0) { return; }
    if (i == 2 || i < 0 || i > 2) { ab_sfx_play(AB_SFX_BACK); close(); return; }
    s_action = i;
    if (s_idle_tm) { lv_timer_delete(s_idle_tm); s_idle_tm = nullptr; }
    ESP_UTILS_LOGI("power menu: %s", i == 0 ? "apagar" : "reiniciar");
    lv_obj_add_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_busy, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(s_busy_ic);
    lv_label_set_text(s_busy_lbl, tr(i == 0 ? T_PW_OFFING : T_PW_RESTARTING));
    lv_label_set_text(s_busy_hint, tr(T_PW_SAVING));
    if (ab_escuchar_recording()) { ab_escuchar_stop("power"); }
    ab_music_stop();
    music::hide();
    voice::stop();
    s_wait_ms = 0;
    s_step_tm = lv_timer_create(step_cb, 200, nullptr);
}

} // namespace ai_buddy::power
