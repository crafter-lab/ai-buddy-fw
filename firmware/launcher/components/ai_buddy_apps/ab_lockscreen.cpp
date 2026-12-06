#include <cstdlib>
#include <cstdio>
#include <ctime>
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbLock"
#include "esp_lib_utils.h"
#include "ab_lockscreen.hpp"
#include "ab_music_ui.hpp"
#include "ab_escuchar.h"
#include "ab_escuchar_ui.hpp"
#include "ab_voice.hpp"
#include "ab_lockface.h"
#include "ab_pets.h"
#include "ab_pwr_sense.h"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_ring.hpp"
#include "ab_dice_ui.hpp"
#include "ab_power_menu.hpp"
#include "ab_focus_ui.hpp"
#include "ab_desk_ui.hpp"
#include "ab_uso_ui.hpp"
#include "ab_alarm_ui.hpp"
#include "ab_sfx.h"
#include "ab_energy.hpp"
#include "ab_energy_pol.h"
#include "ab_world_ui.h"
#include "systems/phone/esp_brookesia_phone.hpp"

LV_FONT_DECLARE(ab_font_digits_64)
LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::lock {

static constexpr int kScreens = sys::LOCK_COUNT;
static constexpr int kSwipeMin = 70;            /* px */
static constexpr int kTapMax = 20;              /* px */
static constexpr uint32_t kAutoLockMs = 120000; /* PWR fallback */

static lv_obj_t *s_root, *s_lf, *s_uso;
static lv_obj_t *s_dots[kScreens];
static lv_timer_t *s_timer, *s_unlock_tm;
static int s_cur;
static bool s_locked;
static bool s_aod_view;   /* 0.5.7: side-button cycle step "AOD" (digital clock, always-on look) without touching the saved setting */
/* 0.5.9-c (sheet 04 "Ciclo de boton lateral en LOCK"): while locked each short PWR press goes Reloj -> Cara -> Temporizador -> Dados -> Reloj.
 * Temporizador shows the Focus session (tap = start / pause / resume); Dados rolls two dice on a tap. Swipes still move between the lock screens. */
static constexpr int kCycN = 3,   /* 0.6.0-b (t417u): Dados left the cycle, it lives in Juegos now */
                     kViewTimer = sys::LOCK_COUNT, kViewDice = sys::LOCK_COUNT + 1;
static int s_cyc = -1;                                  /* cycle step 0..3, -1 = not cycling (swipe navigation) */
static lv_obj_t *s_cyc_lbl, *s_cara_t, *s_cara_d, *s_cara_eye[2], *s_tmr, *s_tmr_ring, *s_tmr_hd, *s_tmr_big, *s_tmr_hint, *s_dice, *s_dice_sum, *s_dice_hd, *s_dice_hint, *s_pip[2][9];
static int s_dv[2] = {5, 3}, s_tmr_pct = 100; static uint32_t s_tmr_col = 0x34D399;
static lv_point_t s_p0;
static uint32_t s_t0;

/* ---------------------------------------------------------------- Uso acumulado (example data; 0.5.9-d: sheet 15 "Bloqueo 4a vista",
 * same numbers as the Uso app: top 4 agents + the rest) */
struct UsoRow { const char *name; int pct; uint32_t col; };
static const UsoRow kUso[] = {
    {"Claude Code", 74, 0xD97757}, {"Grok Bot", 58, 0xF5F5F7}, {"Orca", 34, 0x9CA3AF}, {"Meta Muse", 24, 0x6EC6F0}, {"Resto (4)", 18, 0x8B7FD6},
};
static lv_obj_t *txt(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    return l;
}
static lv_obj_t *box(lv_obj_t *p, int w, int h, uint32_t c, int r)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, r, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}
static void build_uso(lv_obj_t *p)
{
    const bool en = language() == LANG_EN;
    lv_obj_t *t = txt(p, en ? "USAGE SO FAR" : "USO ACUMULADO", &ab_font_hanken_16, 0xE5E7EB);
    lv_obj_set_style_text_letter_space(t, 1, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 104);
    lv_obj_t *st = txt(p, en ? "Dec \xC2\xB7 via Hub \xC2\xB7 2 m ago \xC2\xB7 Example" : "dic \xC2\xB7 v\xC3\xAD" "a Hub \xC2\xB7 hace 2 m \xC2\xB7 Ejemplo", &ab_font_hanken_14, 0x2BD99F);
    lv_obj_align(st, LV_ALIGN_TOP_MID, 0, 128);
    for (int i = 0; i < 5; i++) {
        const UsoRow &r = kUso[i];
        const int y = 166 + i * 42;
        lv_obj_t *m = box(p, 18, 18, r.col, LV_RADIUS_CIRCLE);   /* own coloured dot, no mascot art */
        lv_obj_align(m, LV_ALIGN_TOP_LEFT, 96, y + 1);
        lv_obj_t *n = txt(p, r.name, &ab_font_hanken_14, 0xFFFFFF);
        lv_obj_align(n, LV_ALIGN_TOP_LEFT, 124, y + 1);
        lv_obj_t *tr = box(p, 92, 8, 0x262B33, 4);
        lv_obj_align(tr, LV_ALIGN_TOP_LEFT, 232, y + 6);
        lv_obj_t *bar = box(tr, 92 * r.pct / 100, 8, r.col, 4);
        lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);
        char b[8]; snprintf(b, sizeof(b), "%d%%", r.pct);
        lv_obj_t *v = txt(p, b, &ab_font_hanken_14, 0xE5E7EB);
        lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -98, y + 1);
    }
}

