#include "ab_sfx.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbRing"
#include "esp_lib_utils.h"
#include "esp_heap_caps.h"
#include "ab_ring.hpp"
#include <cstring>
#include "ab_voice.hpp"
#include "ab_music_ui.hpp"
#include "ab_escuchar_ui.hpp"
#include "ab_icons.h"
#include "ab_pets.h"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ai_buddy_apps.hpp"
#include "systems/phone/esp_brookesia_phone.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

using namespace esp_brookesia;

namespace ai_buddy::ring {

enum Act : int { A_SETTINGS, A_CLOCK, A_USAGE, A_SOON, A_AGENTS, A_MUSIC, A_FACES, A_ESCUCHAR };
struct Stop { int name; int glyph; int act; };   /* name: StrId, or -1 + literal in raw */
static const Stop kMain[] = {
    {T_SETTINGS, AB_GLYPH_GEAR, A_SETTINGS}, {T_R_CLOCK, AB_GLYPH_CLOCK, A_CLOCK}, {T_USAGE, AB_GLYPH_USAGE, A_USAGE},
    {T_R_MUSIC, AB_GLYPH_MUSIC, A_MUSIC}, {T_R_ESCUCHAR, AB_GLYPH_ESCUCHAR, A_ESCUCHAR},
    {T_R_FACES, AB_GLYPH_FACE, A_FACES}, {-1, AB_GLYPH_FOCUS, A_SOON}, {T_R_BREATH, AB_GLYPH_BREATH, A_SOON},
    {-2, AB_GLYPH_ECHO, A_SOON}, {-3, AB_GLYPH_PONG, A_SOON}, {-4, AB_GLYPH_TRACKPAD, A_SOON},
    {-5, AB_GLYPH_COMPOSIO, A_SOON}, {-6, AB_GLYPH_NETWORK, A_SOON}, {T_R_AGENTS, AB_GLYPH_AGENTS, A_AGENTS},
};
static const char *stop_name(int n)   /* names that are not translated (product names) */
{
    switch (n) { case -1: return "Focus"; case -2: return "Echo"; case -3: return "Pong"; case -4: return "Trackpad"; case -5: return "Composio"; case -6: return "Tailscale"; default: return tr(n); }
}
static constexpr int kMainN = sizeof(kMain) / sizeof(kMain[0]);
static constexpr int kMaxStops = 20;
static constexpr int kC = 233;              /* panel centre */
static constexpr int kDotR = 204;           /* dot ring radius */
static constexpr int kPrevY = 215;          /* preview centre y */
static constexpr int kSwipeMin = 70, kTapMax = 20, kBezelMin = 150;
static constexpr float kStepDeg = 24.0f;
static constexpr int kBigPx = 216;          /* card pet: 24 x 9 */

static esp_brookesia::systems::phone::Phone *s_phone;
static lv_obj_t *s_card_st, *s_card_h;
static lv_obj_t *s_root, *s_prev, *s_img, *s_name, *s_hint, *s_toast, *s_quad[4], *s_card, *s_card_img, *s_card_name;
static lv_obj_t *s_dots[kMaxStops];
static lv_obj_t *s_pv[2];                  /* style preview: two eyes drawn with plain objects (v4 / Grok Bot) */
static int s_idx_st;
static lv_image_dsc_t s_big, s_quad_dsc[4];
static lv_timer_t *s_poll, *s_toast_tm;
static int s_level = MAIN, s_idx_main, s_idx_ag;
static bool s_vis, s_bezel, s_bezel_moved, s_quad_ready;
static lv_point_t s_p0;
static uint32_t s_t0;
static float s_ang_acc, s_ang_last, s_ang_total;

static lv_obj_t *txt(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}
static lv_obj_t *box(lv_obj_t *p, int w, int h, uint32_t c, int r)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, r, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}
static lv_obj_t *image(lv_obj_t *p)
{
    lv_obj_t *i = lv_image_create(p);
    lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    return i;
}

