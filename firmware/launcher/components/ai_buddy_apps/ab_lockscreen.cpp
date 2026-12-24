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
#include "ab_game_ui.hpp"
#include "ab_calc_ui.hpp"
#include "ab_radar_ui.hpp"
#include "ab_mando_ui.hpp"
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
static bool s_aod_view;   /* leftover of the old PWR cycle AOD step; never set, kept for aod_view() */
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
    s_cur = ((idx % kScreens) + kScreens) % kScreens;   /* 5 home pages, wrap at both ends */
    if (s_cur != sys::LOCK_PATIO && ab_wui_borrowed()) { ab_wui_detach(); }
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
    if (s_cur == sys::LOCK_PATIO) {      /* 0.6.0-c (Ignacio t425u): the Patio, live and ambient (4 fps), tap = go in */
        ab_lockface_set_view(AB_LOCK_CLOCK);
        lv_obj_add_flag(s_lf, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_uso, LV_OBJ_FLAG_HIDDEN);
        ab_wui_attach(s_root);
        ab_wui_set_accent(sys::accent());
        ab_wui_show_patio(ab_wui_patio_sel(), tr(T_W_PATIO_TITLE), tr(T_LK_PATIO_HINT), tr(T_W_DOOR));
        ab_wui_patio_drift(true);   /* 0.6.0-d (t426u): no manual pan here, the camera drifts by itself */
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
        } else {
            ab_lockface_set_clock_style(s_cur == sys::LOCK_DIGITAL ? AB_CLOCK_DIGITAL : AB_CLOCK_ANALOG, sec, aod);
            ab_lockface_set_view(AB_LOCK_CLOCK);
        }
        push_time();
    }
    paint_dots();
    ESP_UTILS_LOGI("lock screen %d (0 cara, 1 analogico, 2 digital, 3 uso, 4 patio) seconds=%d aod=%d", s_cur, sec, aod);
}

static void tick_cb(lv_timer_t *)
{
    if (!s_locked) {
        if (lv_display_get_inactive_time(nullptr) >= kAutoLockMs) { ESP_UTILS_LOGI("idle %u s -> lock", (unsigned)(kAutoLockMs / 1000)); show(); }
        return;
    }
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
        apply_screen(s_cur + (dx < 0 ? 1 : -1));   /* wrap: yard -> face, face -> yard */
    } else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) {
        if (s_cur == sys::LOCK_PATIO) {
            ESP_UTILS_LOGI("lock: tap on Patio -> unlock, open the Patio");
            ab_wui_detach();
            unlock();
            ring::open_patio();
        }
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

/* 0.8.9.1: unified overlay teardown shared by auto-lock, screen-OFF lock, and PWR short press. */
static void hide_overlays()
{
    dice::hide();
    game::hide();
    calc::hide();
    radar::hide();
    mando::hide();      /* drops the projector link too */
    music::hide();      /* music keeps playing under the lock */
    focus::hide();      /* Focus timer keeps counting */
    desk::hide();
    uso::hide();
    escuchar::hide();   /* recording keeps running under the lock with red dot visible */
}

void show()
{
    if (!s_root) { return; }
    hide_overlays();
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

/* PWR short (0.6.0-d, t426u): unlocked -> lock (lock sound, own synthesis) and go dark; locked -> dark. The old 0.5.7
 * Reloj/Cara/Temporizador cycle is gone. A press on a dark/dim/off screen wakes it onto the lock screen. */
bool aod_view() { return s_aod_view; }
void on_pwr_short()
{
    if (energy::wake()) { ESP_UTILS_LOGI("PWR short press -> wake (dim/off), lock screen stays"); return; }   /* 0.5.9-b: sheet 04 "Despertar PWR" */
    if (power::visible()) { power::close(); return; }   /* PWR short closes the power menu */
    if (alarm::on_pwr()) { return; }                     /* 0.5.9-e: PWR short while the alarm rings = Posponer */
    if (voice::active()) { voice::stop(); }
    hide_overlays();
    /* 0.6.0-d (Ignacio t426u): no Reloj/Cara/Temporizador stepping any more. PWR short always goes straight to the dark
     * lock (black, battery icon only, bolt while charging). A dark/dim/off screen was already woken by energy::wake() above. */
    s_aod_view = false;
    if (!s_locked) { show(); ab_sfx_play(AB_SFX_LOCK); }
    energy::go_dark();
    ESP_UTILS_LOGI("PWR short press -> dark lock");
}
#ifdef AB_QEMU
void sim_time(int h, int m, int s) { s_sim_hms = h * 3600 + m * 60 + s; push_time(); }
void sim_dice(int, int) {}   /* leftover of the lock-cycle Dados view; dice live in Juegos */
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
