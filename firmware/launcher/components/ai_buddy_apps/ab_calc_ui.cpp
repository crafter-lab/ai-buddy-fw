/* ai-buddy 0.8.9: fixed native Calculator overlay (466x466 round AMOLED). Project code. */
#include "ab_calc_ui.hpp"
#include "ab_calc_model.h"
#include "ab_sfx.h"
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbCalc"
#include "esp_lib_utils.h"
#include <cstring>

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::calc {

static constexpr int kW = 466;
static constexpr int kC = 233;

enum KeyKind : uint8_t {
    K_DIGIT, K_DOT, K_OP, K_EQ, K_CLR, K_SIGN, K_PCT, K_BKSP
};

struct KeyDef {
    const char *label;
    KeyKind kind;
    int8_t val;          /* digit char or ab_calc_op_t */
    uint8_t row;
    uint8_t col;
};

static const KeyDef kKeys[20] = {
    {"C",  K_CLR,   0,              0, 0},
    {"+/-",K_SIGN,  0,              0, 1},
    {"%",  K_PCT,   0,              0, 2},
    {"/",  K_OP,    AB_CALC_OP_DIV, 0, 3},

    {"7",  K_DIGIT, '7',            1, 0},
    {"8",  K_DIGIT, '8',            1, 1},
    {"9",  K_DIGIT, '9',            1, 2},
    {"x",  K_OP,    AB_CALC_OP_MUL, 1, 3},

    {"4",  K_DIGIT, '4',            2, 0},
    {"5",  K_DIGIT, '5',            2, 1},
    {"6",  K_DIGIT, '6',            2, 2},
    {"-",  K_OP,    AB_CALC_OP_SUB, 2, 3},

    {"1",  K_DIGIT, '1',            3, 0},
    {"2",  K_DIGIT, '2',            3, 1},
    {"3",  K_DIGIT, '3',            3, 2},
    {"+",  K_OP,    AB_CALC_OP_ADD, 3, 3},

    {"0",  K_DIGIT, '0',            4, 0},
    {".",  K_DOT,   0,              4, 1},
    {"<",  K_BKSP,  0,              4, 2},
    {"=",  K_EQ,    0,              4, 3},
};

/* Row geometry tuned to stay cleanly inside the 466px circular bezel. */
static const int kRowY[5] = {144, 200, 256, 312, 368};
static const int kRowW[5] = { 66,  72,  72,  66,  56};
static const int kRowH[5] = { 48,  48,  48,  48,  46};
static constexpr int kGap = 8;

static lv_obj_t *s_root = nullptr;
static lv_obj_t *s_expr_lbl = nullptr;
static lv_obj_t *s_disp_lbl = nullptr;
static lv_obj_t *s_btn[20] = {};
static ab_calc_t s_calc;

static void sync_ui()
{
    if (!s_root) { return; }
    lv_label_set_text(s_expr_lbl, s_calc.expr);
    lv_label_set_text(s_disp_lbl, s_calc.display);

    const size_t len = strlen(s_calc.display);
    lv_obj_set_style_text_font(s_disp_lbl, (len > 10) ? &ab_font_hanken_16 : &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_disp_lbl, lv_color_hex(s_calc.error ? 0xFF6B6B : 0xF4F7FB), 0);

    for (int i = 0; i < 20; i++) {
        if (kKeys[i].kind == K_OP && s_btn[i]) {
            const bool active = (!s_calc.entering && s_calc.op == (ab_calc_op_t)kKeys[i].val);
            lv_obj_set_style_bg_color(s_btn[i], lv_color_hex(active ? 0x3B82F6 : 0x1E3A5F), 0);
            lv_obj_set_style_border_width(s_btn[i], active ? 2 : 0, 0);
            lv_obj_set_style_border_color(s_btn[i], lv_color_hex(0x93C5FD), 0);
        }
    }
}

static void on_key(lv_event_t *e)
{
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= 20) { return; }
    const KeyDef &k = kKeys[idx];

    switch (k.kind) {
    case K_DIGIT: ab_calc_digit(&s_calc, (char)k.val); ab_sfx_play(AB_SFX_TICK); break;
    case K_DOT:   ab_calc_dot(&s_calc);                ab_sfx_play(AB_SFX_TICK); break;
    case K_OP:    ab_calc_op(&s_calc, (ab_calc_op_t)k.val); ab_sfx_play(AB_SFX_TICK); break;
    case K_EQ:
        ab_calc_equals(&s_calc);
        ab_sfx_play(s_calc.error ? AB_SFX_ERROR : AB_SFX_CONFIRM);
        break;
    case K_CLR:   ab_calc_clear(&s_calc);       ab_sfx_play(AB_SFX_BACK); break;
    case K_SIGN:  ab_calc_toggle_sign(&s_calc); ab_sfx_play(AB_SFX_TICK); break;
    case K_PCT:   ab_calc_percent(&s_calc);     ab_sfx_play(AB_SFX_TICK); break;
    case K_BKSP:  ab_calc_backspace(&s_calc);   ab_sfx_play(AB_SFX_BACK); break;
    }
    sync_ui();
}

