/* ai-buddy 0.8.9: Dragon Radar procedural LVGL 9 overlay. Project code. */
#include "ab_radar_ui.hpp"
#include "ab_radar_model.h"
#include "ab_hub_hook.h"
#include "ab_i18n.hpp"
#include "ab_imu.h"
#include "ab_pets.h"
#include "ab_sfx.h"
#include "ab_system.hpp"
#ifdef AB_PATIO_FEED
#include "ab_patio_feed.h"
#endif
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbRadar"
#include "esp_lib_utils.h"
#include <cmath>
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(ab_font_hanken_14)

namespace ai_buddy::radar {

static constexpr int kW = 466;
static constexpr int kC = 233;
static constexpr int kRadarR = 224;
static constexpr uint32_t kWifiScanPeriodMs = 12000u;
static constexpr uint32_t kAgentPollPeriodMs = 2500u;

static lv_obj_t *s_root = nullptr;
static lv_obj_t *s_canvas = nullptr;
static lv_obj_t *s_top_pill = nullptr;
static lv_obj_t *s_top_lbl = nullptr;
static lv_obj_t *s_bot_pill = nullptr;
static lv_obj_t *s_bot_lbl = nullptr;
static lv_timer_t *s_tm = nullptr;

static ab_radar_t s_radar;
static uint32_t s_last_ms = 0;
static uint32_t s_last_scan_ms = 0;
static uint32_t s_last_wifi_gen = 0;
static uint32_t s_last_agent_ms = 0;
static lv_point_t s_p_down = {0, 0};

static inline const char *L(const char *es, const char *en)
{
    return (language() == LANG_EN) ? en : es;
}

static bool in_obj(lv_obj_t *o, int x, int y, int pad)
{
    if (!o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return false; }
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    return x >= a.x1 - pad && x <= a.x2 + pad && y >= a.y1 - pad && y <= a.y2 + pad;
}

static void persist_prefs()
{
    sys::ext_set_int("rd_mode", (int32_t)s_radar.mode);
    sys::ext_set_int("rd_zoom", (int32_t)s_radar.zoom);
}

static void load_agents_data()
{
    ab_radar_agent_in_t list[AB_RADAR_MAX_BLIPS];
    int count = 0;
    const ab_hub_ops_t *ho = ab_hub_ops();
    const uint32_t mask = (ho && ho->agent_mask) ? ho->agent_mask() : 0u;

#ifdef AB_PATIO_FEED
    ab_patio_feed_t feed;
    if (ab_patio_feed_snapshot(&feed) && feed.valid && feed.n_agents > 0) {
        for (int i = 0; i < feed.n_agents && count < AB_RADAR_MAX_BLIPS; i++) {
            const ab_patio_agent_t &ag = feed.agents[i];
            list[count].id = ag.id[0] ? ag.id : ag.fw_id;
            list[count].name = ag.fw_id[0] ? ag.fw_id : ag.id;
            list[count].presence = (uint8_t)ag.status;
            list[count].unread = ag.unread_dms_owner;
            list[count].live_mac = false;
            count++;
        }
    }
#endif
    if (count == 0) {
        const int pets = ab_pets_count();
        for (int i = 0; i < pets && count < AB_RADAR_MAX_BLIPS; i++) {
            const ab_pet_t *p = ab_pet(i);
            if (!p || !p->id) { continue; }
            const bool live = (i < 16) && (((mask >> i) & 1u) != 0u);
            list[count].id = p->id;
            list[count].name = p->name ? p->name : p->id;
            list[count].presence = live ? 2u : 1u;
            list[count].unread = 0;
            list[count].live_mac = live;
            count++;
        }
    }
    ab_radar_load_agents(&s_radar, list, count);
}

static void load_wifi_data(bool trigger_scan)
{
    sys::ApInfo aps[AB_RADAR_MAX_BLIPS];
    const int n = sys::wifi_scan_results(aps, AB_RADAR_MAX_BLIPS);
    ab_radar_wifi_in_t in[AB_RADAR_MAX_BLIPS];
    for (int i = 0; i < n; i++) {
        in[i].ssid = aps[i].ssid;
        memcpy(in[i].bssid, aps[i].bssid, 6);
        in[i].rssi = aps[i].rssi;
        in[i].channel = aps[i].channel;
        in[i].secure = aps[i].secure;
    }
    ab_radar_load_wifi(&s_radar, in, n);
    s_last_wifi_gen = sys::wifi_scan_generation();
    if (trigger_scan) {
        sys::wifi_scan_start();
        s_last_scan_ms = lv_tick_get();
    }
}

static void load_waypoints_data()
{
    char spec[256] = {};
    if (::ab_sys_ext_get_str("rd_wps", spec, sizeof(spec)) && spec[0]) {
        if (ab_radar_parse_waypoints(&s_radar, spec) > 0) { return; }
    }
    ab_radar_load_default_waypoints(&s_radar);
}

static void refresh_mode_data(bool trigger_wifi_scan)
{
    if (s_radar.mode == AB_RADAR_MODE_AGENTS) {
        load_agents_data();
        s_last_agent_ms = lv_tick_get();
    } else if (s_radar.mode == AB_RADAR_MODE_WIFI) {
        load_wifi_data(trigger_wifi_scan);
    } else {
        load_waypoints_data();
    }
}

static void paint_pills()
{
    if (!s_root) { return; }
    const char *m_txt = (s_radar.mode == AB_RADAR_MODE_AGENTS) ? L("AGENTES", "AGENTS")
                      : (s_radar.mode == AB_RADAR_MODE_WIFI)   ? "WI-FI RSSI"
                                                               : L("7* GPS", "7* GPS");
    char top_b[40];
    snprintf(top_b, sizeof(top_b), "%s · %ux", m_txt, (unsigned)ab_radar_zoom_scale(s_radar.zoom));
    lv_label_set_text(s_top_lbl, top_b);
    lv_obj_center(s_top_lbl);

    char bot_b[56];
    if (s_radar.blip_count > 0 && s_radar.selected_idx >= 0 && s_radar.selected_idx < s_radar.blip_count) {
        const ab_radar_blip_t &b = s_radar.blips[s_radar.selected_idx];
        snprintf(bot_b, sizeof(bot_b), "%s · %s", b.label, b.detail);
    } else if (s_radar.mode == AB_RADAR_MODE_WIFI) {
        snprintf(bot_b, sizeof(bot_b), "%s", L("Escaneando Wi-Fi...", "Scanning Wi-Fi..."));
    } else {
        snprintf(bot_b, sizeof(bot_b), "%s", L("Sin señales", "No signals"));
    }
    lv_label_set_text(s_bot_lbl, bot_b);
    lv_obj_center(s_bot_lbl);
}

/* ---- Procedural Dragon Radar CRT Renderer (LV_EVENT_DRAW_MAIN, zero bitmaps/framebuffers) ---- */
static void on_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int cx = a.x1 + kC;
    const int cy = a.y1 + kC;