/* Caras: 3 styles, then a skin per roster agent (every pet except the last one, which is "Mascota propia") */
static int style_count() { return 3 + (ab_pets_count() - 1); }
static int style_code(int stop) { return stop; }            /* stored value: 0 v4, 1 Grok Bot, 2 mine, 3 + n skin of pet n == the stop index */
int count() { return s_level == MAIN ? kMainN : (s_level == STYLES ? style_count() : ab_pets_count()); }
int index() { return s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag); }
int level() { return s_level; }
bool visible() { return s_vis; }
const char *name()
{
    if (s_level == MAIN) { return stop_name(kMain[s_idx_main].name); }
    if (s_level == STYLES) {
        if (s_idx_st == 0) { return tr(T_STYLE_V4); }
        if (s_idx_st == 1) { return tr(T_STYLE_GROK); }
        if (s_idx_st == 2) { return tr(T_STYLE_MINE); }
        const ab_pet_t *sp = ab_pet(s_idx_st - 3);
        return sp ? sp->name : "";
    }
    const ab_pet_t *p = ab_pet(s_idx_ag);
    if (p && p->id && !strcmp(p->id, "mascota")) { return tr(T_R_YOUR_PET); }
    return p ? p->name : "";
}

static void paint_dots()
{
    const int n = count() < kMaxStops ? count() : kMaxStops;
    const uint32_t acc = sys::accent();
    for (int i = 0; i < kMaxStops; i++) {
        lv_obj_t *d = s_dots[i];
        if (i >= n || s_level == CARD) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
        const bool on = i == index();
        const float a = (-90.0f + (i - (n - 1) / 2.0f) * (320.0f / (n - 1))) * (float)M_PI / 180.0f;
        const int sz = on ? 16 : 8;
        const int x = (int)lroundf(kC + cosf(a) * kDotR) - sz / 2, y = (int)lroundf(kC + sinf(a) * kDotR) - sz / 2;
        lv_obj_set_size(d, sz, sz);
        lv_obj_set_pos(d, x & ~1, y & ~1);   /* even edges: the panel updates on a 2-px grid */
        lv_obj_set_style_bg_color(d, lv_color_hex(on ? acc : 0x4B5563), 0);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
    }
}

static void show_pet(lv_obj_t *img, int idx, int scale, lv_image_dsc_t *dsc, int max_px)
{
    if (ab_pet_render(idx, scale, max_px, dsc)) {
        lv_image_cache_drop(dsc);
        lv_image_set_src(img, dsc);
        lv_obj_invalidate(img);
    }
}

static void paint()
{
    if (!s_root) { return; }
    const bool card = s_level == CARD;
    if (card) { lv_obj_remove_flag(s_card, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 4; i++) { lv_obj_add_flag(s_quad[i], LV_OBJ_FLAG_HIDDEN); }
    lv_obj_set_style_border_color(s_prev, lv_color_hex(0x2A2F38), 0);
    for (int i = 0; i < 2; i++) { lv_obj_add_flag(s_pv[i], LV_OBJ_FLAG_HIDDEN); }
    if (s_level == MAIN) {
        const Stop &s = kMain[s_idx_main];
        if (s.act == A_AGENTS) {   /* preview: the first four pets, 3x */
            lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
            for (int i = 0; i < 4; i++) {
                if (!s_quad_ready) { show_pet(s_quad[i], i, 3, &s_quad_dsc[i], 72); }
                lv_obj_remove_flag(s_quad[i], LV_OBJ_FLAG_HIDDEN);
            }
            s_quad_ready = true;
        } else {
            lv_image_set_src(s_img, &ab_glyph[s.glyph]);
            lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        }
        lv_label_set_text(s_hint, tr(T_R_HINT));
    } else if (s_level == STYLES) {
        if (s_idx_st <= 1) {   /* the two eye styles: a small live-drawn preview of their rest pose */
            lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
            for (int i = 0; i < 2; i++) {
                lv_obj_t *e = s_pv[i];
                const bool g = s_idx_st == 1;
                const int w = g ? (i == 0 ? 24 : 22) : 25, h = g ? (i == 0 ? 49 : 45) : 58;
                const int cx = g ? (i == 0 ? kC - 20 : kC + 38) : (i == 0 ? kC - 33 : kC + 33), cy = g ? kPrevY - (i == 0 ? 2 : 8) : kPrevY;
                lv_obj_set_size(e, w, h);
                lv_obj_set_style_radius(e, w / 2, 0);
                lv_obj_set_pos(e, cx - w / 2, cy - h / 2);
                lv_obj_set_style_transform_pivot_x(e, w / 2, 0);
                lv_obj_set_style_transform_pivot_y(e, h / 2, 0);
                lv_obj_set_style_transform_rotation(e, g ? -180 : 0, 0);   /* Grok Bot rest pose: both eyes lean 18 deg, in parallel */
                lv_obj_remove_flag(e, LV_OBJ_FLAG_HIDDEN);
            }
        } else {
            show_pet(s_img, s_idx_st == 2 ? ab_pet_mine() : s_idx_st - 3, 6, &s_big, kBigPx);
            lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        }
        char b[56]; snprintf(b, sizeof(b), tr(s_idx_st == sys::face_style() ? T_STYLE_CUR : T_STYLE_HINT), s_idx_st + 1, style_count());
        lv_label_set_text(s_hint, b);
    } else if (s_level == AGENTS) {
        show_pet(s_img, s_idx_ag, 6, &s_big, kBigPx);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        char b[48]; snprintf(b, sizeof(b), tr(T_R_AGENTS_HINT), s_idx_ag + 1, ab_pets_count());
        lv_label_set_text(s_hint, b);
    } else {
        show_pet(s_card_img, s_idx_ag, 9, &s_big, kBigPx);
        lv_label_set_text(s_card_name, name());
        lv_label_set_text(s_card_st, tr(T_R_NOT_CONNECTED));
        lv_label_set_text(s_card_h, tr(T_R_CARD_HINT));
    }
    lv_label_set_text(s_name, name());
    paint_dots();
    ESP_UTILS_LOGI("ring level=%d idx=%d/%d '%s'", s_level, index(), count(), name());
}

static void toast(const char *t)
{
    lv_label_set_text(s_toast, t);
    lv_obj_set_style_text_color(s_toast, lv_color_hex(sys::accent()), 0);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    if (s_toast_tm) { lv_timer_reset(s_toast_tm); return; }
    s_toast_tm = lv_timer_create([](lv_timer_t *t) { lv_timer_delete(t); s_toast_tm = nullptr; lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN); }, 1400, nullptr);
}

