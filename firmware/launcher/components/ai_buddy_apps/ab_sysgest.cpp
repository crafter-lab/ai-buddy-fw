/* ai-buddy 0.5.9-b: system gestures (see ab_sysgest.hpp). Project code. */
#include "ab_dice_ui.hpp"
#include "ab_game_ui.hpp"
#include "ab_calc_ui.hpp"
#include "ab_radar_ui.hpp"
#include "ab_mando_ui.hpp"
#include <cstdlib>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbGest"
#include "esp_lib_utils.h"
#include "ab_sysgest.hpp"
#include "ab_system.hpp"
#include "ab_ring.hpp"
#include "ab_lockscreen.hpp"
#include "ab_music_ui.hpp"
#include "ab_focus_ui.hpp"
#include "ab_escuchar_ui.hpp"
#include "ab_desk_ui.hpp"
#include "ab_uso_ui.hpp"
#include "ab_alarm_ui.hpp"
#include "ab_ask_ui.hpp"
#include "ab_power_menu.hpp"
#include "ab_sfx.h"

namespace ai_buddy::sysgest {

static constexpr int kStripThick = 30, kStripLen = 240, kUpMin = 60, kHoldReach = 40, kHoldMs = 700;
static lv_obj_t *s_bot, *s_left;
static lv_timer_t *s_tm;
static int s_mru[4] = {-1, -1, -1, -1};
static lv_point_t s_p0; static uint32_t s_reach_at; static bool s_reached;

int recent(int i) { return (i >= 0 && i < 4) ? s_mru[i] : -1; }

static int foreground()
{
    if (music::visible()) { return APP_MUSIC; }
    if (focus::visible()) { return focus::mode() == focus::BREATH ? APP_BREATH : APP_FOCUS; }
    if (escuchar::visible()) { return APP_ESCUCHAR; }
    return APP_NONE;
}

static void push(int app)
{
    if (app == APP_NONE || app == s_mru[0]) { return; }
    int i = 0;
    for (; i < 3 && s_mru[i] != app; i++) {}
    for (; i > 0; i--) { s_mru[i] = s_mru[i - 1]; }
    s_mru[0] = app;
}

static void close_foreground()
{
    music::hide(); focus::hide(); escuchar::hide();
}

static void open_app(int app)
{
    switch (app) {
    case APP_MUSIC: music::open(); break;
    case APP_FOCUS: focus::open(focus::FOCUS); break;
    case APP_BREATH: focus::open(focus::BREATH); break;
    case APP_ESCUCHAR: escuchar::open(); break;
    default: break;
    }
}

static void do_home()
{
    ESP_UTILS_LOGI("gesture: swipe up -> Home");
    ab_sfx_play(AB_SFX_BACK);
    sys::home_all();
}
static void do_recent()
{
    const int cur = foreground();
    const int prev = cur == APP_NONE ? s_mru[0] : s_mru[1];   /* from Home it goes back to the last app, else to the one before */
    if (prev == APP_NONE || prev == cur) { ESP_UTILS_LOGI("gesture: recents, nothing to go back to"); return; }
    ESP_UTILS_LOGI("gesture: swipe up and hold -> recents: app %d -> %d", cur, prev);
    ab_sfx_play(AB_SFX_TICK);
    close_foreground();
    open_app(prev);
    push(prev);
}
static void do_back()
{
    if (mando::visible()) { ESP_UTILS_LOGI("gesture: left edge -> back (close mando)"); ab_sfx_play(AB_SFX_BACK); mando::hide(); return; }
    if (radar::visible()) { ESP_UTILS_LOGI("gesture: left edge -> back (close radar)"); ab_sfx_play(AB_SFX_BACK); radar::hide(); return; }
    if (calc::visible()) { ESP_UTILS_LOGI("gesture: left edge -> back (close calc)"); ab_sfx_play(AB_SFX_BACK); calc::hide(); return; }
    if (game::visible()) { ESP_UTILS_LOGI("gesture: left edge -> back (close game)"); ab_sfx_play(AB_SFX_BACK); game::hide(); return; }
    if (dice::visible()) { ESP_UTILS_LOGI("gesture: left edge -> back (close dados)"); ab_sfx_play(AB_SFX_BACK); dice::hide(); return; }
    if (desk::visible() || uso::visible() || alarm::visible()) {   /* 0.6.1-c: these had no left-edge back, only swipe down / bottom swipe */
        ESP_UTILS_LOGI("gesture: left edge -> back (close desktop/uso/alarm)"); ab_sfx_play(AB_SFX_BACK);
        if (desk::visible()) { desk::hide(); } else if (uso::visible()) { uso::hide(); } else { alarm::hide(); }
        return;
    }
    if (foreground() != APP_NONE) { ESP_UTILS_LOGI("gesture: left edge -> back (close app)"); ab_sfx_play(AB_SFX_BACK); close_foreground(); }
    else if (ring::visible() && ring::level() > 0) { ESP_UTILS_LOGI("gesture: left edge -> back (ring up)"); ab_sfx_play(AB_SFX_BACK); ring::back(); }
}

static void on_bottom(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { s_p0 = p; s_reached = false; }
    else if (code == LV_EVENT_PRESSING) {
        if (!s_reached && s_p0.y - p.y >= kHoldReach) { s_reached = true; s_reach_at = lv_tick_get(); }
    } else if (code == LV_EVENT_RELEASED) {
        const int dy = s_p0.y - p.y, dx = std::abs(p.x - s_p0.x);
        if (dy < kUpMin || dx > dy) { return; }
        if (s_reached && lv_tick_elaps(s_reach_at) >= (uint32_t)kHoldMs) { do_recent(); } else { do_home(); }
    }
}
static void on_left(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { s_p0 = p; }
    else if (code == LV_EVENT_RELEASED && p.x - s_p0.x >= kUpMin && std::abs(p.y - s_p0.y) < p.x - s_p0.x) { do_back(); }
}

static void tick(lv_timer_t *)
{
    push(foreground());
    const bool on = !lock::locked() && !power::visible() && !ring::approve_visible() && !ask::visible();
    lv_obj_t *s[2] = {s_bot, s_left};
    for (lv_obj_t *o : s) {
        if (on) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(o); } else { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
    }
}

static lv_obj_t *strip(int x, int y, int w, int h, lv_event_cb_t cb)
{
    lv_obj_t *o = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(o, cb, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(o, cb, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(o, cb, LV_EVENT_RELEASED, nullptr);
    return o;
}

void init()
{
    if (s_tm) { return; }
    s_bot = strip((466 - kStripLen) / 2, 466 - kStripThick, kStripLen, kStripThick, on_bottom);
    s_left = strip(0, (466 - kStripLen) / 2, kStripThick, kStripLen, on_left);
    s_tm = lv_timer_create(tick, 250, nullptr);
    ask::init();   /* 0.6.2-a: the ¿Permitir? card sits above everything sysgest covers */
    tick(nullptr);
}

void sim_swipe_home() { do_home(); }
void sim_swipe_recent() { do_recent(); }
void sim_swipe_back() { do_back(); }

} // namespace ai_buddy::sysgest
