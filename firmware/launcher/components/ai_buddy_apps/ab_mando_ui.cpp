/* ai-buddy 0.6.0-d: Mando app (see ab_mando_ui.hpp). Own vector UI, sheet-09 palette (dark pads, accent ring). */
#include <cstdio>
#include <cstdlib>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_mando_ui.hpp"
#include "ab_remote_hook.h"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_system.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

static const ab_remote_ops_t *s_ops;
extern "C" void ab_remote_set_ops(const ab_remote_ops_t *ops) { s_ops = ops; }
extern "C" const ab_remote_ops_t *ab_remote_ops(void) { return s_ops; }

namespace ai_buddy::mando {

/* hook actions: same numbers as ab_rc_action_t (main/remote/ab_remote.h; checked there with a static assert) */
enum { RC_UP = 1, RC_DOWN, RC_LEFT, RC_RIGHT, RC_OK, RC_BACK, RC_HOME, RC_MENU, RC_VOL_UP, RC_VOL_DOWN, RC_MUTE, RC_PLAY, RC_POWER };
enum { M_DPAD = 0, M_VOL, M_POINTER };
enum { G_TAP = 3, G_LONG = 5, G_SWIPE_RIGHT = 9 };   /* ab_rc_gesture_t */

static lv_obj_t *s_root, *s_title, *s_status, *s_hint, *s_pad, *s_key[5], *s_key_l[5], *s_mode[3], *s_mode_l[3], *s_touch, *s_pwr, *s_pwr_l;
static lv_timer_t *s_tm;
static int s_m = M_DPAD;
static lv_point_t s_p0, s_plast;
static bool s_long, s_moved;
static const char *L(const char *es, const char *en) { return language() == LANG_EN ? en : es; }

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

static lv_obj_t *box(lv_obj_t *p, int w, int h, uint32_t c, int r)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_style_radius(o, r, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}
static lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    return l;
}

/* pads: 0 up, 1 down, 2 left, 3 right, 4 centre */
static const int kKx[5] = {233, 233, 143, 323, 233}, kKy[5] = {140, 300, 220, 220, 220};
static int key_action(int k)
{
    if (s_m == M_VOL) { static const int a[5] = {RC_VOL_UP, RC_VOL_DOWN, RC_PLAY, RC_MENU, RC_MUTE}; return a[k]; }
    static const int a[5] = {RC_UP, RC_DOWN, RC_LEFT, RC_RIGHT, RC_OK}; return a[k];
}

