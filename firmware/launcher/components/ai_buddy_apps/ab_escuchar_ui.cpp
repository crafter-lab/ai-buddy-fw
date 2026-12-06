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
#include "ab_xz.h"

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
/* 0.5.6: compact "Estoy grabando" pill that stays up after the 4.5 s banner while the Escuchar screen is closed */
static lv_obj_t *s_pill;
static constexpr int kPillW = 168, kPillH = 30, kPillBaseY = 18;
/* 0.5.6: post-session card (local summary + Notion dry-run status, never writes) */
static lv_obj_t *s_post, *s_post_hd, *s_post_time, *s_post_meta, *s_post_box, *s_post_l1, *s_post_l2, *s_post_btn, *s_post_btn_lbl, *s_post_hint;
static uint32_t s_post_dismissed;   /* last_seq the user already closed */
static bool s_post_queued;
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

static void place_pill(int idx)
{
    static const int8_t kDx[9] = { 0, 2, 2, 0, -2, -2, -2, 0, 2 };
    static const int8_t kDy[9] = { 0, 0, 2, 2, 2, 0, -2, -2, -2 };
    int i = idx % 9;
    lv_obj_set_pos(s_pill, ((233 - kPillW / 2) + kDx[i]) & ~1, (kPillBaseY + kDy[i]) & ~1);
}

/* 1 decimal with a Spanish comma: "4,2 MiB" / "820 KiB" */
static void fmt_size(uint32_t b, char *out, size_t n)
{
    if (b >= 1024u * 1024u) {
        uint32_t t = (uint32_t)(((uint64_t)b * 10u + 512u * 1024u) / (1024u * 1024u));
        snprintf(out, n, "%u,%u MiB", (unsigned)(t / 10u), (unsigned)(t % 10u));
    } else {
        snprintf(out, n, "%u KiB", (unsigned)((b + 512u) / 1024u));
    }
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

static void update_indicators(bool rec)
{
    const bool banner_on = s_banner && !lv_obj_has_flag(s_banner, LV_OBJ_FLAG_HIDDEN);
    const bool pill_on = rec && s_pill && !visible() && !banner_on;
    if (s_pill) {
        if (pill_on) { lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_HIDDEN); ensure_topmost(s_pill); }
        else { lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN); }
    }
    if (s_top_dot) {
        if (rec && !pill_on) {
            lv_obj_remove_flag(s_top_dot, LV_OBJ_FLAG_HIDDEN);
            ensure_topmost(s_top_dot);
        } else {
            lv_obj_add_flag(s_top_dot, LV_OBJ_FLAG_HIDDEN);
        }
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
        update_indicators(ab_escuchar_recording());   /* hand over to the pill in the same frame */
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

    /* 0.5.6 dual mode: one physical mic (ab_audio_cap), two readers; say clearly who is using it */
    const ab_xz_state_t xz = rec ? ab_xz_state() : AB_XZ_OFF;
    if (xz == AB_XZ_SPEAKING) {
        lv_label_set_text(s_hint_lbl, tr(T_ESC_XZ_SPEAK));
        lv_obj_set_style_text_color(s_hint_lbl, lv_color_hex(sys::accent()), 0);
    } else if (xz != AB_XZ_OFF) {
        lv_label_set_text(s_hint_lbl, tr(T_ESC_XZ_LISTEN));
        lv_obj_set_style_text_color(s_hint_lbl, lv_color_hex(sys::accent()), 0);
    } else {
        lv_label_set_text(s_hint_lbl, tr(rec ? T_ESC_HINT_ON : T_ESC_HINT_OFF));
        lv_obj_set_style_text_color(s_hint_lbl, lv_color_hex(0x6B7280), 0);
    }
}

