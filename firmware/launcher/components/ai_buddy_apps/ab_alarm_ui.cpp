/* ai-buddy 0.5.9-e: local alarm (see ab_alarm_ui.hpp). Project code. */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbAlarm"
#include "esp_lib_utils.h"
#include "ab_alarm_ui.hpp"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_system.hpp"
#include "ab_energy.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_digits_64)

namespace ai_buddy::alarm {

static constexpr uint32_t kText = 0xF5F5F7, kDim = 0x8B95A7, kCard = 0x161B24, kAmber = 0xF5A524, kRed = 0xE5484D, kGreen = 0x2BD99F;
static constexpr int kC = 233, kSwipeMin = 70, kTapMax = 20, kBezelMin = 150, kSnoozeS = 300, kRingMaxS = 180, kToneEveryMs = 2200;
static constexpr float kStepDeg = 24.0f;

enum View : int { V_LIST, V_ADJ_H, V_ADJ_M, V_RING, V_SNOOZE, V_OFF };
static lv_obj_t *s_root, *s_x, *s_cv;
static lv_timer_t *s_check, *s_tone, *s_auto;
static int s_view = V_LIST;
static int s_hm = 7 * 60, s_days = 0x3E, s_edit_hm;   /* Mon-Fri */
static bool s_on, s_loaded;
static int s_last_fire = -1;          /* minute-of-week of the last firing, so one minute fires once */
static int64_t s_snooze_left_ms = -1; /* >= 0 while snoozed */
static int s_snooze_hm = 7 * 60 + 5;  /* when the snoozed alarm rings again */
static int s_ring_ms;                 /* time ringing */
static uint32_t s_last_tick;
static lv_point_t s_p0; static bool s_drag, s_bezel, s_bezel_moved; static float s_ang_acc, s_ang_last, s_ang_total;
static uint32_t s_t0;

static const char *L(const char *es, const char *en) { return language() == LANG_EN ? en : es; }
bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
bool ringing() { return visible() && s_view == V_RING; }
static void paint();

static void load()
{
    if (s_loaded) { return; }
    s_loaded = true;
    const int hm = (int)sys::ext_int("al_hm", 7 * 60);
    s_hm = hm >= 0 && hm < 24 * 60 ? hm : 7 * 60;
    s_on = sys::ext_int("al_on", 0) != 0;
    const int d = (int)sys::ext_int("al_days", 0x3E);
    s_days = d > 0 && d < 0x80 ? d : 0x3E;
}
static void save()
{
    sys::ext_set_int("al_hm", s_hm);
    sys::ext_set_int("al_on", s_on ? 1 : 0);
    sys::ext_set_int("al_days", s_days);
}
static void hm_str(char *b, size_t n, int hm) { snprintf(b, n, "%02d:%02d", (hm / 60) % 24, hm % 60); }
static const char *days_str()
{
    if (s_days == 0x3E) { return L("Lun a Vie", "Mon to Fri"); }
    if (s_days == 0x7F) { return L("Todos los d\xC3\xAD" "as", "Every day"); }
    if (s_days == 0x41) { return L("Fin de semana", "Weekend"); }
    return L("Algunos d\xC3\xAD" "as", "Some days");
}

static lv_obj_t *xt(const lv_font_t *f, uint32_t c, const char *t, int y, lv_obj_t *p = nullptr, lv_align_t al = LV_ALIGN_TOP_MID, int x = 0)
{
    lv_obj_t *l = lv_label_create(p ? p : s_x);
    lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, t); lv_obj_align(l, al, x, y);
    return l;
}
static lv_obj_t *xbox(lv_obj_t *p, int w, int h, uint32_t bg, int radius)
{
    lv_obj_t *o = lv_obj_create(p ? p : s_x);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h); lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

