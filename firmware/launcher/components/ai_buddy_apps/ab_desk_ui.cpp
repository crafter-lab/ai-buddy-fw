/* ai-buddy 0.5.8: Desktop on the device (see ab_desk_ui.hpp). Project code. */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbDesk"
#include "esp_lib_utils.h"
#include "ab_desk_ui.hpp"
#include "ab_icons.h"
#include "ab_sfx.h"
#include "ab_i18n.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_digits_64)

namespace ai_buddy::desk {

enum Scr : int { S_HUB, S_PAIR, S_QR, S_DIAL, S_TS, S_SOON };
static constexpr uint32_t kTeal = 0x2EE6A6, kText = 0xF5F5F7, kDim = 0x8B95A7, kFaint = 0x2B3340, kRed = 0xEF4444, kGreen = 0x34D399, kAmber = 0xF59E0B;
static constexpr int kC = 233, kSwipeMin = 70, kTapMax = 20, kBezelMin = 150;
static constexpr float kStepDeg = 24.0f;

/* the example QR (29x29, version 3, encodes the text AIBUDDY-EXAMPLE-NOT-A-PAIRING-CODE): rows as bit masks, MSB = left module */
static constexpr int kQrN = 29;
static const uint32_t kQr[kQrN] = {
    0x1FDB3D7F, 0x104DD441, 0x1756795D, 0x174D4F5D, 0x174CEB5D, 0x10512141, 0x1FD5557F, 0x000E7100, 0x146CCF25, 0x1C1ECBCA, 0x05C520A6, 0x17A08A45, 0x0D48B9B2, 0x10A11232, 0x02E7DF47, 0x1E037430, 0x1469CD75, 0x0814CFE4, 0x1D502299, 0x023D8956, 0x1BF7BBF4, 0x001C111A, 0x1FD3DF53, 0x10457712, 0x1742CFF3, 0x174A4FD6, 0x175CE283, 0x10484B21, 0x1FD9F937
};

static lv_obj_t *s_root, *s_cv, *s_glyph, *s_hdr, *s_title, *s_sub, *s_foot, *s_hint, *s_warn, *s_btn, *s_btn_l, *s_chip, *s_chip_l, *s_big;
static lv_obj_t *s_dig[3], *s_card[3], *s_dot[3], *s_cn[3], *s_cs[3];
static int s_scr = S_HUB, s_stop;
static int s_code[3] = {0, 0, 0}, s_cur;
static int s_bright = 72, s_vol = 44, s_dmode;
static lv_point_t s_p0; static bool s_drag, s_bezel, s_bezel_moved; static float s_ang_acc, s_ang_last, s_ang_total;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
static void show(lv_obj_t *o, bool on) { if (on) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); } }
static void paint();

static uint32_t mix(uint32_t a, uint32_t b, int t)   /* t 0..255 */
{
    const int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255, br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    return (uint32_t)(((ar + (br - ar) * t / 255) << 16) | ((ag + (bg - ag) * t / 255) << 8) | (ab + (bb - ab) * t / 255));
}