static void refresh_post(const ab_esc_info_t &in)
{
    if (!s_post) { return; }
    const bool want = visible() && in.state != AB_ESC_RECORDING && in.last_seq != 0 && in.last_seq != s_post_dismissed;
    if (!want) { lv_obj_add_flag(s_post, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(s_post, LV_OBJ_FLAG_HIDDEN);
    s_post_queued = in.pending_chunks > 0;
    const uint32_t acc = sys::accent();
    lv_label_set_text(s_post_hd, tr(s_post_queued ? T_ESC_POST_QUEUED : T_ESC_POST_DONE));
    lv_obj_set_style_text_color(s_post_hd, lv_color_hex(s_post_queued ? 0xFBBF24u : 0xE5E7EBu), 0);
    const uint32_t sec = in.last_duration_ms / 1000u;
    lv_label_set_text_fmt(s_post_time, "%02u:%02u:%02u",
                          (unsigned)(sec / 3600u), (unsigned)((sec / 60u) % 60u), (unsigned)(sec % 60u));
    char sz[24];
    fmt_size(in.last_bytes, sz, sizeof sz);
    const uint32_t pend = in.pending_chunks;
    const uint32_t ok = in.last_chunks > pend ? in.last_chunks - pend : 0;
    lv_label_set_text_fmt(s_post_meta, tr(T_ESC_POST_STATS), (unsigned)ok, (unsigned)pend, sz);
    lv_obj_set_style_text_color(s_post_meta, lv_color_hex(s_post_queued ? 0xFBBF24u : 0x4ADE80u), 0);
    lv_label_set_text(s_post_l1, tr(s_post_queued ? T_ESC_QUEUE_WIFI : T_ESC_NOTION_DRY));
    lv_obj_set_style_text_color(s_post_l1, lv_color_hex(s_post_queued ? 0xFFFFFFu : 0xFCD34Du), 0);
    lv_label_set_text(s_post_l2, tr(s_post_queued ? T_ESC_QUEUE_NOTION : T_ESC_NOTION_NOWRITE));
    lv_obj_set_style_text_color(s_post_l2, lv_color_hex(s_post_queued ? 0xFCD34Du : 0xD1D5DBu), 0);
    lv_label_set_text(s_post_btn_lbl, tr(s_post_queued ? T_ESC_RETRY : T_ESC_DONE_BTN));
    lv_obj_set_style_bg_color(s_post_btn, lv_color_hex(s_post_queued ? 0x1A2230u : acc), 0);
    lv_obj_set_style_border_width(s_post_btn, s_post_queued ? 2 : 0, 0);
    lv_obj_set_style_border_color(s_post_btn, lv_color_hex(acc), 0);
    lv_obj_set_style_text_color(s_post_btn_lbl, lv_color_hex(s_post_queued ? 0xFFFFFFu : 0x000000u), 0);
    lv_label_set_text(s_post_hint, tr(s_post_queued ? T_ESC_QUEUE_HINT : T_ESC_POST_HINT));
}

static void on_post_btn(lv_event_t *)
{
    if (s_post_queued) {   /* "Reintentar ahora": wake the LAN uploader; the card turns into the summary once pend hits 0 */
        ab_sfx_play(AB_SFX_TICK);
        ab_escuchar_store_kick_sync();
        return;
    }
    ab_esc_info_t in;
    ab_escuchar_info(&in);
    s_post_dismissed = in.last_seq;
    ab_sfx_play(AB_SFX_BACK);
    if (s_post) { lv_obj_add_flag(s_post, LV_OBJ_FLAG_HIDDEN); }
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

    /* Unhideable red dot on lv_layer_sys (renders strictly above lock, AOD, face, ring, voice, apps).
     * 0.5.6: once the 4.5 s banner is gone and the Escuchar screen is closed, the dot grows into the compact
     * "Estoy grabando" pill so the recording stays announced in words, not only by a dot. Both drift together. */
    if (rec) {
        uint32_t now = lv_tick_get();
        if (now - s_last_drift_tick >= kDriftMs) {
            s_last_drift_tick = now;
            s_drift_idx = (s_drift_idx + 1) % 9;
            if (s_top_dot) { place_top_dot(s_drift_idx); }
            if (s_pill) { place_pill(s_drift_idx); }
        }
    }
    update_indicators(rec);

    /* Sync attentive calm face when recording state flips (without overriding active xiaozhi turn) */
    if (rec != s_prev_rec) {
        s_prev_rec = rec;
        if (lock::locked() && lock::screen() == sys::LOCK_FACE && !voice::active() && !sys::lock_aod()) {
            ab_lockface_set_mood(rec ? AB_MOOD_FOCUSED : AB_MOOD_SOFT);
        }
    }

    refresh_screen(in);
    refresh_post(in);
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
    ab_esc_info_t in;
    ab_escuchar_info(&in);
    s_post_dismissed = in.last_seq;   /* closing the screen also closes the post-session card */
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

    /* 1b. 0.5.6 post-session card over the whole Escuchar screen (swipes still bubble to s_root) */
    auto mk_label = [](lv_obj_t *p, const lv_font_t *f, uint32_t c, int y) {
        lv_obj_t *l = lv_label_create(p);
        lv_label_set_text(l, "");
        lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
        return l;
    };
    s_post = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_post);
    lv_obj_set_size(s_post, 466, 466);
    lv_obj_set_style_bg_color(s_post, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_post, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_post, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_post, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(s_post, LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(mk_label(s_post, &ab_font_hanken_16, 0x9CA3AF, 58), tr(T_R_ESCUCHAR));
    s_post_hd = mk_label(s_post, &ab_font_hanken_16, 0xE5E7EB, 96);
    s_post_time = mk_label(s_post, &ab_font_hanken_30, 0xF5F5F7, 124);
    s_post_meta = mk_label(s_post, &ab_font_hanken_14, 0x4ADE80, 170);
    s_post_box = lv_obj_create(s_post);
    lv_obj_remove_style_all(s_post_box);
    lv_obj_set_size(s_post_box, 300, 62);
    lv_obj_align(s_post_box, LV_ALIGN_TOP_MID, 0, 202);
    lv_obj_set_style_radius(s_post_box, 14, 0);
    lv_obj_set_style_bg_color(s_post_box, lv_color_hex(0x1C1406), 0);
    lv_obj_set_style_bg_opa(s_post_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_post_box, 2, 0);
    lv_obj_set_style_border_color(s_post_box, lv_color_hex(0xF59E0B), 0);
    lv_obj_remove_flag(s_post_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_post_box, LV_OBJ_FLAG_EVENT_BUBBLE);
    s_post_l1 = mk_label(s_post_box, &ab_font_hanken_14, 0xFCD34D, 10);
    s_post_l2 = mk_label(s_post_box, &ab_font_hanken_14, 0xD1D5DB, 32);
    s_post_btn = lv_obj_create(s_post);
    lv_obj_remove_style_all(s_post_btn);
    lv_obj_set_size(s_post_btn, 190, 48);
    lv_obj_align(s_post_btn, LV_ALIGN_TOP_MID, 0, 286);
    lv_obj_set_style_radius(s_post_btn, 24, 0);
    lv_obj_set_style_bg_opa(s_post_btn, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_post_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_post_btn, on_post_btn, LV_EVENT_CLICKED, nullptr);
    s_post_btn_lbl = lv_label_create(s_post_btn);
    lv_obj_set_style_text_font(s_post_btn_lbl, &ab_font_hanken_16, 0);
    lv_obj_center(s_post_btn_lbl);
    s_post_hint = lv_label_create(s_post);
    lv_obj_set_style_text_font(s_post_hint, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_post_hint, lv_color_hex(0x6B7280), 0);
    lv_obj_align(s_post_hint, LV_ALIGN_BOTTOM_MID, 0, -48);
    lv_label_set_text(s_post_hint, "");
    lv_obj_add_flag(s_post, LV_OBJ_FLAG_HIDDEN);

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

    /* 5. 0.5.6 persistent compact pill (dot + words) on lv_layer_sys */
    s_pill = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_pill);
    lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_pill, kPillW, kPillH);
    lv_obj_set_style_radius(s_pill, kPillH / 2, 0);
    lv_obj_set_style_bg_color(s_pill, lv_color_hex(0x18181B), 0);
    lv_obj_set_style_bg_opa(s_pill, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_pill, 2, 0);
    lv_obj_set_style_border_color(s_pill, lv_color_hex(0xEF4444), 0);
    lv_obj_t *pd = lv_obj_create(s_pill);
    lv_obj_remove_style_all(pd);
    lv_obj_set_size(pd, 10, 10);
    lv_obj_set_style_radius(pd, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pd, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_bg_opa(pd, LV_OPA_COVER, 0);
    lv_obj_align(pd, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_t *pl = lv_label_create(s_pill);
    lv_label_set_text(pl, tr(T_ESC_BANNER));
    lv_obj_set_style_text_font(pl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(pl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(pl, LV_ALIGN_LEFT_MID, 34, 0);
    place_pill(0);
    lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);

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
    refresh_post(in);
    ESP_UTILS_LOGI("escuchar: open");
}

} // namespace ai_buddy::escuchar