static void paint_status()
{
    const ab_rmt_state_t st = s_ops && s_ops->state ? s_ops->state() : AB_RMT_ERROR;
    const char *t;
    uint32_t c = sys::accent();
    if (!s_ops) { t = L("Control remoto no incluido", "Remote control not in this build"); c = 0x9CA3AF; }
    else if (st == AB_RMT_CONNECTED) { t = L("Conectado al dispositivo", "Connected to device"); }
    else if (st == AB_RMT_ADV) { t = L("Empareja \"AI Buddy Control\"", "Pair \"AI Buddy Control\""); c = 0xFFB124; }
    else if (st == AB_RMT_BUSY) { t = L("Bluetooth en uso por Escuchar", "Bluetooth busy (Escuchar)"); c = 0xFF508F; }
    else if (st == AB_RMT_ERROR) { t = L("Bluetooth no disponible", "Bluetooth unavailable"); c = 0xFF508F; }
    else { t = L("Bluetooth apagado", "Bluetooth off"); c = 0x9CA3AF; }
    lv_label_set_text(s_status, t);
    lv_obj_set_style_text_color(s_status, lv_color_hex(c), 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 84);
}
static void paint()
{
    /* up/down are the left/right chevrons turned 90 degrees (the launcher's Montserrat subset has no up/down glyphs) */
    static const char *kD[5] = {LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, "OK"};
    static const int kRot[5] = {900, 900, 0, 0, 0};
    static const char *kV[5] = {"+", "-", LV_SYMBOL_PLAY, LV_SYMBOL_LIST, nullptr};
    const uint32_t acc = sys::accent();
    char hdr[56];
    const char *base = L("CONTROL REMOTO", "REMOTE CONTROL");
    const char *tname = (s_ops && s_ops->target_name && s_ops->active_target) ? s_ops->target_name(s_ops->active_target()) : nullptr;
    if (tname && tname[0]) { snprintf(hdr, sizeof hdr, "%s \xC2\xB7 %s", base, tname); }
    else { snprintf(hdr, sizeof hdr, "%s", base); }
    lv_label_set_text(s_title, hdr);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 56);
    for (int k = 0; k < 5; k++) {
        if (s_m == M_POINTER) { lv_obj_add_flag(s_key[k], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(s_key[k], LV_OBJ_FLAG_HIDDEN);
        const bool vol = s_m == M_VOL;
        const char *t = vol ? kV[k] : kD[k];
        if (!t) { t = L("Silencio", "Mute"); }
        const bool sym = !vol || k == 2 || k == 3;
        lv_obj_set_style_text_font(s_key_l[k], sym ? &lv_font_montserrat_22 : (k == 4 ? &ab_font_hanken_14 : &ab_font_hanken_30), 0);
        lv_label_set_text(s_key_l[k], t);
        lv_obj_update_layout(s_key_l[k]);
        lv_obj_set_style_transform_pivot_x(s_key_l[k], lv_obj_get_width(s_key_l[k]) / 2, 0);
        lv_obj_set_style_transform_pivot_y(s_key_l[k], lv_obj_get_height(s_key_l[k]) / 2, 0);
        lv_obj_set_style_transform_rotation(s_key_l[k], vol ? 0 : kRot[k], 0);
        lv_obj_center(s_key_l[k]);
        lv_obj_set_style_border_color(s_key[k], lv_color_hex(k == 4 ? acc : 0x2A2D33), 0);
    }
    if (s_m == M_POINTER) { lv_obj_remove_flag(s_touch, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_touch, LV_OBJ_FLAG_HIDDEN); }
    static const char *kEs[3] = {"Flechas", "Volumen", "Puntero"}, *kEn[3] = {"Arrows", "Volume", "Pointer"};
    for (int i = 0; i < 3; i++) {
        lv_label_set_text(s_mode_l[i], L(kEs[i], kEn[i]));
        lv_obj_center(s_mode_l[i]);
        const bool on = i == s_m;
        lv_obj_set_style_bg_color(s_mode[i], lv_color_hex(on ? 0x0B2B21 : 0x151B27), 0);
        lv_obj_set_style_border_color(s_mode[i], lv_color_hex(on ? acc : 0x2A2D33), 0);
        lv_obj_set_style_border_width(s_mode[i], on ? 2 : 1, 0);
        lv_obj_set_style_text_color(s_mode_l[i], lv_color_hex(on ? 0xFFFFFF : 0x9CA3AF), 0);
    }
    lv_label_set_text(s_hint, s_m == M_POINTER ? L("arrastra: mover \xC2\xB7 toca: clic \xC2\xB7 desliza a la derecha: atr\xC3\xA1s",
                                                   "drag: move \xC2\xB7 tap: click \xC2\xB7 swipe right: back")
                                               : L("desliza a la derecha: atr\xC3\xA1s \xC2\xB7 mant\xC3\xA9n: inicio",
                                                   "swipe right: back \xC2\xB7 hold: home"));
    lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 412);
    paint_status();
}

