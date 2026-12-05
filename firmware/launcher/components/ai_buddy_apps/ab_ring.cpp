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
#include "ab_gyro.h"
#include "ab_imu.h"
#include "ai_buddy_apps.hpp"
#include "systems/phone/esp_brookesia_phone.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

using namespace esp_brookesia;

namespace ai_buddy::ring {

enum Act : int {
    A_SETTINGS, A_CLOCK, A_USAGE, A_MUSIC, A_ESCUCHAR,
    A_FOCUS, A_FACES, A_PATIO, A_AGENTS, A_DESKTOP, A_MCP, A_STORE, A_GAMES,
    A_SOON, A_HUB, A_OFFICE
};
struct Stop { int name; int glyph; int act; };

static const Stop kMain[] = {
    {T_SETTINGS, AB_GLYPH_GEAR, A_SETTINGS}, {T_R_CLOCK, AB_GLYPH_CLOCK, A_CLOCK}, {T_USAGE, AB_GLYPH_USAGE, A_USAGE},
    {T_R_MUSIC, AB_GLYPH_MUSIC, A_MUSIC}, {T_R_ESCUCHAR, AB_GLYPH_ESCUCHAR, A_ESCUCHAR},
    {T_R_FOCUS, AB_GLYPH_FOCUS, A_FOCUS}, {T_R_FACES, AB_GLYPH_FACE, A_FACES}, {T_R_PATIO, AB_GLYPH_PATIO, A_SOON},
    {T_R_AGENTS, AB_GLYPH_AGENTS, A_AGENTS}, {T_R_DESKTOP, AB_GLYPH_DESKTOP, A_DESKTOP}, {T_R_MCP, AB_GLYPH_MCP, A_MCP},
    {T_R_STORE, AB_GLYPH_STORE, A_SOON}, {T_R_GAMES, AB_GLYPH_GAMES, A_GAMES},
};
static const Stop kFocus[] = {
    {T_R_FOCUS, AB_GLYPH_FOCUS, A_SOON}, {T_R_BREATH, AB_GLYPH_BREATH, A_SOON},
};
static const Stop kDesktop[] = {
    {T_R_SIN_HUB, AB_GLYPH_HUB, A_HUB}, {T_R_PAIR_MAC, AB_GLYPH_DESKTOP, A_HUB}, {T_R_BRIGHT_VOL, AB_GLYPH_DESKTOP, A_HUB},
    {T_R_TRACKPAD, AB_GLYPH_TRACKPAD, A_HUB}, {T_R_TAILSCALE, AB_GLYPH_NETWORK, A_HUB}, {T_R_TERMINAL, AB_GLYPH_DESKTOP, A_HUB},
    {T_R_READER, AB_GLYPH_DESKTOP, A_HUB}, {T_R_BEEPER, AB_GLYPH_DESKTOP, A_HUB}, {T_R_HOME, AB_GLYPH_DESKTOP, A_HUB},
    {T_R_ENVIRON, AB_GLYPH_DESKTOP, A_HUB},
};
static const Stop kMcp[] = {
    {T_R_MARITIME, AB_GLYPH_MCP, A_SOON}, {T_R_COMPOSIO, AB_GLYPH_COMPOSIO, A_SOON}, {T_R_GWS, AB_GLYPH_MCP, A_SOON},
    {T_R_NOTION, AB_GLYPH_MCP, A_SOON}, {T_R_GRANOLA, AB_GLYPH_MCP, A_SOON}, {T_R_FATHOM, AB_GLYPH_MCP, A_SOON},
    {T_R_FIRECRAWL, AB_GLYPH_MCP, A_SOON}, {T_R_EXA, AB_GLYPH_MCP, A_SOON}, {T_R_GITHUB, AB_GLYPH_MCP, A_SOON},
};
static const Stop kGames[] = {
    {T_R_EMU, AB_GLYPH_SLOT, A_SOON}, {T_R_PONG, AB_GLYPH_PONG, A_SOON}, {T_R_ECHO, AB_GLYPH_ECHO, A_SOON},
    {T_R_DRAGON, AB_GLYPH_GAMES, A_SOON}, {T_R_MAZE, AB_GLYPH_GAMES, A_SOON}, {T_R_SPINNER, AB_GLYPH_GAMES, A_SOON},
    {T_R_BUBBLES, AB_GLYPH_GAMES, A_SOON}, {T_R_TETRIS, AB_GLYPH_GAMES, A_SOON}, {T_R_POKEPET, AB_GLYPH_GAMES, A_SOON},
};

static constexpr int kMainN = (int)(sizeof(kMain) / sizeof(kMain[0]));
static constexpr int kFocusN = (int)(sizeof(kFocus) / sizeof(kFocus[0]));
static constexpr int kDeskN = (int)(sizeof(kDesktop) / sizeof(kDesktop[0]));
static constexpr int kMcpN = (int)(sizeof(kMcp) / sizeof(kMcp[0]));
static constexpr int kGamesN = (int)(sizeof(kGames) / sizeof(kGames[0]));
static constexpr int kMaxStops = 20;
static constexpr int kC = 233;
static constexpr int kDotR = 204;
static constexpr int kPrevY = 215;
static constexpr int kSwipeMin = 70, kTapMax = 20, kBezelMin = 150;
static constexpr float kStepDeg = 24.0f;
static constexpr int kBigPx = 216;
static constexpr int kOffN = 4;

static esp_brookesia::systems::phone::Phone *s_phone;
static lv_obj_t *s_card_st, *s_card_h;
static lv_obj_t *s_root, *s_prev, *s_img, *s_name, *s_hint, *s_toast, *s_quad[4], *s_card, *s_card_img, *s_card_name;
static lv_obj_t *s_dots[kMaxStops];
static lv_obj_t *s_pv[2];
static lv_obj_t *s_stat_row[4], *s_stat_fill[4], *s_stat_lbl[4], *s_off_dot[kOffN], *s_off_page;
static lv_obj_t *s_ap_btn, *s_ap_root, *s_ap_toast, *s_ap_title, *s_ap_hint, *s_ap_no_l, *s_ap_ok, *s_ap_ok_l;
static lv_image_dsc_t s_big, s_quad_dsc[4];
static lv_timer_t *s_poll, *s_toast_tm, *s_ap_tm;
static int s_level = MAIN, s_idx[11], s_back, s_soon_name, s_soon_glyph, s_off_i;
static bool s_vis, s_bezel, s_bezel_moved, s_quad_ready, s_ap_vis;
static lv_point_t s_p0;
static uint32_t s_t0, s_gyro_tick;
static float s_ang_acc, s_ang_last, s_ang_total;
static ab_gyro_nav_t s_gnav;

static const Stop *menu_stops(int *n)
{
    switch (s_level) {
    case MAIN: *n = kMainN; return kMain;
    case FOCUS: *n = kFocusN; return kFocus;
    case DESKTOP: *n = kDeskN; return kDesktop;
    case MCP: *n = kMcpN; return kMcp;
    case GAMES: *n = kGamesN; return kGames;
    default: *n = 0; return nullptr;
    }
}
static bool is_sel()
{
    return s_level == MAIN || s_level == AGENTS || s_level == STYLES
        || s_level == FOCUS || s_level == DESKTOP || s_level == MCP || s_level == GAMES;
}
/* Caras: 17 stops = v4 (code 0) + Grok Bot (code 1) + 15 skins in v6 display order. NVS codes stay on frozen ids. */
static int style_count() { return 2 + (ab_pets_count() > 1 ? ab_pets_count() - 1 : 0); }
static int style_code(int stop) { return stop <= 1 ? stop : ab_pet_style_code(stop - 2); }
static int style_stop(int code)
{
    if (code <= 1) { return code < 0 ? 0 : code; }
    if (code == 2) { return 0; }   /* dedicated stop removed; lock face still shows mascota */
    const int disp = ab_pet_from_style(code);
    if (disp < 0) { return 0; }
    const int s = disp + 2;
    const int n = style_count();
    return s >= n ? 0 : s;
}
static int style_pet(int stop) { return stop <= 1 ? -1 : stop - 2; }

int count()
{
    int n = 0;
    if (menu_stops(&n)) { return n; }
    if (s_level == STYLES) { return style_count(); }
    if (s_level == AGENTS) { return ab_pets_count(); }
    return 1;
}
int index() { return is_sel() ? s_idx[s_level] : 0; }
int level() { return s_level; }
bool visible() { return s_vis; }
bool approve_visible() { return s_ap_vis; }
bool office_xiaozhi()
{
    if (s_level != OFFICE) { return false; }
    const ab_pet_t *p = ab_pet(s_idx[AGENTS]);
    return p && p->id && !strcmp(p->id, voice::home_agent());
}
const char *name()
{
    if (s_level == SOON) { return s_soon_name >= 0 ? tr(s_soon_name) : tr(T_R_SOON); }
    if (s_level == HUB) { return tr(T_R_SIN_HUB); }
    if (s_level == OFFICE) {
        const ab_pet_t *p = ab_pet(s_idx[AGENTS]);
        if (p && p->id && !strcmp(p->id, "mascota")) { return tr(T_R_YOUR_PET); }
        return p ? p->name : "";
    }
    int n = 0;
    const Stop *m = menu_stops(&n);
    if (m) { return tr(m[s_idx[s_level]].name); }
    if (s_level == STYLES) {
        if (s_idx[STYLES] == 0) { return tr(T_STYLE_V4); }
        if (s_idx[STYLES] == 1) { return tr(T_STYLE_GROK); }
        const ab_pet_t *sp = ab_pet(style_pet(s_idx[STYLES]));
        return sp ? sp->name : "";
    }
    const ab_pet_t *p = ab_pet(s_idx[AGENTS]);
    if (p && p->id && !strcmp(p->id, "mascota")) { return tr(T_R_YOUR_PET); }
    return p ? p->name : "";
}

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

static void paint_dots()
{
    const int n = count() < kMaxStops ? count() : kMaxStops;
    const uint32_t acc = sys::accent();
    const bool sel = is_sel();
    const float span = (n > 14 && n > 1) ? (320.0f / (float)(n - 1)) : kStepDeg;
    for (int i = 0; i < kMaxStops; i++) {
        lv_obj_t *d = s_dots[i];
        if (i >= n || !sel || n < 2) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
        const bool on = i == index();
        const float a = (-90.0f + (i - (n - 1) / 2.0f) * span) * (float)M_PI / 180.0f;
        const int sz = on ? 16 : 8;
        const int x = (int)lroundf(kC + cosf(a) * kDotR) - sz / 2, y = (int)lroundf(kC + sinf(a) * kDotR) - sz / 2;
        lv_obj_set_size(d, sz, sz);
        lv_obj_set_pos(d, x & ~1, y & ~1);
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

static int stat_of(int pet, int which)
{
    unsigned h = 2166136261u;
    const ab_pet_t *p = ab_pet(pet);
    const char *id = p && p->id ? p->id : "x";
    while (*id) { h = (h ^ (unsigned char)*id++) * 16777619u; }
    h ^= (unsigned)which * 2654435761u;
    return 38 + (int)(h % 53);
}

static void hide_preview_extras()
{
    for (int i = 0; i < 4; i++) { lv_obj_add_flag(s_quad[i], LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 2; i++) { lv_obj_add_flag(s_pv[i], LV_OBJ_FLAG_HIDDEN); }
    lv_obj_set_style_border_color(s_prev, lv_color_hex(0x2A2F38), 0);
}

static void set_card(bool on)
{
    if (on) { lv_obj_remove_flag(s_card, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 4; i++) {
        if (on && s_level == OFFICE) {
            lv_obj_remove_flag(s_stat_row[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_stat_lbl[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_stat_row[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_stat_lbl[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    for (int i = 0; i < kOffN; i++) {
        if (on && s_level == OFFICE) { lv_obj_remove_flag(s_off_dot[i], LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_add_flag(s_off_dot[i], LV_OBJ_FLAG_HIDDEN); }
    }
    if (on && s_level == OFFICE) { lv_obj_remove_flag(s_off_page, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_off_page, LV_OBJ_FLAG_HIDDEN); }
}

static void paint_office()
{
    const int pet = s_idx[AGENTS];
    const uint32_t acc = sys::accent();
    show_pet(s_card_img, pet, 4, &s_big, 128);
    lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -128);
    lv_label_set_text(s_card_name, name());
    lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 176);
    static const int kStatName[4] = {T_FOOD, T_MOOD, T_ENERGY, T_ORDER};
    for (int i = 0; i < 4; i++) {
        const int v = stat_of(pet, i);
        lv_obj_set_width(s_stat_fill[i], 8 + (212 * v) / 100);
        lv_obj_set_style_bg_color(s_stat_fill[i], lv_color_hex(acc), 0);
        lv_label_set_text(s_stat_lbl[i], tr(kStatName[i]));
    }
    static const int kPage[kOffN] = {T_TALK, T_ERRANDS, T_USAGE, T_APPROVE};
    lv_label_set_text(s_off_page, tr(kPage[s_off_i]));
    lv_obj_set_style_text_color(s_off_page, lv_color_hex(acc), 0);
    for (int i = 0; i < kOffN; i++) {
        lv_obj_set_style_bg_color(s_off_dot[i], lv_color_hex(i == s_off_i ? acc : 0x4B5563), 0);
        lv_obj_set_size(s_off_dot[i], i == s_off_i ? 12 : 8, i == s_off_i ? 12 : 8);
    }
    lv_obj_add_flag(s_card_st, LV_OBJ_FLAG_HIDDEN);
    if (s_off_i == 0) { lv_label_set_text(s_card_h, office_xiaozhi() ? tr(T_TALK) : tr(T_R_SOON)); }
    else if (s_off_i == 1) { lv_label_set_text(s_card_h, tr(T_R_SOON)); }
    else if (s_off_i == 2) { lv_label_set_text(s_card_h, tr(T_USO_SAMPLE)); }
    else { lv_label_set_text(s_card_h, tr(T_APPROVE_H)); }
}

static void paint()
{
    if (!s_root) { return; }
    hide_preview_extras();
    const bool overlay = (s_level == SOON || s_level == HUB || s_level == OFFICE);
    set_card(overlay);
    if (s_ap_btn) {
        if (s_level == MAIN && s_vis) { lv_obj_remove_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_add_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN); }
    }
    if (s_level == OFFICE) {
        paint_office();
        lv_label_set_text(s_name, name());
        paint_dots();
        ESP_UTILS_LOGI("ring level=%d idx=%d/%d '%s'", s_level, s_idx[AGENTS], ab_pets_count(), name());
        return;
    }
    if (s_level == SOON || s_level == HUB) {
        lv_obj_remove_flag(s_card_st, LV_OBJ_FLAG_HIDDEN);
        lv_image_set_src(s_card_img, &ab_glyph[s_level == HUB ? AB_GLYPH_HUB : s_soon_glyph]);
        lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -40);
        lv_label_set_text(s_card_name, s_level == HUB ? tr(T_R_SIN_HUB) : tr(T_R_SOON));
        lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 318);
        lv_label_set_text(s_card_st, s_level == HUB ? tr(T_R_HUB_HINT) : (s_soon_name >= 0 ? tr(s_soon_name) : ""));
        lv_label_set_text(s_card_h, tr(T_R_SOON_HINT));
        lv_label_set_text(s_name, s_level == HUB ? tr(T_R_SIN_HUB) : tr(T_R_SOON));
        paint_dots();
        return;
    }
    if (s_level == MAIN) {
        const Stop &s = kMain[s_idx[MAIN]];
        if (s.act == A_AGENTS) {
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
        lv_label_set_text(s_hint, s.act == A_FOCUS ? tr(T_R_INCL_BREATH) : tr(T_R_HINT));
    } else if (s_level == STYLES) {
        const int st = s_idx[STYLES];
        if (st <= 1) {
            lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
            for (int i = 0; i < 2; i++) {
                lv_obj_t *e = s_pv[i];
                const bool g = st == 1;
                const int w = g ? (i == 0 ? 24 : 22) : 25, h = g ? (i == 0 ? 49 : 45) : 58;
                const int cx = g ? (i == 0 ? kC - 20 : kC + 38) : (i == 0 ? kC - 33 : kC + 33), cy = g ? kPrevY - (i == 0 ? 2 : 8) : kPrevY;
                lv_obj_set_size(e, w, h);
                lv_obj_set_style_radius(e, w / 2, 0);
                lv_obj_set_pos(e, cx - w / 2, cy - h / 2);
                lv_obj_set_style_transform_pivot_x(e, w / 2, 0);
                lv_obj_set_style_transform_pivot_y(e, h / 2, 0);
                lv_obj_set_style_transform_rotation(e, g ? -180 : 0, 0);
                lv_obj_remove_flag(e, LV_OBJ_FLAG_HIDDEN);
            }
        } else {
            show_pet(s_img, style_pet(st), 6, &s_big, kBigPx);
            lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        }
        char b[56]; snprintf(b, sizeof(b), tr(style_code(st) == sys::face_style() ? T_STYLE_CUR : T_STYLE_HINT), st + 1, style_count());
        lv_label_set_text(s_hint, b);
    } else if (s_level == AGENTS) {
        show_pet(s_img, s_idx[AGENTS], 6, &s_big, kBigPx);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        char b[48]; snprintf(b, sizeof(b), tr(T_R_AGENTS_HINT), s_idx[AGENTS] + 1, ab_pets_count());
        lv_label_set_text(s_hint, b);
    } else {
        int n = 0;
        const Stop *m = menu_stops(&n);
        const Stop &s = m[s_idx[s_level]];
        lv_image_set_src(s_img, &ab_glyph[s.glyph]);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        char b[64]; snprintf(b, sizeof(b), tr(T_R_MENU_HINT), tr(s.name), s_idx[s_level] + 1, n);
        lv_label_set_text(s_hint, b);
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

static void step_ex(int d, bool tick)
{
    if (!is_sel()) { return; }
    int &i = s_idx[s_level];
    const int n = i + d;
    if (n < 0 || n >= count()) { ESP_UTILS_LOGI("ring: end stop"); return; }
    i = n;
    if (tick) { ab_sfx_play(AB_SFX_TICK); }
    paint();
}
void step(int d) { step_ex(d, true); }

static void start_app(systems::base::App *app)
{
    if (!s_phone || !app) { return; }
    systems::base::Context::AppEventData ev = {app->getId(), systems::base::Context::AppEventType::START, nullptr};
    s_phone->sendAppEvent(&ev);
}

static void enter(int level)
{
    s_level = level;
    ab_sfx_play(AB_SFX_CATEGORY);
    paint();
}
static void open_soon(int name_id, int glyph)
{
    s_back = s_level;
    s_soon_name = name_id;
    s_soon_glyph = glyph;
    s_level = SOON;
    ab_sfx_play(AB_SFX_ERROR);
    paint();
}
static void open_hub()
{
    s_back = s_level;
    s_level = HUB;
    ab_sfx_play(AB_SFX_CONFIRM);
    paint();
}

void hide_approve()
{
    if (!s_ap_root) { return; }
    s_ap_vis = false;
    lv_obj_add_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
}
void show_approve()
{
    if (!s_ap_root) { return; }
    s_ap_vis = true;
    if (s_ap_title) { lv_label_set_text(s_ap_title, tr(T_APPROVE)); }
    if (s_ap_hint) { lv_label_set_text(s_ap_hint, tr(T_APPROVE_H)); }
    if (s_ap_no_l) { lv_label_set_text(s_ap_no_l, tr(T_CANCEL)); }
    if (s_ap_ok_l) { lv_label_set_text(s_ap_ok_l, tr(T_APPROVE)); }
    if (s_ap_ok) { lv_obj_set_style_bg_color(s_ap_ok, lv_color_hex(sys::accent()), 0); }
    lv_obj_remove_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_ap_root);
    if (s_ap_toast) { lv_obj_add_flag(s_ap_toast, LV_OBJ_FLAG_HIDDEN); }
}

static void office_tap()
{
    if (s_off_i == 0) {
        if (office_xiaozhi()) { voice::start(voice::FROM_RING); return; }
        ab_sfx_play(AB_SFX_ERROR);
        toast(tr(T_R_SOON));
        return;
    }
    if (s_off_i == 3) { show_approve(); return; }
    ab_sfx_play(AB_SFX_ERROR);
    toast(tr(T_R_SOON));
}

void open()
{
    if (s_ap_vis) { return; }
    if (s_level == SOON || s_level == HUB) { back(); return; }
    if (s_level == OFFICE) { office_tap(); return; }
    if (s_level == STYLES) {
        const int code = style_code(s_idx[STYLES]);
        sys::set_face_style(code);
        const int disp = ab_pet_from_style(code);
        if (disp >= 0) { ab_lockface_set_style(AB_STYLE_SKIN, disp); }
        else { ab_lockface_set_style((ab_face_style_t)code, -1); }
        toast(tr(T_STYLE_SET));
        ab_sfx_play(AB_SFX_CONFIRM);
        paint();
        return;
    }
    if (s_level == AGENTS) {
        s_off_i = 0;
        s_level = OFFICE;
        ab_sfx_play(AB_SFX_CONFIRM);
        paint();
        return;
    }
    int n = 0;
    const Stop *m = menu_stops(&n);
    if (!m) { return; }
    const Stop &s = m[s_idx[s_level]];
    switch (s.act) {
    case A_SETTINGS: ab_sfx_play(AB_SFX_CONFIRM); start_app(SettingsApp::requestInstance()); break;
    case A_CLOCK: lock::show_screen(sys::LOCK_ANALOG); break;
    case A_USAGE: lock::show_screen(sys::LOCK_USAGE); break;
    case A_MUSIC: ab_sfx_play(AB_SFX_CONFIRM); music::open(); break;
    case A_ESCUCHAR: ab_sfx_play(AB_SFX_CONFIRM); escuchar::open(); break;
    case A_FOCUS: enter(FOCUS); break;
    case A_FACES: s_idx[STYLES] = style_stop(sys::face_style()); enter(STYLES); break;
    case A_AGENTS: enter(AGENTS); break;
    case A_DESKTOP: enter(DESKTOP); break;
    case A_MCP: enter(MCP); break;
    case A_GAMES: enter(GAMES); break;
    case A_HUB: open_hub(); break;
    case A_SOON: open_soon(s.name, s.glyph); break;
    default: open_soon(s.name, s.glyph); break;
    }
}

void back()
{
    if (s_ap_vis) { hide_approve(); return; }
    if (s_level == SOON || s_level == HUB) { s_level = s_back; }
    else if (s_level == OFFICE) { s_level = AGENTS; }
    else if (s_level == MAIN) { return; }
    else { s_level = MAIN; }
    ab_sfx_play(AB_SFX_BACK);
    paint();
}
void home() { s_level = MAIN; hide_approve(); paint(); }
void reset()
{
    s_level = MAIN;
    for (int i = 0; i < (int)(sizeof s_idx / sizeof s_idx[0]); i++) { s_idx[i] = 0; }
    s_off_i = 0;
    hide_approve();
    paint();
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!s_vis || s_ap_vis) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (s_level == OFFICE) {
        if (dy >= kSwipeMin && ay > ax) { back(); }
        else if (ax >= kSwipeMin && ax > ay) {
            const int n = s_off_i + (dx < 0 ? 1 : -1);
            if (n >= 0 && n < kOffN) { s_off_i = n; ab_sfx_play(AB_SFX_TICK); paint(); }
        } else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { open(); }
        return;
    }
    if (s_level == SOON || s_level == HUB) {
        if ((dy >= kSwipeMin && ay > ax) || (ax < kTapMax && ay < kTapMax && dt_ms < 700)) { back(); }
        return;
    }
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
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; step(+1); }
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; step(-1); }
}

static void on_input(lv_event_t *e)
{
    if (s_ap_vis) { return; }
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; s_t0 = lv_tick_get();
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = is_sel() && (rx * rx + ry * ry) >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED) {
        if (s_bezel) {
            bezel_track(p);
            const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) {
                return;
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
    else {
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
        if (!s_ap_vis) { /* overlay may stay up over an app */ }
    }
}

static void gyro_poll()
{
    const uint32_t now = lv_tick_get();
    float dt = s_gyro_tick ? (float)lv_tick_elaps(s_gyro_tick) / 1000.0f : 0.05f;
    s_gyro_tick = now;
    const float bias = sys::gyro_bias_dps(), dead = sys::gyro_dead_dps();
    if (s_gnav.bias != bias || s_gnav.dead != dead) { ab_gyro_nav_init(&s_gnav, bias, dead); }
    if (dt <= 0.0f || dt > 0.25f) { dt = 0.05f; }
    const bool want = s_vis && is_sel() && !s_ap_vis && !lock::locked() && sys::gyro_enabled() && sys::gyro_nav();
    float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
    const bool ok = want && ab_imu_ok() && ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz);
    const int steps = ab_gyro_nav_feed(&s_gnav, ax, ay, az, gz, dt, ok ? 1 : 0);
    const bool tick = sys::gyro_tick();
    if (steps > 0) { for (int i = 0; i < steps; i++) { step_ex(+1, tick); } }
    else if (steps < 0) { for (int i = 0; i < -steps; i++) { step_ex(-1, tick); } }
}

static void poll_cb(lv_timer_t *)
{
    set_visible(s_phone && s_phone->getManager().getActiveApp() == nullptr);
    gyro_poll();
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
    s_ap_vis = false;
}

void init(esp_brookesia::systems::phone::Phone *phone)
{
    if (s_root) { return; }
    s_phone = phone;
    ab_gyro_nav_init(&s_gnav, sys::gyro_bias_dps(), sys::gyro_dead_dps());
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

    s_prev = box(s_root, 192, 192, 0x000000, LV_RADIUS_CIRCLE);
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

    s_ap_btn = lv_button_create(s_root);
    lv_obj_set_size(s_ap_btn, 44, 44);
    lv_obj_set_style_radius(s_ap_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ap_btn, lv_color_hex(0x1A2230), 0);
    lv_obj_set_style_shadow_width(s_ap_btn, 0, 0);
    lv_obj_set_pos(s_ap_btn, 378, 86);
    lv_obj_t *ap_sym = txt(s_ap_btn, LV_SYMBOL_OK, &lv_font_montserrat_22, 0x2EE6A6);
    lv_obj_center(ap_sym);
    lv_obj_add_event_cb(s_ap_btn, [](lv_event_t *) { show_approve(); }, LV_EVENT_CLICKED, nullptr);

    s_card = box(s_root, 466, 466, 0x000000, 0);
    s_card_img = image(s_card);
    lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -40);
    s_card_name = txt(s_card, "", &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 318);
    s_card_st = txt(s_card, "", &ab_font_hanken_16, 0x9CA3AF);
    lv_obj_set_width(s_card_st, 320);
    lv_label_set_long_mode(s_card_st, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_card_st, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_card_st, LV_ALIGN_TOP_MID, 0, 360);
    s_card_h = txt(s_card, "", &ab_font_hanken_14, 0x6B7280);
    lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 400);
    static const int kStatY[4] = {224, 244, 264, 284};
    for (int i = 0; i < 4; i++) {
        s_stat_lbl[i] = txt(s_card, "", &ab_font_hanken_14, 0x9CA3AF);
        lv_obj_set_pos(s_stat_lbl[i], 48, kStatY[i] - 14);
        s_stat_row[i] = box(s_card, 220, 8, 0x1A2230, 4);
        lv_obj_set_pos(s_stat_row[i], 123, kStatY[i]);
        s_stat_fill[i] = box(s_stat_row[i], 80, 8, 0x2EE6A6, 4);
        lv_obj_set_pos(s_stat_fill[i], 0, 0);
    }
    s_off_page = txt(s_card, "", &ab_font_hanken_16, 0x2EE6A6);
    lv_obj_align(s_off_page, LV_ALIGN_TOP_MID, 0, 312);
    for (int i = 0; i < kOffN; i++) {
        s_off_dot[i] = box(s_card, 8, 8, 0x4B5563, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(s_off_dot[i], 197 + i * 18, 430);
    }
    lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN);

    make_approve();

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_vis = false;
    s_poll = lv_timer_create(poll_cb, 50, nullptr);
    lv_timer_t *hm = lv_timer_create([](lv_timer_t *t) {
        (void)t;
        ESP_UTILS_LOGI("heap: internal free %u, largest DMA block %u, min ever %u, psram free %u",
                       (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                       (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                       (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }, 25000, nullptr);
    lv_timer_set_repeat_count(hm, 1);
    poll_cb(nullptr);
}

} // namespace ai_buddy::ring
