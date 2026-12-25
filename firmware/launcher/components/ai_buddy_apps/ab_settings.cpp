/* ai-buddy launcher 0.3.0-base: Ajustes (Wi-Fi, Pantalla, Sonido, Acerca de), Spanish, round 466x466.
 * Page set and Wi-Fi flow follow Waveshare ESP32-S3-Touch-AMOLED-1.75 firmware/brookesia Settings/WlanPage
 * (Apache-2.0); UI rewritten for LVGL 9 + Hanken Grotesk. See THIRD_PARTY.md. */
#include <cstdio>
#include <cstring>
#if AB_V6_FLOW
#include <cmath>
#endif
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "bsp/esp-bsp.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbSettings"
#include "esp_lib_utils.h"
#include "ai_buddy_apps.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_ota.h"
#if AB_PATIO_FEED
#include "ab_patio_feed.h"
#endif
#include "ab_lockscreen.hpp"
#if AB_V6_FLOW
#include "ab_imu.h"
#include "ab_gyro.h"
#endif
#include "ab_icons.h"
#include "ab_escuchar_store.h"
#include "ab_sfx.h"
#include "ab_xz.h"
LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

using namespace esp_brookesia;
namespace ai_buddy {

static lv_obj_t *s_confirm = nullptr;   /* armed "Olvidar" button on the Guardadas page */

static constexpr uint32_t kBg = 0x000000, kRow = 0x1A2230, kRowPr = 0x2A3446, kText = 0xFFFFFF, kDim = 0x9CA3AF,
                          kOk = 0x5CF08A, kWarn = 0xFFB020, kErr = 0xFF453A;
static uint32_t kAccent = 0x2EE6A6;   /* Ajustes > Color (default Lima), refreshed in show() */

static lv_obj_t *label(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    return l;
}
static lv_obj_t *sym(lv_obj_t *p, const char *s, uint32_t c)
{
    lv_obj_t *l = label(p, s, &lv_font_montserrat_22, c);
    return l;
}
static lv_obj_t *button(lv_obj_t *p, const char *t, int w, int h, uint32_t bg, uint32_t fg)
{
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = label(b, t, &ab_font_hanken_16, fg);
    lv_obj_center(l);
    return b;
}
static lv_obj_t *row(lv_obj_t *p, int w, int h)
{
    lv_obj_t *r = lv_button_create(p);
    lv_obj_set_size(r, w, h);
    lv_obj_set_style_radius(r, 16, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(kRow), 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(kRowPr), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_pad_all(r, 0, 0);
    return r;
}
static lv_obj_t *column(lv_obj_t *p, int w, int h, int y)
{
    lv_obj_t *c = lv_obj_create(p);
    lv_obj_set_size(c, w, h);
    lv_obj_align(c, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
    return c;
}

static bool s_st_repaint;          /* Almacenamiento: repaint after a scan, do not request another one */
static lv_obj_t *s_lk_btn[4];     /* Ajustes > Pantalla de bloqueo: default-screen rows (valid only on Page::LOCK) */
static lv_obj_t *s_lk_err;        /* "No se pudo guardar" notice on Page::LOCK */
#if AB_V6_FLOW
static lv_timer_t *s_gcal_tm;
static lv_obj_t *s_gcal_st;
static void gyro_cal_stop_tm();
#endif

/* 0.5.6: progress ring without lv_arc (CONFIG_LV_USE_ARC=n since 0.5.5): two lv_draw_arc calls in DRAW_MAIN.
 * Only one ring is on screen at a time (Almacenamiento or the gyro calibration), so its style lives in statics. */
static uint32_t s_pr_track = 0x1A2230, s_pr_ind = 0x2EE6A6;
static int s_pr_width = 12;
static void prog_ring_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = (a.x1 + a.x2) / 2;
    d.center.y = (a.y1 + a.y2) / 2;
    d.radius = (uint16_t)(lv_area_get_width(&a) / 2);
    d.width = s_pr_width;
    d.rounded = 1;
    d.color = lv_color_hex(s_pr_track);
    d.start_angle = 0;
    d.end_angle = 360;
    lv_draw_arc(layer, &d);
    const int pm = (int)(intptr_t)lv_obj_get_user_data(o);   /* 0..1000 */
    if (pm > 0) {
        d.color = lv_color_hex(s_pr_ind);
        d.start_angle = 270;
        d.end_angle = 270 + (pm >= 1000 ? 360 : pm * 360 / 1000);
        lv_draw_arc(layer, &d);
    }
}
static lv_obj_t *prog_ring(lv_obj_t *p, int size, int y, int width, uint32_t track, uint32_t ind)
{
    s_pr_track = track; s_pr_ind = ind; s_pr_width = width;
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, size, size);
    lv_obj_align(o, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void *)(intptr_t)0);
    lv_obj_add_event_cb(o, prog_ring_draw, LV_EVENT_DRAW_MAIN, nullptr);
    return o;
}
static void prog_ring_set(lv_obj_t *o, int permille)
{
    if (!o) { return; }
    if (permille < 0) { permille = 0; }
    if (permille > 1000) { permille = 1000; }
    if ((int)(intptr_t)lv_obj_get_user_data(o) == permille) { return; }
    lv_obj_set_user_data(o, (void *)(intptr_t)permille);
    lv_obj_invalidate(o);
}

/* ---------------------------------------------------------------- app */
SettingsApp *SettingsApp::_instance = nullptr;
SettingsApp *SettingsApp::requestInstance() { if (!_instance) { _instance = new SettingsApp(); } return _instance; }
SettingsApp::SettingsApp(): App("Ajustes", &ab_icon_ajustes_112, true, false, false) {}