void step(int d)
{
    if (approve_visible()) { return; }
    if (s_level == CARD) { return; }
    int &i = s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag);
    const int n = i + d;
    if (n < 0 || n >= count()) { ESP_UTILS_LOGI("ring: end stop"); return; }   /* no wrap */
    i = n;
    ab_sfx_play(AB_SFX_TICK);   /* 0.4.8: the approved PSP-style scroll tick on every ring step (t1198u) */
    paint();
}

static void start_app(systems::base::App *app)
{
    if (!s_phone || !app) { return; }
    systems::base::Context::AppEventData ev = {app->getId(), systems::base::Context::AppEventType::START, nullptr};
    s_phone->sendAppEvent(&ev);
}

void open()
{
    if (approve_visible()) { return; }
    if (s_level == CARD) { back(); return; }
    if (s_level == STYLES) {   /* tap = choose this face, persist it, show it under the lock at once */
        const int code = style_code(s_idx_st);
        sys::set_face_style(code);
        if (code >= 3) { ab_lockface_set_style(AB_STYLE_SKIN, code - 3); }
        else { ab_lockface_set_style((ab_face_style_t)code, -1); }
        toast(tr(T_STYLE_SET));
        ab_sfx_play(AB_SFX_CONFIRM);
        paint();
        return;
    }
    if (s_level == AGENTS) {
        const ab_pet_t *pet = ab_pet(s_idx_ag);
        if (pet && pet->id && !strcmp(pet->id, voice::home_agent())) { voice::start(voice::FROM_RING); return; }   /* xiaozhi talks */
        s_level = CARD; ab_sfx_play(AB_SFX_CONFIRM); paint(); return;
    }
    switch (kMain[s_idx_main].act) {
    case A_SETTINGS: ab_sfx_play(AB_SFX_CONFIRM); start_app(SettingsApp::requestInstance()); break;
    case A_CLOCK: lock::show_screen(sys::LOCK_ANALOG); break;     /* same screens as the lock carousel */
    case A_USAGE: lock::show_screen(sys::LOCK_USAGE); break;
    case A_AGENTS: s_level = AGENTS; ab_sfx_play(AB_SFX_CATEGORY); paint(); break;
    case A_FACES: s_level = STYLES; s_idx_st = sys::face_style() < style_count() ? sys::face_style() : 0; ab_sfx_play(AB_SFX_CATEGORY); paint(); break;
    case A_MUSIC: ab_sfx_play(AB_SFX_CONFIRM); music::open(); break;
    case A_ESCUCHAR: ab_sfx_play(AB_SFX_CONFIRM); escuchar::open(); break;
    default: ab_sfx_play(AB_SFX_ERROR); toast(tr(T_R_SOON)); break;
    }
}

