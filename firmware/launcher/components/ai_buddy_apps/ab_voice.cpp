#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_voice.hpp"
#include "ab_xz.h"
#include "ab_music.h"
#include "ab_music_ui.hpp"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_ring.hpp"
#include "ab_xz_proto.h"

LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)

namespace ai_buddy::voice {

static constexpr int kSwipeMin = 60, kTapMax = 24;
static lv_obj_t *s_root, *s_state_lbl, *s_text_lbl;
static lv_timer_t *s_poll, *s_close_tm;
static Origin s_from = FROM_LOCK;
static bool s_active;
static int s_mood = AB_MOOD_HAPPY;
static lv_point_t s_p0; static uint32_t s_t0;
static int s_pending;                 /* XZ_ACT_* asked by xiaozhi (MCP open_app / go_home), run when it finishes talking */
static lv_timer_t *s_act_tm;

const char *home_agent() { return "xiaozhi"; }
bool active() { return s_active; }

static void hide_now()
{
    if (s_close_tm) { lv_timer_delete(s_close_tm); s_close_tm = nullptr; }
    if (s_act_tm) { lv_timer_delete(s_act_tm); s_act_tm = nullptr; }
    s_pending = 0;
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_active = false;
    ab_lockface_set_look(0, 0);
    ab_lockface_set_mood(AB_MOOD_SOFT);
    if (s_from == FROM_RING) { lock::unlock(); }   /* back to the ring; from the lock, stay on the Cara */
}
static void close_later(uint32_t ms)
{
    if (s_close_tm) { lv_timer_delete(s_close_tm); }
    s_close_tm = lv_timer_create([](lv_timer_t *) { s_close_tm = nullptr; hide_now(); }, ms, nullptr);
    lv_timer_set_repeat_count(s_close_tm, 1);
}

/* Voice -> OS (0.4.4): hang up, close the layer, then open the app on the ring. Navigation only. */
static void run_action()
{
    const int act = s_pending; s_pending = 0;
    if (s_act_tm) { lv_timer_delete(s_act_tm); s_act_tm = nullptr; }
    if (!act || !s_active) { return; }
    ESP_UTILS_LOGI("voice: action %d", act);
    ab_xz_stop();
    lv_label_set_text(s_state_lbl, "");
    if (s_close_tm) { lv_timer_delete(s_close_tm); }
    s_close_tm = lv_timer_create([](lv_timer_t *t) {
        const int a = (int)(intptr_t)lv_timer_get_user_data(t);
        s_close_tm = nullptr;
        if (a == XZ_ACT_LOCK) { s_from = FROM_LOCK; hide_now(); lock::show(); return; }
        s_from = FROM_RING; hide_now();   /* FROM_RING: leaves the lock for the ring */
        ring::voice_open(a == XZ_ACT_UNLOCK ? XZ_ACT_HOME : a);
    }, 700, (void *)(intptr_t)act);   /* the speaker is released by then (Música shares it) */
    lv_timer_set_repeat_count(s_close_tm, 1);
}

static const char *err_text(int err)
{
    static char b[64];
    switch (err) {
    case AB_XZ_ERR_NO_ACTIVATION: return tr(T_V_NO_ACT);
    case AB_XZ_ERR_NO_WIFI: return tr(T_V_NO_WIFI);
    case AB_XZ_ERR_CONNECT: return tr(T_V_CONNECT);
    case AB_XZ_ERR_HELLO: return tr(T_V_HELLO);
    case AB_XZ_ERR_AUDIO: return tr(T_V_AUDIO);
    case AB_XZ_ERR_ACTIVATE: snprintf(b, sizeof b, tr(T_V_ACTIVATE), ab_xz_activation_code()); return b;
    case AB_XZ_ERR_CLOSED: return tr(T_V_CLOSED);
    default: return tr(T_V_NOMEM);
    }
}

static void show_state(int st)
{
    switch (st) {
    case AB_XZ_CONNECTING: lv_label_set_text(s_state_lbl, tr(T_V_CONNECTING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(AB_MOOD_NEUTRAL); break;
    case AB_XZ_LISTENING: lv_label_set_text(s_state_lbl, tr(T_V_LISTENING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(AB_MOOD_LISTENING); break;
    case AB_XZ_THINKING: lv_label_set_text(s_state_lbl, tr(T_V_THINKING)); ab_lockface_set_mood(AB_MOOD_NEUTRAL); ab_lockface_set_look(14, -16); break;
    case AB_XZ_SPEAKING: lv_label_set_text(s_state_lbl, tr(T_V_SPEAKING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood((ab_mood_t)s_mood); break;
    default: break;
    }
    ESP_UTILS_LOGI("voice: state %d", st);
}

static void poll_cb(lv_timer_t *)
{
    ab_xz_event_t ev;
    while (ab_xz_poll(&ev)) {
        if (!s_active) { continue; }
        switch (ev.kind) {
        case AB_XZ_EV_STATE:
            if (ev.state == AB_XZ_OFF) { if (!s_close_tm) { lv_label_set_text(s_state_lbl, tr(T_V_BYE)); ab_lockface_play(AB_ANIM_WINK); close_later(1200); } }
            else { show_state(ev.state); if (ev.state == AB_XZ_LISTENING) { s_mood = AB_MOOD_HAPPY; } }
            if (s_pending && (ev.state == AB_XZ_LISTENING || ev.state == AB_XZ_OFF)) { run_action(); }   /* done talking */
            break;
        case AB_XZ_EV_RETRY: {
            static char rb[48]; snprintf(rb, sizeof rb, tr(T_V_RETRY), ev.err);
            lv_label_set_text(s_state_lbl, rb);
            break;
        }
        case AB_XZ_EV_ACTION:
            /* face feedback until the v4 Celebrando / Confundido faces: success = joy, refused = surprised */
            s_mood = ev.err == XZ_ACT_FAIL ? AB_MOOD_SURPRISED : AB_MOOD_JOY; ab_lockface_set_mood((ab_mood_t)s_mood);
            if (ev.err == XZ_ACT_FAIL) { ESP_UTILS_LOGI("voice: tool refused"); break; }
            if (ev.err == XZ_ACT_VOLUME) { sys::set_volume(ev.state); ab_xz_set_volume(ev.state); ESP_UTILS_LOGI("voice: volume %d", ev.state); break; }
            if (ev.err == XZ_ACT_BRIGHTNESS) { sys::set_brightness(ev.state); ESP_UTILS_LOGI("voice: brightness %d", ev.state); break; }
            if (ev.err == XZ_ACT_MOOD) { s_mood = ev.state; ab_lockface_set_mood((ab_mood_t)s_mood); ESP_UTILS_LOGI("voice: mood %d", ev.state); break; }
            s_pending = ev.err;
            if (s_act_tm) { lv_timer_delete(s_act_tm); }
            s_act_tm = lv_timer_create([](lv_timer_t *) { s_act_tm = nullptr; run_action(); }, 12000, nullptr);   /* never wait forever */
            lv_timer_set_repeat_count(s_act_tm, 1);
            break;
        case AB_XZ_EV_USER_TEXT: lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0x9CA3AF), 0); lv_label_set_text(s_text_lbl, ev.text); break;
        case AB_XZ_EV_BOT_TEXT: lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0xFFFFFF), 0); lv_label_set_text(s_text_lbl, ev.text); break;
        case AB_XZ_EV_EMOTION: s_mood = ev.err; if (ab_xz_state() == AB_XZ_SPEAKING) { ab_lockface_set_mood((ab_mood_t)s_mood); } break;
        case AB_XZ_EV_ERROR:
            lv_label_set_text(s_state_lbl, "");
            lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0xFCA5A5), 0);
            lv_label_set_text(s_text_lbl, err_text(ev.err));
            ab_lockface_set_mood(AB_MOOD_TIRED);
            close_later(ev.err == AB_XZ_ERR_ACTIVATE ? 15000 : 4000);
            break;
        }
    }
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!s_active) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (dy >= kSwipeMin && ay > ax) { ESP_UTILS_LOGI("voice: swipe down -> hang up"); stop(); }
    else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) {
        if (s_close_tm) { hide_now(); return; }   /* error or goodbye on screen: tap closes */
        ESP_UTILS_LOGI("voice: tap (state %d)", ab_xz_state());
        ab_xz_tap();
    }
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) { lv_indev_get_point(in, &s_p0); s_t0 = lv_tick_get(); return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(s_t0));
}