bool SettingsApp::run(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(kBg), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    _page = lv_obj_create(scr);
    lv_obj_set_size(_page, 466, 466);
    lv_obj_center(_page);
    lv_obj_set_style_bg_opa(_page, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(_page, 0, 0);
    lv_obj_set_style_pad_all(_page, 0, 0);
    lv_obj_remove_flag(_page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(_page, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_timer_create(pollCb, 500, this);
    show(Page::MENU);
    return true;
}

bool SettingsApp::back(void)
{
    switch (_cur) {
    case Page::PASSWORD:
    case Page::SAVED:  show(Page::WIFI); return true;
#if AB_V6_FLOW
    case Page::GYRO_CAL: show(Page::GYRO); return true;
#endif
    case Page::STORAGE_DETAIL: show(Page::STORAGE); return true;
    case Page::MENU:   return notifyCoreClosed();
    default:           show(Page::MENU); return true;
    }
}

bool SettingsApp::close(void)
{
#if AB_V6_FLOW
    gyro_cal_stop_tm();
    s_gcal_st = nullptr;
#endif
    if (_ta && lv_obj_is_valid(_ta)) { lv_textarea_set_text(_ta, ""); }   /* COUNCIL-B1 #10: no typed password left in the heap */
    _page = _status = _list = _ta = _sw = _ota_bar = _ota_pct = nullptr;
    s_confirm = nullptr;
    s_lk_btn[0] = s_lk_btn[1] = s_lk_btn[2] = s_lk_btn[3] = s_lk_err = nullptr;
    _cur = Page::MENU;
    return true;
}

static void title(lv_obj_t *p, const char *t, SettingsApp *app, bool with_back, const lv_font_t *font = &ab_font_hanken_30)
{
    lv_obj_t *l = label(p, t, font, kText);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 34 + (lv_font_get_line_height(&ab_font_hanken_30) - lv_font_get_line_height(font)) / 2);
    lv_obj_set_width(l, 220);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (with_back) {
        lv_obj_t *b = lv_button_create(p);
        lv_obj_set_size(b, 48, 48);
        lv_obj_set_style_radius(b, 24, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(kRow), 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_align(b, LV_ALIGN_TOP_MID, -128, 34);
        lv_obj_center(sym(b, LV_SYMBOL_LEFT, kText));
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            static_cast<SettingsApp *>(lv_event_get_user_data(e))->back();
        }, LV_EVENT_CLICKED, app);
    }
}

void SettingsApp::show(Page p)
{
    if (!_page) { return; }
#if AB_V6_FLOW
    gyro_cal_stop_tm();
    s_gcal_st = nullptr;
#endif
    lv_obj_clean(_page);
    _status = _list = _ta = _sw = _ota_bar = _ota_pct = nullptr;
    s_lk_btn[0] = s_lk_btn[1] = s_lk_btn[2] = s_lk_btn[3] = s_lk_err = nullptr;
    _cur = p;
    kAccent = sys::accent();
    switch (p) {
    case Page::MENU:     buildMenu(); break;
    case Page::WIFI:     buildWifi(); break;
    case Page::PASSWORD: buildPassword(); break;
    case Page::SAVED:    buildSaved(); break;
    case Page::DISPLAY:  buildDisplay(); break;
    case Page::LOCK:     buildLock(); break;
    case Page::SOUND:    buildSound(); break;
    case Page::COLOR:    buildColor(); break;
    case Page::UPDATE:   buildUpdate(); break;
    case Page::ABOUT:    buildAbout(); break;
    case Page::LANGUAGE: buildLanguage(); break;
    case Page::STORAGE:
        if (!s_st_repaint) { _usage_ticks = 0; ab_escuchar_store_request_usage(); }   /* fresh scan on entry only */
        buildStorage(); break;
    case Page::STORAGE_DETAIL: buildStorageDetail(); break;
#if AB_V6_FLOW
    case Page::GYRO:     buildGyro(); break;
    case Page::GYRO_CAL: buildGyroCal(); break;
#endif
    }
}

/* ---------------------------------------------------------------- menu */
struct MenuItem { const char *symbol; int text; SettingsApp::Page page; };
static const MenuItem kMenu[] = {
    {LV_SYMBOL_WIFI, T_WIFI, SettingsApp::Page::WIFI},
    {LV_SYMBOL_EYE_OPEN, T_DISPLAY, SettingsApp::Page::DISPLAY},
    {LV_SYMBOL_IMAGE, T_LOCKSCREEN, SettingsApp::Page::LOCK},
    {LV_SYMBOL_VOLUME_MAX, T_SOUND, SettingsApp::Page::SOUND},
#if AB_V6_FLOW
    {LV_SYMBOL_REFRESH, T_GYRO, SettingsApp::Page::GYRO},
#else
    {LV_SYMBOL_REFRESH, T_GYRO, SettingsApp::Page::MENU},   /* switch row, no page */
#endif
    {LV_SYMBOL_TINT, T_COLOR, SettingsApp::Page::COLOR},
    {LV_SYMBOL_KEYBOARD, T_LANGUAGE, SettingsApp::Page::LANGUAGE},
    {LV_SYMBOL_SD_CARD, T_STORAGE, SettingsApp::Page::STORAGE},
    {LV_SYMBOL_DOWNLOAD, T_OTA_TITLE, SettingsApp::Page::UPDATE},
    {LV_SYMBOL_LIST, T_ABOUT, SettingsApp::Page::ABOUT},
};

/* 0.9.4: procedural download glyph (arrow into a tray) for Ajustes > Actualizacion, drawn with lv_line primitives. */
static lv_obj_t *download_icon(lv_obj_t *p, uint32_t c)
{
    lv_obj_t *box = lv_obj_create(p);
    lv_obj_remove_style_all(box);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, 24, 24);
    static const lv_point_precise_t kStem[] = {{12, 2}, {12, 14}};
    static const lv_point_precise_t kHead[] = {{6, 9}, {12, 15}, {18, 9}};
    static const lv_point_precise_t kTray[] = {{3, 17}, {3, 21}, {21, 21}, {21, 17}};
    const lv_point_precise_t *pts[] = {kStem, kHead, kTray};
    const uint32_t cnt[] = {2, 3, 4};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *l = lv_line_create(box);
        lv_line_set_points(l, pts[i], cnt[i]);
        lv_obj_set_style_line_width(l, 3, 0);
        lv_obj_set_style_line_color(l, lv_color_hex(c), 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
    return box;
}

void SettingsApp::buildMenu()
{
    title(_page, tr(T_SETTINGS), this, false);
    lv_obj_t *col = column(_page, 320, 312, 96);
#if AB_V6_FLOW
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
#endif
    for (const auto &m : kMenu) {
        lv_obj_t *r = row(col, 320, 56);
        lv_obj_t *s;
        if (m.page == Page::UPDATE) {   /* 0.9.4: LV_SYMBOL_DOWNLOAD (U+F019) is not in the Montserrat 22 subset, so the row drew a blank box */
            s = download_icon(r, kAccent);
        } else {
            s = sym(r, m.symbol, kAccent);
        }
        lv_obj_align(s, LV_ALIGN_LEFT_MID, 22, 0);
        lv_obj_t *l = label(r, tr(m.text), &ab_font_hanken_22, kText);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 62, 0);
        if (m.page == Page::WIFI) {
            _status = label(r, "", &ab_font_hanken_14, kDim);
            lv_obj_set_width(_status, 120);
            lv_label_set_long_mode(_status, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(_status, LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_align(_status, LV_ALIGN_RIGHT_MID, -18, 0);
        }
#if !AB_V6_FLOW
        if (m.page == Page::MENU) {   /* Giroscopio: on/off switch in the list itself (flow sheet v3, nvs_ext "gyro") */
            lv_obj_t *sw = lv_switch_create(r);
            lv_obj_set_size(sw, 56, 30);
            lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -18, 0);
            lv_obj_set_style_bg_color(sw, lv_color_hex(kAccent), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
            if (sys::gyro_enabled()) { lv_obj_add_state(sw, LV_STATE_CHECKED); }
            lv_obj_add_event_cb(sw, [](lv_event_t *e) {
                sys::set_gyro_enabled(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
            }, LV_EVENT_VALUE_CHANGED, nullptr);
            lv_obj_add_event_cb(r, [](lv_event_t *e) {   /* tapping the row toggles too */
                lv_obj_t *sw2 = lv_obj_get_child((lv_obj_t *)lv_event_get_current_target(e), -1);
                if (!sw2) { return; }
                if (lv_obj_has_state(sw2, LV_STATE_CHECKED)) { lv_obj_remove_state(sw2, LV_STATE_CHECKED); } else { lv_obj_add_state(sw2, LV_STATE_CHECKED); }
                lv_obj_send_event(sw2, LV_EVENT_VALUE_CHANGED, nullptr);
            }, LV_EVENT_CLICKED, nullptr);
            continue;
        }
#endif
        lv_obj_add_event_cb(r, [](lv_event_t *e) {
            auto *self = SettingsApp::requestInstance();
            self->show(static_cast<const MenuItem *>(lv_event_get_user_data(e))->page);
        }, LV_EVENT_CLICKED, (void *)&m);
    }
    refreshWifiStatus();
}

/* ---------------------------------------------------------------- Wi-Fi */
static const char *bars(int rssi) { return tr(rssi > -60 ? T_SIG_GOOD : rssi > -72 ? T_SIG_OK : T_SIG_WEAK); }

void SettingsApp::refreshWifiStatus()
{
    if (!_status) { return; }
    using sys::WifiState;
    char ss[33], ip[16];
    uint32_t c = kDim;
    char txt[96];
    const WifiState st = sys::wifi_state();
    switch (st) {
    case WifiState::OFF:        snprintf(txt, sizeof(txt), "%s", tr(T_WF_OFF)); break;
    case WifiState::SCANNING:   snprintf(txt, sizeof(txt), "%s", tr(T_WF_SCANNING)); c = kAccent; break;
    case WifiState::CONNECTING: snprintf(txt, sizeof(txt), "%s", tr(T_WF_CONNECTING)); c = kWarn; break;
    case WifiState::FAILED:     sys::wifi_fail_reason(txt, sizeof(txt)); c = kErr; break;
    case WifiState::CONNECTED:
        if (sys::wifi_connected_ssid(ss, sizeof(ss))) {
            if (_cur == Page::MENU) { snprintf(txt, sizeof(txt), "%s", ss); }
            else if (sys::wifi_ip(ip, sizeof(ip))) {
#if AB_PATIO_FEED && defined(ESP_PLATFORM)
                ab_patio_status_t pst;
                if (ab_patio_status_snapshot(&pst) && pst.token_set) {
                    snprintf(txt, sizeof(txt), "%s · %s · Hub:%s", ss, ip, ab_patio_health_name(pst.health));
                } else {
                    snprintf(txt, sizeof(txt), "%s · %s", ss, ip);
                }
#else
                snprintf(txt, sizeof(txt), "%s · %s", ss, ip);
#endif
            }
            else { snprintf(txt, sizeof(txt), tr(T_WF_CONNECTED_TO), ss); }
        } else { snprintf(txt, sizeof(txt), "%s", tr(T_WF_CONNECTED)); }
        c = kOk; break;
    default:                    snprintf(txt, sizeof(txt), "%s", tr(T_WF_DISCONNECTED)); break;
    }
    if (!sys::nvs_ok() && _cur == Page::WIFI) { strlcat(txt, tr(T_WF_NO_SAVE), sizeof(txt)); }
    else if (st == WifiState::CONNECTED && sys::wifi_save_failed()) { strlcat(txt, tr(T_WF_NOT_SAVED), sizeof(txt)); }
    lv_label_set_text(_status, txt);
    lv_obj_set_style_text_color(_status, lv_color_hex(c), 0);
}

void SettingsApp::buildWifi()
{
    title(_page, tr(T_WIFI), this, true);
    _sw = lv_switch_create(_page);
    lv_obj_set_size(_sw, 64, 34);
    lv_obj_align(_sw, LV_ALIGN_TOP_MID, 124, 40);
    lv_obj_set_style_bg_color(_sw, lv_color_hex(kAccent), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (sys::wifi_enabled()) { lv_obj_add_state(_sw, LV_STATE_CHECKED); }
    lv_obj_add_event_cb(_sw, [](lv_event_t *e) {
        auto *self = static_cast<SettingsApp *>(lv_event_get_user_data(e));
        sys::wifi_set_enabled(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
        self->_seen_gen = 0;
        self->refreshWifiList();
    }, LV_EVENT_VALUE_CHANGED, this);

    _status = label(_page, "", &ab_font_hanken_16, kDim);
    lv_obj_set_width(_status, 320);
    lv_label_set_long_mode(_status, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(_status, LV_ALIGN_TOP_MID, 0, 92);

    _list = column(_page, 330, 236, 124);
    lv_obj_add_flag(_list, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *scan = button(_page, tr(T_SCAN), 124, 46, kRow, kText);
    lv_obj_align(scan, LV_ALIGN_TOP_MID, -68, 372);
    lv_obj_add_event_cb(scan, [](lv_event_t *) { sys::wifi_scan_start(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *saved = button(_page, tr(T_SAVED), 124, 46, kRow, kText);
    lv_obj_align(saved, LV_ALIGN_TOP_MID, 68, 372);
    lv_obj_add_event_cb(saved, [](lv_event_t *e) {
        static_cast<SettingsApp *>(lv_event_get_user_data(e))->show(Page::SAVED);
    }, LV_EVENT_CLICKED, this);

    _seen_gen = 0;
    refreshWifiList();
    refreshWifiStatus();
    if (sys::wifi_scan_generation() == 0) { sys::wifi_scan_start(); }
}

struct ApSlot { char ssid[33]; bool secure; bool saved; };
static ApSlot s_slots[16];

void SettingsApp::refreshWifiList()
{
    if (!_list) { return; }
    uint32_t gen = sys::wifi_scan_generation();
    if (gen == _seen_gen && gen != 0) { return; }
    _seen_gen = gen;
    lv_obj_clean(_list);
    if (!sys::wifi_enabled()) {
        lv_obj_t *l = label(_list, tr(T_WF_IS_OFF), &ab_font_hanken_16, kDim);
        (void)l;
        return;
    }
    sys::ApInfo aps[16];
    int n = sys::wifi_scan_results(aps, 16);
    if (n == 0) {
        label(_list, gen == 0 ? tr(T_WF_SCANNING) : tr(T_NO_NETS), &ab_font_hanken_16, kDim);
        return;
    }
    for (int i = 0; i < n; i++) {
        ApSlot &s = s_slots[i];
        strlcpy(s.ssid, aps[i].ssid, sizeof(s.ssid));
        s.secure = aps[i].secure; s.saved = aps[i].saved;
        lv_obj_t *r = row(_list, 320, 58);
        uint32_t sc = aps[i].rssi > -60 ? kOk : aps[i].rssi > -72 ? kWarn : kErr;
        lv_obj_t *w = sym(r, LV_SYMBOL_WIFI, sc);
        lv_obj_align(w, LV_ALIGN_LEFT_MID, 16, 0);
        lv_obj_t *nm = label(r, aps[i].ssid, &ab_font_hanken_22, kText);
        lv_obj_set_width(nm, 220);
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 52, -9);
        lv_obj_t *sub = label(r, aps[i].saved ? tr(T_NET_SAVED) : (aps[i].secure ? tr(T_NET_SECURE) : tr(T_NET_OPEN)),
                              &ab_font_hanken_14, aps[i].saved ? kAccent : kDim);
        lv_obj_align(sub, LV_ALIGN_LEFT_MID, 52, 14);
        lv_obj_add_event_cb(r, [](lv_event_t *e) {
            auto *slot = static_cast<ApSlot *>(lv_event_get_user_data(e));
            auto *self = SettingsApp::requestInstance();
            if (slot->saved) { sys::wifi_connect_saved(slot->ssid); self->refreshWifiStatus(); return; }
            if (!slot->secure) { sys::wifi_connect(slot->ssid, ""); self->refreshWifiStatus(); return; }
            strlcpy(self->_target, slot->ssid, sizeof(self->_target));
            self->show(Page::PASSWORD);
        }, LV_EVENT_CLICKED, &s);
    }
}

#if CONFIG_AB_SERIAL_SHOT
/* LVGL briefly displays the most recently typed password character. */
static lv_obj_t *s_password_field;
extern "C" bool ab_shot_password_visible() { return s_password_field && lv_obj_is_visible(s_password_field); }
#endif

void SettingsApp::buildPassword()
{
    title(_page, _target, this, true);
    lv_obj_t *hint = label(_page, tr(T_PASSWORD), &ab_font_hanken_16, kDim);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 92);
    _ta = lv_textarea_create(_page);
#if CONFIG_AB_SERIAL_SHOT
    s_password_field = _ta;
    lv_obj_null_on_delete(&s_password_field);
#endif
    lv_obj_set_size(_ta, 300, 52);
    lv_obj_align(_ta, LV_ALIGN_TOP_MID, 0, 118);
    lv_textarea_set_one_line(_ta, true);
    lv_textarea_set_password_mode(_ta, true);
    lv_textarea_set_max_length(_ta, 64);
    lv_obj_set_style_text_font(_ta, &lv_font_montserrat_22, 0);
    lv_obj_set_style_bg_color(_ta, lv_color_hex(kRow), 0);
    lv_obj_set_style_text_color(_ta, lv_color_hex(kText), 0);
    lv_obj_set_style_border_color(_ta, lv_color_hex(kAccent), LV_STATE_FOCUSED);

    lv_obj_t *kb = lv_keyboard_create(_page);
    lv_obj_set_size(kb, 344, 196);
    lv_obj_align(kb, LV_ALIGN_TOP_MID, 0, 184);
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_18, 0);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0x0B1118), 0);
    lv_keyboard_set_textarea(kb, _ta);
    lv_obj_add_event_cb(kb, [](lv_event_t *e) {
        auto *self = static_cast<SettingsApp *>(lv_event_get_user_data(e));
        if (lv_event_get_code(e) == LV_EVENT_READY) {
            const char *pw = lv_textarea_get_text(self->_ta);
            sys::wifi_connect(self->_target, pw);
            lv_textarea_set_text(self->_ta, "");
            self->show(Page::WIFI);
        } else {
            self->show(Page::WIFI);
        }
    }, LV_EVENT_READY, this);
    lv_obj_add_event_cb(kb, [](lv_event_t *e) {
        auto *self = static_cast<SettingsApp *>(lv_event_get_user_data(e));
        if (self->_ta) { lv_textarea_set_text(self->_ta, ""); }
        self->show(Page::WIFI);
    }, LV_EVENT_CANCEL, this);
    char okb[64]; snprintf(okb, sizeof okb, tr(T_PRESS_TO_CONNECT), LV_SYMBOL_OK);
    lv_obj_t *ok = label(_page, okb, &lv_font_montserrat_14, kDim);
    lv_obj_align(ok, LV_ALIGN_TOP_MID, 0, 392);
}

static sys::SavedAp s_saved[10];

void SettingsApp::buildSaved()
{
    title(_page, tr(T_SAVED), this, true);
    _status = label(_page, tr(T_SHARED_WITH_ASSISTANT), &ab_font_hanken_14, kDim);
    lv_obj_align(_status, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_t *col = column(_page, 330, 290, 122);
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    s_confirm = nullptr;
    int n = sys::wifi_saved(s_saved, 10);
    if (n == 0) { label(col, sys::nvs_ok() ? tr(T_NO_SAVED_NETS) : tr(T_CANT_READ_MEM), &ab_font_hanken_16, kDim); return; }
    for (int i = 0; i < n; i++) {
        lv_obj_t *r = row(col, 320, 58);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *nm = label(r, s_saved[i].ssid, &ab_font_hanken_22, kText);
        lv_obj_set_width(nm, 180);
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 18, 0);
        lv_obj_t *b = button(r, tr(T_FORGET), 104, 40, 0x3B1A1A, kErr);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, -10, 0);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            lv_obj_t *btn = lv_event_get_target_obj(e);
            auto *ap = static_cast<sys::SavedAp *>(lv_event_get_user_data(e));
            if (s_confirm != btn) {             /* first tap arms, second tap forgets */
                if (s_confirm && lv_obj_is_valid(s_confirm)) { lv_label_set_text(lv_obj_get_child(s_confirm, 0), tr(T_FORGET)); }
                s_confirm = btn;
                lv_label_set_text(lv_obj_get_child(btn, 0), tr(T_SURE));
                return;
            }
            sys::wifi_forget(ap->ssid);
            SettingsApp::requestInstance()->show(SettingsApp::Page::SAVED);
        }, LV_EVENT_CLICKED, &s_saved[i]);
    }
}

/* ---------------------------------------------------------------- display / sound */
static lv_obj_t *slider_page(lv_obj_t *page, const char *what, int min, int max, int val, lv_obj_t **value_lbl)
{
    lv_obj_t *l = label(page, what, &ab_font_hanken_22, kText);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, -70);
    *value_lbl = label(page, "", &ab_font_hanken_30, kAccent);
    lv_label_set_text_fmt(*value_lbl, "%d %%", val);
    lv_obj_align(*value_lbl, LV_ALIGN_CENTER, 0, -24);
    lv_obj_t *s = lv_slider_create(page);
    lv_obj_set_size(s, 300, 18);
    lv_obj_align(s, LV_ALIGN_CENTER, 0, 34);
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(kText), LV_PART_KNOB);
    lv_obj_set_ext_click_area(s, 20);
    return s;
}

