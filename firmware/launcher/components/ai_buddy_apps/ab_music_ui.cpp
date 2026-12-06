/* Música: round player screen on lv_layer_sys. Tap ⏮ ⏯ ⏭, swipe left/right = previous/next, swipe down = close (keeps playing). */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_music.h"
#include "ab_music_ui.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_xz.h"

LV_FONT_DECLARE(ab_font_digits_64)
LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::music {

static constexpr int kSwipeMin = 70;
static lv_obj_t *s_hd;
static lv_obj_t *s_root, *s_arc, *s_title, *s_by, *s_time, *s_play_lbl, *s_play, *s_msg, *s_bars[5];
static lv_timer_t *s_poll, *s_vol_save;
static uint32_t s_vol_shown_at;   /* 0.5.7: volume readout in the message line for 1.5 s after - / + */
static lv_point_t s_p0; static uint32_t s_t0; static bool s_drag;
/* 0.5.9-c, sheet 07 "Volumen": a bezel turn (24 degrees = 5 %) shows a tick ring with the level for 1.5 s */
static lv_obj_t *s_vol, *s_vol_ticks, *s_vol_num, *s_vol_pct, *s_vol_hd, *s_vol_sub, *s_vol_lim;
static float s_ang_last, s_ang_acc, s_ang_total; static bool s_bezel, s_bezel_moved;
static constexpr int kStepDeg = 24, kBezelMin = 150, kTicks = 45;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

static void refresh()
{
    const int i = ab_music_current();
    const ab_tune_t *t = ab_music_tune(i);
    const int len = ab_music_tune_ms(i), pos = ab_music_pos_ms();
    const bool on = ab_music_playing();
    static const int kTitle[] = {T_M_ODE, T_M_ELISE, T_M_STAR, T_M_ARP};
    static const int kBy[] = {-1, -1, T_M_TRAD, -2};   /* -1 composer name, -2 project name: not translated */
    lv_label_set_text(s_title, tr(kTitle[i % 4]));
    lv_label_set_text(s_by, kBy[i % 4] > 0 ? tr(kBy[i % 4]) : t->by);
    lv_label_set_text_fmt(s_time, "%d:%02d / %d:%02d", pos / 60000, pos / 1000 % 60, len / 60000, len / 1000 % 60);
    lv_bar_set_value(s_arc, len ? (int)(1000LL * pos / len) : 0, LV_ANIM_OFF);
    lv_label_set_text(s_play_lbl, on ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    const int e = ab_music_error();
    const bool vol_on = s_vol_shown_at && lv_tick_elaps(s_vol_shown_at) < 1500;
    if (vol_on) {
        lv_label_set_text_fmt(s_vol_num, "%d", ab_xz_volume());
        lv_obj_remove_flag(s_vol, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_vol_ticks);
    } else { lv_obj_add_flag(s_vol, LV_OBJ_FLAG_HIDDEN); }
    if (vol_on) {
        lv_label_set_text(s_msg, "");
    } else if (ab_music_voice_paused()) {   /* 0.5.7: xiaozhi has the speaker; the tune resumes by itself afterwards */
        lv_label_set_text(s_msg, tr(T_M_VOICE_PAUSE));
        lv_obj_set_style_text_color(s_msg, lv_color_hex(0xFCD34D), 0);
    } else {
        lv_label_set_text(s_msg, e == 1 ? tr(T_M_VOICE_BUSY) : e == 2 ? tr(T_M_NO_SPEAKER) : "");
        lv_obj_set_style_text_color(s_msg, lv_color_hex(0xFCA5A5), 0);
    }
    /* tiny level meter: procedural, follows the beat while playing */
    const uint32_t k = lv_tick_get() / 90;
    for (int b = 0; b < 5; b++) {
        const int h = on ? 8 + (int)((k * (b * 7 + 3) + b * 13) % 26) : 6;
        lv_obj_set_height(s_bars[b], h); lv_obj_set_y(s_bars[b], 324 - h);
    }
}

static lv_obj_t *button(int cx, int cy, int d, const char *sym, bool filled, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(s_root);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, d, d);
    lv_obj_set_pos(b, cx - d / 2, cy - d / 2);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_20, 0);
    lv_obj_set_style_bg_color(b, filled ? lv_color_hex(sys::accent()) : lv_color_hex(0xFFFFFF), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, sym);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(l, filled ? lv_color_hex(0x000000) : lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(l);
    if (filled) { s_play_lbl = l; s_play = b; }
    return b;
}

void toggle() { ab_music_toggle(); if (visible()) { refresh(); } }

/* 0.5.7: volume - / + (5 % steps, 10..100 like Ajustes > Sonido); live at once, saved 1 s after the last press */
void volume_step(int dir)
{
    int v = ab_xz_volume() + (dir < 0 ? -5 : 5);
    v = v < 10 ? 10 : v > 100 ? 100 : v;
    ab_xz_set_volume(v);
    s_vol_shown_at = lv_tick_get(); if (!s_vol_shown_at) { s_vol_shown_at = 1; }
    if (s_vol_save) { lv_timer_reset(s_vol_save); }
    else {
        s_vol_save = lv_timer_create([](lv_timer_t *t) { lv_timer_delete(t); s_vol_save = nullptr; if (!sys::set_volume(ab_xz_volume())) { ESP_UTILS_LOGW("music: volume not saved"); } }, 1000, nullptr);
    }
    if (visible()) { refresh(); }
}
static void draw_vol_ticks(lv_event_t *e)   /* 45 ticks over 270 degrees from 7:30 o'clock, the level lit in the accent */
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
    l.width = 4; l.round_start = 1; l.round_end = 1;
    const int lit = ab_xz_volume() * kTicks / 100;
    for (int i = 0; i < kTicks; i++) {
        const int32_t ang = 135 + i * 6;
        const int32_t sn = lv_trigo_sin(ang), cs = lv_trigo_cos(ang);
        const int r1 = (i == lit - 1) ? 188 : 196, r2 = 212;
        l.p1.x = 233 + (cs * r1 >> LV_TRIGO_SHIFT); l.p1.y = 233 + (sn * r1 >> LV_TRIGO_SHIFT);
        l.p2.x = 233 + (cs * r2 >> LV_TRIGO_SHIFT); l.p2.y = 233 + (sn * r2 >> LV_TRIGO_SHIFT);
        l.color = lv_color_hex(i < lit ? sys::accent() : 0x333333);
        lv_draw_line(layer, &l);
    }
}
static lv_obj_t *vlabel(const lv_font_t *f, uint32_t col)
{
    lv_obj_t *l = lv_label_create(s_vol);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}