void init()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_text_lbl = lv_label_create(s_root);
    lv_obj_set_width(s_text_lbl, 300);
    lv_label_set_long_mode(s_text_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_text_lbl, 44);
    lv_obj_set_style_text_font(s_text_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_align(s_text_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(s_text_lbl, LV_ALIGN_TOP_MID, 0, 62);
    lv_label_set_text(s_text_lbl, "");

    s_state_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_state_lbl, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(s_state_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(s_state_lbl, LV_ALIGN_BOTTOM_MID, 0, -70);
    lv_label_set_text(s_state_lbl, "");

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_poll = lv_timer_create(poll_cb, 50, nullptr);
}

void start(Origin from)
{
    if (!s_root) { return; }
    if (s_active && !s_close_tm) { return; }
    if (s_close_tm) { lv_timer_delete(s_close_tm); s_close_tm = nullptr; }
    if (music::visible()) { music::hide(); }
    ab_music_stop();                            /* one speaker: the conversation wins */
    s_from = from; s_active = true; s_mood = AB_MOOD_HAPPY;
    ESP_UTILS_LOGI("voice: start with %s (from %s)", home_agent(), from == FROM_RING ? "ring" : "lock");
    lock::show_screen(sys::LOCK_FACE);          /* the Cara is the face of the conversation */
    lv_label_set_text(s_text_lbl, "");
    lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    show_state(AB_XZ_CONNECTING);
    ab_xz_set_volume(sys::volume());
    ab_xz_start();
}

void stop()
{
    if (!s_active) { return; }
    ab_xz_stop();
    if (!s_close_tm) { lv_label_set_text(s_state_lbl, tr(T_V_BYE)); close_later(900); }
}

} // namespace ai_buddy::voice