void back()
{
    if (approve_visible()) { hide_approve(); return; }
    if (s_level == CARD) { s_level = AGENTS; }
    else if (s_level == AGENTS || s_level == STYLES) { s_level = MAIN; }
    else { return; }
    ab_sfx_play(AB_SFX_BACK);
    paint();
}
void home() { hide_approve(); s_level = MAIN; paint(); }
void reset() { hide_approve(); s_level = MAIN; s_idx_main = 0; s_idx_ag = 0; paint(); }   /* Agentes always opens on xiaozhi (the Home agent) */

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!s_vis || approve_visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (dy >= kSwipeMin && ay > ax) { back(); }
    else if (ax >= kSwipeMin && ax > ay) { step(dx < 0 ? 1 : -1); }
    else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { open(); }
}

static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - kC), (float)(p.x - kC)) * 180.0f / (float)M_PI; }

static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; step(+1); }   /* clockwise = next */
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; step(-1); }
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_t0 = lv_tick_get();
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = s_level != CARD && (rx * rx + ry * ry) >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED) {
        if (s_bezel) {
            bezel_track(p);   /* the touch panel may report few PRESSING samples: account for the rest of the arc */
            const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) {
                return;       /* a drag that started on the bezel is a turn, never a swipe */
            }
        }
        on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(s_t0));
    }
}

static void set_visible(bool v)
{
    if (v == s_vis) { return; }
    s_vis = v;
    if (v) { lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN); paint(); }
    else { lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
}

/* Home = no app in the foreground. Brookesia's own Home gesture / BOOT Home pause the app, so the ring comes back by itself. */
static void poll_cb(lv_timer_t *)
{
    set_visible(s_phone && s_phone->getManager().getActiveApp() == nullptr);
}

static lv_obj_t *s_ap_root, *s_ap_toast, *s_ap_title, *s_ap_hint, *s_ap_no_l, *s_ap_ok, *s_ap_ok_l;
static lv_timer_t *s_ap_tm;

bool approve_visible()
{
    return s_ap_root && !lv_obj_has_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
}

static void make_approve()
{
    s_ap_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_ap_root);
    lv_obj_set_size(s_ap_root, 466, 466);
    lv_obj_set_pos(s_ap_root, 0, 0);
    lv_obj_set_style_bg_color(s_ap_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_ap_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_ap_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_ap_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *img = image(s_ap_root);
    lv_image_set_src(img, &ab_glyph[AB_GLYPH_APPROVE]);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, -70);
    s_ap_title = txt(s_ap_root, tr(T_APPROVE), &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_ap_title, LV_ALIGN_TOP_MID, 0, 280);
    s_ap_hint = txt(s_ap_root, tr(T_APPROVE_H), &ab_font_hanken_14, 0x9CA3AF);
    lv_obj_set_width(s_ap_hint, 320);
    lv_label_set_long_mode(s_ap_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_ap_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ap_hint, LV_ALIGN_TOP_MID, 0, 322);
    lv_obj_t *no = lv_button_create(s_ap_root);
    lv_obj_set_size(no, 140, 48);
    lv_obj_set_style_radius(no, 24, 0);
    lv_obj_set_style_bg_color(no, lv_color_hex(0x1A2230), 0);
    lv_obj_set_style_shadow_width(no, 0, 0);
    lv_obj_align(no, LV_ALIGN_TOP_MID, -80, 380);
    s_ap_no_l = txt(no, tr(T_CANCEL), &ab_font_hanken_16, 0xFFFFFF);
    lv_obj_center(s_ap_no_l);
    lv_obj_add_event_cb(no, [](lv_event_t *) { hide_approve(); }, LV_EVENT_CLICKED, nullptr);
    s_ap_ok = lv_button_create(s_ap_root);
    lv_obj_set_size(s_ap_ok, 140, 48);
    lv_obj_set_style_radius(s_ap_ok, 24, 0);
    lv_obj_set_style_bg_color(s_ap_ok, lv_color_hex(sys::accent()), 0);
    lv_obj_set_style_shadow_width(s_ap_ok, 0, 0);
    lv_obj_align(s_ap_ok, LV_ALIGN_TOP_MID, 80, 380);
    s_ap_ok_l = txt(s_ap_ok, tr(T_APPROVE), &ab_font_hanken_16, 0x001018);
    lv_obj_center(s_ap_ok_l);
    lv_obj_add_event_cb(s_ap_ok, [](lv_event_t *) {
        ab_sfx_play(AB_SFX_CONFIRM);
        if (s_ap_toast) {
            lv_label_set_text(s_ap_toast, tr(T_APPROVED));
            lv_obj_remove_flag(s_ap_toast, LV_OBJ_FLAG_HIDDEN);
        }
        if (s_ap_tm) { lv_timer_reset(s_ap_tm); }
        else {
            s_ap_tm = lv_timer_create([](lv_timer_t *tm) {
                lv_timer_delete(tm); s_ap_tm = nullptr; hide_approve();
            }, 900, nullptr);
        }
    }, LV_EVENT_CLICKED, nullptr);
    s_ap_toast = txt(s_ap_root, "", &ab_font_hanken_16, 0x2EE6A6);
    lv_obj_align(s_ap_toast, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_add_flag(s_ap_toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
}

void hide_approve()
{
    if (!s_ap_root) { return; }
    if (s_ap_tm) { lv_timer_delete(s_ap_tm); s_ap_tm = nullptr; }
    lv_obj_add_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
}
void show_approve()
{
    if (!s_root) { return; }
    if (!s_ap_root) { make_approve(); }
    hide_approve();
    if (s_ap_title) { lv_label_set_text(s_ap_title, tr(T_APPROVE)); }
    if (s_ap_hint) { lv_label_set_text(s_ap_hint, tr(T_APPROVE_H)); }
    if (s_ap_no_l) { lv_label_set_text(s_ap_no_l, tr(T_CANCEL)); }
    if (s_ap_ok_l) { lv_label_set_text(s_ap_ok_l, tr(T_APPROVE)); }
    if (s_ap_ok) { lv_obj_set_style_bg_color(s_ap_ok, lv_color_hex(sys::accent()), 0); }
    lv_obj_remove_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_ap_root);
    if (s_ap_toast) { lv_obj_add_flag(s_ap_toast, LV_OBJ_FLAG_HIDDEN); }
}