static void draw_cv(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    if (s_scr == S_DIAL) {   /* 50 radial marks over 270 deg, the lit ones teal -> green */
        const int v = s_dmode ? s_vol : s_bright;
        const int lit = (v * 50 + 50) / 100;
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
        l.width = 5; l.round_start = 1; l.round_end = 1;
        for (int i = 0; i < 50; i++) {
            const int32_t ang = 135 + (i * 270) / 49;
            const int32_t s = lv_trigo_sin(ang), c = lv_trigo_cos(ang);
            const bool on = i < lit;
            const int r1 = on ? 176 : 184, r2 = 208;
            l.p1.x = kC + (c * r1 >> LV_TRIGO_SHIFT); l.p1.y = kC + (s * r1 >> LV_TRIGO_SHIFT);
            l.p2.x = kC + (c * r2 >> LV_TRIGO_SHIFT); l.p2.y = kC + (s * r2 >> LV_TRIGO_SHIFT);
            l.color = lv_color_hex(on ? mix(0x1AA37C, kTeal, i * 255 / 49) : kFaint);
            lv_draw_line(layer, &l);
        }
    } else if (s_scr == S_PAIR) {   /* 40 faint marks, the turned position lit; a check under each confirmed digit */
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
        l.width = 4; l.round_start = 1; l.round_end = 1;
        const int pos = s_code[s_cur] * 4;   /* 10 digits over 40 marks */
        for (int i = 0; i < 40; i++) {
            const int32_t ang = i * 9 - 90;
            const int32_t s = lv_trigo_sin(ang), c = lv_trigo_cos(ang);
            const int d = (i - pos + 40) % 40;
            const bool lit = d == 0 || d == 1 || d == 39;
            const int r1 = lit ? 186 : 196, r2 = 210;
            l.p1.x = kC + (c * r1 >> LV_TRIGO_SHIFT); l.p1.y = kC + (s * r1 >> LV_TRIGO_SHIFT);
            l.p2.x = kC + (c * r2 >> LV_TRIGO_SHIFT); l.p2.y = kC + (s * r2 >> LV_TRIGO_SHIFT);
            l.color = lv_color_hex(lit ? kTeal : kFaint);
            lv_draw_line(layer, &l);
        }
        l.width = 4; l.color = lv_color_hex(kTeal);
        for (int i = 0; i < s_cur; i++) {
            const int cx = kC + (i - 1) * 76;   /* digit centre */
            l.p1.x = cx - 12; l.p1.y = 244; l.p2.x = cx - 3; l.p2.y = 253; lv_draw_line(layer, &l);
            l.p1.x = cx - 3; l.p1.y = 253; l.p2.x = cx + 13; l.p2.y = 235; lv_draw_line(layer, &l);
        }
    } else if (s_scr == S_QR) {
        const int mod = 5, quiet = 12, side = kQrN * mod + 2 * quiet;
        const int x0 = kC - side / 2, y0 = 76;
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r);
        r.bg_color = lv_color_white(); r.radius = 10;
        lv_area_t a = {x0, y0, x0 + side - 1, y0 + side - 1};
        lv_draw_rect(layer, &r, &a);
        r.bg_color = lv_color_black(); r.radius = 0;
        for (int y = 0; y < kQrN; y++) {
            for (int x = 0; x < kQrN; x++) {
                if (!((kQr[y] >> (kQrN - 1 - x)) & 1u)) { continue; }
                lv_area_t m = {x0 + quiet + x * mod, y0 + quiet + y * mod, x0 + quiet + x * mod + mod - 1, y0 + quiet + y * mod + mod - 1};
                lv_draw_rect(layer, &r, &m);
            }
        }
    }
}