void SettingsApp::buildDisplay()
{
    title(_page, tr(T_DISPLAY), this, true);
    lv_obj_t *v;
    lv_obj_t *s = slider_page(_page, tr(T_BRIGHTNESS), 10, 100, sys::brightness(), &v);
    lv_obj_add_event_cb(s, [](lv_event_t *e) {
        lv_event_code_t code = lv_event_get_code(e);   /* COUNCIL-B1 #2: never LV_EVENT_DELETE / draw events */
        if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) { return; }
        lv_obj_t *sl = lv_event_get_target_obj(e);
        int val = lv_slider_get_value(sl);
        lv_label_set_text_fmt(static_cast<lv_obj_t *>(lv_event_get_user_data(e)), "%d %%", val);
        if (code == LV_EVENT_RELEASED) { sys::set_brightness(val); }
        else {
#ifndef AB_QEMU
            bsp_display_brightness_set(val);
#endif
        }
    }, LV_EVENT_ALL, v);
    lv_obj_t *n = label(_page, tr(T_LAUNCHER_ONLY), &ab_font_hanken_14, kDim);
    lv_obj_align(n, LV_ALIGN_CENTER, 0, 90);
}

/* ---------------------------------------------------------------- pantalla de bloqueo (0.4.0-lock3) */
static void paint_lock_choice(int sel)
{
    for (int i = 0; i < 4; i++) {
        if (!s_lk_btn[i]) { continue; }
        lv_obj_set_style_bg_color(s_lk_btn[i], lv_color_hex(i == sel ? kAccent : kRow), 0);
        lv_obj_t *l = lv_obj_get_child(s_lk_btn[i], 0);
        if (l) { lv_obj_set_style_text_color(l, lv_color_hex(i == sel ? 0x001018 : kText), 0); }
    }
}

