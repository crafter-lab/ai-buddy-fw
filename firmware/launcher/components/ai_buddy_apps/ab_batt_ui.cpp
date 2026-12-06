/* ai-buddy 0.5.8: battery indicator (see ab_batt_ui.hpp). Project code. */
#include <cstdio>
#include "lvgl.h"
#include "ab_batt_ui.hpp"
#include "ab_energy.hpp"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)

namespace ai_buddy::batt {

static constexpr int kBodyW = 18, kBodyH = 9, kTop = 3;
static constexpr uint32_t kBase = 0x8B95A7, kLow = 0xFF6B5E, kChg = 0x2EE6A6;
static lv_obj_t *s_root, *s_body, *s_fill, *s_nub, *s_lbl, *s_bolt;   /* 0.6.0-b: bolt replaces the icon while charging */
static constexpr int kBoltW = 10;
static int s_pct = -1; static bool s_chg, s_dim;
static lv_timer_t *s_tm;

bool is_low() { return s_pct >= 0 && s_pct < 20 && !s_chg; }
int percent() { return s_pct; }

static void paint()
{
    if (!s_root) { return; }
    if (s_pct < 0) { lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    const uint32_t col = s_chg ? kChg : (s_pct < 20 ? kLow : kBase);
    /* low contrast by default; the low colour is the only thing that stands out; AOD dims everything */
    const lv_opa_t opa = s_dim ? (lv_opa_t)70 : (is_low() ? (lv_opa_t)255 : (lv_opa_t)150);
    lv_obj_set_style_opa(s_root, opa, 0);
    lv_obj_set_style_border_color(s_body, lv_color_hex(col), 0);
    lv_obj_set_style_bg_color(s_nub, lv_color_hex(col), 0);
    lv_obj_set_style_bg_color(s_fill, lv_color_hex(col), 0);
    lv_obj_set_style_text_color(s_lbl, lv_color_hex(col), 0);
    int fw = (kBodyW - 4) * s_pct / 100;
    if (fw < 1 && s_pct > 0) { fw = 1; }
    lv_obj_set_width(s_fill, fw > 0 ? fw : 1);
    if (fw <= 0) { lv_obj_add_flag(s_fill, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_remove_flag(s_fill, LV_OBJ_FLAG_HIDDEN); }
    lv_label_set_text_fmt(s_lbl, "%d%%", s_pct);
    /* centre icon + text as one group */
    lv_obj_update_layout(s_root);
    const int tw = (int)lv_obj_get_width(s_lbl);
    if (s_bolt) {
        if (s_chg) { lv_obj_add_flag(s_body, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_nub, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_bolt, LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_remove_flag(s_body, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_nub, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_bolt, LV_OBJ_FLAG_HIDDEN); }
        if (s_chg) {
            const int total = kBoltW + 4 + tw;
            lv_obj_set_pos(s_bolt, (466 - total) / 2, 1);
            lv_obj_set_pos(s_lbl, (466 - total) / 2 + kBoltW + 4, 0);
            lv_obj_invalidate(s_bolt);
            return;
        }
    }
    const int total = kBodyW + 2 + 4 + tw;
    lv_obj_set_pos(s_body, (466 - total) / 2, kTop);
    lv_obj_set_pos(s_nub, (466 - total) / 2 + kBodyW, kTop + 3);
    lv_obj_set_pos(s_lbl, (466 - total) / 2 + kBodyW + 2 + 4, 0);
}

void set(int percent, bool charging)
{
    if (percent > 100) { percent = 100; }
    if (percent == s_pct && charging == s_chg) { return; }
    s_pct = percent < 0 ? -1 : percent; s_chg = charging;
    paint();
}
void sim_set(int percent, bool charging) { set(percent, charging); }

static void tick(lv_timer_t *)
{
    if (!s_root) { return; }
    lv_obj_move_foreground(s_root);
    energy::raise();   /* 0.5.9: the simulator's backlight stand-in stays above the indicator */
    /* other layer_sys UIs created later (or shown later) never cover it */
    const bool dim = lock::locked() && (sys::lock_aod() || lock::aod_view());
    if (dim != s_dim) { s_dim = dim; paint(); }
}

static void draw_bolt(lv_event_t *e)   /* small lightning bolt, 10 x 15, charge colour */
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    const int x = a.x1, y = a.y1;
    lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t);
    t.color = lv_color_hex(kChg); t.opa = LV_OPA_COVER;
    t.p[0].x = x + 7; t.p[0].y = y;     t.p[1].x = x + 1; t.p[1].y = y + 8;  t.p[2].x = x + 6; t.p[2].y = y + 8;
    lv_draw_triangle(layer, &t);
    t.p[0].x = x + 4; t.p[0].y = y + 6; t.p[1].x = x + 9; t.p[1].y = y + 6;  t.p[2].x = x + 3; t.p[2].y = y + 15;
    lv_draw_triangle(layer, &t);
}

static lv_obj_t *plain(lv_obj_t *p, int w, int h)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

void init()
{
    if (s_root) { return; }
    s_root = plain(lv_layer_sys(), 466, 18);
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    s_body = plain(s_root, kBodyW, kBodyH);
    lv_obj_set_style_border_width(s_body, 1, 0);
    lv_obj_set_style_radius(s_body, 2, 0);
    lv_obj_set_style_border_opa(s_body, LV_OPA_COVER, 0);
    s_fill = plain(s_body, kBodyW - 4, kBodyH - 4);
    lv_obj_set_pos(s_fill, 1, 1);
    lv_obj_set_style_bg_opa(s_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_fill, 1, 0);
    s_nub = plain(s_root, 2, 3);
    lv_obj_set_style_bg_opa(s_nub, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_nub, 1, 0);
    s_bolt = plain(s_root, kBoltW, 16);
    lv_obj_add_event_cb(s_bolt, draw_bolt, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_add_flag(s_bolt, LV_OBJ_FLAG_HIDDEN);
    s_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_lbl, &ab_font_hanken_14, 0);
    lv_label_set_text(s_lbl, "");
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_tm = lv_timer_create(tick, 150, nullptr);   /* cheap: a no-op while it is already on top */
#ifdef AB_QEMU
    set(76, false);   /* the simulator has no PMU: fixed, deterministic value for the gate frames */
#else
    int p; bool c;
    if (sys::battery(p, c)) { set(p, c); }
#endif
}

}  // namespace ai_buddy::batt