    /* 1. Deep emerald CRT circular backdrop */
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.radius = LV_RADIUS_CIRCLE;
    bg.bg_color = lv_color_hex(0x062812);
    bg.bg_opa = LV_OPA_COVER;
    bg.border_width = 3;
    bg.border_color = lv_color_hex(0x14A048);
    bg.border_opa = LV_OPA_COVER;
    lv_area_t disc_a = {cx - kRadarR, cy - kRadarR, cx + kRadarR, cy + kRadarR};
    lv_draw_rect(layer, &bg, &disc_a);

    /* Subtle inner phosphor radial glow */
    lv_draw_rect_dsc_t glow;
    lv_draw_rect_dsc_init(&glow);
    glow.radius = LV_RADIUS_CIRCLE;
    glow.bg_color = lv_color_hex(0x0B4420);
    glow.bg_opa = LV_OPA_40;
    lv_area_t g1 = {cx - 140, cy - 140, cx + 140, cy + 140};
    lv_draw_rect(layer, &glow, &g1);

    /* 2. Authentic Dragon Radar square emerald grid (spacing scales with zoom) */
    const int cell = (s_radar.zoom == 0) ? 38 : (s_radar.zoom == 1 ? 56 : 82);
    lv_draw_line_dsc_t grid;
    lv_draw_line_dsc_init(&grid);
    grid.color = lv_color_hex(0x14A048);
    grid.width = 1;
    grid.opa = LV_OPA_50;

