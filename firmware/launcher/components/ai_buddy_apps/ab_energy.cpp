/* ai-buddy 0.5.9-b: screen energy states (see ab_energy.hpp). Project code. */
#include <cstdio>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbEnergy"
#include "esp_lib_utils.h"
#include "ab_energy.hpp"
#include "ab_energy_pol.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "ab_voice.hpp"
#include "ab_escuchar.h"
#include "ab_power_menu.hpp"
#include "ab_i18n.hpp"
#include "ab_batt_ui.hpp"
#ifndef AB_QEMU
#include "bsp/esp-bsp.h"
#include "esp_lcd_panel_ops.h"
#include "esp_wifi.h"
#endif

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)

namespace ai_buddy::energy {

static ab_en_state_t s_st = AB_EN_ACTIVE;
static void *s_panel_h = nullptr;
static bool s_panel_off = false;
static lv_obj_t *s_cover, *s_usb;          /* s_cover: simulator stand-in for the backlight; s_usb: "Pausa USB" mark on the lock layer */
static lv_obj_t *s_bolt, *s_l1, *s_l2, *s_arc;
static lv_timer_t *s_tm;
static bool s_usb_now, s_swallow;
static bool s_force_dark;   /* 0.6.0-d (t426u): PWR short -> straight to the dark lock stage, without waiting for the idle time */
static uint32_t s_woke_at;
static int s_sim_idle = -1;
#ifdef AB_QEMU
static bool s_enabled;
#endif

void set_panel(void *panel_handle) { s_panel_h = panel_handle; }
int state() { return (int)s_st; }
bool usb_hold() { return s_usb_now && s_st == AB_EN_ACTIVE && lock::locked() && lv_display_get_inactive_time(nullptr) >= AB_EN_DIM_MS; }

static void apply_backlight()
{
    int pct = ab_en_backlight(s_st, sys::brightness());
    /* 0.6.0-e (t432u): on the black lock stage only the battery is lit, so the DIM backlight made it nearly invisible.
     * Keep 3/4 of the user brightness there: on AMOLED a black screen with one small grey label costs next to nothing. */
    if (s_st == AB_EN_DIM && s_usb && !lv_obj_has_flag(s_usb, LV_OBJ_FLAG_HIDDEN)) {
        const int dark_pct = sys::brightness() * 3 / 4;
        if (pct < dark_pct) { pct = dark_pct; }
    }
#ifndef AB_QEMU
    bsp_display_brightness_set(pct);
#else
    if (!s_cover) { return; }
    if (s_st == AB_EN_ACTIVE) { lv_obj_add_flag(s_cover, LV_OBJ_FLAG_HIDDEN); }
    else {
        lv_obj_remove_flag(s_cover, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_opa(s_cover, s_st == AB_EN_OFF ? LV_OPA_COVER : (lv_opa_t)(255 - 255 * pct / sys::brightness()), 0);
        lv_obj_move_foreground(s_cover);
    }
#endif
}

static void set_state(ab_en_state_t n)
{
    if (n == s_st) { return; }
    ESP_UTILS_LOGI("screen %s -> %s (idle %u ms, usb=%d)", s_st == AB_EN_ACTIVE ? "on" : s_st == AB_EN_DIM ? "dim" : "off",
                   n == AB_EN_ACTIVE ? "on" : n == AB_EN_DIM ? "dim" : "off", (unsigned)lv_display_get_inactive_time(nullptr), s_usb_now ? 1 : 0);
    if (n == AB_EN_OFF && !lock::locked()) { lock::show(); }   /* waking always lands on the lock screen */
    if (s_st == AB_EN_OFF && n == AB_EN_ACTIVE) { s_woke_at = lv_tick_get(); }
    s_st = n;
#ifndef AB_QEMU
    /* 0.7.0 battery optimization: hardware AMOLED display off + Wi-Fi MAX_MODEM when AB_EN_OFF; instant wake on active. */
    const bool want_off = (n == AB_EN_OFF);
    if (s_panel_h && want_off != s_panel_off) {
        if (!want_off) { esp_lcd_panel_disp_on_off((esp_lcd_panel_handle_t)s_panel_h, true); }
        apply_backlight();
        if (want_off) { esp_lcd_panel_disp_on_off((esp_lcd_panel_handle_t)s_panel_h, false); }
        s_panel_off = want_off;
    } else {
        apply_backlight();
    }
    if (!voice::active()) {
        esp_wifi_set_ps(want_off ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
    }
#else
    apply_backlight();
#endif
}

bool wake()
{
    const bool vis = s_usb && !lv_obj_has_flag(s_usb, LV_OBJ_FLAG_HIDDEN);   /* dark stage on screen (forced, idle or USB hold) */
    const bool was_dark = s_force_dark || vis;
    s_force_dark = false;
    if (vis) { lv_obj_add_flag(s_usb, LV_OBJ_FLAG_HIDDEN); }   /* 0.6.0-d: show the lock now, not at the next tick */
    if (s_st == AB_EN_ACTIVE && !was_dark) { return false; }
    lv_display_trigger_activity(nullptr);
    set_state(AB_EN_ACTIVE);
    return true;
}
bool swallow_tap()
{
    if (s_force_dark) { wake(); return true; }                          /* 0.6.0-d: the touch that leaves the dark lock is not a tap */
    if (s_st == AB_EN_OFF) { wake(); return true; }                       /* the touch that wakes the panel is not a tap */
    if (s_woke_at && lv_tick_elaps(s_woke_at) < 700) { s_woke_at = 0; return true; }
    return false;
}

static bool keep_awake()
{
    ab_esc_info_t in; ab_escuchar_info(&in);
    return voice::active() || in.state != AB_ESC_IDLE || power::visible();
}

static int s_pct = 100;
static void paint_usb(bool on)
{
    if (!s_usb) { return; }
    if (!on) { lv_obj_add_flag(s_usb, LV_OBJ_FLAG_HIDDEN); apply_backlight(); return; }
    /* 0.6.0-b (Ignacio t417u): the second lock stage is fully dark. No ring, no text, also on USB; only the battery
     * indicator (lv_layer_sys, raised by batt every 150 ms) stays, and while charging it shows the bolt glyph. */
    s_pct = batt::percent() < 0 ? 100 : batt::percent();
    lv_obj_add_flag(s_arc, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_bolt, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_l1, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_l2, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_usb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_usb);
    apply_backlight();
}

static void tick(lv_timer_t *)
{
#ifdef AB_QEMU
    if (!s_enabled) { return; }
#else
    static int n;
    if ((n++ % 8) == 0) { s_usb_now = sys::usb_present(); }              /* every 2 s: one read-only I2C byte */
#endif
    const uint32_t idle = s_sim_idle >= 0 ? (uint32_t)s_sim_idle : lv_display_get_inactive_time(nullptr);
    if (s_force_dark && (!lock::locked() || keep_awake())) { s_force_dark = false; }
    ab_en_state_t d = (ab_en_state_t)ab_en_decide(idle, s_usb_now ? 1 : 0, keep_awake() ? 1 : 0);
    if (s_force_dark && d == AB_EN_ACTIVE) { d = AB_EN_DIM; }
    set_state(d);
    const bool hold = lock::locked() && (idle >= AB_EN_DIM_MS || s_force_dark) && !keep_awake();   /* 0.6.0-b: dark stage with or without USB */
    if (hold != (s_usb && !lv_obj_has_flag(s_usb, LV_OBJ_FLAG_HIDDEN))) { paint_usb(hold); }
}

void go_dark()
{
    if (!lock::locked() || keep_awake()) { return; }
    s_force_dark = true;
    ESP_UTILS_LOGI("dark lock (PWR short)");
    set_state(AB_EN_DIM);
    paint_usb(true);
}
bool dark() { return s_force_dark || (lock::locked() && s_usb && !lv_obj_has_flag(s_usb, LV_OBJ_FLAG_HIDDEN)); }

void raise()
{
    if (s_cover && !lv_obj_has_flag(s_cover, LV_OBJ_FLAG_HIDDEN)) { lv_obj_move_foreground(s_cover); }
}

static void draw_bolt(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    const int x = a.x1, y = a.y1;
    lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t);
    t.color = lv_color_hex(sys::accent()); t.opa = LV_OPA_COVER;
    t.p[0].x = x + 17; t.p[0].y = y;      t.p[1].x = x + 3;  t.p[1].y = y + 19; t.p[2].x = x + 14; t.p[2].y = y + 19;
    lv_draw_triangle(layer, &t);
    t.p[0].x = x + 11; t.p[0].y = y + 15; t.p[1].x = x + 22; t.p[1].y = y + 15; t.p[2].x = x + 8;  t.p[2].y = y + 36;
    lv_draw_triangle(layer, &t);
}

static void draw_charge(lv_event_t *e)   /* charge ring: dark track + accent arc from 12 o'clock, clockwise */
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = 233; d.center.y = 233; d.radius = 214; d.width = 8; d.rounded = 1;
    d.start_angle = 0; d.end_angle = 360; d.color = lv_color_hex(0x262626);
    lv_draw_arc(layer, &d);
    if (s_pct > 0) {
        d.start_angle = 270; d.end_angle = 270 + (int32_t)(s_pct * 3.6f); if (d.end_angle >= 630) { d.end_angle = 629; }
        d.color = lv_color_hex(sys::accent());
        lv_draw_arc(layer, &d);
    }
}

void init()
{
    if (s_tm) { return; }
    lv_obj_t *top = lv_layer_sys();
    s_usb = lv_obj_create(top);
    lv_obj_remove_style_all(s_usb);
    lv_obj_set_size(s_usb, 466, 466);
    lv_obj_set_style_bg_color(s_usb, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_usb, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_usb, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_arc = lv_obj_create(s_usb);
    lv_obj_remove_style_all(s_arc);
    lv_obj_set_size(s_arc, 466, 466);
    lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_arc, draw_charge, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_bolt = lv_obj_create(s_usb);
    lv_obj_remove_style_all(s_bolt);
    lv_obj_set_size(s_bolt, 26, 38);
    lv_obj_align(s_bolt, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_remove_flag(s_bolt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_bolt, draw_bolt, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_l1 = lv_label_create(s_usb);
    lv_obj_set_style_text_font(s_l1, &ab_font_hanken_16, 0);
    lv_obj_align(s_l1, LV_ALIGN_TOP_MID, 0, 388);
    s_l2 = lv_label_create(s_usb);
    lv_obj_set_style_text_font(s_l2, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_l2, lv_color_hex(0xE5E7EB), 0);
    lv_obj_align(s_l2, LV_ALIGN_TOP_MID, 0, 412);
    lv_obj_add_flag(s_usb, LV_OBJ_FLAG_HIDDEN);
#ifdef AB_QEMU
    s_cover = lv_obj_create(top);
    lv_obj_remove_style_all(s_cover);
    lv_obj_set_size(s_cover, 466, 466);
    lv_obj_set_style_bg_color(s_cover, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_cover, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_cover, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_cover, LV_OBJ_FLAG_HIDDEN);
#endif
    s_tm = lv_timer_create(tick, 250, nullptr);
#ifndef AB_QEMU
    s_usb_now = sys::usb_present();
#endif
}

void sim_idle(int ms) { s_sim_idle = ms; }
#ifdef AB_QEMU
void sim_usb(bool on) { s_usb_now = on; }
void sim_enable(bool on) { s_enabled = on; if (!on) { set_state(AB_EN_ACTIVE); } }
#else
void sim_usb(bool) {}
void sim_enable(bool) {}
#endif

} // namespace ai_buddy::energy

extern "C" bool ab_energy_is_sleeping(void)
{
    return ai_buddy::energy::state() == AB_EN_OFF || ai_buddy::energy::dark();
}