static void lock_saved(bool ok)
{
    if (!s_lk_err) { return; }
    if (ok) { lv_obj_add_flag(s_lk_err, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_remove_flag(s_lk_err, LV_OBJ_FLAG_HIDDEN); }
}

static lv_obj_t *switch_row(lv_obj_t *page, const char *text, int y, bool on, lv_event_cb_t cb)
{
    lv_obj_t *r = row(page, 300, 52);
    lv_obj_align(r, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_t *l = label(r, text, &ab_font_hanken_22, kText);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 24, 0);
    lv_obj_t *sw = lv_switch_create(r);
    lv_obj_set_size(sw, 60, 32);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -20, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(kAccent), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (on) { lv_obj_add_state(sw, LV_STATE_CHECKED); }
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return sw;
}

void SettingsApp::buildLock()
{
    title(_page, tr(T_LOCK), this, true);
    lv_obj_t *cap = label(_page, tr(T_SCREEN_WHEN_LOCKED), &ab_font_hanken_14, kDim);
    lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 86);
    const char *const kNames[4] = {tr(T_FACE), tr(T_ANALOG), tr(T_DIGITAL), tr(T_USAGE)};
    for (int i = 0; i < 4; i++) {
        s_lk_btn[i] = button(_page, kNames[i], 146, 46, kRow, kText);
        lv_obj_align(s_lk_btn[i], LV_ALIGN_TOP_MID, (i % 2) ? 77 : -77, 110 + (i / 2) * 54);
        lv_obj_add_event_cb(s_lk_btn[i], [](lv_event_t *e) {
            int sel = (int)(intptr_t)lv_event_get_user_data(e);
            lock_saved(sys::set_lock_default(sel));
            paint_lock_choice(sel);
        }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    paint_lock_choice(sys::lock_default());
    _sw = switch_row(_page, tr(T_SECONDS), 226, sys::clock_seconds(), [](lv_event_t *e) {
        lock_saved(sys::set_clock_seconds(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED)));
    });
    switch_row(_page, tr(T_ALWAYS_ON), 284, sys::lock_aod(), [](lv_event_t *e) {
        lock_saved(sys::set_lock_aod(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED)));
    });
    switch_row(_page, tr(T_FACE_PET), 342, sys::face_pet(), [](lv_event_t *e) {   /* faces v4: A ojos / B Tu mascota */
        lock_saved(sys::set_face_pet(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED)));
    });

    lv_obj_t *n = label(_page, tr(T_LOCK_HINT), &ab_font_hanken_14, kDim);
    lv_obj_set_width(n, 250);
    lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 402);

    s_lk_err = label(_page, tr(T_LOCK_SAVE_ERR), &ab_font_hanken_14, 0xFF6B6B);
    lv_obj_set_width(s_lk_err, 260);
    lv_label_set_long_mode(s_lk_err, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_lk_err, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_lk_err, LV_ALIGN_TOP_MID, 0, 402);   /* over the hint, only on a failed save */
    lv_obj_set_style_bg_color(s_lk_err, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_lk_err, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_lk_err, LV_OBJ_FLAG_HIDDEN);
}

/* ---------------------------------------------------------------- color (flow sheet v4: 9 accents, nvs_ext "accent") */
void SettingsApp::buildColor()
{
    title(_page, tr(T_COLOR), this, true);
    const int sel = sys::accent_index();
    for (int i = 0; i < sys::kAccentCount; i++) {
        const sys::Accent &a = sys::accent_info(i);
        const int x = (i % 3 - 1) * 96, y = 98 + (i / 3) * 92;
        lv_obj_t *b = lv_button_create(_page);
        lv_obj_set_size(b, 52, 52);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(a.rgb), 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(b, i == sel ? 4 : 0, 0);
        lv_obj_align(b, LV_ALIGN_TOP_MID, x, y);
        lv_obj_t *l = label(_page, tr(a.name_id), &ab_font_hanken_14, i == sel ? kText : kDim);
        lv_obj_align_to(l, b, LV_ALIGN_OUT_BOTTOM_MID, 0, 4);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            sys::set_accent_index((int)(intptr_t)lv_event_get_user_data(e));
            SettingsApp::requestInstance()->show(Page::COLOR);   /* repaint with the new accent */
        }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

/* ---------------------------------------------------------------- language (nvs_ext "lang": 0 Espa\xC3\xB1ol default, 1 English) */
void SettingsApp::buildLanguage()
{
    title(_page, tr(T_LANGUAGE), this, true);
    static const char *const kNames[LANG_COUNT] = {"Espa\xC3\xB1ol", "English"};   /* autonyms: same in every language */
    for (int i = 0; i < LANG_COUNT; i++) {
        const bool on = language() == i;
        lv_obj_t *b = button(_page, kNames[i], 220, 56, on ? kAccent : kRow, on ? 0x000000 : kText);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 120 + i * 76);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            const bool ok = set_language((int)(intptr_t)lv_event_get_user_data(e));
            lock::refresh_language();
            if (!ok) { ESP_UTILS_LOGW("language not saved"); }
            SettingsApp::requestInstance()->show(Page::LANGUAGE);   /* repaint in the new language */
        }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

void SettingsApp::buildSound()
{
    title(_page, tr(T_SOUND), this, true);
    lv_obj_t *v;
    lv_obj_t *s = slider_page(_page, tr(T_VOLUME), 10, 100, sys::volume(), &v);   /* xiaozhi treats 0 as 10 */
    _status = label(_page, sys::nvs_ok() ? tr(T_VOLUME_NOTE) : tr(T_CANT_SAVE), &ab_font_hanken_14,
                    sys::nvs_ok() ? kDim : kErr);
    lv_obj_align(_status, LV_ALIGN_CENTER, 0, 150);
    if (!sys::nvs_ok()) { lv_obj_add_state(s, LV_STATE_DISABLED); }
    lv_obj_add_event_cb(s, [](lv_event_t *e) {
        lv_event_code_t code = lv_event_get_code(e);
        if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) { return; }
        lv_obj_t *sl = lv_event_get_target_obj(e);
        int val = lv_slider_get_value(sl);
        lv_label_set_text_fmt(static_cast<lv_obj_t *>(lv_event_get_user_data(e)), "%d %%", val);
        if (code == LV_EVENT_VALUE_CHANGED) { ab_xz_set_volume(val); return; }   /* 0.5.7: live while dragging (Música follows) */
        if (!sys::set_volume(val)) { ESP_UTILS_LOGW("volume not saved"); }
        ab_sfx_play(AB_SFX_TICK);   /* hear the new level */
    }, LV_EVENT_ALL, v);
    /* 0.5.7: mute switch for the system sounds (ring tick, lock, confirm...); voice and Música are not affected */
    switch_row(_page, tr(T_SYS_SOUNDS), 300, sys::sfx_on(), [](lv_event_t *e) {
        const bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
        if (!sys::set_sfx_on(on)) { ESP_UTILS_LOGW("system sounds switch not saved"); }
        if (on) { ab_sfx_play(AB_SFX_CONFIRM); }
    });
}

