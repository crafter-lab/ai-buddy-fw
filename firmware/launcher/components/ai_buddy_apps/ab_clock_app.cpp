/* ai-buddy launcher: Reloj app (phase 2 preview of the LOCK face, refs #12 #13 #14 #15).
 * Full-screen lock face: analog or digital clock (Ajustes > Reloj), tap toggles clock <-> robot eyes,
 * long press plays the next playful animation. BOOT / swipe-up leave the app as usual. */
#include <ctime>
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbClock"
#include "esp_lib_utils.h"
#include "ai_buddy_apps.hpp"
#include "ab_system.hpp"
#include "ab_lockface.h"

#include "ab_icons.h"

using namespace esp_brookesia;
namespace ai_buddy {

ClockApp *ClockApp::_instance = nullptr;
ClockApp *ClockApp::requestInstance() { if (!_instance) { _instance = new ClockApp(); } return _instance; }
ClockApp::ClockApp(): App("Reloj", &ab_icon_reloj_112, true, false, false) {}

static void push_time()
{
    time_t now = time(nullptr);
    struct tm t = {};
    localtime_r(&now, &t);
    /* no fake time (SWE review item 1): until SNTP synced, or an RTC that already holds a 2026+ date, show "--:--" */
    const bool synced = sys::time_synced();
    const bool valid = synced || t.tm_year >= 126;
    ab_lockface_set_time_valid(valid);
    if (valid) { ab_lockface_set_time(t.tm_hour, t.tm_min, t.tm_sec); }
    if (synced) { ab_lockface_set_date(t.tm_mon + 1, t.tm_mday); }
    else { ab_lockface_set_date(0, 0); }
}

void ClockApp::applySettings()
{
    const int style = sys::clock_style();
    const bool sec = sys::clock_seconds();
    ESP_UTILS_LOGI("Reloj: style=%s seconds=%d", style == 1 ? "digital" : "analog", sec);
    ab_lockface_set_clock_style(style == 1 ? AB_CLOCK_DIGITAL : AB_CLOCK_ANALOG, sec, false);
}

bool ClockApp::run(void)
{
    ESP_UTILS_LOGI("Reloj: run");
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *root = ab_lockface_create(scr);
    ab_lockface_set_mood(AB_MOOD_SOFT);
    applySettings();
    push_time();
    ab_lockface_set_view(AB_LOCK_CLOCK);
    lv_obj_add_event_cb(root, [](lv_event_t *) {
        static int next = AB_ANIM_LAUGH;
        ab_lockface_set_view(AB_LOCK_FACE);
        ab_lockface_play(static_cast<ab_anim_t>(next));
        next = next + 1 >= AB_ANIM_COUNT ? AB_ANIM_LAUGH : next + 1;
    }, LV_EVENT_LONG_PRESSED, nullptr);
    _timer = lv_timer_create([](lv_timer_t *) { push_time(); }, 1000, nullptr);
    return true;
}

bool ClockApp::back(void)
{
    return notifyCoreClosed();
}

bool ClockApp::pause(void)
{
    ESP_UTILS_LOGI("Reloj: pause");
    if (_timer) { lv_timer_pause(_timer); }
    ab_lockface_set_view(AB_LOCK_CLOCK);   /* hides the face: eye timer and 208 KB canvas are released */
    return true;
}

bool ClockApp::resume(void)
{
    ESP_UTILS_LOGI("Reloj: resume");
    if (_timer) { lv_timer_resume(_timer); }
    applySettings();
    push_time();
    ab_lockface_set_view(AB_LOCK_CLOCK);
    return true;
}

bool ClockApp::close(void)
{
    if (_timer) { lv_timer_delete(_timer); _timer = nullptr; }
    ab_lockface_destroy();
    return true;
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, ClockApp, "Reloj", []() {
    return std::shared_ptr<ClockApp>(ClockApp::requestInstance(), [](ClockApp *) {});
})

} // namespace ai_buddy
