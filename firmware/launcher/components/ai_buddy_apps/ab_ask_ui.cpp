/* ai-buddy 0.6.2-a: ¿Permitir? card (see ab_ask_ui.hpp). Project code. */
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbAsk"
#include "esp_lib_utils.h"
#include "ab_ask_ui.hpp"
#include "ab_hub_hook.h"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_system.hpp"
#include "ab_energy.hpp"
#include "ab_lockface.h"
#include "ab_alarm_ui.hpp"
#include "ab_focus_ui.hpp"
#include "ab_escuchar_store.h"
#if AB_PATIO_FEED
#include "ab_patio_feed.h"
#endif

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::ask {

enum St { ASK = 0, DENY, DONE_OK, DONE_NO, TIMEOUT, CANCELLED };
static constexpr int kC = 233, kBezelMin = 150, kTapMax = 20;
static constexpr float kStepDeg = 24.0f;
static constexpr uint32_t kTimeoutMs = 60000, kResultMs = 1200;
static constexpr uint32_t kGreen = 0x2EE6A6, kRed = 0xF0525B, kAmber = 0xF59E0B, kDim = 0x9CA3AF;

static lv_obj_t *s_root, *s_arc, *s_hdr, *s_risk, *s_timer_l, *s_box, *s_title, *s_body, *s_big, *s_hint, *s_mark, *s_btn_ok, *s_btn_no;
static lv_timer_t *s_poll;
static ab_hub_ask_t s_cur;
static int s_st = ASK;
static int s_pct = 1000; static uint32_t s_arc_col = 0x34D399;   /* countdown ring, drawn by hand (no lv_arc in this build) */
static bool s_live;          /* a request is waiting for the user's answer */
static uint32_t s_t0, s_done_at, s_timeout_ms = kTimeoutMs;
static bool s_is_patio;
static char s_patio_id[48];
static char s_patio_risk[12];
static lv_point_t s_p0; static uint32_t s_pt0;
static bool s_bezel, s_bezel_moved; static float s_ang_last, s_ang_acc;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

static lv_obj_t *label(const lv_font_t *f, uint32_t c, int y, int w)
{
    lv_obj_t *l = lv_label_create(s_root);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (w > 0) { lv_obj_set_width(l, w); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); }
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

static void paint()
{
    if (!s_root) { return; }
    const bool done = s_st >= DONE_OK;
    const uint32_t col = s_st == DENY || s_st == DONE_NO ? kRed : s_st == DONE_OK ? kGreen : s_st == TIMEOUT || s_st == CANCELLED ? kAmber : sys::accent();
    char hdr[64];
    snprintf(hdr, sizeof hdr, "%s%s%s", s_cur.agent[0] ? s_cur.agent : "", s_cur.agent[0] ? " \xC2\xB7 " : "", tr(T_ASK_HDR));
    lv_label_set_text(s_hdr, hdr);
    lv_label_set_text(s_title, s_cur.title[0] ? s_cur.title : "-");
    lv_label_set_text(s_body, s_cur.body);
    if (s_cur.body[0]) { lv_obj_remove_flag(s_body, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_body, LV_OBJ_FLAG_HIDDEN); }
    static const int kBig[] = {T_ASK_ALLOW, T_ASK_DENY, T_ASK_OK, T_ASK_NO, T_ASK_TIMEOUT, T_ASK_CANCEL};
    lv_label_set_text(s_big, tr(kBig[s_st]));
    lv_obj_set_style_text_color(s_big, lv_color_hex(done ? col : (s_st == DENY ? kRed : 0xFFFFFF)), 0);
    const int hint = s_st == ASK ? T_ASK_HINT : s_st == DENY ? T_ASK_HINT_D : s_st == TIMEOUT ? T_ASK_TIMEOUT_H : s_st == CANCELLED ? T_ASK_CANCEL_H : T_ASK_SENT;
    lv_label_set_text(s_hint, tr(hint));
    s_arc_col = col; lv_obj_invalidate(s_arc);
    lv_obj_set_style_border_color(s_box, lv_color_hex(s_st == DENY ? kRed : 0x334155), 0);
    if (s_risk) {
        const char *rk = s_patio_risk[0] ? s_patio_risk : "medium";
        const uint32_t rcol = !strcmp(rk, "high") ? kRed : !strcmp(rk, "low") ? kGreen : kAmber;
        lv_label_set_text(s_risk, !strcmp(rk, "high") ? "HIGH RISK" : !strcmp(rk, "low") ? "LOW RISK" : "MEDIUM");
        lv_obj_set_style_bg_color(s_risk, lv_color_hex(rcol), 0);
        lv_obj_set_style_text_color(s_risk, lv_color_hex(!strcmp(rk, "high") ? 0xFFFFFF : 0x0B1018), 0);
    }
    if (s_btn_ok && s_btn_no) {
        if (done) {
            lv_obj_add_flag(s_btn_ok, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_btn_no, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_big, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(s_btn_ok, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_btn_no, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_big, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (done) { lv_obj_remove_flag(s_mark, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_mark, LV_OBJ_FLAG_HIDDEN); }
    lv_obj_set_style_border_color(s_mark, lv_color_hex(col), 0);
    lv_obj_set_style_bg_color(s_mark, lv_color_hex(col), 0);
}

static void finish(int st)
{
    const bool answer = s_live && (st == DONE_OK || st == DONE_NO || st == TIMEOUT);
    if (answer) {
        if (s_is_patio) {
#if AB_PATIO_FEED && defined(ESP_PLATFORM)
            if (st == DONE_OK || st == DONE_NO) {
                ab_patio_approval_resolve(s_patio_id, st == DONE_OK);
            }
#endif
        } else {
            const ab_hub_ops_t *ops = ab_hub_ops();
            if (ops && ops->answer) { ops->answer(s_cur.id, st == DONE_OK ? 1 : 0); }
        }
        ESP_UTILS_LOGI("ask: %s", st == DONE_OK ? "allowed (touch)" : st == DONE_NO ? "denied (touch)" : "timed out (expired)");
    }
    s_live = false;
    s_st = st; s_done_at = lv_tick_get();
    ab_sfx_play(st == DONE_OK ? AB_SFX_APPROVE : st == CANCELLED ? AB_SFX_TICK : AB_SFX_BACK);
    s_pct = 0; lv_obj_invalidate(s_arc);
    paint();
}

static void show(const ab_hub_ask_t &a)
{
    if (!s_root) { return; }
    if (s_live) { finish(DONE_NO); }   /* a new request replaces an unanswered one: the old one is denied, never allowed */
    s_cur = a; s_st = ASK; s_live = true; s_t0 = lv_tick_get(); s_done_at = 0; s_is_patio = false; s_patio_id[0] = 0; snprintf(s_patio_risk, sizeof s_patio_risk, "medium"); s_timeout_ms = kTimeoutMs;
    energy::wake();
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    s_pct = 1000; lv_obj_invalidate(s_arc);
    ab_sfx_play(AB_SFX_CATEGORY);
    ESP_UTILS_LOGI("ask: card shown");
    paint();
}


#if AB_PATIO_FEED && defined(ESP_PLATFORM)
static void show_patio(const ab_patio_approval_t &apr)
{
    if (!s_root || !apr.valid) { return; }
    if (s_live && s_is_patio && !strcmp(s_patio_id, apr.id)) { return; }
    if (s_live) { finish(DONE_NO); }
    memset(&s_cur, 0, sizeof s_cur);
    strlcpy(s_cur.id, apr.id, sizeof s_cur.id);
    strlcpy(s_cur.agent, apr.agent_id, sizeof s_cur.agent);
    strlcpy(s_cur.title, apr.action, sizeof s_cur.title);
    strlcpy(s_cur.body, apr.summary, sizeof s_cur.body);
    strlcpy(s_patio_id, apr.id, sizeof s_patio_id);
    strlcpy(s_patio_risk, apr.risk[0] ? apr.risk : "medium", sizeof s_patio_risk);
    uint32_t rem_ms = apr.remaining_sec * 1000u;
    if (rem_ms < 5000u) { rem_ms = 5000u; }
    if (rem_ms > 300000u) { rem_ms = 300000u; }
    s_timeout_ms = rem_ms;
    s_is_patio = true;
    s_st = ASK; s_live = true; s_t0 = lv_tick_get(); s_done_at = 0;
    energy::wake();
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    s_pct = 1000; lv_obj_invalidate(s_arc);
    ab_sfx_play(AB_SFX_CATEGORY);
    ESP_UTILS_LOGI("ask: patio approval shown (%s)", s_patio_id);
    paint();
}
#endif

static void draw_ring(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = kC; d.center.y = kC; d.radius = 224; d.width = 6; d.rounded = 1;
    d.start_angle = 0; d.end_angle = 360; d.color = lv_color_hex(0x1F2937);
    lv_draw_arc(layer, &d);
    if (s_pct > 0) {
        d.start_angle = 270; d.end_angle = 270 + s_pct * 360 / 1000; if (d.end_angle >= 630) { d.end_angle = 629; }
        d.color = lv_color_hex(s_arc_col);
        lv_draw_arc(layer, &d);
    }
}
static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - kC), (float)(p.x - kC)) * 180.0f / (float)M_PI; }

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in || !s_live) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_pt0 = lv_tick_get();
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = rx * rx + ry * ry >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        const float a = angle_of(p);
        float d = a - s_ang_last;
        if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
        s_ang_last = a; s_ang_acc += d;
        if (s_ang_acc <= -kStepDeg && s_st == ASK) { s_st = DENY; s_bezel_moved = true; s_ang_acc = 0; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (s_ang_acc >= kStepDeg && s_st == DENY) { s_st = ASK; s_bezel_moved = true; s_ang_acc = 0; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (std::fabs(s_ang_acc) >= kStepDeg) { s_bezel_moved = true; s_ang_acc = 0; }
    } else if (code == LV_EVENT_RELEASED) {
        if (energy::swallow_tap()) { return; }
        const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
        if (s_bezel_moved) { return; }
        const bool tap = std::abs(dx) < kTapMax && std::abs(dy) < kTapMax && lv_tick_elaps(s_pt0) < 700;
        if (tap) { finish(s_st == ASK ? DONE_OK : DONE_NO); }
        else if (s_st == ASK) { s_st = DENY; ab_sfx_play(AB_SFX_TICK); paint(); }   /* a swipe never allows: it goes to ¿Denegar? */
    }
}

static void tick(lv_timer_t *)
{
    const ab_hub_ops_t *ops = ab_hub_ops();
    if (ops && ops->ask_poll) {
        ab_hub_ask_t a;
        const int f = ops->ask_poll(&a);
        if (f == AB_HUB_ASK_NEW) { show(a); }
        else if (f == AB_HUB_ASK_CANCEL && s_live && !strcmp(a.id, s_cur.id)) { s_live = false; finish(CANCELLED); ESP_UTILS_LOGI("ask: withdrawn by the Mac"); }
    }
    /* 0.6.5-a: apply remote Mac config / alarm / focus / context face updates on the LVGL UI thread */
    if (ops && ops->sync_poll) {
        ab_hub_sync_t sy;
        if (ops->sync_poll(&sy)) {
            if (sy.mask & AB_SYNC_FACE) {
                ab_mood_t m = AB_MOOD_SOFT;
                if (!strcmp(sy.face_mode, "agents")) m = AB_MOOD_FOCUSED;
                else if (!strcmp(sy.face_mode, "media")) m = AB_MOOD_HAPPY;
                else if (!strcmp(sy.face_mode, "call")) m = AB_MOOD_LISTENING;
                else if (!strcmp(sy.face_mode, "focus")) m = AB_MOOD_ANGRY;
                ab_lockface_set_mood(m);
            }
            if (sy.mask & AB_SYNC_CFG) {
                if (sy.bright >= 10 && sy.bright <= 100) sys::set_brightness(sy.bright);
                if (sy.vol >= 0 && sy.vol <= 100) sys::set_volume(sy.vol);
                if (sy.sfx >= 0) sys::set_sfx_on(sy.sfx != 0);
                if (sy.lang_en >= 0) set_language(sy.lang_en ? LANG_EN : LANG_ES);
                if (sy.gyro >= 0) sys::set_gyro_enabled(sy.gyro != 0);
#if AB_V6_FLOW
                if (sy.gnav >= 0) sys::set_gyro_nav(sy.gnav != 0);
#endif
                if (sy.aod >= 0) sys::set_lock_aod(sy.aod != 0);
            }
            if (sy.mask & AB_SYNC_ALARM) {
                alarm::apply_remote(sy.al_hh, sy.al_mm, sy.al_on != 0, sy.al_days);
            }
            if (sy.mask & AB_SYNC_FOCUS) {
                focus::apply_remote(sy.fc_min, sy.fc_on != 0);
            }
            if ((sy.mask & (AB_SYNC_CFG | AB_SYNC_PUSH)) && ops->cfg_report) {
                ab_esc_store_stats_t es = {};
                ab_escuchar_store_stats(&es);
                const int su = (int)(es.fs_used / 1024u);
                const int st = (int)(es.fs_total > 0 ? es.fs_total / 1024u : 16384u);
                int gnav = 0;
#if AB_V6_FLOW
                gnav = sys::gyro_nav() ? 1 : 0;
#endif
                ops->cfg_report(sys::brightness(), sys::volume(), sys::sfx_on() ? 1 : 0,
                                language() == LANG_EN ? 1 : 0, sys::gyro_enabled() ? 1 : 0,
                                gnav, sys::lock_aod() ? 1 : 0, su, st);
            }
            if ((sy.mask & (AB_SYNC_ALARM | AB_SYNC_PUSH)) && ops->alarm_report) {
                int hh = 7, mm = 0, dm = 0x3E; bool on = false;
                alarm::get_state(&hh, &mm, &on, &dm);
                ops->alarm_report(hh, mm, on ? 1 : 0, dm);
            }
            if ((sy.mask & (AB_SYNC_FOCUS | AB_SYNC_PUSH)) && ops->focus_report) {
                int fm = 25; bool act = false;
                focus::get_state(&fm, &act);
                ops->focus_report(fm, act ? 1 : 0);
            }
        }
    }
#if AB_PATIO_FEED && defined(ESP_PLATFORM)
    {
        ab_patio_approval_t apr;
        if (ab_patio_approval_snapshot(&apr) && apr.valid) {
            if (!s_live || !s_is_patio || strcmp(s_patio_id, apr.id) != 0) {
                show_patio(apr);
            }
        }
    }
#endif
    if (!visible()) { return; }
    lv_obj_move_foreground(s_root);
    if (s_live) {
        lv_display_trigger_activity(nullptr);   /* keep the panel awake while a request waits */
        const uint32_t el = lv_tick_elaps(s_t0);
        const uint32_t lim = s_timeout_ms ? s_timeout_ms : kTimeoutMs;
        if (el >= lim) { finish(TIMEOUT); return; }
        { const int np = (int)(1000 - el * 1000 / lim); if (np / 5 != s_pct / 5) { s_pct = np; lv_obj_invalidate(s_arc); } }
        if (s_timer_l) {
            unsigned rem_s = (unsigned)((lim - el + 999u) / 1000u);
            lv_label_set_text_fmt(s_timer_l, "%us", rem_s);
        }
    } else if (s_done_at && lv_tick_elaps(s_done_at) >= kResultMs) {
        s_done_at = 0;
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }
}

void init()
{
    if (s_root) { return; }
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    s_arc = lv_obj_create(s_root);   /* countdown around the bezel */
    lv_obj_remove_style_all(s_arc);
    lv_obj_set_size(s_arc, 466, 466);
    lv_obj_remove_flag(s_arc, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_event_cb(s_arc, draw_ring, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_hdr = label(&ab_font_hanken_14, kDim, 86, 300);
    lv_obj_set_style_text_letter_space(s_hdr, 1, 0);
    s_box = lv_obj_create(s_root);   /* the command / action, in a dark box like the sheet */
    lv_obj_remove_style_all(s_box);
    lv_obj_set_size(s_box, 320, 92);
    lv_obj_align(s_box, LV_ALIGN_TOP_MID, 0, 116);
    lv_obj_set_style_radius(s_box, 16, 0);
    lv_obj_set_style_bg_color(s_box, lv_color_hex(0x111827), 0);
    lv_obj_set_style_bg_opa(s_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_box, 2, 0);
    lv_obj_remove_flag(s_box, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_title = lv_label_create(s_box);
    lv_obj_set_style_text_font(s_title, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_title, 296);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_title, 66);
    lv_obj_center(s_title);
    s_body = label(&ab_font_hanken_14, kDim, 216, 300);
    lv_obj_set_height(s_body, 40);
    lv_label_set_long_mode(s_body, LV_LABEL_LONG_DOT);
    s_mark = lv_obj_create(s_root);   /* result dot (green allowed, red denied, amber timed out / cancelled) */
    lv_obj_remove_style_all(s_mark);
    lv_obj_set_size(s_mark, 26, 26);
    lv_obj_align(s_mark, LV_ALIGN_TOP_MID, 0, 262);
    lv_obj_set_style_radius(s_mark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_mark, 3, 0);
    lv_obj_set_style_bg_opa(s_mark, LV_OPA_40, 0);
    lv_obj_remove_flag(s_mark, LV_OBJ_FLAG_CLICKABLE);
    s_big = label(&ab_font_hanken_30, 0xFFFFFF, 296, 0);
    s_risk = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_risk, &ab_font_hanken_14, 0);
    lv_obj_set_style_bg_opa(s_risk, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_risk, 10, 0);
    lv_obj_set_style_pad_hor(s_risk, 10, 0);
    lv_obj_set_style_pad_ver(s_risk, 3, 0);
    lv_obj_align(s_risk, LV_ALIGN_TOP_MID, -32, 54);
    lv_obj_remove_flag(s_risk, LV_OBJ_FLAG_CLICKABLE);
    s_timer_l = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_timer_l, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_timer_l, lv_color_hex(kAmber), 0);
    lv_obj_align(s_timer_l, LV_ALIGN_TOP_MID, 54, 57);
    lv_obj_remove_flag(s_timer_l, LV_OBJ_FLAG_CLICKABLE);

    s_btn_ok = lv_button_create(s_root);
    lv_obj_set_size(s_btn_ok, 126, 48);
    lv_obj_align(s_btn_ok, LV_ALIGN_TOP_MID, -70, 294);
    lv_obj_set_style_radius(s_btn_ok, 24, 0);
    lv_obj_set_style_bg_color(s_btn_ok, lv_color_hex(kGreen), 0);
    lv_obj_set_style_border_width(s_btn_ok, 0, 0);
    lv_obj_t *ok_l = lv_label_create(s_btn_ok);
    lv_obj_set_style_text_font(ok_l, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(ok_l, lv_color_hex(0x06201A), 0);
    lv_label_set_text(ok_l, "Approve");
    lv_obj_center(ok_l);
    lv_obj_add_event_cb(s_btn_ok, [](lv_event_t *) {
        if (s_live && !energy::swallow_tap()) { finish(DONE_OK); }
    }, LV_EVENT_CLICKED, nullptr);

    s_btn_no = lv_button_create(s_root);
    lv_obj_set_size(s_btn_no, 126, 48);
    lv_obj_align(s_btn_no, LV_ALIGN_TOP_MID, 70, 294);
    lv_obj_set_style_radius(s_btn_no, 24, 0);
    lv_obj_set_style_bg_color(s_btn_no, lv_color_hex(kRed), 0);
    lv_obj_set_style_border_width(s_btn_no, 0, 0);
    lv_obj_t *no_l = lv_label_create(s_btn_no);
    lv_obj_set_style_text_font(no_l, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(no_l, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(no_l, "Deny");
    lv_obj_center(no_l);
    lv_obj_add_event_cb(s_btn_no, [](lv_event_t *) {
        if (s_live && !energy::swallow_tap()) { finish(DONE_NO); }
    }, LV_EVENT_CLICKED, nullptr);

    s_hint = label(&ab_font_hanken_14, kDim, 354, 300);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_poll = lv_timer_create(tick, 200, nullptr);
}

void sim_show(const char *agent, const char *title, const char *body)
{
    ab_hub_ask_t a; memset(&a, 0, sizeof a);
    snprintf(a.id, sizeof a.id, "sim%u", (unsigned)lv_tick_get());
    snprintf(a.agent, sizeof a.agent, "%s", agent ? agent : "");
    snprintf(a.title, sizeof a.title, "%s", title ? title : "");
    snprintf(a.body, sizeof a.body, "%s", body ? body : "");
    show(a);
}
void sim_cancel() { if (s_live) { s_live = false; finish(CANCELLED); } }
void sim_deny_mode(bool on) { if (s_live) { s_st = on ? DENY : ASK; paint(); } }
void sim_finish(int result) { if (s_live) { finish(result == 1 ? DONE_OK : result == 2 ? TIMEOUT : DONE_NO); } }

} // namespace ai_buddy::ask