/* bell drawn from rects / triangles (no glyph in the fonts): cx, top y, size s (body height) */
static void draw_bell(lv_layer_t *layer, int cx, int y, int s, uint32_t col)
{
    lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.bg_color = lv_color_hex(col);
    r.radius = s / 2; lv_area_t dome = {cx - s / 3, y, cx + s / 3, y + s * 2 / 3}; lv_draw_rect(layer, &r, &dome);
    r.radius = 0; lv_area_t body = {cx - s / 3, y + s / 3, cx + s / 3, y + s * 3 / 4}; lv_draw_rect(layer, &r, &body);
    lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t); t.color = lv_color_hex(col);
    t.p[0].x = cx - s / 3; t.p[0].y = y + s / 2; t.p[1].x = cx - s / 2; t.p[1].y = y + s * 3 / 4 + 1; t.p[2].x = cx - s / 3; t.p[2].y = y + s * 3 / 4 + 1; lv_draw_triangle(layer, &t);
    t.p[0].x = cx + s / 3; t.p[0].y = y + s / 2; t.p[1].x = cx + s / 2; t.p[1].y = y + s * 3 / 4 + 1; t.p[2].x = cx + s / 3; t.p[2].y = y + s * 3 / 4 + 1; lv_draw_triangle(layer, &t);
    r.radius = 3; lv_area_t lip = {cx - s / 2, y + s * 3 / 4, cx + s / 2, y + s * 3 / 4 + s / 8}; lv_draw_rect(layer, &r, &lip);
    r.radius = LV_RADIUS_CIRCLE; lv_area_t clap = {cx - s / 8, y + s * 7 / 8, cx + s / 8, y + s * 7 / 8 + s / 4}; lv_draw_rect(layer, &r, &clap);
    lv_area_t knob = {cx - s / 10, y - s / 8, cx + s / 10, y + s / 12}; lv_draw_rect(layer, &r, &knob);
}
static void ring_arc(lv_layer_t *layer, int r, int w, int a0, int a1, uint32_t col, lv_opa_t opa = LV_OPA_COVER)
{
    lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
    a.center.x = kC; a.center.y = kC; a.radius = r; a.width = w; a.start_angle = a0; a.end_angle = a1; a.color = lv_color_hex(col); a.opa = opa;
    lv_draw_arc(layer, &a);
}
static void draw_cv(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    switch (s_view) {
    case V_LIST: draw_bell(layer, 136, 183, 24, kAmber); break;
    case V_ADJ_H: case V_ADJ_M: {   /* 30 ticks round the rim, the active one amber */
        for (int i = 0; i < 30; i++) {
            const int32_t ang = i * 12;
            const int32_t sn = lv_trigo_sin(ang), cs = lv_trigo_cos(ang);
            const int frac = s_view == V_ADJ_H ? ((s_edit_hm / 60) % 12) * 30 : (s_edit_hm % 60) * 6;   /* hand angle, 0 = 12 o'clock */
            const bool hot = i == (((frac + 270) % 360) + 6) / 12 % 30;
            lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l); l.width = hot ? 5 : 3; l.round_start = l.round_end = 1;
            l.color = lv_color_hex(hot ? kAmber : 0x4B5160);
            const int r0 = hot ? 176 : 184, r1 = 204;
            l.p1.x = kC + (cs * r0 >> LV_TRIGO_SHIFT); l.p1.y = kC + (sn * r0 >> LV_TRIGO_SHIFT);
            l.p2.x = kC + (cs * r1 >> LV_TRIGO_SHIFT); l.p2.y = kC + (sn * r1 >> LV_TRIGO_SHIFT);
            lv_draw_line(layer, &l);
        }
        lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.radius = LV_RADIUS_CIRCLE; d.bg_color = lv_color_hex(kDim);
        lv_area_t d1 = {kC - 3, 212, kC + 3, 218}; lv_draw_rect(layer, &d, &d1);
        lv_area_t d2 = {kC - 3, 232, kC + 3, 238}; lv_draw_rect(layer, &d, &d2);
        break;
    }
    case V_RING:
        ring_arc(layer, 214, 6, 0, 360, kAmber, LV_OPA_30);   /* glow */
        ring_arc(layer, 206, 8, 0, 360, kAmber);
        ring_arc(layer, 186, 2, 0, 360, kAmber, LV_OPA_40);
        draw_bell(layer, kC, 92, 34, kAmber);
        break;
    case V_SNOOZE: {
        ring_arc(layer, 206, 8, 0, 360, 0x2A2D33);
        const int left = s_snooze_left_ms < 0 ? 0 : (int)(s_snooze_left_ms * 360 / (kSnoozeS * 1000LL));
        if (left > 0) { ring_arc(layer, 206, 8, 270, 270 + left, kAmber); }
        draw_bell(layer, kC, 128, 26, kAmber);
        break;
    }
    case V_OFF: {
        lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
        a.center.x = kC; a.center.y = 166; a.radius = 46; a.width = 6; a.start_angle = 0; a.end_angle = 360; a.color = lv_color_hex(kGreen);
        lv_draw_arc(layer, &a);
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l); l.width = 8; l.round_start = l.round_end = 1; l.color = lv_color_hex(kGreen);
        l.p1.x = kC - 20; l.p1.y = 166; l.p2.x = kC - 5; l.p2.y = 182; lv_draw_line(layer, &l);
        l.p1.x = kC - 5; l.p1.y = 182; l.p2.x = kC + 22; l.p2.y = 152; lv_draw_line(layer, &l);
        break;
    }
    }
}