/* ---------------------------------------------------------------- about */
/* ---------------------------------------------------------------- Actualizacion (OTA) */
static void fmt_ota_size(uint32_t b, char *out, size_t n)
{
    if (b >= 1024u * 1024u) {
        uint32_t tenths = (uint32_t)(((uint64_t)b * 10u + 524288u) / (1024u * 1024u));
        snprintf(out, n, "%u,%u MiB", (unsigned)(tenths / 10u), (unsigned)(tenths % 10u));
    } else {
        snprintf(out, n, "%u KiB", (unsigned)((b + 512u) / 1024u));
    }
}

void SettingsApp::buildUpdate()
{
    ab_ota_init();
    ab_ota_status_t st;
    ab_ota_snapshot(&st);
    _ota_gen = st.gen;
    _ota_state = (int)st.state;

    title(_page, tr(T_OTA_TITLE), this, true, &ab_font_hanken_22);

    /* Current version + active OTA slot */
    char cur[64];
    snprintf(cur, sizeof(cur), "v%s \xC2\xB7 %s", st.current_ver, st.running_slot);
    lv_obj_t *vl = label(_page, cur, &ab_font_hanken_16, kDim);
    lv_obj_align(vl, LV_ALIGN_TOP_MID, 0, 88);

    /* Channel toggle pill (Hub Mac / GitHub) */
    bool busy = (st.state == AB_OTA_CHECKING || st.state == AB_OTA_DOWNLOADING || st.state == AB_OTA_VERIFYING);
    lv_obj_t *ch_btn = lv_button_create(_page);
    lv_obj_set_size(ch_btn, 250, 40);
    lv_obj_set_style_radius(ch_btn, 20, 0);
    lv_obj_set_style_bg_color(ch_btn, lv_color_hex(kRow), 0);
    lv_obj_set_style_shadow_width(ch_btn, 0, 0);
    lv_obj_align(ch_btn, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_t *ch_lbl = label(ch_btn, tr(st.channel == AB_OTA_CH_HUB ? T_OTA_CH_HUB : T_OTA_CH_GH),
                             &ab_font_hanken_16, busy ? kDim : kAccent);
    lv_obj_center(ch_lbl);
    if (!busy) {
        lv_obj_add_event_cb(ch_btn, [](lv_event_t *) {
            ab_ota_status_t cur_st;
            ab_ota_snapshot(&cur_st);
            ab_ota_channel_t next = (cur_st.channel == AB_OTA_CH_HUB) ? AB_OTA_CH_GITHUB : AB_OTA_CH_HUB;
            ab_ota_set_channel(next);
            SettingsApp::requestInstance()->show(Page::UPDATE);
        }, LV_EVENT_CLICKED, nullptr);
    }

    /* Status card */
    lv_obj_t *card = lv_obj_create(_page);
    lv_obj_set_size(card, 320, 126);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 170);
    lv_obj_set_style_radius(card, 18, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(kRow), 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    char head[64] = {0};
    char sub[160] = {0};
    uint32_t head_col = kText;

    switch (st.state) {
    case AB_OTA_IDLE:
        snprintf(head, sizeof(head), "%s", tr(T_OTA_TAP_CH));
        snprintf(sub, sizeof(sub), "%s", st.has_hub_cfg ? "Hub :7435 / GitHub Releases" : "GitHub Releases (HTTPS)");
        head_col = kDim;
        break;
    case AB_OTA_CHECKING:
        snprintf(head, sizeof(head), "%s", tr(T_OTA_CHECKING));
        head_col = kAccent;
        break;
    case AB_OTA_UP_TO_DATE:
        snprintf(head, sizeof(head), "%s (v%s)", tr(T_OTA_UPTODATE), st.avail_ver[0] ? st.avail_ver : st.current_ver);
        snprintf(sub, sizeof(sub), "%s", st.avail_notes[0] ? st.avail_notes : st.avail_variant);
        head_col = kOk;
        break;
    case AB_OTA_AVAILABLE: {
        char sz[24];
        fmt_ota_size(st.avail_size, sz, sizeof(sz));
        snprintf(head, sizeof(head), "%s: v%s", tr(T_OTA_AVAIL), st.avail_ver);
        snprintf(sub, sizeof(sub), "%s%s%s", sz, st.avail_notes[0] ? " \xC2\xB7 " : "", st.avail_notes);
        head_col = kAccent;
        break;
    }
    case AB_OTA_DOWNLOADING:
        snprintf(head, sizeof(head), "%s", tr(T_OTA_DL));
        head_col = kAccent;
        break;
    case AB_OTA_VERIFYING:
        snprintf(head, sizeof(head), "%s", tr(T_OTA_VERIFY));
        head_col = kWarn;
        break;
    case AB_OTA_READY_REBOOT:
        snprintf(head, sizeof(head), "%s", tr(T_OTA_READY));
        snprintf(sub, sizeof(sub), "v%s", st.avail_ver);
        head_col = kOk;
        break;
    case AB_OTA_ERROR:
        snprintf(head, sizeof(head), "Error OTA");
        snprintf(sub, sizeof(sub), "%s", st.err_msg[0] ? st.err_msg : "Fallo de red");
        head_col = kErr;
        break;
    }

    lv_obj_t *hl = label(card, head, &ab_font_hanken_22, head_col);
    lv_obj_set_width(hl, 290);
    lv_label_set_long_mode(hl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(hl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hl, LV_ALIGN_TOP_MID, 0, 4);

    if (st.state == AB_OTA_DOWNLOADING || st.state == AB_OTA_VERIFYING) {
        _ota_bar = lv_bar_create(card);
        lv_obj_set_size(_ota_bar, 270, 14);
        lv_bar_set_range(_ota_bar, 0, 100);
        lv_bar_set_value(_ota_bar, st.progress_pct, LV_ANIM_OFF);
        lv_obj_set_style_radius(_ota_bar, 7, 0);
        lv_obj_set_style_radius(_ota_bar, 7, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(_ota_bar, lv_color_hex(0x2a2f3a), 0);
        lv_obj_set_style_bg_color(_ota_bar, lv_color_hex(kAccent), LV_PART_INDICATOR);
        lv_obj_align(_ota_bar, LV_ALIGN_CENTER, 0, 12);

        char pct_txt[32];
        snprintf(pct_txt, sizeof(pct_txt), "%u%% (%u / %u KiB)",
                 (unsigned)st.progress_pct, (unsigned)(st.bytes_done / 1024u), (unsigned)(st.bytes_total / 1024u));
        _ota_pct = label(card, pct_txt, &ab_font_hanken_14, kDim);
        lv_obj_align(_ota_pct, LV_ALIGN_BOTTOM_MID, 0, -2);
    } else if (sub[0]) {
        lv_obj_t *sl = label(card, sub, &ab_font_hanken_16, kDim);
        lv_obj_set_width(sl, 290);
        lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(sl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(sl, LV_ALIGN_BOTTOM_MID, 0, -4);
    }

    /* Primary action button */
    if (!busy) {
        lv_obj_t *act = lv_button_create(_page);
        lv_obj_set_size(act, 260, 56);
        lv_obj_set_style_radius(act, 28, 0);
        lv_obj_set_style_shadow_width(act, 0, 0);
        lv_obj_align(act, LV_ALIGN_TOP_MID, 0, 316);

        const char *btn_txt = tr(T_OTA_CHECK);
        uint32_t btn_col = kAccent;
        if (st.state == AB_OTA_AVAILABLE) {
            btn_txt = tr(T_OTA_INSTALL);
            btn_col = kOk;
        } else if (st.state == AB_OTA_READY_REBOOT) {
            btn_txt = tr(T_OTA_REBOOT);
            btn_col = kOk;
        }
        lv_obj_set_style_bg_color(act, lv_color_hex(btn_col), 0);
        lv_obj_t *al = label(act, btn_txt, &ab_font_hanken_22, 0x0b0d12);
        lv_obj_center(al);

        lv_obj_add_event_cb(act, [](lv_event_t *) {
            ab_ota_status_t cur_st;
            ab_ota_snapshot(&cur_st);
            if (cur_st.state == AB_OTA_AVAILABLE) {
                ab_ota_install();
            } else if (cur_st.state == AB_OTA_READY_REBOOT) {
                ab_ota_reboot();
            } else {
                ab_ota_check(cur_st.channel);
            }
            SettingsApp::requestInstance()->show(Page::UPDATE);
        }, LV_EVENT_CLICKED, nullptr);
    }
}

void SettingsApp::buildAbout()
{
    title(_page, tr(T_ABOUT), this, true);
    /* credits first (t1114u): this is Ignacio's own OS */
    lv_obj_add_flag(_page, LV_OBJ_FLAG_SCROLLABLE);   /* longer page: scroll vertically, round screen needs bottom room */
    lv_obj_set_scroll_dir(_page, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(_page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_bottom(_page, 120, 0);
    lv_obj_t *os = label(_page, "AI Buddy OS", &ab_font_hanken_30, kText);
    lv_obj_align(os, LV_ALIGN_TOP_MID, 0, 96);
    lv_obj_t *by = label(_page, tr(T_CREATED_BY), &ab_font_hanken_22, sys::accent());
    lv_obj_set_style_text_align(by, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align_to(by, os, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);
    _status = label(_page, "", &ab_font_hanken_16, kText);
    lv_obj_set_width(_status, 320);
    lv_obj_set_style_text_align(_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(_status, 6, 0);
    lv_label_set_long_mode(_status, LV_LABEL_LONG_WRAP);
    lv_obj_align_to(_status, by, LV_ALIGN_OUT_BOTTOM_MID, 0, 14);

    const esp_app_desc_t *me = esp_app_get_description();
    const char *xz = sys::xiaozhi_version();   /* cached at boot: no flash reads on the PSRAM LVGL stack */
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char ip[16]; snprintf(ip, sizeof ip, "%s", tr(T_NO_NETWORK));
    sys::wifi_ip(ip, sizeof(ip));
    lv_label_set_text_fmt(_status, tr(T_ABOUT_FMT),
        me->version, esp_get_idf_version(), mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], ip, sys::location_text(),
        sys::time_synced() ? tr(T_SYNCED) : tr(T_NOT_SYNCED),
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    (void)xz;
}

#if AB_V6_FLOW
/* ---------------------------------------------------------------- giroscopio (#92): on/off, flat navigation, tick, 24°, calibrate */
static ab_gyro_cal_t s_gcal;
static int s_gcal_step;          /* 0 = slow turn, 1 = still */
static int s_gcal_n;
static int s_gcal_ok;            /* IMU samples actually read */

static void gyro_cal_stop_tm()
{
    if (s_gcal_tm) { lv_timer_delete(s_gcal_tm); s_gcal_tm = nullptr; }
}

static lv_obj_t *gyro_sw_row(lv_obj_t *col, const char *text, bool on, lv_event_cb_t cb)
{
    lv_obj_t *r = row(col, 320, 52);
    lv_obj_t *l = label(r, text, &ab_font_hanken_22, kText);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_t *sw = lv_switch_create(r);
    lv_obj_set_size(sw, 56, 30);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -16, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(kAccent), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (on) { lv_obj_add_state(sw, LV_STATE_CHECKED); }
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(r, [](lv_event_t *e) {
        lv_obj_t *sw2 = lv_obj_get_child((lv_obj_t *)lv_event_get_current_target(e), -1);
        if (!sw2) { return; }
        if (lv_obj_has_state(sw2, LV_STATE_CHECKED)) { lv_obj_remove_state(sw2, LV_STATE_CHECKED); } else { lv_obj_add_state(sw2, LV_STATE_CHECKED); }
        lv_obj_send_event(sw2, LV_EVENT_VALUE_CHANGED, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    return sw;
}

void SettingsApp::buildGyro()
{
    title(_page, tr(T_GYRO), this, true);
    lv_obj_t *col = column(_page, 320, 300, 96);
    gyro_sw_row(col, tr(T_GYRO_ON), sys::gyro_enabled(), [](lv_event_t *e) {
        sys::set_gyro_enabled(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
    });
    gyro_sw_row(col, tr(T_GYRO_NAV), sys::gyro_nav(), [](lv_event_t *e) {
        sys::set_gyro_nav(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
    });
    gyro_sw_row(col, tr(T_GYRO_TICK), sys::gyro_tick(), [](lv_event_t *e) {
        sys::set_gyro_tick(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
    });
    lv_obj_t *step = row(col, 320, 52);
    lv_obj_remove_flag(step, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *sl = label(step, tr(T_GYRO_STEP), &ab_font_hanken_22, kText);
    lv_obj_align(sl, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_t *cal = button(col, tr(T_GYRO_CAL), 220, 48, kAccent, 0x001018);
    lv_obj_add_event_cb(cal, [](lv_event_t *) {
        s_gcal_step = 0;
        gyro_cal_stop_tm();
        SettingsApp::requestInstance()->show(Page::GYRO_CAL);
    }, LV_EVENT_CLICKED, nullptr);
    if (!ab_imu_ok()) {
        lv_obj_t *miss = label(col, tr(T_GYRO_NOSENSOR), &ab_font_hanken_14, kWarn);
        lv_obj_set_style_text_align(miss, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(miss, 280);
    }
}

/* 0.5.6 guided calibration (#19): 1) one slow flat lap, 24° per tick, the full lap is the "tope";
 * 2) 2 s still to measure the gz bias, restarted if it moves; 3) result, saved by the firmware in nvs_ext. */
static constexpr int kCalTicks = 15;            /* 360 / AB_GYRO_STEP_DEG */
static constexpr float kCalDead = 3.0f;         /* deg/s ignored while turning (sheet contract) */
static constexpr float kCalMoved = 20.0f;       /* |gz| above this during step 2 means it moved */
static float s_gcal_deg;                         /* step 1: accumulated |turn| */
static int s_gcal_ticks;
static uint32_t s_gcal_last;
static float s_gcal_bias, s_gcal_rms;
static bool s_gcal_saved;
static lv_obj_t *s_gcal_arc, *s_gcal_val, *s_gcal_dot[kCalTicks];

static void gyro_cal_paint_turn()
{
    if (!s_gcal_val || !lv_obj_is_valid(s_gcal_val)) { return; }
    int deg = (int)s_gcal_deg;
    if (deg > 360) { deg = 360; }
    lv_label_set_text_fmt(s_gcal_val, tr(T_GYRO_TURN_DEG), deg);
    prog_ring_set(s_gcal_arc, deg * 1000 / 360);
    for (int i = 0; i < kCalTicks; i++) {
        lv_obj_set_style_bg_color(s_gcal_dot[i], lv_color_hex(i < s_gcal_ticks ? kAccent : kRow), 0);
    }
}

static void gyro_cal_turn_sample(lv_timer_t *)
{
    float ax, ay, az, gx, gy, gz;
    const uint32_t now = lv_tick_get();
    float dt = (float)(now - s_gcal_last) / 1000.0f;
    s_gcal_last = now;
    if (dt <= 0.0f || dt > 0.25f) { dt = 0.05f; }
    if (!ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz)) { return; }
    float w = fabsf(gz - sys::gyro_bias_dps());
    if (w < kCalDead) { return; }
    s_gcal_deg += w * dt;
    int t = (int)(s_gcal_deg / AB_GYRO_STEP_DEG);
    if (t > kCalTicks) { t = kCalTicks; }
    if (t != s_gcal_ticks) {
        s_gcal_ticks = t;
        if (t < kCalTicks && sys::gyro_tick()) { ab_sfx_play(AB_SFX_TICK); }
    }
    gyro_cal_paint_turn();
    if (s_gcal_deg >= 360.0f) {   /* tope: the lap is complete, move on by itself */
        gyro_cal_stop_tm();
        ab_sfx_play(AB_SFX_CONFIRM);
        s_gcal_step = 1;
        SettingsApp::requestInstance()->show(SettingsApp::Page::GYRO_CAL);
    }
}

static void gyro_cal_still_sample(lv_timer_t *)
{
    float ax, ay, az, gx, gy, gz;
    s_gcal_n++;
    if (ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz)) {
        if (fabsf(gz) > kCalMoved) {   /* it moved: start the 2 s again */
            ab_gyro_cal_begin(&s_gcal);
            s_gcal_n = 0;
            s_gcal_ok = 0;
            if (s_gcal_st && lv_obj_is_valid(s_gcal_st)) { lv_label_set_text(s_gcal_st, tr(T_GYRO_MOVED)); }
        } else {
            ab_gyro_cal_add(&s_gcal, gz);
            s_gcal_ok++;
            if (s_gcal_ok == 10 && s_gcal_st && lv_obj_is_valid(s_gcal_st)) { lv_label_set_text(s_gcal_st, ""); }   /* still again */
        }
    }
    if (s_gcal_val && lv_obj_is_valid(s_gcal_val)) {
        int ds = s_gcal_n / 2;   /* 50 ms samples -> tenths of a second */
        if (ds > 20) { ds = 20; }
        lv_label_set_text_fmt(s_gcal_val, tr(T_GYRO_STILL_T), ds / 10, ds % 10);
        prog_ring_set(s_gcal_arc, ds * 50);
    }
    if (s_gcal_n < 40) { return; }   /* ~2 s at 50 ms */
    gyro_cal_stop_tm();
    if (s_gcal_ok < 20) {
        if (s_gcal_st && lv_obj_is_valid(s_gcal_st)) { lv_label_set_text(s_gcal_st, tr(T_GYRO_NOSENSOR)); }
        return;
    }
    s_gcal_bias = 0;
    s_gcal_rms = 0;
    ab_gyro_cal_end(&s_gcal, &s_gcal_bias, &s_gcal_rms);
    s_gcal_saved = sys::set_gyro_cal(s_gcal_bias, s_gcal_rms);   /* firmware's own nvs_ext keys gyro_bias / gyro_nse */
    ab_sfx_play(s_gcal_saved ? AB_SFX_CONFIRM : AB_SFX_ERROR);
    s_gcal_step = 2;
    SettingsApp::requestInstance()->show(SettingsApp::Page::GYRO_CAL);
}

static lv_obj_t *gyro_cal_ring(lv_obj_t *page, int range, bool ticks)
{
    (void)range;
    s_gcal_arc = prog_ring(page, 196, 156, 10, kRow, kAccent);
    for (int i = 0; i < kCalTicks; i++) { s_gcal_dot[i] = nullptr; }
    if (ticks) {   /* one mark per 24° step, outside the ring */
        for (int i = 0; i < kCalTicks; i++) {
            const float a = (float)i * (2.0f * 3.14159265f / kCalTicks) - 3.14159265f / 2.0f;
            lv_obj_t *d = lv_obj_create(page);
            lv_obj_remove_style_all(d);
            lv_obj_set_size(d, 8, 8);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(d, lv_color_hex(kRow), 0);
            lv_obj_set_pos(d, 233 + (int)lroundf(cosf(a) * 112.0f) - 4, 254 + (int)lroundf(sinf(a) * 112.0f) - 4);
            s_gcal_dot[i] = d;
        }
    }
    s_gcal_val = label(page, "", &ab_font_hanken_22, kText);
    lv_obj_align(s_gcal_val, LV_ALIGN_TOP_MID, 0, 240);
    return s_gcal_arc;
}

void SettingsApp::buildGyroCal()
{
    s_gcal_val = nullptr;
    s_gcal_arc = nullptr;
    if (s_gcal_step == 2) {   /* result: tap anywhere to go back to Giroscopio */
        lv_obj_t *ok = lv_obj_create(_page);
        lv_obj_remove_style_all(ok);
        lv_obj_set_size(ok, 96, 96);
        lv_obj_align(ok, LV_ALIGN_TOP_MID, 0, 84);
        lv_obj_set_style_radius(ok, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ok, 4, 0);
        lv_obj_set_style_border_color(ok, lv_color_hex(s_gcal_saved ? kAccent : kWarn), 0);
        lv_obj_center(sym(ok, s_gcal_saved ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE, s_gcal_saved ? kAccent : kWarn));
        lv_obj_t *t = label(_page, tr(s_gcal_saved ? T_GYRO_DONE : T_GYRO_NOTSAVED), &ab_font_hanken_30, kText);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 200);
        lv_obj_t *eq = label(_page, tr(T_GYRO_STEP_EQ), &ab_font_hanken_16, kText);
        lv_obj_align(eq, LV_ALIGN_TOP_MID, 0, 250);
        const int b10 = (int)lroundf(s_gcal_bias * 10.0f);
        const int ab10 = b10 < 0 ? -b10 : b10;
        lv_obj_t *bl = label(_page, "", &ab_font_hanken_14, s_gcal_saved ? kAccent : kWarn);
        lv_label_set_text_fmt(bl, tr(T_GYRO_SAVED), b10 < 0 ? "-" : "", ab10 / 10, ab10 % 10);
        lv_obj_align(bl, LV_ALIGN_TOP_MID, 0, 280);
        char n[40];
        snprintf(n, sizeof n, tr(T_GYRO_NOISE), (int)lroundf(s_gcal_rms * 1000.0f));
        lv_obj_t *nl = label(_page, n, &ab_font_hanken_14, kDim);
        lv_obj_align(nl, LV_ALIGN_TOP_MID, 0, 304);
        lv_obj_t *tb = label(_page, tr(T_GYRO_TAP_BACK), &ab_font_hanken_14, kDim);
        lv_obj_align(tb, LV_ALIGN_TOP_MID, 0, 372);
        lv_obj_t *tap = lv_obj_create(_page);   /* full-screen tap target, cleaned with the page */
        lv_obj_remove_style_all(tap);
        lv_obj_set_size(tap, 466, 466);
        lv_obj_add_flag(tap, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(tap, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_event_cb(tap, [](lv_event_t *) {
            s_gcal_step = 0;
            SettingsApp::requestInstance()->show(Page::GYRO);
        }, LV_EVENT_CLICKED, nullptr);
        return;
    }
    title(_page, tr(s_gcal_step ? T_GYRO_STEP2_T : T_GYRO_STEP1_T), this, true, &ab_font_hanken_16);
    lv_obj_t *big = label(_page, tr(s_gcal_step ? T_GYRO_STILL : T_GYRO_TURN), &ab_font_hanken_22, kText);
    lv_obj_align(big, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_t *h = label(_page, tr(s_gcal_step ? T_GYRO_STILL_H : T_GYRO_TURN_H), &ab_font_hanken_14, kDim);
    lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 124);
    s_gcal_st = label(_page, "", &ab_font_hanken_14, kWarn);
    lv_obj_set_width(s_gcal_st, 280);
    lv_obj_set_style_text_align(s_gcal_st, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_gcal_st, LV_ALIGN_TOP_MID, 0, 370);
    gyro_cal_stop_tm();
    if (s_gcal_step == 0) {
        gyro_cal_ring(_page, 360, true);
        s_gcal_deg = 0;
        s_gcal_ticks = 0;
        gyro_cal_paint_turn();
        lv_obj_t *skip = button(_page, tr(T_GYRO_SKIP), 120, 40, kRow, kText);
        lv_obj_align(skip, LV_ALIGN_TOP_MID, 0, 392);
        lv_obj_add_event_cb(skip, [](lv_event_t *) {
            gyro_cal_stop_tm();
            s_gcal_step = 1;
            SettingsApp::requestInstance()->show(Page::GYRO_CAL);
        }, LV_EVENT_CLICKED, nullptr);
        if (!ab_imu_ok()) { lv_label_set_text(s_gcal_st, tr(T_GYRO_NOSENSOR)); return; }
        s_gcal_last = lv_tick_get();
        s_gcal_tm = lv_timer_create(gyro_cal_turn_sample, 50, nullptr);
        return;
    }
    gyro_cal_ring(_page, 20, false);
    lv_label_set_text_fmt(s_gcal_val, tr(T_GYRO_STILL_T), 0, 0);
    if (!ab_imu_ok()) { lv_label_set_text(s_gcal_st, tr(T_GYRO_NOSENSOR)); return; }
    ab_gyro_cal_begin(&s_gcal);
    s_gcal_n = 0;
    s_gcal_ok = 0;
    s_gcal_tm = lv_timer_create(gyro_cal_still_sample, 50, nullptr);
}
#endif
/* ---------------------------------------------------------------- almacenamiento (#67): read-only LittleFS usage */
static void fmt_size(uint32_t b, char *out, size_t n)   /* "4,8 MiB" / "820 KiB" (Spanish decimal comma) */
{
    if (b >= 1024u * 1024u) {
        uint32_t t = (uint32_t)(((uint64_t)b * 10u + 512u * 1024u) / (1024u * 1024u));
        if (t % 10u) { snprintf(out, n, "%u,%u MiB", (unsigned)(t / 10u), (unsigned)(t % 10u)); }
        else { snprintf(out, n, "%u MiB", (unsigned)(t / 10u)); }
    } else {
        snprintf(out, n, "%u KiB", (unsigned)((b + 512u) / 1024u));
    }
}

void SettingsApp::buildStorage()
{
    title(_page, tr(T_STORAGE), this, true, &ab_font_hanken_22);
    ab_esc_usage_t u;
    ab_escuchar_store_usage(&u);
    _usage_gen = u.gen;
    if (u.gen == 0) { ab_escuchar_store_request_usage(); }
    if (!u.mounted || u.fs_total == 0) {
        lv_obj_t *l = label(_page, tr(u.mounted ? T_ST_SCANNING : T_ST_NOFS), &ab_font_hanken_16, kDim);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
        return;
    }
    const uint32_t pct = (uint32_t)(((uint64_t)u.fs_used * 100u + u.fs_total / 2u) / u.fs_total);
    const bool full = pct >= 90u;
    const uint32_t ring_c = full ? kWarn : kAccent;
    lv_obj_t *ring_o = prog_ring(_page, 236, 92, 14, kRow, ring_c);
    prog_ring_set(ring_o, (int)(pct > 100u ? 1000u : pct * 10u));

    char used[24], tot[24], fre[24], line[64];
    fmt_size(u.fs_used, used, sizeof used);
    fmt_size(u.fs_total, tot, sizeof tot);
    fmt_size(u.fs_total > u.fs_used ? u.fs_total - u.fs_used : 0, fre, sizeof fre);
    lv_obj_t *big = label(_page, used, &ab_font_hanken_30, kText);
    lv_obj_align(big, LV_ALIGN_TOP_MID, 0, 162);
    snprintf(line, sizeof line, tr(T_ST_USED_OF), tot, (unsigned)pct);
    lv_obj_t *sub = label(_page, line, &ab_font_hanken_14, kDim);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 204);
    snprintf(line, sizeof line, tr(T_ST_FREE), fre);
    lv_obj_t *fl = label(_page, line, &ab_font_hanken_14, ring_c);
    lv_obj_align(fl, LV_ALIGN_TOP_MID, 0, 228);

    lv_obj_t *bd = button(_page, tr(T_ST_BREAKDOWN), 170, 46, kRow, kText);
    lv_obj_align(bd, LV_ALIGN_TOP_MID, 0, 342);
    lv_obj_add_event_cb(bd, [](lv_event_t *) { SettingsApp::requestInstance()->show(Page::STORAGE_DETAIL); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *note = label(_page, tr(full ? T_ST_FULL : T_ST_READONLY), &ab_font_hanken_14, full ? kWarn : kDim);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, 398);
}

void SettingsApp::buildStorageDetail()
{
    title(_page, tr(T_ST_BREAKDOWN), this, true);
    ab_esc_usage_t u;
    ab_escuchar_store_usage(&u);
    _usage_gen = u.gen;
    if (u.gen == 0) { ab_escuchar_store_request_usage(); }
    lv_obj_t *col = column(_page, 330, 240, 104);
    lv_obj_set_style_pad_row(col, 10, 0);
    char sub_q[48];
    snprintf(sub_q, sizeof sub_q, tr(T_ST_QUEUE_SUB), (unsigned)u.queue_sessions, (unsigned)u.pending_chunks);
    const struct { int name; const char *sub; uint32_t bytes; uint32_t color; } rows[] = {
        {T_ST_REC, tr(T_ST_REC_SUB), u.rec_bytes, 0xEF4444},
        {T_ST_QUEUE, sub_q, u.queue_bytes, 0xFBBF24},
        {T_ST_OTHER, tr(T_ST_OTHER_SUB), u.other_bytes, 0x6B7280},
    };
    const uint32_t used = u.fs_used ? u.fs_used : 1u;
    for (const auto &r : rows) {
        lv_obj_t *rw = row(col, 320, 70);
        lv_obj_remove_flag(rw, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *n = label(rw, tr(r.name), &ab_font_hanken_16, kText);
        lv_obj_align(n, LV_ALIGN_TOP_LEFT, 20, 10);
        char sz[24];
        fmt_size(r.bytes, sz, sizeof sz);
        lv_obj_t *v = label(rw, sz, &ab_font_hanken_16, kText);
        lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -20, 10);
        lv_obj_t *sb = label(rw, r.sub, &ab_font_hanken_14, kDim);
        lv_obj_align(sb, LV_ALIGN_TOP_LEFT, 20, 32);
        lv_obj_t *track = lv_obj_create(rw);
        lv_obj_remove_style_all(track);
        lv_obj_set_size(track, 280, 6);
        lv_obj_align(track, LV_ALIGN_BOTTOM_MID, 0, -8);
        lv_obj_set_style_radius(track, 3, 0);
        lv_obj_set_style_bg_color(track, lv_color_hex(0x0B1118), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        uint32_t w = (uint32_t)(((uint64_t)r.bytes * 280u + used / 2u) / used);
        if (r.bytes && w < 6u) { w = 6u; }
        if (w > 280u) { w = 280u; }
        if (w) {
            lv_obj_t *bar = lv_obj_create(track);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, (int32_t)w, 6);
            lv_obj_set_style_radius(bar, 3, 0);
            lv_obj_set_style_bg_color(bar, lv_color_hex(r.color), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        }
    }
    lv_obj_t *note = label(_page, tr(T_ST_NOTE), &ab_font_hanken_14, kDim);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, 356);
}

/* ---------------------------------------------------------------- poll */
void SettingsApp::pollCb(lv_timer_t *t)
{
    auto *self = static_cast<SettingsApp *>(lv_timer_get_user_data(t));
    if (!self->_page) { return; }
    if (self->_cur == Page::MENU || self->_cur == Page::WIFI) { self->refreshWifiStatus(); }
    if (self->_cur == Page::STORAGE || self->_cur == Page::STORAGE_DETAIL) {
        /* ask for a fresh read-only scan every ~5 s; repaint when a new one lands */
        if (++self->_usage_ticks >= 10) { self->_usage_ticks = 0; ab_escuchar_store_request_usage(); }
        ab_esc_usage_t u;
        ab_escuchar_store_usage(&u);
        if (u.gen != self->_usage_gen) { s_st_repaint = true; self->show(self->_cur); s_st_repaint = false; return; }
    }
    if (self->_cur == Page::UPDATE) {
        ab_ota_status_t st;
        ab_ota_snapshot(&st);
        if (st.gen != self->_ota_gen) {
            self->_ota_gen = st.gen;
            if ((int)st.state == self->_ota_state && st.state == AB_OTA_DOWNLOADING &&
                self->_ota_bar && lv_obj_is_valid(self->_ota_bar) &&
                self->_ota_pct && lv_obj_is_valid(self->_ota_pct)) {
                lv_bar_set_value(self->_ota_bar, st.progress_pct, LV_ANIM_OFF);
                char pct_txt[32];
                snprintf(pct_txt, sizeof(pct_txt), "%u%% (%u / %u KiB)",
                         (unsigned)st.progress_pct, (unsigned)(st.bytes_done / 1024u), (unsigned)(st.bytes_total / 1024u));
                lv_label_set_text(self->_ota_pct, pct_txt);
            } else {
                self->show(Page::UPDATE);
                return;
            }
        }
    }
    if (self->_cur == Page::WIFI) {
        self->refreshWifiList();
        if (self->_sw) {
            bool on = sys::wifi_enabled();
            if (on != lv_obj_has_state(self->_sw, LV_STATE_CHECKED)) {
                if (on) { lv_obj_add_state(self->_sw, LV_STATE_CHECKED); } else { lv_obj_remove_state(self->_sw, LV_STATE_CHECKED); }
            }
        }
    }
}

ESP_UTILS_REGISTER_PLUGIN_WITH_CONSTRUCTOR(systems::base::App, SettingsApp, "Ajustes", []() {
    return std::shared_ptr<SettingsApp>(SettingsApp::requestInstance(), [](SettingsApp *) {});
})

} // namespace ai_buddy