static lv_obj_t *lab(lv_obj_t *p, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(l, "");
    return l;
}
static void put(lv_obj_t *l, const char *t, int y)
{
    lv_label_set_text(l, t);
    lv_obj_set_width(l, 340);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
}
static lv_obj_t *pill(lv_obj_t *p, int w, int h, uint32_t bg, lv_opa_t opa, lv_obj_t **lbl, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_bg_opa(b, opa, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    *lbl = lv_label_create(b);
    lv_obj_center(*lbl);
    return b;
}

static void hide_all()
{
    show(s_glyph, false); show(s_hdr, false); show(s_title, false); show(s_sub, false); show(s_foot, false); show(s_hint, false); show(s_warn, false);
    show(s_btn, false); show(s_chip, false); show(s_big, false);
    for (int i = 0; i < 3; i++) { show(s_dig[i], false); show(s_card[i], false); }
}
static void dial_val(char *b, size_t n) { snprintf(b, n, "%d", s_dmode ? s_vol : s_bright); }

static void paint()
{
    if (!s_root) { return; }
    hide_all();
    char b[64];
    lv_obj_set_style_image_recolor_opa(s_glyph, s_scr == S_HUB ? LV_OPA_COVER : LV_OPA_TRANSP, 0);   /* the missing-host monitor is drawn dim, as on the sheet */
    lv_obj_set_style_image_recolor(s_glyph, lv_color_hex(0x6B7280), 0);
    switch (s_scr) {
    case S_HUB:
        ab_glyph_ensure(AB_GLYPH_HUB);
        lv_image_set_src(s_glyph, &ab_glyph[AB_GLYPH_HUB]); lv_image_set_scale(s_glyph, 200);
        show(s_glyph, true); lv_obj_align(s_glyph, LV_ALIGN_TOP_MID, 0, 104 - 24);
        put(s_title, tr(T_R_SIN_HUB), 214); lv_obj_set_style_text_color(s_title, lv_color_hex(kText), 0); show(s_title, true);
        put(s_sub, tr(T_R_HUB_HINT), 262); show(s_sub, true);
        lv_label_set_text(s_btn_l, tr(T_R_PAIR_MAC)); lv_obj_set_size(s_btn, 210, 46); lv_obj_align(s_btn, LV_ALIGN_TOP_MID, 0, 300);
        show(s_btn, true);
        put(s_foot, tr(T_D_NOHUB_FOOT), 366); show(s_foot, true);
        break;
    case S_PAIR:
        put(s_hdr, tr(T_D_PAIR_HDR), 70); show(s_hdr, true);
        for (int i = 0; i < 3; i++) {
            snprintf(b, sizeof b, "%d", s_code[i]);
            lv_label_set_text(s_dig[i], b);
            lv_obj_set_style_text_color(s_dig[i], lv_color_hex(i < s_cur ? kTeal : (i == s_cur ? kText : 0x4B5563)), 0);
            lv_obj_set_width(s_dig[i], 70);
            lv_obj_align(s_dig[i], LV_ALIGN_TOP_MID, (i - 1) * 76, 150);
            show(s_dig[i], true);
        }
        snprintf(b, sizeof b, tr(T_D_PAIR_TURN), s_code[s_cur]); put(s_sub, b, 276); show(s_sub, true);
        put(s_foot, tr(T_D_PAIR_EX), 316); show(s_foot, true);
        put(s_hint, tr(T_D_PAIR_HINT), 346); show(s_hint, true);
        break;
    case S_QR:
        put(s_title, tr(T_D_QR_TITLE), 292); lv_obj_set_style_text_color(s_title, lv_color_hex(kText), 0); show(s_title, true);
        put(s_sub, tr(T_D_QR_SUB), 330); show(s_sub, true);
        put(s_hint, tr(T_D_QR_HINT), 360); show(s_hint, true);
        break;
    case S_DIAL:
        put(s_hdr, tr(s_dmode ? T_D_VOL_HDR : T_D_BRIGHT_HDR), 96); show(s_hdr, true);
        dial_val(b, sizeof b); lv_label_set_text(s_big, b); lv_obj_set_width(s_big, 200); lv_obj_align(s_big, LV_ALIGN_TOP_MID, 0, 150); show(s_big, true);
        put(s_sub, tr(T_D_DIAL_FOOT), 244); show(s_sub, true);
        lv_label_set_text(s_chip_l, tr(T_D_DIAL_CHIP)); lv_obj_set_size(s_chip, 170, 38); lv_obj_align(s_chip, LV_ALIGN_TOP_MID, 0, 292); show(s_chip, true);
        put(s_foot, tr(T_D_NOCTRL), 346); show(s_foot, true);
        break;
    case S_TS: {
        put(s_hdr, tr(T_D_TS_HDR), 62); show(s_hdr, true);
        put(s_warn, tr(T_D_EXAMPLE), 90); show(s_warn, true);
        static const char *kName[3] = {"mi-mac (Ejemplo)", "caja-bot (Ejemplo)", "router-box (Ejemplo)"};
        const int kSub[3] = {T_D_TS_DIRECT, T_D_TS_DOWN, T_D_TS_DERP};
        for (int i = 0; i < 3; i++) {
            lv_obj_align(s_card[i], LV_ALIGN_TOP_MID, 0, 124 + i * 70); show(s_card[i], true);
            lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(i == 1 ? kRed : kGreen), 0);
            lv_label_set_text(s_cn[i], kName[i]); lv_label_set_text(s_cs[i], tr(kSub[i]));
        }
        put(s_foot, tr(T_D_TS_FOOT), 346); show(s_foot, true);
        put(s_hint, tr(T_R_SOON_HINT), 376); show(s_hint, true);
        break;
    }
    default: {   /* S_SOON: every other stop */
        static const int kName[10] = {T_R_SIN_HUB, T_R_PAIR_MAC, T_R_BRIGHT_VOL, T_R_TRACKPAD, T_R_TAILSCALE, T_R_TERMINAL, T_R_READER, T_R_BEEPER, T_R_HOME, T_R_ENVIRON};
        static const int kGly[10] = {AB_GLYPH_HUB, AB_GLYPH_PAIR, AB_GLYPH_GAUGE, AB_GLYPH_TRACKPAD, AB_GLYPH_NETWORK, AB_GLYPH_TERMINAL, AB_GLYPH_BOOK, AB_GLYPH_CHAT, AB_GLYPH_HOME, AB_GLYPH_CHIP};
        static const int kSubId[10] = {T_D_SUB0, T_D_SUB1, T_D_SUB2, T_D_SUB3, T_D_SUB4, T_D_SUB5, T_D_SUB6, T_D_SUB7, T_D_SUB8, T_D_SUB9};
        ab_glyph_ensure(kGly[s_stop]);
        lv_image_set_src(s_glyph, &ab_glyph[kGly[s_stop]]); lv_image_set_scale(s_glyph, 256);
        show(s_glyph, true); lv_obj_align(s_glyph, LV_ALIGN_TOP_MID, 0, 92);
        put(s_title, tr(kName[s_stop]), 214); lv_obj_set_style_text_color(s_title, lv_color_hex(kText), 0); show(s_title, true);
        put(s_sub, tr(T_R_SOON), 262); lv_obj_set_style_text_color(s_sub, lv_color_hex(kAmber), 0); lv_obj_set_style_text_font(s_sub, &ab_font_hanken_22, 0); show(s_sub, true);
        put(s_foot, tr(kSubId[s_stop]), 306); show(s_foot, true);
        put(s_warn, tr(T_D_NEEDS_HUB), 336); show(s_warn, true);
        put(s_hint, tr(T_R_SOON_HINT), 384); show(s_hint, true);
        break;
    }
    }
    if (s_scr != S_SOON) { lv_obj_set_style_text_color(s_sub, lv_color_hex(s_scr == S_PAIR ? kText : kDim), 0); lv_obj_set_style_text_font(s_sub, s_scr == S_PAIR ? &ab_font_hanken_22 : &ab_font_hanken_16, 0); }
    lv_obj_set_style_text_color(s_warn, lv_color_hex(s_scr == S_TS ? kAmber : kDim), 0);
    lv_obj_invalidate(s_cv);
}