    for (int d = cell; d < kRadarR; d += cell) {
        const float chord = sqrtf((float)(kRadarR * kRadarR - d * d));
        const int c = (int)chord - 2;
        if (c <= 0) { continue; }
        /* Vertical lines */
        grid.p1.x = cx + d; grid.p1.y = cy - c; grid.p2.x = cx + d; grid.p2.y = cy + c;
        lv_draw_line(layer, &grid);
        grid.p1.x = cx - d; grid.p1.y = cy - c; grid.p2.x = cx - d; grid.p2.y = cy + c;
        lv_draw_line(layer, &grid);
        /* Horizontal lines */
        grid.p1.x = cx - c; grid.p1.y = cy + d; grid.p2.x = cx + c; grid.p2.y = cy + d;
        lv_draw_line(layer, &grid);
        grid.p1.x = cx - c; grid.p1.y = cy - d; grid.p2.x = cx + c; grid.p2.y = cy - d;
        lv_draw_line(layer, &grid);
    }

    /* Crisp center crosshair axes */
    grid.color = lv_color_hex(0x28F070);
    grid.opa = LV_OPA_70;
    grid.p1.x = cx - kRadarR + 4; grid.p1.y = cy; grid.p2.x = cx + kRadarR - 4; grid.p2.y = cy;
    lv_draw_line(layer, &grid);
    grid.p1.x = cx; grid.p1.y = cy - kRadarR + 4; grid.p2.x = cx; grid.p2.y = cy + kRadarR - 4;
    lv_draw_line(layer, &grid);

    /* 3. Concentric range rings */
    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.center.x = cx; ring.center.y = cy;
    ring.start_angle = 0; ring.end_angle = 360;
    ring.width = 1;
    ring.color = lv_color_hex(0x28F070);
    ring.opa = LV_OPA_40;
    const int radii[3] = {74, 148, 214};
    for (int i = 0; i < 3; i++) {
        ring.radius = radii[i];
        lv_draw_arc(layer, &ring);
    }

    /* 4. Radial sonar sweep trail + bright leading ray */
    lv_draw_line_dsc_t sw;
    lv_draw_line_dsc_init(&sw);
    sw.round_end = 1;
    static const lv_opa_t kTrailOpa[5] = {LV_OPA_10, LV_OPA_20, LV_OPA_30, LV_OPA_50, LV_OPA_90};
    for (int t = 0; t < 5; t++) {
        const float deg = s_radar.sweep_deg - (float)(4 - t) * 5.0f;
        const float rad = deg * 0.0174532925f;
        sw.color = lv_color_hex(t == 4 ? 0x6BFF9E : 0x28F070);
        sw.width = (t == 4) ? 2 : 3;
        sw.opa = kTrailOpa[t];
        sw.p1.x = cx;
        sw.p1.y = cy;
        sw.p2.x = cx + (int)lroundf(sinf(rad) * (float)(kRadarR - 4));
        sw.p2.y = cy - (int)lroundf(cosf(rad) * (float)(kRadarR - 4));
        lv_draw_line(layer, &sw);
    }

    /* 5. Pulsing golden-yellow Dragon Ball blips */
    lv_draw_rect_dsc_t blip;
    lv_draw_rect_dsc_init(&blip);
    blip.radius = LV_RADIUS_CIRCLE;
    const float global_pulse = 0.5f + 0.5f * sinf((float)s_radar.elapsed_ms * 0.008f);

