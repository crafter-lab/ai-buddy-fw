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
#include "ab_power_menu.hpp"
#include "ab_focus_ui.hpp"
#include "ab_desk_ui.hpp"
#include "ab_sfx.h"
#include "ab_energy.hpp"
#include "systems/phone/esp_brookesia_phone.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)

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
static lv_point_t s_p0;
static uint32_t s_t0;

/* ---------------------------------------------------------------- Uso acumulado (sample data, flow sheet v3) */
struct UsoRow { const char *name; int pct; uint32_t col; bool service; };
static const UsoRow kUso[] = {
    {"Claude", 62, 0xD77858, false}, {"Codex", 18, 0x7A9DFF, true}, {"Grok", 35, 0xF5F5F7, false},
    {"Antigravity", 71, 0x3186FF, true}, {"Cue \xC2\xB7 Manus", 40, 0x429DFA, false}, {"xiaozhi", 12, 0x8F86C9, false},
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
    lv_obj_t *t = txt(p, tr(T_USO_TITLE), &ab_font_hanken_22, 0xE5E7EB);
    lv_obj_set_style_text_letter_space(t, 3, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *st = txt(p, tr(T_USO_SUB), &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_align(st, LV_ALIGN_TOP_MID, 0, 70);
    for (int i = 0; i < 6; i++) {
        const UsoRow &r = kUso[i];
        const int y = 104 + i * 46;
        /* own simple mark: brand-colour dot (filled = agent, ring = subscription service) */
        lv_obj_t *m = box(p, 20, 20, r.col, LV_RADIUS_CIRCLE);
        if (r.service) { lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(m, 4, 0); lv_obj_set_style_border_color(m, lv_color_hex(r.col), 0); }
        lv_obj_align(m, LV_ALIGN_TOP_LEFT, 92, y + 2);
        lv_obj_t *n = txt(p, r.name, &ab_font_hanken_16, 0xFFFFFF);
        lv_obj_align(n, LV_ALIGN_TOP_LEFT, 122, y);
        char b[8]; snprintf(b, sizeof(b), "%d %%", r.pct);
        lv_obj_t *v = txt(p, b, &ab_font_hanken_16, 0xE5E7EB);
        lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -92, y);
        lv_obj_t *tr = box(p, 252, 8, 0x262B33, 4);
        lv_obj_align(tr, LV_ALIGN_TOP_LEFT, 122, y + 26);
        lv_obj_t *bar = box(tr, 252 * r.pct / 100, 8, r.col, 4);
        lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);
    }
    lv_obj_t *d = txt(p, tr(T_USO_SAMPLE), &ab_font_hanken_14, 0x6B7280);
    lv_obj_align(d, LV_ALIGN_TOP_MID, 0, 384);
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
    if (s_sim_hms >= 0) { t.tm_hour = s_sim_hms / 3600; t.tm_min = (s_sim_hms / 60) % 60; t.tm_sec = s_sim_hms % 60; t.tm_mon = 11; t.tm_mday = 3; t.tm_year = 126; }
    const bool synced = s_sim_hms >= 0 || sys::time_synced();
#else
    const bool synced = sys::time_synced();          /* no fake time before SNTP / a 2026+ RTC */
#endif
    const bool valid = synced || t.tm_year >= 126;
    ab_lockface_set_time_valid(valid);
    if (valid) { ab_lockface_set_time(t.tm_hour, t.tm_min, t.tm_sec); }
    if (synced) { ab_lockface_set_date(t.tm_mon + 1, t.tm_mday); } else { ab_lockface_set_date(0, 0); }
    int wk, wt;
    if (sys::weather(wk, wt)) { ab_lockface_set_weather((ab_weather_t)wk, wt); }
}

static void paint_dots()
{
    const bool aod = sys::lock_aod() || s_aod_view;
    for (int i = 0; i < kScreens; i++) {
        if (s_dots[i]) { lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == s_cur ? (aod ? 0x707070 : 0xFFFFFF) : 0x3A3A3A), 0); }
    }
}

static void apply_screen(int idx)
{
    if (!s_root) { return; }
    s_cur = ((idx % kScreens) + kScreens) % kScreens;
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
    if (s_cur == sys::LOCK_USAGE) {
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
        } else {
            ab_lockface_set_clock_style(s_cur == sys::LOCK_DIGITAL ? AB_CLOCK_DIGITAL : AB_CLOCK_ANALOG, sec, aod);
            ab_lockface_set_view(AB_LOCK_CLOCK);
        }
        push_time();
    }
    paint_dots();
    ESP_UTILS_LOGI("lock screen %d (0 cara, 1 analogico, 2 digital, 3 uso) seconds=%d aod=%d", s_cur, sec, aod);
}

static void tick_cb(lv_timer_t *)
{
    if (!s_locked) {
        if (lv_display_get_inactive_time(nullptr) >= kAutoLockMs) { ESP_UTILS_LOGI("idle %u s -> lock", (unsigned)(kAutoLockMs / 1000)); show(); }
        return;
    }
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
        apply_screen(s_cur + (dx < 0 ? 1 : -1));
    } else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) {
        if (s_cur == sys::LOCK_FACE) {   /* the face reacts, then the lock opens */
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
    if (voice::active()) { voice::stop(); }
    music::hide();      /* the music keeps playing under the lock */
    focus::hide();      /* a Focus timer keeps counting */
    desk::hide();
    escuchar::hide();   /* recording keeps running under the lock with red dot visible */
    if (s_locked) {
        if (s_cur == sys::LOCK_ANALOG) { s_aod_view = false; apply_screen(sys::LOCK_DIGITAL); }
        else if (s_cur == sys::LOCK_DIGITAL && !s_aod_view && !sys::lock_aod()) { s_aod_view = true; apply_screen(sys::LOCK_DIGITAL); }
        else { s_aod_view = false; apply_screen(sys::LOCK_ANALOG); }
        ESP_UTILS_LOGI("PWR short press -> clock cycle: %s", s_cur == sys::LOCK_ANALOG ? "analog" : s_aod_view ? "aod" : "digital");
        ab_sfx_play(AB_SFX_TICK);
    } else {
        ESP_UTILS_LOGI("PWR short press -> lock screen");
        show();
        ab_sfx_play(AB_SFX_LOCK);
    }
}
#ifdef AB_QEMU
void sim_time(int h, int m, int s) { s_sim_hms = h * 3600 + m * 60 + s; push_time(); }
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
    s_timer = lv_timer_create(tick_cb, 1000, nullptr);
    power::init();
    ab_pwr_sense_start([]() { on_pwr_short(); });
    ab_pwr_sense_set_long_cb([]() { on_pwr_long(); });
    show();   /* the lock screen is the first thing on screen at boot */
}

} // namespace ai_buddy::lock