void init(esp_brookesia::systems::phone::Phone *phone)
{
    if (s_root) { return; }
    s_phone = phone;
    /* Brookesia makes its own system screen the display's sys layer (status + navigation bars live there). The ring is created
     * on it BEFORE the lock layer: bars < ring < lock. It is never re-stacked; the lock raises itself on every show(). */
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_prev = box(s_root, 192, 192, 0x000000, LV_RADIUS_CIRCLE);   /* preview disc, no clip (round masks stay out of the hot path) */
    lv_obj_set_style_border_width(s_prev, 3, 0);
    lv_obj_set_pos(s_prev, kC - 96, kPrevY - 96);
    s_img = image(s_root);
    lv_obj_align(s_img, LV_ALIGN_CENTER, 0, kPrevY - kC);
    for (int i = 0; i < 2; i++) { s_pv[i] = box(s_root, 24, 56, 0xFFFFFF, 12); lv_obj_add_flag(s_pv[i], LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 4; i++) {
        s_quad[i] = image(s_root);
        lv_obj_align(s_quad[i], LV_ALIGN_CENTER, (i % 2) ? 40 : -40, kPrevY - kC + ((i / 2) ? 40 : -40));
    }
    s_name = txt(s_root, "", &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_name, LV_ALIGN_TOP_MID, 0, 330);
    s_hint = txt(s_root, "", &ab_font_hanken_14, 0x8E8E93);
    lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 374);
    s_toast = txt(s_root, "", &ab_font_hanken_16, 0x2EE6A6);
    lv_obj_align(s_toast, LV_ALIGN_TOP_MID, 0, 92);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < kMaxStops; i++) { s_dots[i] = box(s_root, 8, 8, 0x4B5563, LV_RADIUS_CIRCLE); }

    /* agent card: the pet big, its name, what is still missing (connecting each agent is phase 3) */
    s_card = box(s_root, 466, 466, 0x000000, 0);
    s_card_img = image(s_card);
    lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -40);
    s_card_name = txt(s_card, "", &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 318);
    s_card_st = txt(s_card, "", &ab_font_hanken_16, 0x9CA3AF);
    lv_obj_align(s_card_st, LV_ALIGN_TOP_MID, 0, 360);
    s_card_h = txt(s_card, "", &ab_font_hanken_14, 0x6B7280);
    lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 388);
    lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN);

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_vis = false;
    s_poll = lv_timer_create(poll_cb, 100, nullptr);
    lv_timer_t *hm = lv_timer_create([](lv_timer_t *t) {   /* one heap line for the boot log: internal DMA headroom for the panel */
        ESP_UTILS_LOGI("heap: internal free %u, largest DMA block %u, min ever %u, psram free %u",
                       (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                       (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                       (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }, 25000, nullptr);
    lv_timer_set_repeat_count(hm, 1);
    poll_cb(nullptr);
}

} // namespace ai_buddy::ring