    for (int i = 0; i < s_radar.blip_count && i < AB_RADAR_MAX_BLIPS; i++) {
        int bx = 0, by = 0;
        bool clamped = false;
        if (!ab_radar_project(&s_radar, i, cx, cy, kRadarR, &bx, &by, &clamped)) { continue; }
        const ab_radar_blip_t &b = s_radar.blips[i];
        const bool sel = (i == s_radar.selected_idx);
        const uint32_t since_ping = s_radar.elapsed_ms - s_radar.last_blip_ping_ms[i];
        const bool fresh = (s_radar.last_blip_ping_ms[i] > 0u && since_ping < 900u);

        if (clamped) {
            /* Edge rim indicator for zoomed-out targets */
            blip.bg_color = lv_color_hex(0xFFD43B);
            blip.bg_opa = sel ? LV_OPA_90 : LV_OPA_50;
            blip.border_width = 0;
            lv_area_t rim = {bx - 4, by - 4, bx + 4, by + 4};
            lv_draw_rect(layer, &blip, &rim);
            continue;
        }

        /* Soft pulsing halo */
        const int halo_r = (b.priority >= 2u ? 14 : 10) + (fresh ? 6 : (int)(global_pulse * 3.0f));
        blip.bg_color = lv_color_hex(0xFFD43B);
        blip.bg_opa = fresh ? LV_OPA_50 : (sel ? LV_OPA_40 : LV_OPA_20);
        blip.border_width = sel ? 2 : 0;
        blip.border_color = lv_color_hex(0xFFF3B0);
        blip.border_opa = LV_OPA_80;
        lv_area_t ha = {bx - halo_r, by - halo_r, bx + halo_r, by + halo_r};
        lv_draw_rect(layer, &blip, &ha);

        /* Bright golden-yellow Dragon Ball core */
        const int core_r = (b.priority >= 2u) ? 7 : 5;
        blip.bg_color = lv_color_hex(0xFFD43B);
        blip.bg_opa = LV_OPA_COVER;
        blip.border_width = 0;
        lv_area_t ca = {bx - core_r, by - core_r, bx + core_r, by + core_r};
        lv_draw_rect(layer, &blip, &ca);

        /* Hot white-gold inner glint */
        blip.bg_color = lv_color_hex(0xFFF7CC);
        lv_area_t ga = {bx - 2, by - 2, bx + 2, by + 2};
        lv_draw_rect(layer, &blip, &ga);
    }

    /* 6. Crisp white/red center player triangle arrow (authentic Dragon Radar) */
    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.color = lv_color_hex(0xFFFFFF);
    tri.opa = LV_OPA_COVER;
    tri.p[0].x = cx;      tri.p[0].y = cy - 13;
    tri.p[1].x = cx - 10; tri.p[1].y = cy + 9;
    tri.p[2].x = cx + 10; tri.p[2].y = cy + 9;
    lv_draw_triangle(layer, &tri);