static void build_vol()
{
    s_vol = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_vol);
    lv_obj_set_size(s_vol, 466, 466);
    lv_obj_set_style_bg_color(s_vol, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_vol, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_vol, LV_OBJ_FLAG_CLICKABLE);
    s_vol_ticks = lv_obj_create(s_vol);
    lv_obj_remove_style_all(s_vol_ticks);
    lv_obj_set_size(s_vol_ticks, 466, 466);
    lv_obj_remove_flag(s_vol_ticks, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_vol_ticks, draw_vol_ticks, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_vol_hd = vlabel(&ab_font_hanken_14, 0x9CA3AF);
    lv_obj_set_style_text_letter_space(s_vol_hd, 2, 0);
    lv_label_set_text(s_vol_hd, tr(T_M_VOL_HD));
    lv_obj_align(s_vol_hd, LV_ALIGN_TOP_MID, 0, 150);
    s_vol_num = vlabel(&ab_font_digits_64, 0xFFFFFF);
    lv_label_set_text(s_vol_num, "70");
    lv_obj_align(s_vol_num, LV_ALIGN_CENTER, -22, -6);
    s_vol_pct = vlabel(&ab_font_hanken_30, 0xFFFFFF);
    lv_label_set_text(s_vol_pct, "%");
    lv_obj_align_to(s_vol_pct, s_vol_num, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -8);
    s_vol_sub = vlabel(&ab_font_hanken_14, 0x9CA3AF);
    lv_label_set_text(s_vol_sub, tr(T_M_VOL_SUB));
    lv_obj_align(s_vol_sub, LV_ALIGN_CENTER, 0, 52);
    s_vol_lim = vlabel(&ab_font_hanken_14, 0x6B7280);
    lv_label_set_text_fmt(s_vol_lim, "%s %%", tr(T_M_VOL_LIM));
    lv_obj_align(s_vol_lim, LV_ALIGN_CENTER, 0, 104);
    lv_obj_add_flag(s_vol, LV_OBJ_FLAG_HIDDEN);
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    ESP_UTILS_LOGI("music: closed (%s)", ab_music_playing() ? "still playing" : "paused");
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    (void)dt_ms;
    if (dy >= kSwipeMin && ay > ax) { hide(); }
    else if (ax >= kSwipeMin && ax > ay) { ab_music_next(dx < 0 ? 1 : -1); refresh(); }
}