/* ---------------------------------------------------------------- core */
#ifdef AB_QEMU
static int s_sim_hms = -1;   /* simulator: frozen clock for the contact sheets */
#endif
static void push_time()
{
    time_t now = time(nullptr);
    struct tm t = {};
    localtime_r(&now, &t);
#ifdef AB_QEMU
    if (s_sim_hms >= 0) { t.tm_hour = s_sim_hms / 3600; t.tm_min = (s_sim_hms / 60) % 60; t.tm_sec = s_sim_hms % 60; t.tm_mon = 11; t.tm_mday = 3; t.tm_year = 126; t.tm_wday = 4; }
    const bool synced = s_sim_hms >= 0 || sys::time_synced();
#else
    const bool synced = sys::time_synced();          /* no fake time before SNTP / a 2026+ RTC */
#endif
    const bool valid = synced || t.tm_year >= 126;
    ab_lockface_set_time_valid(valid);
    if (valid) { ab_lockface_set_time(t.tm_hour, t.tm_min, t.tm_sec); }
    if (synced) { ab_lockface_set_date(t.tm_mon + 1, t.tm_mday); } else { ab_lockface_set_date(0, 0); }
    if (s_cara_t && !lv_obj_has_flag(s_cara_t, LV_OBJ_FLAG_HIDDEN)) {   /* Cara in the cycle shows the time too (sheet 04) */
        static const char *const kDEs[] = {"dom", "lun", "mar", "mi\xC3\xA9", "jue", "vie", "s\xC3\xA1" "b"}, *const kDEn[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char *const kMEs[] = {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"}, *const kMEn[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const bool en = language() == LANG_EN;
        if (valid) { lv_label_set_text_fmt(s_cara_t, "%02d:%02d", t.tm_hour, t.tm_min); } else { lv_label_set_text(s_cara_t, "--:--"); }
        if (synced) { lv_label_set_text_fmt(s_cara_d, "%s %d %s", (en ? kDEn : kDEs)[t.tm_wday % 7], t.tm_mday, (en ? kMEn : kMEs)[t.tm_mon % 12]); } else { lv_label_set_text(s_cara_d, ""); }
    }
    int wk, wt;
    if (sys::weather(wk, wt)) { ab_lockface_set_weather((ab_weather_t)wk, wt); }
}

static void paint_dots()
{
    const bool aod = sys::lock_aod() || s_aod_view;
    const int hi = s_cyc >= 0 ? s_cyc : s_cur;   /* the four dots are the four cycle steps while cycling */
    for (int i = 0; i < kScreens; i++) {
        if (s_dots[i]) { lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == hi ? (aod ? 0x707070 : 0xFFFFFF) : 0x3A3A3A), 0); }
    }
}