    tri.color = lv_color_hex(0xEF4444);
    tri.p[0].x = cx;     tri.p[0].y = cy - 8;
    tri.p[1].x = cx - 6; tri.p[1].y = cy + 6;
    tri.p[2].x = cx + 6; tri.p[2].y = cy + 6;
    lv_draw_triangle(layer, &tri);
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p;
    lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p_down = p;
        return;
    }
    if (code != LV_EVENT_RELEASED) { return; }

    /* Ignore left-edge back swipes (handled by ab_sysgest) */
    if (s_p_down.x < 34 && p.x - s_p_down.x > 40) { return; }
    /* Ignore large drags */
    if (std::abs(p.x - s_p_down.x) > 36 || std::abs(p.y - s_p_down.y) > 36) { return; }

    if (in_obj(s_top_pill, p.x, p.y, 14)) {
        ab_radar_next_mode(&s_radar);
        persist_prefs();
        refresh_mode_data(true);
        paint_pills();
        ab_sfx_play(AB_SFX_CATEGORY);
        lv_obj_invalidate(s_canvas);
        return;
    }

    if (in_obj(s_bot_pill, p.x, p.y, 14)) {
        ab_radar_next_target(&s_radar);
        paint_pills();
        ab_sfx_play(AB_SFX_TICK);
        lv_obj_invalidate(s_canvas);
        return;
    }

    /* Check if user tapped directly on a blip */
    for (int i = 0; i < s_radar.blip_count && i < AB_RADAR_MAX_BLIPS; i++) {
        int bx = 0, by = 0;
        bool clamped = false;
        if (ab_radar_project(&s_radar, i, kC, kC, kRadarR, &bx, &by, &clamped)) {
            const int dx = p.x - bx, dy = p.y - by;
            if (dx * dx + dy * dy <= 24 * 24) {
                s_radar.selected_idx = i;
                paint_pills();
                ab_sfx_play(AB_SFX_RADAR_PING);
                lv_obj_invalidate(s_canvas);
                return;
            }
        }
    }

    /* Tap anywhere else on the radar CRT: cycle zoom 1x -> 2x -> 4x */
    ab_radar_next_zoom(&s_radar);
    persist_prefs();
    paint_pills();
    ab_sfx_play(AB_SFX_RADAR_PING);
    lv_obj_invalidate(s_canvas);
}

static void on_tick(lv_timer_t *)
{
    if (!visible()) { return; }
    const uint32_t now = lv_tick_get();
    const uint32_t dt = s_last_ms ? lv_tick_diff(now, s_last_ms) : 33u;
    s_last_ms = now;

    float gz = 0.0f;
    if (ab_imu_ok()) {
        float ax = 0, ay = 0, az = 0, gx = 0, gy = 0;
        if (ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz)) {
            /* keep radar responsive to wrist rotation */
        } else {
            gz = 0.0f;
        }
    }

    if (ab_radar_tick(&s_radar, dt, gz)) {
        ab_sfx_play(AB_SFX_RADAR_PING);
    }

    /* Periodic live data refresh per mode */
    if (s_radar.mode == AB_RADAR_MODE_WIFI) {
        const uint32_t gen = sys::wifi_scan_generation();
        if (gen != s_last_wifi_gen) {
            load_wifi_data(false);
            paint_pills();
        } else if (lv_tick_diff(now, s_last_scan_ms) >= kWifiScanPeriodMs) {
            sys::wifi_scan_start();
            s_last_scan_ms = now;
        }
    } else if (s_radar.mode == AB_RADAR_MODE_AGENTS) {
        if (lv_tick_diff(now, s_last_agent_ms) >= kAgentPollPeriodMs) {
            load_agents_data();
            s_last_agent_ms = now;
            paint_pills();
        }
    }

    lv_obj_invalidate(s_canvas);
}