static void rotate(int d)   /* one 24 degree step of the bezel */
{
    if (s_scr == S_PAIR) { s_code[s_cur] = (s_code[s_cur] + d + 10) % 10; ab_sfx_play(AB_SFX_TICK); paint(); }
    else if (s_scr == S_DIAL) {
        int &v = s_dmode ? s_vol : s_bright;
        const int n = v + 2 * d; v = n < 0 ? 0 : n > 100 ? 100 : n;
        ab_sfx_play(AB_SFX_TICK); paint();
    }
}
static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - kC), (float)(p.x - kC)) * 180.0f / (float)M_PI; }
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; rotate(+1); }
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; rotate(-1); }
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}
static void tap()
{
    if (s_scr == S_PAIR) {
        if (s_cur < 2) { s_cur++; ab_sfx_play(AB_SFX_CONFIRM); paint(); }
        else { s_cur = 0; s_code[0] = s_code[1] = s_code[2] = 0; ab_sfx_play(AB_SFX_ERROR); paint(); }   /* no Mac to pair with: start over */
    } else if (s_scr == S_TS || s_scr == S_SOON) { ab_sfx_play(AB_SFX_BACK); hide(); }
}
void on_gesture(int dx, int dy, int dt_ms)
{
    if (!visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    const bool down = dy >= kSwipeMin && ay > ax, up = -dy >= kSwipeMin && ay > ax;
    if (s_scr == S_PAIR || s_scr == S_QR) {   /* sheet 09: swipe down = QR, swipe up = back to the code; up from the code leaves */
        if (down && s_scr == S_PAIR) { s_scr = S_QR; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (up && s_scr == S_QR) { s_scr = S_PAIR; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (up || (down && s_scr == S_QR)) { ab_sfx_play(AB_SFX_BACK); hide(); }
    } else if (down) { ab_sfx_play(AB_SFX_BACK); hide(); }
    if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { tap(); }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    static uint32_t t0;
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; t0 = lv_tick_get(); s_drag = true;
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = (s_scr == S_PAIR || s_scr == S_DIAL) && (rx * rx + ry * ry) >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED && s_drag) {
        s_drag = false;
        if (s_bezel) {
            bezel_track(p);
            const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) { return; }
        }
        on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(t0));
    }
}