static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - 233), (float)(p.x - 233)) * 180.0f / 3.14159265f; }
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; volume_step(+1); }    /* clockwise = louder */
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; volume_step(-1); }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_t0 = lv_tick_get(); s_drag = true;
        const int rx = p.x - 233, ry = p.y - 233;
        s_bezel = (rx * rx + ry * ry) >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
        return;
    }
    if (!s_drag) { return; }
    if (code == LV_EVENT_PRESSING) { if (s_bezel) { bezel_track(p); } return; }
    s_drag = false;
    if (s_bezel) { bezel_track(p); if (s_bezel_moved) { return; } }   /* a turn is not a swipe; a straight swipe from the rim still is */
    on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(s_t0));
}

void init()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_arc = lv_bar_create(s_root);   /* progress (LV_USE_ARC is off to keep the image small) */
    lv_obj_set_size(s_arc, 200, 6);
    lv_obj_set_pos(s_arc, 133, 336);
    lv_bar_set_range(s_arc, 0, 1000);
    lv_obj_set_style_radius(s_arc, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(s_arc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_arc, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_arc, lv_color_hex(0x262626), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_arc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_arc, lv_color_hex(sys::accent()), LV_PART_INDICATOR);
    lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *hd = lv_label_create(s_root);
    s_hd = hd; lv_label_set_text(hd, tr(T_M_TITLE));
    lv_obj_set_style_text_font(hd, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(hd, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(hd, LV_ALIGN_TOP_MID, 0, 64);

    s_title = lv_label_create(s_root);
    lv_obj_set_width(s_title, 330);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_title, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 112);

    s_by = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_by, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_by, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(s_by, LV_ALIGN_TOP_MID, 0, 156);

    button(126, 240, 72, LV_SYMBOL_PREV, false, [](lv_event_t *) { ab_music_next(-1); refresh(); });
    button(233, 240, 104, LV_SYMBOL_PLAY, true, [](lv_event_t *) { toggle(); });
    button(340, 240, 72, LV_SYMBOL_NEXT, false, [](lv_event_t *) { ab_music_next(1); refresh(); });

    for (int b = 0; b < 5; b++) {
        s_bars[b] = lv_obj_create(s_root);
        lv_obj_remove_style_all(s_bars[b]);
        lv_obj_set_style_bg_opa(s_bars[b], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_bars[b], lv_color_hex(sys::accent()), 0);
        lv_obj_set_style_radius(s_bars[b], 3, 0);
        lv_obj_set_size(s_bars[b], 8, 6);
        lv_obj_set_pos(s_bars[b], 233 - 34 + b * 14, 318);
    }


    s_time = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_time, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_time, lv_color_hex(0xF5F5F7), 0);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 350);

    s_msg = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_msg, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(0xFCA5A5), 0);
    lv_obj_align(s_msg, LV_ALIGN_TOP_MID, 0, 378);
    lv_label_set_text(s_msg, "");

    build_vol();
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_poll = lv_timer_create([](lv_timer_t *) { if (visible()) { refresh(); } }, 200, nullptr);
}

void open()
{
    if (!s_root) { return; }
    /* accent may have changed in Ajustes since boot */
    lv_obj_set_style_bg_color(s_arc, lv_color_hex(sys::accent()), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_play, lv_color_hex(sys::accent()), 0);
    for (int b = 0; b < 5; b++) { lv_obj_set_style_bg_color(s_bars[b], lv_color_hex(sys::accent()), 0); }
    lv_label_set_text(s_hd, tr(T_M_TITLE));
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    refresh();
    ESP_UTILS_LOGI("music: open");
}

} // namespace ai_buddy::music
