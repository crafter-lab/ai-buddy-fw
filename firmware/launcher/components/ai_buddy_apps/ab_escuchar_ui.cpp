#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "lvgl.h"
#include "esp_lib_utils.h"
#include "ab_escuchar.h"
#include "ab_escuchar_store.h"
#include "ab_escuchar_ui.hpp"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_voice.hpp"
#include "ab_sfx.h"
#include "ab_system.hpp"
#include "ab_i18n.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::escuchar {

static constexpr int kSwipeMin = 70;
static constexpr uint32_t kBannerMs = 4500;
static constexpr uint32_t kDriftMs = 30000;
static constexpr int kDotBaseX = 226;   /* centered 14 px dot at x=226..240, top inner edge y=20..34 */
static constexpr int kDotBaseY = 20;

static lv_obj_t *s_root, *s_hd, *s_state_lbl, *s_time_lbl, *s_btn, *s_btn_lbl, *s_meta_lbl, *s_queue_lbl, *s_pin_box, *s_pin_lbl, *s_hint_lbl;
static lv_obj_t *s_top_dot, *s_banner, *s_banner_lbl;
static lv_timer_t *s_poll, *s_banner_tm;
static lv_point_t s_p0;
static uint32_t s_t0, s_last_start_seq, s_last_drift_tick;
static int s_drift_idx;
static bool s_drag, s_prev_rec;

#if CONFIG_AB_SERIAL_SHOT
extern "C" bool ab_shot_pin_visible()
{
    return s_pin_box && !lv_obj_has_flag(s_pin_box, LV_OBJ_FLAG_HIDDEN);
}
#endif

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

static void place_top_dot(int idx)
{
    /* 1-2 px burn-in drift table on even CO5300 coordinates */
    static const int8_t kDx[9] = { 0, 2, 2, 0, -2, -2, -2, 0, 2 };
    static const int8_t kDy[9] = { 0, 0, 2, 2, 2, 0, -2, -2, -2 };
    int i = idx % 9;
    int x = (kDotBaseX + kDx[i]) & ~1;
    int y = (kDotBaseY + kDy[i]) & ~1;
    lv_obj_set_pos(s_top_dot, x, y);
}

static void ensure_topmost(lv_obj_t *obj)
{
    if (!obj) { return; }
    lv_obj_t *p = lv_obj_get_parent(obj);
    if (!p) { return; }
    uint32_t cnt = lv_obj_get_child_count(p);
    if (cnt > 0 && lv_obj_get_child(p, (int32_t)cnt - 1) != obj) {
        lv_obj_move_foreground(obj);
    }
}

static void show_consent_banner()
{
    if (!s_banner) { return; }
    lv_label_set_text(s_banner_lbl, tr(T_ESC_BANNER));
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_HIDDEN);
    ensure_topmost(s_banner);
    if (s_banner_tm) { lv_timer_reset(s_banner_tm); return; }
    s_banner_tm = lv_timer_create([](lv_timer_t *t) {
        lv_timer_delete(t);
        s_banner_tm = nullptr;
        if (s_banner) { lv_obj_add_flag(s_banner, LV_OBJ_FLAG_HIDDEN); }
    }, kBannerMs, nullptr);
}

static void refresh_screen(const ab_esc_info_t &in)
{
    if (!visible()) { return; }
    const bool rec = (in.state == AB_ESC_RECORDING);
    lv_label_set_text(s_hd, tr(T_R_ESCUCHAR));

    if (rec) {
        lv_label_set_text(s_state_lbl, tr(T_ESC_BANNER));
        lv_obj_set_style_text_color(s_state_lbl, lv_color_hex(0xFCA5A5), 0);
        lv_obj_set_style_bg_color(s_btn, lv_color_hex(0xEF4444), 0);
        lv_label_set_text(s_btn_lbl, LV_SYMBOL_STOP);
        lv_obj_set_style_text_color(s_btn_lbl, lv_color_hex(0xFFFFFF), 0);
    } else {
        const char *st = tr(T_ESC_READY);
        if (!strcmp(in.last_stop_reason, "battery")) { st = tr(T_ESC_STOP_BATT); }
        else if (!strcmp(in.last_stop_reason, "max_duration")) { st = tr(T_ESC_STOP_MAX); }
        else if (!strcmp(in.last_stop_reason, "error")) { st = tr(T_ESC_STOP_ERR); }
        lv_label_set_text(s_state_lbl, st);
        lv_obj_set_style_text_color(s_state_lbl, lv_color_hex(0xE5E7EB), 0);
        lv_obj_set_style_bg_color(s_btn, lv_color_hex(sys::accent()), 0);
        lv_label_set_text(s_btn_lbl, LV_SYMBOL_AUDIO);
        lv_obj_set_style_text_color(s_btn_lbl, lv_color_hex(0x000000), 0);
    }

    uint32_t sec = in.elapsed_ms / 1000u;
    lv_label_set_text_fmt(s_time_lbl, "%02u:%02u:%02u",
                          (unsigned)(sec / 3600u), (unsigned)((sec / 60u) % 60u), (unsigned)(sec % 60u));

    /* 0.5.2: line 1 = bridge reachability (/v1/health) + BLE state; line 2 = offline queue pending/synced */
    const char *br_lbl = in.bridge_health == 1 ? "Puente OK"
                       : (in.bridge_health == 0 ? "Puente ca\xC3\xAD""do" : "Sin puente");
    uint32_t br_col = in.bridge_health == 1 ? 0x4ADE80u
                    : (in.bridge_health == 0 ? 0xF87171u : 0x9CA3AFu);
    if (in.ble_connected) {
        lv_label_set_text_fmt(s_meta_lbl, "%s \xC2\xB7 %s", br_lbl, in.ble_encrypted ? "BLE OK" : "BLE...");
    } else if (in.ble_active) {
        lv_label_set_text_fmt(s_meta_lbl, "%s \xC2\xB7 BLE", br_lbl);
    } else {
        lv_label_set_text(s_meta_lbl, br_lbl);
    }
    lv_obj_set_style_text_color(s_meta_lbl, lv_color_hex(br_col), 0);

    lv_label_set_text_fmt(s_queue_lbl, "Cola: %u pend \xC2\xB7 %u ok",
                          (unsigned)in.pending_chunks, (unsigned)in.synced_chunks);
    lv_obj_set_style_text_color(s_queue_lbl,
                                lv_color_hex(in.pending_chunks > 0 ? 0xFBBF24u : 0x9CA3AFu), 0);

    lv_label_set_text(s_hint_lbl, tr(rec ? T_ESC_HINT_ON : T_ESC_HINT_OFF));
}

