/* ai-buddy 0.5.7: PWR long-press menu (see ab_power_menu.hpp). Project code. */
#include <cstdio>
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

LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::power {

static constexpr uint32_t kRed = 0xF87171, kText = 0xF5F5F7, kDim = 0x9CA3AF;
static lv_obj_t *s_root, *s_menu, *s_busy, *s_busy_lbl, *s_busy_hint;
static lv_timer_t *s_idle_tm, *s_step_tm;
static int s_action = -1, s_wait_ms;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

/* power glyph drawn with primitives (no Montserrat POWER glyph in the subset): open ring + vertical bar */
static void draw_power(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2 + 2;
    const uint32_t col = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = cx; d.center.y = cy; d.radius = 15; d.width = 4; d.rounded = 1;
    d.start_angle = 300; d.end_angle = 240; d.color = lv_color_hex(col);
    lv_draw_arc(layer, &d);
    lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
    l.color = lv_color_hex(col); l.width = 4; l.round_start = 1; l.round_end = 1;
    l.p1.x = cx; l.p1.y = cy - 19; l.p2.x = cx; l.p2.y = cy - 4;
    lv_draw_line(layer, &l);
}

static lv_obj_t *round_btn(lv_obj_t *p, int cx, int cy, uint32_t ring, const char *sym, int idx, const char *label)
{
    lv_obj_t *b = lv_obj_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 96, 96);
    lv_obj_set_pos(b, cx - 48, cy - 48);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x161616), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(ring), 0);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x2A2A2A), LV_STATE_PRESSED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, [](lv_event_t *e) { choose((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    if (sym) {
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, sym);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_22, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(ring), 0);
        lv_obj_center(l);
    } else {
        lv_obj_add_event_cb(b, draw_power, LV_EVENT_DRAW_MAIN_END, (void *)(uintptr_t)ring);
    }
    lv_obj_t *t = lv_label_create(p);
    lv_label_set_text(t, label);
    lv_obj_set_style_text_font(t, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(kText), 0);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_update_layout(t);
    lv_obj_set_pos(t, cx - lv_obj_get_width(t) / 2, cy + 58);
    return b;
}

static void build()
{
    lv_obj_clean(s_root);
    s_menu = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_menu);
    lv_obj_set_size(s_menu, 466, 466);
    lv_obj_remove_flag(s_menu, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *hd = lv_label_create(s_menu);
    lv_label_set_text(hd, tr(T_PW_TITLE));
    lv_obj_set_style_text_font(hd, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(hd, lv_color_hex(kText), 0);
    lv_obj_align(hd, LV_ALIGN_TOP_MID, 0, 88);
    lv_obj_t *sub = lv_label_create(s_menu);
    lv_label_set_text(sub, tr(T_PW_SUB));
    lv_obj_set_style_text_font(sub, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(sub, lv_color_hex(kDim), 0);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 122);
    round_btn(s_menu, 113, 228, kRed, nullptr, 0, tr(T_PW_OFF));
    round_btn(s_menu, 233, 228, sys::accent(), LV_SYMBOL_REFRESH, 1, tr(T_PW_RESTART));
    round_btn(s_menu, 353, 228, kDim, LV_SYMBOL_CLOSE, 2, tr(T_CANCEL));
    lv_obj_t *n = lv_label_create(s_menu);
    lv_label_set_text(n, tr(T_PW_HINT));
    lv_obj_set_width(n, 260);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(n, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(n, lv_color_hex(kDim), 0);
    lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 352);

    s_busy = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_busy);
    lv_obj_set_size(s_busy, 466, 466);
    lv_obj_add_flag(s_busy, LV_OBJ_FLAG_HIDDEN);
    s_busy_lbl = lv_label_create(s_busy);
    lv_obj_set_style_text_font(s_busy_lbl, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_busy_lbl, lv_color_hex(kText), 0);
    lv_obj_align(s_busy_lbl, LV_ALIGN_CENTER, 0, -10);
    s_busy_hint = lv_label_create(s_busy);
    lv_obj_set_width(s_busy_hint, 280);
    lv_obj_set_style_text_align(s_busy_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_busy_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_busy_hint, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_busy_hint, lv_color_hex(kDim), 0);
    lv_obj_align(s_busy_hint, LV_ALIGN_CENTER, 0, 40);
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
    if (in.state != AB_ESC_IDLE && s_wait_ms < 6000) { return; }
    if (s_wait_ms < 1200) { return; }   /* keep the frame up long enough to be read */
    lv_timer_delete(t); s_step_tm = nullptr;
    finish();
}

void choose(int i)
{
    if (!visible() || s_action >= 0) { return; }
    if (i == 2 || i < 0 || i > 2) { ab_sfx_play(AB_SFX_BACK); close(); return; }
    s_action = i;
    if (s_idle_tm) { lv_timer_delete(s_idle_tm); s_idle_tm = nullptr; }
    ESP_UTILS_LOGI("power menu: %s", i == 0 ? "apagar" : "reiniciar");
    lv_obj_add_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_busy, LV_OBJ_FLAG_HIDDEN);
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