static void paint()
{
    if (!s_root) { return; }
    lv_obj_clean(s_x);
    char b[64];
    switch (s_view) {
    case V_LIST: {
        lv_obj_t *h = xt(&ab_font_hanken_14, kAmber, L("ALARMA LOCAL", "LOCAL ALARM"), 96); lv_obj_set_style_text_letter_space(h, 2, 0);
        xt(&ab_font_hanken_14, kDim, "SNTP \xC2\xB7 America/Lima (UTC-5)", 120);
        lv_obj_t *c = xbox(nullptr, 292, 84, kCard, 14); lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 170);
        lv_obj_set_style_border_width(c, 2, 0); lv_obj_set_style_border_color(c, lv_color_hex(s_on ? kAmber : 0x3A3F4A), 0);
        hm_str(b, sizeof b, s_hm);
        xt(&ab_font_hanken_30, s_on ? kText : kDim, b, 10, c, LV_ALIGN_TOP_LEFT, 66);
        xt(&ab_font_hanken_14, kDim, days_str(), 50, c, LV_ALIGN_TOP_LEFT, 66);
        lv_obj_t *sw = xbox(c, 52, 30, s_on ? kGreen : 0x3A3F4A, 15); lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -16, 0);
        lv_obj_t *kn = xbox(sw, 24, 24, 0xFFFFFF, 12); lv_obj_align(kn, s_on ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, s_on ? -3 : 3, 0);
        xt(&ab_font_hanken_14, kText, L("toca: editar \xC2\xB7 gira: activar", "tap: edit \xC2\xB7 turn: on / off"), 276);
        if (s_on) { hm_str(b, sizeof b, s_hm); char nb[64]; snprintf(nb, sizeof nb, L("pr\xC3\xB3xima: %s", "next: %s"), b); xt(&ab_font_hanken_14, kAmber, nb, 302); }
        else { xt(&ab_font_hanken_14, kDim, L("desactivada", "off"), 302); }
        xt(&ab_font_hanken_14, 0x6B7280, sys::time_synced() ? L("aviso por ES8311 (sin motor)", "ES8311 tone (no motor)") : L("espera la hora SNTP para sonar", "waits for the SNTP time to ring"), 328);
        break;
    }
    case V_ADJ_H: case V_ADJ_M: {
        lv_obj_t *h = xt(&ab_font_hanken_14, kAmber, L("AJUSTAR HORA", "SET TIME"), 112); lv_obj_set_style_text_letter_space(h, 2, 0);
        for (int k = 0; k < 2; k++) {
            const bool act = (k == 0) == (s_view == V_ADJ_H);
            lv_obj_t *bx = xbox(nullptr, 110, 92, act ? 0x2A2110 : 0x1E2430, 12); lv_obj_align(bx, LV_ALIGN_TOP_MID, k ? 66 : -66, 180);
            if (act) { lv_obj_set_style_border_width(bx, 3, 0); lv_obj_set_style_border_color(bx, lv_color_hex(kAmber), 0); }
            snprintf(b, sizeof b, "%02d", k ? s_edit_hm % 60 : s_edit_hm / 60);
            xt(&ab_font_digits_64, act ? kAmber : kText, b, 0, bx, LV_ALIGN_CENTER, 0);
        }
        xt(&ab_font_hanken_14, kText, s_view == V_ADJ_H ? L("gira 24\xC2\xB0: cambia hora", "turn 24\xC2\xB0: hours") : L("gira 24\xC2\xB0: cambia minutos", "turn 24\xC2\xB0: minutes"), 290);
        xt(&ab_font_hanken_14, kDim, s_view == V_ADJ_H ? L("toca: pasar a minutos y guardar", "tap: minutes, then save") : L("toca: guardar", "tap: save"), 314);
        xt(&ab_font_hanken_14, 0x6B7280, "America/Lima", 338);
        break;
    }
    case V_RING: {
        hm_str(b, sizeof b, s_hm);
        xt(&ab_font_digits_64, kText, b, 146);
        xt(&ab_font_hanken_14, kAmber, L("Alarma \xC2\xB7 tono ES8311", "Alarm \xC2\xB7 ES8311 tone"), 232);
        lv_obj_t *p = xbox(nullptr, 112, 38, kGreen, 19); lv_obj_align(p, LV_ALIGN_TOP_MID, -64, 262);
        xt(&ab_font_hanken_14, 0x00140C, L("Posponer", "Snooze"), 0, p, LV_ALIGN_CENTER, 0);
        lv_obj_t *o = xbox(nullptr, 112, 38, 0x1A0E10, 19); lv_obj_align(o, LV_ALIGN_TOP_MID, 64, 262);
        lv_obj_set_style_border_width(o, 2, 0); lv_obj_set_style_border_color(o, lv_color_hex(kRed), 0);
        xt(&ab_font_hanken_14, kRed, L("Apagar", "Stop"), 0, o, LV_ALIGN_CENTER, 0);
        xt(&ab_font_hanken_14, kText, L("toca = +5 min \xC2\xB7 gira = apagar", "tap = +5 min \xC2\xB7 turn = stop"), 314);
        break;
    }
    case V_SNOOZE: {
        xt(&ab_font_hanken_22, kText, L("Pospuesta +5 min", "Snoozed +5 min"), 172);
        hm_str(b, sizeof b, s_snooze_hm);
        xt(&ab_font_digits_64, kAmber, b, 204);
        xt(&ab_font_hanken_14, kText, L("vuelve a Bloqueo con aviso", "back to Lock, it rings again"), 290);
        xt(&ab_font_hanken_14, 0x6B7280, L("SNTP Lima \xC2\xB7 PWR = posponer", "SNTP Lima \xC2\xB7 PWR = snooze"), 314);
        break;
    }
    case V_OFF: default: {
        xt(&ab_font_hanken_22, kText, L("Alarma apagada", "Alarm off"), 236);
        hm_str(b, sizeof b, s_hm); char nb[64];
        { static const char *const kD[] = {"dom", "lun", "mar", "mi\xC3\xA9", "jue", "vie", "s\xC3\xA1" "b"}, *const kDe[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
          time_t now = time(nullptr); struct tm t = {}; localtime_r(&now, &t);
          int nd = -1; for (int k = 1; k <= 7; k++) { if (s_days & (1 << ((t.tm_wday + k) % 7))) { nd = k; break; } }
          if (nd == 1 || !sys::time_synced()) { snprintf(nb, sizeof nb, L("pr\xC3\xB3xima: ma\xC3\xB1" "ana %s", "next: tomorrow %s"), b); }
          else { const int w = (t.tm_wday + (nd < 0 ? 1 : nd)) % 7; snprintf(nb, sizeof nb, L("pr\xC3\xB3xima: %s %s", "next: %s %s"), language() == LANG_EN ? kDe[w] : kD[w], b); } }
        xt(&ab_font_hanken_14, kText, nb, 274);
        xt(&ab_font_hanken_14, kGreen, L("vuelve al Reloj en 1,2 s", "back to the Clock in 1.2 s"), 300);
        break;
    }
    }
    lv_obj_invalidate(s_cv);
}