static void build()
{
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

    s_cv = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_cv);
    lv_obj_set_size(s_cv, 466, 466);
    lv_obj_remove_flag(s_cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cv, draw_cv, LV_EVENT_DRAW_MAIN_END, nullptr);

    s_glyph = lv_image_create(s_root);
    lv_obj_remove_flag(s_glyph, LV_OBJ_FLAG_CLICKABLE);
    s_hdr = lab(s_root, &ab_font_hanken_14, kDim);
    lv_obj_set_style_text_letter_space(s_hdr, 2, 0);
    s_title = lab(s_root, &ab_font_hanken_30, kText);
    s_sub = lab(s_root, &ab_font_hanken_16, kDim);
    s_foot = lab(s_root, &ab_font_hanken_14, kDim);
    s_hint = lab(s_root, &ab_font_hanken_14, kTeal);
    s_warn = lab(s_root, &ab_font_hanken_14, kDim);
    s_big = lab(s_root, &ab_font_digits_64, kText);
    for (int i = 0; i < 3; i++) { s_dig[i] = lab(s_root, &ab_font_digits_64, kText); }

    s_btn = pill(s_root, 210, 46, kTeal, LV_OPA_COVER, &s_btn_l, [](lv_event_t *) { s_scr = S_PAIR; s_cur = 0; ab_sfx_play(AB_SFX_CONFIRM); paint(); });
    lv_obj_set_style_text_font(s_btn_l, &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_btn_l, lv_color_hex(0x001018), 0);
    s_chip = pill(s_root, 170, 38, 0xFFFFFF, LV_OPA_20, &s_chip_l, [](lv_event_t *) { s_dmode ^= 1; ab_sfx_play(AB_SFX_TICK); paint(); });
    lv_obj_set_style_text_font(s_chip_l, &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_chip_l, lv_color_hex(kText), 0);

    for (int i = 0; i < 3; i++) {   /* Tailscale rows */
        s_card[i] = lv_obj_create(s_root);
        lv_obj_remove_style_all(s_card[i]);
        lv_obj_set_size(s_card[i], 290, 60);
        lv_obj_set_style_radius(s_card[i], 14, 0);
        lv_obj_set_style_bg_color(s_card[i], lv_color_hex(0x141A24), 0);
        lv_obj_set_style_bg_opa(s_card[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_card[i], LV_OBJ_FLAG_CLICKABLE);
        s_dot[i] = lv_obj_create(s_card[i]);
        lv_obj_remove_style_all(s_dot[i]);
        lv_obj_set_size(s_dot[i], 14, 14);
        lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_align(s_dot[i], LV_ALIGN_LEFT_MID, 16, 0);
        s_cn[i] = lv_label_create(s_card[i]);
        lv_obj_set_style_text_font(s_cn[i], &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_cn[i], lv_color_hex(kText), 0);
        lv_obj_align(s_cn[i], LV_ALIGN_TOP_LEFT, 42, 9);
        s_cs[i] = lv_label_create(s_card[i]);
        lv_obj_set_style_text_font(s_cs[i], &ab_font_hanken_14, 0); lv_obj_set_style_text_color(s_cs[i], lv_color_hex(kDim), 0);
        lv_obj_align(s_cs[i], LV_ALIGN_TOP_LEFT, 42, 34);
    }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

void open(int stop)
{
    if (stop < 0 || stop > 9) { return; }
    if (!s_root) { build(); }
    s_stop = stop;
    switch (stop) {
    case 0: s_scr = S_HUB; break;
    case 1: s_scr = S_PAIR; s_cur = 0; s_code[0] = s_code[1] = s_code[2] = 0; break;
    case 2: s_scr = S_DIAL; break;
    case 4: s_scr = S_TS; break;
    default: s_scr = S_SOON; break;
    }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
    ESP_UTILS_LOGI("desk: open stop %d", stop);
}

void sim_pair(int d0, int d1, int d2, int cur) { if (!s_root) { return; } s_scr = S_PAIR; s_code[0] = d0; s_code[1] = d1; s_code[2] = d2; s_cur = cur < 0 ? 0 : cur > 2 ? 2 : cur; paint(); }
void sim_dial(int mode, int value) { if (!s_root) { return; } s_scr = S_DIAL; s_dmode = mode ? 1 : 0; (mode ? s_vol : s_bright) = value; paint(); }
void sim_qr(bool on) { if (!s_root) { return; } s_scr = on ? S_QR : S_PAIR; paint(); }

} // namespace ai_buddy::desk