static void paint_timer();
static void paint_dice();
static void roll_dice();
static void paint_cyc()
{
    if (!s_cyc_lbl) { return; }
    static const int kName[kCycN] = {T_LK_N_CLOCK, T_LK_N_FACE, T_LK_N_TIMER};
    if (s_cyc < 0) { lv_obj_add_flag(s_cyc_lbl, LV_OBJ_FLAG_HIDDEN); return; }
    lv_label_set_text_fmt(s_cyc_lbl, tr(T_LK_CYC_FMT), s_cyc + 1, tr(kName[s_cyc]));
    lv_obj_set_style_text_color(s_cyc_lbl, lv_color_hex(s_cyc >= 2 ? 0xF59E0B : sys::accent()), 0);   /* sheet: the two proposed steps are amber */
    lv_obj_align(s_cyc_lbl, LV_ALIGN_TOP_MID, 0, s_cyc == 2 ? 326 : 376);   /* inside the timer ring, like the sheet */
    lv_obj_remove_flag(s_cyc_lbl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_cyc_lbl);
}
static void apply_screen(int idx)
{
    if (!s_root) { return; }
    const bool special = idx == kViewTimer || idx == kViewDice;
    s_cur = special ? idx : ((idx % kScreens) + kScreens) % kScreens;
    if (s_cur != sys::LOCK_PATIO && ab_wui_borrowed()) { ab_wui_detach(); }
    lv_obj_add_flag(s_tmr, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_dice, LV_OBJ_FLAG_HIDDEN);
    if (s_cur != sys::LOCK_FACE) { lv_obj_add_flag(s_cara_t, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cara_d, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cara_eye[0], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cara_eye[1], LV_OBJ_FLAG_HIDDEN); }
    ab_lockface_set_accent(sys::accent());
    {
        const int fs = sys::face_style();   /* skins beyond the roster (or the pet slot itself) fall back to v4 */
        if (fs >= 3 && fs - 3 < ab_pets_count() - 1) { ab_lockface_set_style(AB_STYLE_SKIN, fs - 3); }
        else if (fs == 1 || fs == 2) { ab_lockface_set_style((ab_face_style_t)fs, -1); }
        else { ab_lockface_set_style(AB_STYLE_V4, -1); }
    }
    if (s_cur != sys::LOCK_DIGITAL) { s_aod_view = false; }
    const bool aod = sys::lock_aod() || s_aod_view;
    const bool sec = sys::clock_seconds();
    if (special) {
        ab_lockface_set_view(AB_LOCK_CLOCK);             /* releases the face */
        lv_obj_add_flag(s_lf, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
        if (s_cur == kViewTimer) { lv_obj_remove_flag(s_tmr, LV_OBJ_FLAG_HIDDEN); paint_timer(); }
        else { lv_obj_remove_flag(s_dice, LV_OBJ_FLAG_HIDDEN); paint_dice(); }
    } else if (s_cur == sys::LOCK_PATIO) {      /* 0.6.0-c (Ignacio t425u): the Patio, live and ambient (4 fps), tap = go in */
        ab_lockface_set_view(AB_LOCK_CLOCK);
        lv_obj_add_flag(s_lf, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
        ab_wui_attach(s_root);
        ab_wui_set_accent(sys::accent());
        ab_wui_show_patio(ab_wui_patio_sel(), tr(T_W_PATIO_TITLE), tr(T_LK_PATIO_HINT), tr(T_W_DOOR));
        ab_wui_set_frame_ms(250);
        ab_wui_pause(lv_display_get_inactive_time(nullptr) >= AB_EN_DIM_MS);
        for (int i = 0; i < kScreens; i++) { if (s_dots[i]) { lv_obj_move_foreground(s_dots[i]); } }
    } else if (s_cur == sys::LOCK_USAGE) {
        ab_lockface_set_view(AB_LOCK_CLOCK);             /* releases the face */
        lv_obj_add_flag(s_lf, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_opa(s_uso, aod ? LV_OPA_60 : LV_OPA_COVER, 0);
    } else {
        lv_obj_add_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_lf, LV_OBJ_FLAG_HIDDEN);
        if (s_cur == sys::LOCK_FACE) {
            ab_lockface_set_mood(aod ? AB_MOOD_TIRED : (ab_escuchar_recording() ? AB_MOOD_FOCUSED : AB_MOOD_SOFT));
            ab_lockface_set_view(AB_LOCK_FACE);
            const bool cyc_face = s_cyc >= 0;   /* sheet 04 "2/4 Cara": small static eyes above the time + date (own pills, the live face is hidden) */
            if (cyc_face) { lv_obj_add_flag(s_lf, LV_OBJ_FLAG_HIDDEN); }
            for (int i = 0; i < 2; i++) { if (cyc_face) { lv_obj_remove_flag(s_cara_eye[i], LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_cara_eye[i], LV_OBJ_FLAG_HIDDEN); } }
            if (cyc_face) { lv_obj_remove_flag(s_cara_t, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(s_cara_d, LV_OBJ_FLAG_HIDDEN); }
            else { lv_obj_add_flag(s_cara_t, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(s_cara_d, LV_OBJ_FLAG_HIDDEN); }
        } else {
            ab_lockface_set_clock_style(s_cur == sys::LOCK_DIGITAL ? AB_CLOCK_DIGITAL : AB_CLOCK_ANALOG, sec, aod);
            ab_lockface_set_view(AB_LOCK_CLOCK);
        }
        push_time();
    }
    paint_dots();
    paint_cyc();
    ESP_UTILS_LOGI("lock screen %d (0 cara, 1 analogico, 2 digital, 3 uso, 4 patio, 5 temporizador, 6 dados) seconds=%d aod=%d", s_cur, sec, aod);
}

static void draw_timer_ring(lv_event_t *e)   /* dark track + the remaining part of the session from 12 o'clock, clockwise */
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = 233; d.center.y = 233; d.radius = 165; d.width = 11; d.rounded = 1;
    d.start_angle = 0; d.end_angle = 360; d.color = lv_color_hex(0x262626);
    lv_draw_arc(layer, &d);
    if (s_tmr_pct > 0) {
        d.start_angle = 270; d.end_angle = 270 + (int32_t)(s_tmr_pct * 3.6f); if (d.end_angle >= 630) { d.end_angle = 629; }
        d.color = lv_color_hex(s_tmr_col);
        lv_draw_arc(layer, &d);
    }
}
static void paint_timer()
{
    int st = 0; uint32_t left = 0, total = 0;
    focus::quick_info(&st, &left, &total);
    lv_label_set_text(s_tmr_hd, tr(T_LK_TMR_HD));
    s_tmr_pct = (st == 0 || total == 0) ? 100 : (int)(100ull * left / total);
    s_tmr_col = st == 2 ? 0xF59E0B : sys::accent();
    const uint32_t sec = (left + 999) / 1000;
    lv_label_set_text_fmt(s_tmr_big, "%02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
    lv_obj_set_style_text_color(s_tmr_big, lv_color_hex(st == 2 ? 0xD1D5DB : 0xFFFFFF), 0);
    lv_label_set_text(s_tmr_hint, tr(st == 0 ? T_LK_TMR_START : st == 2 ? T_LK_TMR_RESUME : st == 3 ? T_LK_TMR_NEW : T_LK_TMR_PAUSE));
    lv_obj_align(s_tmr_big, LV_ALIGN_CENTER, 0, -8);
    lv_obj_align(s_tmr_hint, LV_ALIGN_CENTER, 0, 52);
    lv_obj_invalidate(s_tmr_ring);
}
static void paint_dice()
{
    /* pip bits of the 3x3 grid: 0 1 2 / 3 4 5 / 6 7 8 */
    static const uint16_t kM[7] = {0, 1 << 4, (1 << 0) | (1 << 8), (1 << 0) | (1 << 4) | (1 << 8), (1 << 0) | (1 << 2) | (1 << 6) | (1 << 8),
                                   (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 8), (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8)};
    for (int d = 0; d < 2; d++) {
        for (int i = 0; i < 9; i++) {
            if (kM[s_dv[d]] & (1 << i)) { lv_obj_remove_flag(s_pip[d][i], LV_OBJ_FLAG_HIDDEN); lv_obj_set_style_bg_color(s_pip[d][i], lv_color_hex(sys::accent()), 0); }
            else { lv_obj_add_flag(s_pip[d][i], LV_OBJ_FLAG_HIDDEN); }
        }
    }
    lv_label_set_text(s_dice_hd, tr(T_LK_DICE_HD));
    lv_label_set_text(s_dice_hint, tr(T_LK_DICE_HINT));
    lv_label_set_text_fmt(s_dice_sum, "%d + %d = %d", s_dv[0], s_dv[1], s_dv[0] + s_dv[1]);
}
static void roll_dice()
{
    s_dv[0] = 1 + (int)(lv_rand(0, 5)); s_dv[1] = 1 + (int)(lv_rand(0, 5));
    ESP_UTILS_LOGI("lock: dice %d + %d", s_dv[0], s_dv[1]);
    ab_sfx_play(AB_SFX_TICK);
    paint_dice();
}
static lv_obj_t *cl_label(lv_obj_t *p, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}
static lv_obj_t *cl_view(lv_obj_t *p)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 466, 466);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}
static void build_cycle_views()
{
    s_cara_t = cl_label(s_root, &ab_font_digits_64, 0xFFFFFF);
    lv_obj_align(s_cara_t, LV_ALIGN_CENTER, 0, 29);
    lv_obj_add_flag(s_cara_t, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *e = lv_obj_create(s_root);
        lv_obj_remove_style_all(e);
        lv_obj_set_size(e, 34, 78);
        lv_obj_set_pos(e, 233 + (i ? 20 : -54), 108);
        lv_obj_set_style_radius(e, 17, 0);
        lv_obj_set_style_bg_color(e, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(e, LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_width(e, 26, 0);
        lv_obj_set_style_shadow_color(e, lv_color_white(), 0);
        lv_obj_set_style_shadow_opa(e, LV_OPA_30, 0);
        lv_obj_remove_flag(e, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(e, LV_OBJ_FLAG_HIDDEN);
        s_cara_eye[i] = e;
    }
    s_cara_d = cl_label(s_root, &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_align(s_cara_d, LV_ALIGN_CENTER, 0, 85);
    lv_obj_add_flag(s_cara_d, LV_OBJ_FLAG_HIDDEN);
    /* Temporizador */
    s_tmr = cl_view(s_root);
    s_tmr_ring = cl_view(s_tmr); lv_obj_remove_flag(s_tmr_ring, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_tmr_ring, draw_timer_ring, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_tmr_hd = cl_label(s_tmr, &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_set_style_text_letter_space(s_tmr_hd, 2, 0);
    lv_obj_align(s_tmr_hd, LV_ALIGN_TOP_MID, 0, 150);
    s_tmr_big = cl_label(s_tmr, &ab_font_digits_64, 0xFFFFFF);
    s_tmr_hint = cl_label(s_tmr, &ab_font_hanken_14, 0x9CA3AF);
    /* Dados */
    s_dice = cl_view(s_root);
    s_dice_hd = cl_label(s_dice, &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_set_style_text_letter_space(s_dice_hd, 2, 0);
    lv_obj_align(s_dice_hd, LV_ALIGN_TOP_MID, 0, 136);
    for (int d = 0; d < 2; d++) {
        lv_obj_t *die = lv_obj_create(s_dice);
        lv_obj_remove_style_all(die);
        lv_obj_set_size(die, 84, 84);
        lv_obj_set_pos(die, 233 + (d ? 14 : -98), 176);
        lv_obj_set_style_radius(die, 18, 0);
        lv_obj_set_style_bg_color(die, lv_color_hex(0x151B24), 0);
        lv_obj_set_style_bg_opa(die, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(die, 2, 0);
        lv_obj_set_style_border_color(die, lv_color_hex(0x4A5666), 0);
        lv_obj_remove_flag(die, LV_OBJ_FLAG_CLICKABLE);
        for (int i = 0; i < 9; i++) {
            lv_obj_t *pip = lv_obj_create(die);
            lv_obj_remove_style_all(pip);
            lv_obj_set_size(pip, 13, 13);
            lv_obj_set_pos(pip, 14 + (i % 3) * 20 - 1, 14 + (i / 3) * 20 - 1);
            lv_obj_set_style_radius(pip, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(pip, LV_OPA_COVER, 0);
            lv_obj_remove_flag(pip, LV_OBJ_FLAG_CLICKABLE);
            s_pip[d][i] = pip;
        }
    }
    s_dice_sum = cl_label(s_dice, &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_dice_sum, LV_ALIGN_TOP_MID, 0, 282);
    s_dice_hint = cl_label(s_dice, &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_align(s_dice_hint, LV_ALIGN_TOP_MID, 0, 326);
    s_cyc_lbl = cl_label(s_root, &ab_font_hanken_14, 0x34D399);
    lv_obj_align(s_cyc_lbl, LV_ALIGN_TOP_MID, 0, 376);
    lv_obj_add_flag(s_cyc_lbl, LV_OBJ_FLAG_HIDDEN);
}

static void tick_cb(lv_timer_t *)
{
    if (!s_locked) {
        if (lv_display_get_inactive_time(nullptr) >= kAutoLockMs) { ESP_UTILS_LOGI("idle %u s -> lock", (unsigned)(kAutoLockMs / 1000)); show(); }
        return;
    }
    if (s_cur == kViewTimer) { paint_timer(); }
    if (s_cur == sys::LOCK_PATIO) { ab_wui_pause(lv_display_get_inactive_time(nullptr) >= AB_EN_DIM_MS); return; }   /* dark stage: no redraw */
    if (s_cur != sys::LOCK_USAGE) { push_time(); }
}

static bool s_long;   /* a long press on the Cara opened the voice: ignore its release */
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { lv_indev_get_point(in, &s_p0); s_t0 = lv_tick_get(); s_long = false; }
    else if (code == LV_EVENT_LONG_PRESSED) {
        lv_point_t p; lv_indev_get_point(in, &p);
        if (s_locked && s_cur == sys::LOCK_FACE && std::abs(p.x - s_p0.x) < kTapMax && std::abs(p.y - s_p0.y) < kTapMax) {
            s_long = true;
            ESP_UTILS_LOGI("lock: long press on Cara -> talk to %s", voice::home_agent());
            voice::start(voice::FROM_LOCK);
        }
    }
    else if (code == LV_EVENT_RELEASED) {
        if (s_long) { s_long = false; return; }
        lv_point_t p; lv_indev_get_point(in, &p);
        on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(s_t0));
    }
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!s_locked) { return; }
    if (energy::swallow_tap()) { return; }   /* 0.5.9-b: the touch that wakes the panel from OFF does nothing else */
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (dy <= -kSwipeMin && ay > ax) {
        ESP_UTILS_LOGI("lock: swipe up -> unlock");
        unlock();
    } else if (ax >= kSwipeMin && ax > ay) {
        s_aod_view = false;
        s_cyc = -1;
        apply_screen(s_cur >= kScreens ? (int)sys::LOCK_ANALOG : s_cur + (dx < 0 ? 1 : -1));
    } else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) {
        if (s_cur == kViewDice) { roll_dice(); }
        else if (s_cur == sys::LOCK_PATIO) {
            ESP_UTILS_LOGI("lock: tap on Patio -> unlock, open the Patio");
            ab_wui_detach();
            unlock();
            ring::open_patio();
        }
        else if (s_cur == kViewTimer) { focus::quick_toggle(); paint_timer(); ab_sfx_play(AB_SFX_TICK); }
        else if (s_cur == sys::LOCK_FACE) {   /* the face reacts, then the lock opens */
            ESP_UTILS_LOGI("lock: tap on face -> smile, unlock");
            ab_lockface_play(AB_ANIM_JOY_HOP);
            if (!s_unlock_tm) {
                s_unlock_tm = lv_timer_create([](lv_timer_t *t) { lv_timer_delete(t); s_unlock_tm = nullptr; if (s_locked) { unlock(); } }, 650, nullptr);
            }
        } else {
            ESP_UTILS_LOGI("lock: tap -> unlock");
            unlock();
        }
    }
}

void show()
{
    if (!s_root) { return; }
    if (s_unlock_tm) { lv_timer_delete(s_unlock_tm); s_unlock_tm = nullptr; }
    s_locked = true;
    s_aod_view = false;
    s_cyc = -1;
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    apply_screen(sys::lock_default());
}

void show_screen(int screen)
{
    show();
    apply_screen(screen);
}

void unlock()
{
    if (!s_root) { return; }
    if (s_unlock_tm) { lv_timer_delete(s_unlock_tm); s_unlock_tm = nullptr; }
    if (s_locked) { ab_sfx_play(AB_SFX_UNLOCK); }   /* 0.5.8 */
    s_locked = false;
    if (ab_wui_borrowed()) { ab_wui_detach(); ring::refresh(); }   /* 0.6.0-c: give the world layer back to the ring */
    ab_lockface_set_view(AB_LOCK_CLOCK);   /* frees the face timer/widgets while hidden */
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_display_trigger_activity(nullptr);  /* restart the auto-lock countdown */
}

void refresh_language()
{
    if (!s_uso) { return; }
    lv_obj_clean(s_uso);   /* the usage page is the only lock screen with text */
    build_uso(s_uso);
}

bool locked() { return s_locked; }
int screen() { return s_cur; }

/* 0.5.7 (#16): while locked, the side button cycles the clock: analog -> digital -> AOD (digital, always-on look) -> analog.
 * From Cara or Uso it goes to the analog clock. Unlocked, it locks with the lock sound (#d, own synthesis, ab_sfx_lock.c). */
bool aod_view() { return s_aod_view; }
void on_pwr_short()
{
    if (energy::wake()) { ESP_UTILS_LOGI("PWR short press -> wake (dim/off), lock screen stays"); return; }   /* 0.5.9-b: sheet 04 "Despertar PWR" */
    if (power::visible()) { power::close(); return; }   /* PWR short closes the power menu */
    if (alarm::on_pwr()) { return; }                     /* 0.5.9-e: PWR short while the alarm rings = Posponer */
    dice::hide();
    if (voice::active()) { voice::stop(); }
    music::hide();      /* the music keeps playing under the lock */
    focus::hide();      /* a Focus timer keeps counting */
    desk::hide();
    uso::hide();
    escuchar::hide();   /* recording keeps running under the lock with red dot visible */
    if (s_locked) {
        const int base = s_cyc >= 0 ? s_cyc : (s_cur == sys::LOCK_FACE ? 1 : s_cur == kViewTimer ? 2 : 0);
        s_cyc = (base + 1) % kCycN;
        s_aod_view = false;
        static const int kScr[kCycN] = {-1, sys::LOCK_FACE, kViewTimer};
        apply_screen(s_cyc == 0 ? (sys::lock_default() == sys::LOCK_DIGITAL ? (int)sys::LOCK_DIGITAL : (int)sys::LOCK_ANALOG) : kScr[s_cyc]);
        ESP_UTILS_LOGI("PWR short press -> cycle %d/%d: %s", s_cyc + 1, kCycN, s_cyc == 0 ? "reloj" : s_cyc == 1 ? "cara" : "temporizador");
        ab_sfx_play(AB_SFX_TICK);
    } else {
        ESP_UTILS_LOGI("PWR short press -> lock screen");
        show();
        ab_sfx_play(AB_SFX_LOCK);
    }
}
#ifdef AB_QEMU
void sim_time(int h, int m, int s) { s_sim_hms = h * 3600 + m * 60 + s; push_time(); }
void sim_dice(int a, int b) { s_dv[0] = a; s_dv[1] = b; if (s_cur == kViewDice) { paint_dice(); } }
#endif
void on_pwr_long()
{
    ESP_UTILS_LOGI("PWR long hold -> power menu");
    power::open();
}

/* Brookesia's gesture widget polls the touch panel on its own timer and sends press/pressing/release events to its event object,
 * so a swipe on the lock layer would also flip launcher pages or trigger back/home. While locked, a PREPROCESS callback (runs before
 * the manager's callbacks) stops those events. */
static void gesture_gate_cb(lv_event_t *e)
{
    if (s_locked || ring::visible()) { lv_event_stop_processing(e); }   /* the ring (Home) owns its own swipes too */
}

void init(esp_brookesia::systems::phone::Phone *phone)
{
    if (s_root) { return; }
    if (phone) {
        auto *g = phone->getManager().getGesture();
        if (g && g->getEventObj()) {
            lv_obj_add_event_cb(g->getEventObj(), gesture_gate_cb, (lv_event_code_t)(g->getPressEventCode() | LV_EVENT_PREPROCESS), nullptr);
            lv_obj_add_event_cb(g->getEventObj(), gesture_gate_cb, (lv_event_code_t)(g->getPressingEventCode() | LV_EVENT_PREPROCESS), nullptr);
            lv_obj_add_event_cb(g->getEventObj(), gesture_gate_cb, (lv_event_code_t)(g->getReleaseEventCode() | LV_EVENT_PREPROCESS), nullptr);
        } else {
            ESP_UTILS_LOGW("no Brookesia gesture object: lock swipes may reach the launcher");
        }
    }
    s_root = lv_obj_create(lv_layer_sys());   /* above Brookesia's top-layer status/navigation bars */
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_center(s_root);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_LONG_PRESSED, nullptr);

    s_lf = ab_lockface_create(s_root);
    lv_obj_remove_flag(s_lf, LV_OBJ_FLAG_CLICKABLE);   /* the lock layer owns every touch */
    lv_obj_remove_flag(s_lf, LV_OBJ_FLAG_GESTURE_BUBBLE);

    s_uso = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_uso);
    lv_obj_set_size(s_uso, 466, 466);
    lv_obj_remove_flag(s_uso, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_uso, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
    build_uso(s_uso);

    for (int i = 0; i < kScreens; i++) {   /* page dots inside the chord at the bottom */
        lv_obj_t *d = box(s_root, 8, 8, 0x3A3A3A, LV_RADIUS_CIRCLE);
        lv_obj_align(d, LV_ALIGN_BOTTOM_MID, (i * 2 - (kScreens - 1)) * 9, -24);
        s_dots[i] = d;
    }
    build_cycle_views();
    s_timer = lv_timer_create(tick_cb, 1000, nullptr);
    power::init();
    ab_pwr_sense_start([]() { on_pwr_short(); });
    ab_pwr_sense_set_long_cb([]() { on_pwr_long(); });
    show();   /* the lock screen is the first thing on screen at boot */
}

} // namespace ai_buddy::lock
