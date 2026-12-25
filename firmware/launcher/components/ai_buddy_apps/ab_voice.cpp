#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_voice.hpp"
#include "ab_xz.h"
#include "ab_escuchar.h"
#include "ab_music.h"
#include "ab_music_ui.hpp"
#include "ab_escuchar_ui.hpp"
#include "ab_lockface.h"
#include "ab_auto_face.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"

LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)

namespace ai_buddy::voice {

static constexpr int kSwipeMin = 60, kTapMax = 24;
static lv_obj_t *s_root, *s_agent_lbl, *s_state_lbl, *s_text_lbl;
static lv_timer_t *s_poll, *s_close_tm;
static Origin s_from = FROM_LOCK;
static bool s_active;
static char s_agent_id[24] = "xiaozhi";
static char s_agent_name[32] = "xiaozhi";
#if CONFIG_AB_SERIAL_SHOT
static bool s_activation_message;
extern "C" bool ab_shot_activation_visible() { return s_active && s_activation_message; }
#endif
static int s_mood = AB_MOOD_HAPPY;
static lv_point_t s_p0; static uint32_t s_t0;

const char *home_agent() { return s_agent_id[0] ? s_agent_id : "xiaozhi"; }
void set_agent(const char *id, const char *label)
{
    if (id && id[0]) { snprintf(s_agent_id, sizeof s_agent_id, "%s", id); }
    if (label && label[0]) { snprintf(s_agent_name, sizeof s_agent_name, "%s", label); }
    else if (id && id[0]) { snprintf(s_agent_name, sizeof s_agent_name, "%s", id); }
}
bool active() { return s_active; }

static void hide_now()
{
    if (s_close_tm) { lv_timer_delete(s_close_tm); s_close_tm = nullptr; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_active = false;
    ab_lockface_set_look(0, 0);
    ab_lockface_set_mood(ab_escuchar_recording() ? AB_MOOD_FOCUSED : AB_MOOD_SOFT);
    if (s_from == FROM_RING) { lock::unlock(); }   /* back to the ring; from the lock, stay on the Cara */
}
static void close_later(uint32_t ms)
{
    if (s_close_tm) { lv_timer_delete(s_close_tm); }
    s_close_tm = lv_timer_create([](lv_timer_t *) { s_close_tm = nullptr; hide_now(); }, ms, nullptr);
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

/* faces v4: a plain answer shows "Hablando" (mouth); a strong emotion from the server wins */
static ab_mood_t talk_mood()
{
    const ab_mood_t m = (ab_mood_t)s_mood;
    return (m == AB_MOOD_HAPPY || m == AB_MOOD_NEUTRAL || m == AB_MOOD_SOFT) ? AB_MOOD_SPEAKING : m;
}

static void show_state(int st)
{
    switch (st) {
    case AB_XZ_CONNECTING: lv_label_set_text(s_state_lbl, tr(T_V_CONNECTING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(AB_MOOD_NEUTRAL); break;
    case AB_XZ_LISTENING: lv_label_set_text(s_state_lbl, tr(T_V_LISTENING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(AB_MOOD_LISTENING); break;
    case AB_XZ_THINKING: lv_label_set_text(s_state_lbl, tr(T_V_THINKING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(AB_MOOD_THINKING); break;
    case AB_XZ_SPEAKING: lv_label_set_text(s_state_lbl, tr(T_V_SPEAKING)); ab_lockface_set_look(0, 0); ab_lockface_set_mood(talk_mood()); break;
    default: break;
    }
    ESP_UTILS_LOGI("voice: state %d", st);
}

static void poll_cb(lv_timer_t *)
{
    ab_lockface_set_level(ab_xz_level());   /* the Escuchando ring follows the mic */
    ab_xz_event_t ev;
    while (ab_xz_poll(&ev)) {
        if (!s_active) { continue; }
        switch (ev.kind) {
        case AB_XZ_EV_STATE:
            if (ev.state == AB_XZ_OFF) { if (!s_close_tm) { lv_label_set_text(s_state_lbl, tr(T_V_BYE)); ab_lockface_play(AB_ANIM_WINK); close_later(1200); } }
            else { show_state(ev.state); if (ev.state == AB_XZ_LISTENING) { s_mood = AB_MOOD_HAPPY; } }
            break;
        case AB_XZ_EV_USER_TEXT: lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0x9CA3AF), 0); lv_label_set_text(s_text_lbl, ev.text); break;
        case AB_XZ_EV_BOT_TEXT: lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0xFFFFFF), 0); lv_label_set_text(s_text_lbl, ev.text); break;
        case AB_XZ_EV_EMOTION: s_mood = ev.err; if (ab_xz_state() == AB_XZ_SPEAKING) { ab_lockface_set_mood(talk_mood()); } break;
        case AB_XZ_EV_RETRY: {
            static char rb[48]; snprintf(rb, sizeof rb, tr(T_V_RETRY), ev.err);
            lv_label_set_text(s_state_lbl, rb);
            break;
        }
        case AB_XZ_EV_ERROR:
#if CONFIG_AB_SERIAL_SHOT
            s_activation_message = ev.err == AB_XZ_ERR_ACTIVATE;
#endif
            lv_label_set_text(s_state_lbl, "");
            lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0xFCA5A5), 0);
            lv_label_set_text(s_text_lbl, err_text(ev.err));
            ab_lockface_set_mood(AB_MOOD_SAD);   /* faces v4: Triste = error o sin red */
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

    s_agent_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_agent_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_agent_lbl, lv_color_hex(0x38BDF8), 0);
    lv_obj_align(s_agent_lbl, LV_ALIGN_TOP_MID, 0, 34);
    lv_label_set_text(s_agent_lbl, "");
    lv_obj_add_flag(s_agent_lbl, LV_OBJ_FLAG_HIDDEN);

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

/* 0.9.4: talking to an agent switches the watch face (the Cara) to that agent's face and persists it,
 * exactly like choosing it in the Caras ring. Unknown ids leave the current face untouched. */
static void apply_agent_face(const char *id)
{
    const int code = ab_auto_face_style_for_agent(id);
    if (code < 0) { return; }
    sys::set_face_style(code);
    if (code >= 3) { ab_lockface_set_style(AB_STYLE_SKIN, code - 3); }
    else { ab_lockface_set_style((ab_face_style_t)code, -1); }
    ESP_UTILS_LOGI("voice: auto face for %s -> style %d", id ? id : "", code);
}

void start_agent(Origin from, const char *id, const char *label)
{
    set_agent(id, label);
    start(from);
}

void start(Origin from)
{
    if (!s_root) { return; }
    if (s_active && !s_close_tm) { return; }
    if (s_close_tm) { lv_timer_delete(s_close_tm); s_close_tm = nullptr; }
    if (music::visible()) { music::hide(); }
    if (escuchar::visible()) { escuchar::hide(); }
    ab_music_yield_to_voice();                  /* one speaker: the conversation wins; 0.5.7 resumes the music afterwards */
#if CONFIG_AB_SERIAL_SHOT
    s_activation_message = false;
#endif
    s_from = from; s_active = true; s_mood = AB_MOOD_HAPPY;
    ESP_UTILS_LOGI("voice: start with %s (from %s)", home_agent(), from == FROM_RING ? "ring" : "lock");
    lock::show_screen(sys::LOCK_FACE);          /* the Cara is the face of the conversation */
    apply_agent_face(home_agent());            /* 0.9.4: the Cara becomes this agent's face */
    if (s_agent_lbl) {
        if (strcmp(home_agent(), "xiaozhi") != 0) {
            lv_label_set_text(s_agent_lbl, s_agent_name[0] ? s_agent_name : home_agent());
            lv_obj_remove_flag(s_agent_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_agent_lbl, LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_label_set_text(s_text_lbl, "");
    lv_obj_set_style_text_color(s_text_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    show_state(AB_XZ_CONNECTING);
    ab_xz_set_volume(sys::volume());
    ab_xz_start_agent(home_agent());
}

void stop()
{
    if (!s_active) { return; }
    ab_xz_stop();
    if (!s_close_tm) { lv_label_set_text(s_state_lbl, tr(T_V_BYE)); close_later(900); }
}

} // namespace ai_buddy::voice