static uint32_t key_bg(KeyKind kind)
{
    switch (kind) {
    case K_CLR:  return 0x3B1F2B;
    case K_SIGN:
    case K_PCT:
    case K_BKSP: return 0x263247;
    case K_OP:   return 0x1E3A5F;
    case K_EQ:   return 0x159962;
    default:     return 0x181F2C;
    }
}

static uint32_t key_fg(KeyKind kind)
{
    switch (kind) {
    case K_CLR: return 0xFCA5A5;
    case K_OP:  return 0x93C5FD;
    case K_EQ:  return 0xFFFFFF;
    default:    return 0xEEF2F8;
    }
}

static void build()
{
    /* 0.8.9.1: lv_layer_sys() sits above the ring (also on lv_layer_sys). lv_layer_top() is below it,
     * so the calculator opened behind the ring and looked like it never opened. */
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_set_size(s_root, kW, kW);
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x090C12), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_style_radius(s_root, 0, 0);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);

    /* Display panel inside the upper circular chord */
    s_expr_lbl = lv_label_create(s_root);
    lv_obj_set_width(s_expr_lbl, 272);
    lv_obj_align(s_expr_lbl, LV_ALIGN_TOP_MID, 0, 48);
    lv_obj_set_style_text_align(s_expr_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(s_expr_lbl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_expr_lbl, lv_color_hex(0x7E8B9E), 0);
    lv_label_set_long_mode(s_expr_lbl, LV_LABEL_LONG_CLIP);

    s_disp_lbl = lv_label_create(s_root);
    lv_obj_set_width(s_disp_lbl, 286);
    lv_obj_align(s_disp_lbl, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_style_text_align(s_disp_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(s_disp_lbl, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_disp_lbl, lv_color_hex(0xF4F7FB), 0);
    lv_label_set_long_mode(s_disp_lbl, LV_LABEL_LONG_CLIP);

    /* Subtle divider line below display */
    lv_obj_t *div = lv_obj_create(s_root);
    lv_obj_set_size(div, 288, 1);
    lv_obj_align(div, LV_ALIGN_TOP_MID, 0, 128);
    lv_obj_set_style_bg_color(div, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(div, 0, 0);
    lv_obj_remove_flag(div, LV_OBJ_FLAG_CLICKABLE);

    /* 4x5 touch keypad */
    for (int i = 0; i < 20; i++) {
        const KeyDef &k = kKeys[i];
        const int rw = kRowW[k.row];
        const int rh = kRowH[k.row];
        const int total_w = 4 * rw + 3 * kGap;
        const int x0 = kC - total_w / 2;
        const int x = x0 + k.col * (rw + kGap);
        const int y = kRowY[k.row];

        lv_obj_t *b = lv_obj_create(s_root);
        lv_obj_set_size(b, rw, rh);
        lv_obj_set_pos(b, x, y);
        lv_obj_set_style_radius(b, rh / 2, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(key_bg(k.kind)), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x334155), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(b, on_key, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *lbl = lv_label_create(b);
        lv_label_set_text(lbl, k.label);
        lv_obj_set_style_text_font(lbl, (k.kind == K_SIGN) ? &ab_font_hanken_14 : &ab_font_hanken_16, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(key_fg(k.kind)), 0);
        lv_obj_center(lbl);
        lv_obj_remove_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
        s_btn[i] = b;
    }

    ab_calc_init(&s_calc);
    sync_ui();
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

void open()
{
    if (!s_root) { build(); }
    sync_ui();
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    ab_sfx_play(AB_SFX_CONFIRM);
    ESP_UTILS_LOGI("calc: open");
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

} // namespace ai_buddy::calc