static void stop_tone() { if (s_tone) { lv_timer_delete(s_tone); s_tone = nullptr; } }   /* the last 0.9 s tone just ends (ab_sfx_stop would mute every sound for 5 s) */
static void stop_auto() { if (s_auto) { lv_timer_delete(s_auto); s_auto = nullptr; } }
void hide()
{
    stop_tone(); stop_auto();
    if (!visible()) { return; }
    if (s_view == V_RING) { s_snooze_left_ms = -1; ESP_UTILS_LOGI("alarm: hidden while ringing -> off"); }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clean(s_x);
}
static void after(int ms, void (*fn)())
{
    stop_auto();
    s_auto = lv_timer_create([](lv_timer_t *t) { auto f = (void (*)())lv_timer_get_user_data(t); s_auto = nullptr; lv_timer_delete(t); f(); }, ms, (void *)fn);
}
static void show(int v)
{
    s_view = v;
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
}
static void snooze()
{
    stop_tone();
    s_snooze_left_ms = kSnoozeS * 1000LL;
    s_snooze_hm = (s_hm + kSnoozeS / 60) % (24 * 60);
    if (sys::time_synced()) { time_t now = time(nullptr); struct tm t = {}; localtime_r(&now, &t); s_snooze_hm = (t.tm_hour * 60 + t.tm_min + kSnoozeS / 60) % (24 * 60); }
    ESP_UTILS_LOGI("alarm: snooze +%d s", kSnoozeS);
    ab_sfx_play(AB_SFX_CONFIRM);
    show(V_SNOOZE);
    after(1500, [] { if (visible() && s_view == V_SNOOZE) { hide(); } });   /* back to Lock; the snooze keeps counting */
}
static void turn_off()
{
    stop_tone();
    s_snooze_left_ms = -1;
    ESP_UTILS_LOGI("alarm: off");
    ab_sfx_play(AB_SFX_CONFIRM);
    show(V_OFF);
    after(1200, [] { if (visible() && s_view == V_OFF) { hide(); } });
}
static void build();
static void fire()
{
    if (!s_root) { build(); }
    (void)energy::wake();
    s_ring_ms = 0;
    show(V_RING);
    stop_tone();
    ab_sfx_play(AB_SFX_ALARM);
    s_tone = lv_timer_create([](lv_timer_t *) {
        s_ring_ms += kToneEveryMs;
        if (s_ring_ms >= kRingMaxS * 1000) { ESP_UTILS_LOGI("alarm: rang %d s without an answer -> snooze", kRingMaxS); snooze(); return; }
        ab_sfx_play(AB_SFX_ALARM);
    }, kToneEveryMs, nullptr);
    ESP_UTILS_LOGI("alarm: ringing %02d:%02d", s_hm / 60, s_hm % 60);
}
static void check_at(int hh, int mm, int wday, int elapsed_ms)
{
    if (s_snooze_left_ms >= 0 && !ringing()) {
        s_snooze_left_ms -= elapsed_ms;
        if (visible() && s_view == V_SNOOZE) { lv_obj_invalidate(s_cv); }
        if (s_snooze_left_ms <= 0) { s_snooze_left_ms = -1; fire(); return; }
    }
    if (!s_on || ringing()) { return; }
    const int mow = wday * 24 * 60 + hh * 60 + mm;
    if (hh * 60 + mm != s_hm || !(s_days & (1 << wday)) || s_last_fire == mow) { return; }
    s_last_fire = mow;
    fire();
}
static void check_cb(lv_timer_t *)
{
    const uint32_t now = lv_tick_get();
    const int el = (int)(now - s_last_tick); s_last_tick = now;
    if (!sys::time_synced()) {   /* never ring on an unsynced clock; a running snooze still counts */
        if (s_snooze_left_ms >= 0) { check_at(-1, -1, 0, el); }
        return;
    }
    time_t t = time(nullptr); struct tm lt = {}; localtime_r(&t, &lt);
    check_at(lt.tm_hour, lt.tm_min, lt.tm_wday, el);
}
void init()
{
    load();
    if (!s_check) { s_last_tick = lv_tick_get(); s_check = lv_timer_create(check_cb, 1000, nullptr); }
}