static void poll_cb(lv_timer_t *)
{
    ab_esc_info_t in;
    ab_escuchar_info(&in);
    const bool rec = (in.state == AB_ESC_RECORDING);

    /* Consent banner on every new recording start (UI or serial) */
    if (in.start_seq != s_last_start_seq) {
        s_last_start_seq = in.start_seq;
        if (rec) { show_consent_banner(); }
    }

    /* 6-digit BLE passkey overlay on lv_layer_sys (visible even when Escuchar screen is closed or locked) */
    if (s_pin_box) {
        if (in.passkey_active) {
            lv_label_set_text_fmt(s_pin_lbl, "PIN BLE: %06u", (unsigned)in.passkey);
            lv_obj_remove_flag(s_pin_box, LV_OBJ_FLAG_HIDDEN);
            ensure_topmost(s_pin_box);
        } else {
            lv_obj_add_flag(s_pin_box, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* Unhideable red dot on lv_layer_sys (renders strictly above lock, AOD, face, ring, voice, apps) */
    if (s_top_dot) {
        if (rec) {
            lv_obj_remove_flag(s_top_dot, LV_OBJ_FLAG_HIDDEN);
            ensure_topmost(s_top_dot);
            uint32_t now = lv_tick_get();
            if (now - s_last_drift_tick >= kDriftMs) {
                s_last_drift_tick = now;
                s_drift_idx = (s_drift_idx + 1) % 9;
                place_top_dot(s_drift_idx);
            }
        } else {
            lv_obj_add_flag(s_top_dot, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* Sync attentive calm face when recording state flips (without overriding active xiaozhi turn) */
    if (rec != s_prev_rec) {
        s_prev_rec = rec;
        if (lock::locked() && lock::screen() == sys::LOCK_FACE && !voice::active() && !sys::lock_aod()) {
            ab_lockface_set_mood(rec ? AB_MOOD_FOCUSED : AB_MOOD_SOFT);
        }
    }

    refresh_screen(in);
}

static void on_toggle(lv_event_t *)
{
    if (ab_escuchar_recording()) {
        ab_sfx_play(AB_SFX_BACK);
        ab_escuchar_stop("user");
    } else {
        if (ab_escuchar_start()) { ab_sfx_play(AB_SFX_CONFIRM); }
        else { ab_sfx_play(AB_SFX_ERROR); }
    }
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    ESP_UTILS_LOGI("escuchar: ui closed (%s)", ab_escuchar_recording() ? "recording in background" : "idle");
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    (void)dt_ms;
    if (dy >= kSwipeMin && ay > ax) { hide(); }
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) { lv_indev_get_point(in, &s_p0); s_t0 = lv_tick_get(); s_drag = true; return; }
    if (!s_drag) { return; }
    s_drag = false;
    lv_point_t p; lv_indev_get_point(in, &p);
    on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(s_t0));
}

void init()
{
    /* 1. App screen on lv_layer_sys */
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_hd = lv_label_create(s_root);
    lv_label_set_text(s_hd, tr(T_R_ESCUCHAR));
    lv_obj_set_style_text_font(s_hd, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_hd, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(s_hd, LV_ALIGN_TOP_MID, 0, 58);

    s_state_lbl = lv_label_create(s_root);
    lv_obj_set_width(s_state_lbl, 340);
    lv_obj_set_style_text_align(s_state_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_state_lbl, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(s_state_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(s_state_lbl, LV_ALIGN_TOP_MID, 0, 96);

    s_time_lbl = lv_label_create(s_root);
    lv_label_set_text(s_time_lbl, "00:00:00");
    lv_obj_set_style_text_font(s_time_lbl, &ab_font_hanken_30, 0);
    lv_obj_set_style_text_color(s_time_lbl, lv_color_hex(0xF5F5F7), 0);
    lv_obj_align(s_time_lbl, LV_ALIGN_TOP_MID, 0, 134);

    s_btn = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_btn);
    lv_obj_set_size(s_btn, 112, 112);
    lv_obj_set_pos(s_btn, 233 - 56, 246 - 56);
    lv_obj_set_style_radius(s_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_btn, lv_color_hex(sys::accent()), 0);
    lv_obj_add_flag(s_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_btn, on_toggle, LV_EVENT_CLICKED, nullptr);

    s_btn_lbl = lv_label_create(s_btn);
    lv_label_set_text(s_btn_lbl, LV_SYMBOL_AUDIO);
    lv_obj_set_style_text_font(s_btn_lbl, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(s_btn_lbl, lv_color_hex(0x000000), 0);
    lv_obj_center(s_btn_lbl);

    s_meta_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_meta_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_meta_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(s_meta_lbl, LV_ALIGN_TOP_MID, 0, 314);
    lv_label_set_text(s_meta_lbl, "");

    s_queue_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_queue_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_queue_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_obj_align(s_queue_lbl, LV_ALIGN_TOP_MID, 0, 342);
    lv_label_set_text(s_queue_lbl, "");

    s_hint_lbl = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_hint_lbl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_hint_lbl, lv_color_hex(0x6B7280), 0);
    lv_obj_align(s_hint_lbl, LV_ALIGN_BOTTOM_MID, 0, -48);
    lv_label_set_text(s_hint_lbl, tr(T_ESC_HINT_OFF));

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);

    /* 2. Global BLE passkey pill on lv_layer_sys (visible even if screen locked or closed) */
    s_pin_box = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_pin_box);
    lv_obj_remove_flag(s_pin_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_pin_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_pin_box, 260, 56);
    lv_obj_align(s_pin_box, LV_ALIGN_BOTTOM_MID, 0, -90);
    lv_obj_set_style_radius(s_pin_box, 16, 0);
    lv_obj_set_style_bg_color(s_pin_box, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_bg_opa(s_pin_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_pin_box, 2, 0);
    lv_obj_set_style_border_color(s_pin_box, lv_color_hex(0x38BDF8), 0);
    lv_obj_add_flag(s_pin_box, LV_OBJ_FLAG_HIDDEN);
    s_pin_lbl = lv_label_create(s_pin_box);
    lv_obj_set_style_text_font(s_pin_lbl, &ab_font_hanken_22, 0);
    lv_obj_set_style_text_color(s_pin_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(s_pin_lbl);

    /* 3. Unhideable red dot on lv_layer_sys (above lock, AOD, face, ring, voice, apps) */
    s_top_dot = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_top_dot);
    lv_obj_remove_flag(s_top_dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_top_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_top_dot, 14, 14);
    lv_obj_set_style_radius(s_top_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_top_dot, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_bg_opa(s_top_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_top_dot, 2, 0);
    lv_obj_set_style_border_color(s_top_dot, lv_color_hex(0x111827), 0);
    place_top_dot(0);
    lv_obj_add_flag(s_top_dot, LV_OBJ_FLAG_HIDDEN);

    /* 4. "Estoy grabando" consent banner on lv_layer_sys */
    s_banner = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_banner);
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_banner, 240, 44);
    lv_obj_align(s_banner, LV_ALIGN_TOP_MID, 0, 46);
    lv_obj_set_style_radius(s_banner, 22, 0);
    lv_obj_set_style_bg_color(s_banner, lv_color_hex(0x18181B), 0);
    lv_obj_set_style_bg_opa(s_banner, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_banner, 2, 0);
    lv_obj_set_style_border_color(s_banner, lv_color_hex(0xEF4444), 0);
    s_banner_lbl = lv_label_create(s_banner);
    lv_label_set_text(s_banner_lbl, tr(T_ESC_BANNER));
    lv_obj_set_style_text_font(s_banner_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_banner_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(s_banner_lbl);
    lv_obj_add_flag(s_banner, LV_OBJ_FLAG_HIDDEN);

    s_poll = lv_timer_create(poll_cb, 250, nullptr);
}

void open()
{
    if (!s_root) { return; }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    ab_escuchar_store_kick_sync();
    ab_esc_info_t in;
    ab_escuchar_info(&in);
    refresh_screen(in);
    ESP_UTILS_LOGI("escuchar: open");
}

} // namespace ai_buddy::escuchar