static void build()
{
    /* 0.8.9.1: lv_layer_sys() sits above the ring (also on lv_layer_sys). lv_layer_top() is below it,
     * so Dragon Radar opened behind the ring and looked like it never opened. */
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_set_size(s_root, kW, kW);
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x031409), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_style_radius(s_root, 0, 0);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);

    s_canvas = lv_obj_create(s_root);
    lv_obj_set_size(s_canvas, kW, kW);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_set_style_bg_opa(s_canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_canvas, 0, 0);
    lv_obj_set_style_pad_all(s_canvas, 0, 0);
    lv_obj_remove_flag(s_canvas, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_canvas, on_draw, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(s_canvas, on_input, LV_EVENT_ALL, nullptr);

    /* Minimal top mode/zoom capsule pill */
    s_top_pill = lv_obj_create(s_root);
    lv_obj_set_size(s_top_pill, 168, 28);
    lv_obj_align(s_top_pill, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_set_style_radius(s_top_pill, 14, 0);
    lv_obj_set_style_bg_color(s_top_pill, lv_color_hex(0x041F0E), 0);
    lv_obj_set_style_bg_opa(s_top_pill, LV_OPA_80, 0);
    lv_obj_set_style_border_width(s_top_pill, 1, 0);
    lv_obj_set_style_border_color(s_top_pill, lv_color_hex(0x28F070), 0);
    lv_obj_set_style_pad_all(s_top_pill, 0, 0);
    lv_obj_remove_flag(s_top_pill, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    s_top_lbl = lv_label_create(s_top_pill);
    lv_obj_set_style_text_font(s_top_lbl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_top_lbl, lv_color_hex(0x86EFAC), 0);
    lv_obj_remove_flag(s_top_lbl, LV_OBJ_FLAG_CLICKABLE);

    /* Minimal bottom target status capsule pill */
    s_bot_pill = lv_obj_create(s_root);
    lv_obj_set_size(s_bot_pill, 228, 30);
    lv_obj_align(s_bot_pill, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_obj_set_style_radius(s_bot_pill, 15, 0);
    lv_obj_set_style_bg_color(s_bot_pill, lv_color_hex(0x041F0E), 0);
    lv_obj_set_style_bg_opa(s_bot_pill, LV_OPA_80, 0);
    lv_obj_set_style_border_width(s_bot_pill, 1, 0);
    lv_obj_set_style_border_color(s_bot_pill, lv_color_hex(0x14A048), 0);
    lv_obj_set_style_pad_all(s_bot_pill, 0, 0);
    lv_obj_remove_flag(s_bot_pill, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    s_bot_lbl = lv_label_create(s_bot_pill);
    lv_obj_set_width(s_bot_lbl, 212);
    lv_obj_set_style_text_align(s_bot_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_bot_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_bot_lbl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_bot_lbl, lv_color_hex(0xFFD43B), 0);
    lv_obj_remove_flag(s_bot_lbl, LV_OBJ_FLAG_CLICKABLE);

    s_tm = lv_timer_create(on_tick, 33, nullptr);
    lv_timer_pause(s_tm);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

void open()
{
    if (!s_root) { build(); }
    const int32_t m = sys::ext_int("rd_mode", AB_RADAR_MODE_AGENTS);
    const int32_t z = sys::ext_int("rd_zoom", 0);
    ab_radar_init(&s_radar, (uint8_t)m, (uint8_t)z);
    s_last_ms = lv_tick_get();
    refresh_mode_data(true);
    paint_pills();
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    lv_obj_invalidate(s_canvas);
    lv_timer_resume(s_tm);
    ab_sfx_play(AB_SFX_RADAR_PING);
    ESP_UTILS_LOGI("radar: open mode=%u zoom=%u blips=%d", (unsigned)s_radar.mode, (unsigned)s_radar.zoom, s_radar.blip_count);
}

void hide()
{
    if (!visible()) { return; }
    lv_timer_pause(s_tm);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

} // namespace ai_buddy::radar

extern "C" void ab_radar_serial_cmd(const char *arg)
{
    if (!arg || !arg[0]) { return; }
    if (strcmp(arg, "clear") == 0) {
        ::ab_sys_ext_erase("rd_wps");
        ESP_UTILS_LOGI("radar: cleared custom waypoints");
    } else if (strncmp(arg, "wp ", 3) == 0) {
        const char *spec = arg + 3;
        ab_radar_t test_r;
        ab_radar_init(&test_r, AB_RADAR_MODE_WAYPOINTS, 0);
        const int n = ab_radar_parse_waypoints(&test_r, spec);
        if (n > 0) {
            ::ab_sys_ext_set_str("rd_wps", spec);
            ESP_UTILS_LOGI("radar: saved %d custom waypoints", n);
        } else {
            ESP_UTILS_LOGW("radar: invalid waypoint spec");
        }
    }
}
