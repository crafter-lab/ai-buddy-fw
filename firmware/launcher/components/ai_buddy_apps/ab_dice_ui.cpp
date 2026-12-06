/* ai-buddy 0.6.0-b: Dados app (see ab_dice_ui.hpp). Same look as the 0.5.9-c lock view (dark dice, accent pips). Project code. */
#include <cstdlib>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_dice_ui.hpp"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_system.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::dice {

static lv_obj_t *s_root, *s_hd, *s_sum, *s_hint, *s_exit, *s_pip[2][9];
static int s_dv[2] = {3, 5};
static lv_point_t s_p0;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

static lv_obj_t *plain(lv_obj_t *p, int w, int h)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}
static lv_obj_t *label(const lv_font_t *f, uint32_t c, int y)
{
    lv_obj_t *l = lv_label_create(s_root);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

static void paint()
{
    static const uint16_t kM[7] = {0, 1 << 4, (1 << 0) | (1 << 8), (1 << 0) | (1 << 4) | (1 << 8), (1 << 0) | (1 << 2) | (1 << 6) | (1 << 8),
                                   (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 8), (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8)};
    for (int d = 0; d < 2; d++) {
        for (int i = 0; i < 9; i++) {
            if (kM[s_dv[d]] & (1 << i)) { lv_obj_remove_flag(s_pip[d][i], LV_OBJ_FLAG_HIDDEN); lv_obj_set_style_bg_color(s_pip[d][i], lv_color_hex(sys::accent()), 0); }
            else { lv_obj_add_flag(s_pip[d][i], LV_OBJ_FLAG_HIDDEN); }
        }
    }
    lv_label_set_text(s_hd, tr(T_LK_N_DICE));
    lv_label_set_text(s_hint, tr(T_LK_DICE_HINT));
    lv_label_set_text(s_exit, tr(T_DICE_EXIT));
    lv_label_set_text_fmt(s_sum, "%d + %d = %d", s_dv[0], s_dv[1], s_dv[0] + s_dv[1]);
}
static void roll()
{
    s_dv[0] = 1 + (int)lv_rand(0, 5); s_dv[1] = 1 + (int)lv_rand(0, 5);
    ESP_UTILS_LOGI("dados: %d + %d", s_dv[0], s_dv[1]);
    ab_sfx_play(AB_SFX_TICK);
    paint();
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { s_p0 = p; return; }
    if (code != LV_EVENT_RELEASED) { return; }
    const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
    if (dy >= 70 && std::abs(dy) > std::abs(dx)) { ab_sfx_play(AB_SFX_BACK); hide(); return; }
    if (std::abs(dx) < 20 && std::abs(dy) < 20) { roll(); }
}

static void build()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    s_hd = label(&ab_font_hanken_14, 0x9CA3AF, 136);
    lv_obj_set_style_text_letter_space(s_hd, 2, 0);
    for (int d = 0; d < 2; d++) {
        lv_obj_t *die = plain(s_root, 84, 84);
        lv_obj_set_pos(die, 233 + (d ? 14 : -98), 176);
        lv_obj_set_style_radius(die, 18, 0);
        lv_obj_set_style_bg_color(die, lv_color_hex(0x151B24), 0);
        lv_obj_set_style_bg_opa(die, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(die, 2, 0);
        lv_obj_set_style_border_color(die, lv_color_hex(0x4A5666), 0);
        for (int i = 0; i < 9; i++) {
            lv_obj_t *pip = plain(die, 13, 13);
            lv_obj_set_pos(pip, 14 + (i % 3) * 20 - 1, 14 + (i / 3) * 20 - 1);
            lv_obj_set_style_radius(pip, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(pip, LV_OPA_COVER, 0);
            s_pip[d][i] = pip;
        }
    }
    s_sum = label(&ab_font_hanken_30, 0xFFFFFF, 282);
    s_hint = label(&ab_font_hanken_14, 0x9CA3AF, 326);
    s_exit = label(&ab_font_hanken_14, 0x6B7280, 350);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

void open()
{
    if (!s_root) { build(); }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
    ab_sfx_play(AB_SFX_APP_GAMES);
    ESP_UTILS_LOGI("dados: open");
}
void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

} // namespace ai_buddy::dice