static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - kC), (float)(p.x - kC)) * 180.0f / (float)M_PI; }
static void rotate(int d)
{
    switch (s_view) {
    case V_LIST: s_on = !s_on; save(); ab_sfx_play(AB_SFX_TICK); paint(); break;
    case V_ADJ_H: s_edit_hm = ((s_edit_hm / 60 + d + 24) % 24) * 60 + s_edit_hm % 60; ab_sfx_play(AB_SFX_TICK); paint(); break;
    case V_ADJ_M: s_edit_hm = (s_edit_hm / 60) * 60 + (s_edit_hm % 60 + d + 60) % 60; ab_sfx_play(AB_SFX_TICK); paint(); break;
    case V_RING: turn_off(); break;
    default: break;
    }
}
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; rotate(+1); if (!visible() || s_view >= V_RING) { s_ang_acc = 0; return; } }
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; rotate(-1); if (!visible() || s_view >= V_RING) { s_ang_acc = 0; return; } }
}
static void tap(const lv_point_t &p)
{
    switch (s_view) {
    case V_LIST: s_edit_hm = s_hm; ab_sfx_play(AB_SFX_TICK); show(V_ADJ_H); break;
    case V_ADJ_H: ab_sfx_play(AB_SFX_TICK); show(V_ADJ_M); break;
    case V_ADJ_M: s_hm = s_edit_hm; s_on = true; s_last_fire = -1; save(); ab_sfx_play(AB_SFX_CONFIRM); show(V_LIST);
        ESP_UTILS_LOGI("alarm: set %02d:%02d on", s_hm / 60, s_hm % 60); break;
    case V_RING: if (p.x > kC + 8 && p.y >= 250 && p.y <= 312) { turn_off(); } else { snooze(); } break;
    case V_SNOOZE: hide(); break;
    case V_OFF: hide(); break;
    }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        if (energy::swallow_tap()) { s_drag = false; return; }
        s_p0 = p; s_t0 = lv_tick_get(); s_drag = true;
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = (rx * rx + ry * ry) >= kBezelMin * kBezelMin && s_view <= V_RING;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_drag && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED && s_drag) {
        s_drag = false;
        const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
        if (s_bezel) {
            bezel_track(p);
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) { return; }
        }
        if (dy >= kSwipeMin && std::abs(dy) > std::abs(dx) && s_view != V_RING) {   /* back */
            ab_sfx_play(AB_SFX_BACK);
            if (s_view == V_ADJ_H || s_view == V_ADJ_M) { show(V_LIST); } else { hide(); }
            return;
        }
        if (std::abs(dx) < kTapMax && std::abs(dy) < kTapMax && lv_tick_elaps(s_t0) < 700) { tap(p); }
    }
}
static void build()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    s_x = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_x); lv_obj_set_size(s_x, 466, 466);
    lv_obj_remove_flag(s_x, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_cv = lv_obj_create(s_root);   /* above the labels: the bell sits on the alarm card */
    lv_obj_remove_style_all(s_cv); lv_obj_set_size(s_cv, 466, 466);
    lv_obj_remove_flag(s_cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cv, draw_cv, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}
void open()
{
    load();
    if (!s_root) { build(); }
    show(V_LIST);
}
bool on_pwr()
{
    if (ringing()) { snooze(); return true; }
    if (visible()) { hide(); }
    return false;
}
void sim_view(int view)
{
    load();
    if (!s_root) { build(); }
    stop_tone(); stop_auto();
    s_edit_hm = s_hm;
    if (view == V_SNOOZE && s_snooze_left_ms < 0) { s_snooze_left_ms = kSnoozeS * 1000LL; s_snooze_hm = (s_hm + 5) % (24 * 60); }
    show(view);
}
void apply_remote(int hh, int mm, bool on, int days_mask)
{
    load();
    if (hh >= 0 && hh < 24 && mm >= 0 && mm < 60) { s_hm = hh * 60 + mm; }
    s_on = on;
    if (days_mask > 0 && days_mask < 0x80) { s_days = days_mask; }
    s_last_fire = -1;
    save();
    if (visible()) { paint(); }
}
void get_state(int *hh, int *mm, bool *on, int *days_mask)
{
    load();
    if (hh) { *hh = (s_hm / 60) % 24; }
    if (mm) { *mm = s_hm % 60; }
    if (on) { *on = s_on; }
    if (days_mask) { *days_mask = s_days; }
}
void sim_set(int hh, int mm, bool on) { load(); s_hm = hh * 60 + mm; s_on = on; s_last_fire = -1; save(); if (visible()) { paint(); } }
void sim_check(int hh, int mm, int wday) { load(); check_at(hh, mm, wday, 0); }
void sim_snooze_elapse(int s) { if (s_snooze_left_ms >= 0) { check_at(-1, -1, 0, s * 1000); } }

} // namespace ai_buddy::alarm
