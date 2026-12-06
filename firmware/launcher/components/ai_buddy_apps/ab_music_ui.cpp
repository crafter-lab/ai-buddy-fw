/* Música: round player screen on lv_layer_sys. Tap ⏮ ⏯ ⏭, swipe left/right = previous/next, swipe down = close (keeps playing). */
#include <cstdio>
#include <cstdlib>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_music.h"
#include "ab_music_ui.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_xz.h"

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
    if (s_vol_shown_at && lv_tick_elaps(s_vol_shown_at) < 1500) {
        lv_label_set_text_fmt(s_msg, tr(T_M_VOLUME_FMT), ab_xz_volume());
        lv_obj_set_style_text_color(s_msg, lv_color_hex(sys::accent()), 0);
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
static lv_obj_t *small_btn(int cx, int cy, const char *txt, int dir)
{
    lv_obj_t *b = lv_obj_create(s_root);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 48, 48);
    lv_obj_set_pos(b, cx - 24, cy - 24);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0xFFFFFF), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(b, 8);
    lv_obj_add_event_cb(b, [](lv_event_t *e) { volume_step((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void *)(intptr_t)dir);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(l);
    return b;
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

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) { lv_indev_get_point(in, &s_p0); s_t0 = lv_tick_get(); s_drag = true; return; }
    if (!s_drag) { return; }
    s_drag = false;
    lv_point_t p; lv_indev_get_point(in, &p);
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

    small_btn(150, 306, "-", -1);   /* 0.5.7: volume, flanking the level bars */
    small_btn(316, 306, "+", 1);

    s_time = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_time, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_time, lv_color_hex(0xF5F5F7), 0);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 350);

    s_msg = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_msg, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(0xFCA5A5), 0);
    lv_obj_align(s_msg, LV_ALIGN_TOP_MID, 0, 378);
    lv_label_set_text(s_msg, "");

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