static void send(int a)
{
    if (!s_ops || !s_ops->gesture) { ab_sfx_play(AB_SFX_ERROR); return; }
    /* actions go through the backend's action path: gesture() with mode -1 means "a is an action id" */
    const int rc = s_ops->gesture(-1, a);
    ESP_UTILS_LOGI("mando: action %d -> %s", a, rc == 0 ? "sent" : "not sent");
    ab_sfx_play(rc == 0 ? AB_SFX_TICK : AB_SFX_ERROR);
}
static bool in_box(lv_obj_t *o, int x, int y)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return false; }
    lv_area_t a; lv_obj_get_coords(o, &a);
    return x >= a.x1 - 4 && x <= a.x2 + 4 && y >= a.y1 - 4 && y <= a.y2 + 4;
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { s_p0 = s_plast = p; s_long = false; s_moved = false; return; }
    if (code == LV_EVENT_PRESSING) {
        if (s_m == M_POINTER && s_ops && s_ops->mouse && s_ops->accel && s_p0.y > 110 && s_p0.y < 350) {
            const int dx = p.x - s_plast.x, dy = p.y - s_plast.y;
            if (std::abs(p.x - s_p0.x) > 12 || std::abs(p.y - s_p0.y) > 12) { s_moved = true; }
            if (s_moved && (dx || dy)) { s_ops->mouse(s_ops->accel(dx), s_ops->accel(dy), 0, 0); }
        }
        s_plast = p;
        return;
    }
    if (code == LV_EVENT_LONG_PRESSED) {
        if (s_m == M_POINTER && s_moved) { return; }
        s_long = true;
        send(RC_HOME);
        return;
    }
    if (code != LV_EVENT_RELEASED || s_long) { return; }
    const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
    if (std::abs(dx) < 20 && std::abs(dy) < 20 && p.y >= 40 && p.y <= 82 && s_ops && s_ops->next_target && s_ops->target_count && s_ops->target_count() > 1) {
        s_ops->next_target();
        ab_sfx_play(AB_SFX_TICK);
        paint();
        return;
    }
    if (std::abs(dx) < 20 && std::abs(dy) < 20 && s_pwr && in_box(s_pwr, p.x, p.y)) {
        send(RC_POWER);
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (std::abs(dx) < 20 && std::abs(dy) < 20 && in_box(s_mode[i], p.x, p.y)) {
            s_m = i; ab_sfx_play(AB_SFX_TICK); ESP_UTILS_LOGI("mando: mode %d", i); paint(); return;
        }
    }
    if (dx >= 80 && std::abs(dx) > std::abs(dy)) { send(RC_BACK); return; }
    if (s_m == M_POINTER) {
        if (!s_moved && s_ops && s_ops->mouse) {   /* tap = left click: press + release */
            s_ops->mouse(0, 0, 0, 1); s_ops->mouse(0, 0, 0, 0); ab_sfx_play(AB_SFX_TICK);
        }
        return;
    }
    if (std::abs(dx) < 24 && std::abs(dy) < 24) {
        for (int k = 0; k < 5; k++) { if (in_box(s_key[k], p.x, p.y)) { send(key_action(k)); return; } }
    }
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
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_LONG_PRESSED, nullptr);
    s_title = label(s_root, &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_set_style_text_letter_space(s_title, 1, 0);
    s_status = label(s_root, &ab_font_hanken_14, 0x2EE6A6);
    s_pad = box(s_root, 252, 252, 0x0D1117, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_pad, 233 - 126, 220 - 126);
    lv_obj_set_style_border_color(s_pad, lv_color_hex(0x1F2430), 0);
    lv_obj_set_style_border_width(s_pad, 2, 0);
    for (int k = 0; k < 5; k++) {
        const int d = k == 4 ? 84 : 64;
        s_key[k] = box(s_root, d, d, 0x151B27, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(s_key[k], kKx[k] - d / 2, kKy[k] - d / 2);
        lv_obj_set_style_border_width(s_key[k], k == 4 ? 3 : 1, 0);
        s_key_l[k] = label(s_key[k], &lv_font_montserrat_22, 0xE5E7EB);
    }
    s_touch = label(s_root, &ab_font_hanken_16, 0x6B7280);   /* pointer mode: the whole pad is a trackpad */
    lv_label_set_text(s_touch, "TRACKPAD");
    lv_obj_set_style_text_letter_space(s_touch, 3, 0);
    lv_obj_align(s_touch, LV_ALIGN_TOP_MID, 0, 210);
    for (int i = 0; i < 3; i++) {
        s_mode[i] = box(s_root, 96, 44, 0x151B27, 22);
        lv_obj_set_pos(s_mode[i], 233 - 150 + i * 102 - 0, 352);
        lv_obj_set_style_border_width(s_mode[i], 1, 0);
        s_mode_l[i] = label(s_mode[i], &ab_font_hanken_14, 0x9CA3AF);
    }
    /* 0.6.6-a: dedicated red Power On/Off button (HID Consumer 0x0030 + IR NEC Power) */
    s_pwr = box(s_root, 50, 50, 0x3A1215, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_pwr, 344, 100);
    lv_obj_set_style_border_color(s_pwr, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_border_width(s_pwr, 2, 0);
    s_pwr_l = label(s_pwr, &ab_font_hanken_14, 0xFCA5A5);
    lv_label_set_text(s_pwr_l, "PWR");
    lv_obj_center(s_pwr_l);
    s_hint = label(s_root, &ab_font_hanken_14, 0x6B7280);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

void open()
{
    if (!s_root) { build(); }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    s_m = M_DPAD;
    paint();
    ESP_UTILS_LOGI("mando: open (backend %s)", s_ops ? "AB_REMOTE" : "none");
    if (s_ops && s_ops->start) {
        const bool ok = s_ops->start();
        ESP_UTILS_LOGI("mando: BLE HID %s", ok ? "advertising" : "not started");
    }
    paint_status();
    if (!s_tm) { s_tm = lv_timer_create([](lv_timer_t *) { if (visible()) { paint_status(); } }, 400, nullptr); }
    else { lv_timer_resume(s_tm); }
    ab_sfx_play(AB_SFX_CONFIRM);
}
void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    if (s_tm) { lv_timer_pause(s_tm); }
    if (s_ops && s_ops->stop) { s_ops->stop(); }
    ESP_UTILS_LOGI("mando: close");
}

} // namespace ai_buddy::mando
