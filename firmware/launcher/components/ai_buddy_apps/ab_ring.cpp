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
#include "ab_hub_hook.h"
#include <cstring>
#include "ab_voice.hpp"
#include "ab_xz.h"
#include "ab_music_ui.hpp"
#include "ab_escuchar_ui.hpp"
#include "ab_icons.h"
#include "ab_pets.h"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "ab_i18n.hpp"
#include "ab_focus_ui.hpp"
#include "ab_desk_ui.hpp"
#include "ab_uso_ui.hpp"
#include "ab_alarm_ui.hpp"
#include "ab_icons.h"
#include <ctime>
#include "ab_world.h"
#include "ab_world_ui.h"
#include "ab_pokepet.h"
#include "ab_dice_ui.hpp"
#include "ab_game_ui.hpp"
#include "ab_calc_ui.hpp"
#include "ab_radar_ui.hpp"
#include <ctime>
#include "ab_mando_ui.hpp"
#include "ab_ask_ui.hpp"
#include "ab_power_menu.hpp"
#if AB_V6_FLOW
#include "ab_imu.h"
#include "ab_gyro.h"
#endif
#include "ai_buddy_apps.hpp"
#include "systems/phone/esp_brookesia_phone.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_30)

using namespace esp_brookesia;

namespace ai_buddy::ring {

#if AB_V6_FLOW
enum Act : int {
    A_SETTINGS, A_CLOCK, A_USAGE, A_MUSIC, A_ESCUCHAR,
    A_FOCUS, A_FACES, A_PATIO, A_AGENTS, A_DESKTOP, A_MCP, A_STORE, A_GAMES,
    A_SOON, A_HUB, A_OFFICE, A_FOCUS_TIMER, A_BREATH, A_DESK, A_CLOCK_VIEW, A_ALARM, A_POKEPET, A_DICE, A_ECHO, A_SPINNER, A_MANDO, A_DRAGON, A_CALC
};
struct Stop { int name; int glyph; int act; };

static const Stop kMain[] = {
    {T_SETTINGS, AB_GLYPH_GEAR, A_SETTINGS}, {T_R_CLOCK, AB_GLYPH_CLOCK, A_CLOCK}, {T_R_CALC, AB_GLYPH_CALC, A_CALC}, {T_USAGE, AB_GLYPH_USAGE, A_USAGE},
    {T_R_MUSIC, AB_GLYPH_MUSIC, A_MUSIC}, {T_R_ESCUCHAR, AB_GLYPH_ESCUCHAR, A_ESCUCHAR},
    {T_R_FOCUS, AB_GLYPH_FOCUS, A_FOCUS}, {T_R_FACES, AB_GLYPH_FACE, A_FACES}, {T_R_PATIO, AB_GLYPH_PATIO, A_PATIO},
    {T_R_AGENTS, AB_GLYPH_AGENTS, A_AGENTS}, {T_R_DESKTOP, AB_GLYPH_DESKTOP, A_DESKTOP}, {T_R_MCP, AB_GLYPH_MCP, A_MCP},
    {T_R_STORE, AB_GLYPH_STORE, A_SOON}, {T_R_GAMES, AB_GLYPH_GAMES, A_GAMES},
};
static const Stop kFocus[] = {
    {T_R_FOCUS, AB_GLYPH_FOCUS, A_FOCUS_TIMER}, {T_R_BREATH, AB_GLYPH_BREATH, A_BREATH},   /* 0.5.7 (#66) */
};
static const Stop kClocks[] = {   /* 0.5.9-e (#71): Reloj opens a sub-menu, the clock view and the local alarm */
    {T_R_CLOCK, AB_GLYPH_CLOCK, A_CLOCK_VIEW}, {T_R_ALARM, AB_GLYPH_CLOCK, A_ALARM},
};
static const Stop kDesktop[] = {   /* 0.6.5-a: Control remoto right after Presentación (Ignacio 20:35) */
    {T_R_SIN_HUB, AB_GLYPH_HUB, A_DESK}, {T_R_PAIR_MAC, AB_GLYPH_PAIR, A_DESK},
    {T_R_BRIGHT_MAC, AB_GLYPH_GAUGE, A_DESK}, {T_R_VOL_MAC, AB_GLYPH_MUSIC, A_DESK},
    {T_R_TRACKPAD, AB_GLYPH_TRACKPAD, A_DESK}, {T_R_PRESENT, AB_GLYPH_FOCUS, A_DESK},
    {T_R_MANDO, AB_GLYPH_TRACKPAD, A_MANDO},   /* Control remoto (BLE HID) */
    {T_R_TAILSCALE, AB_GLYPH_NETWORK, A_DESK}, {T_R_TERMINAL, AB_GLYPH_TERMINAL, A_DESK},
    {T_R_READER, AB_GLYPH_BOOK, A_DESK}, {T_R_BEEPER, AB_GLYPH_CHAT, A_DESK},
    {T_R_HOME, AB_GLYPH_HOME, A_DESK}, {T_R_ENVIRON, AB_GLYPH_CHIP, A_DESK},
};
static const Stop kMcp[] = {
    {T_R_MARITIME, AB_GLYPH_MCP, A_SOON}, {T_R_COMPOSIO, AB_GLYPH_COMPOSIO, A_SOON}, {T_R_GWS, AB_GLYPH_MCP, A_SOON},
    {T_R_NOTION, AB_GLYPH_MCP, A_SOON}, {T_R_GRANOLA, AB_GLYPH_MCP, A_SOON}, {T_R_FATHOM, AB_GLYPH_MCP, A_SOON},
    {T_R_FIRECRAWL, AB_GLYPH_MCP, A_SOON}, {T_R_EXA, AB_GLYPH_MCP, A_SOON}, {T_R_GITHUB, AB_GLYPH_MCP, A_SOON},
};
static const Stop kGames[] = {
    {T_R_EMU, AB_GLYPH_SLOT, A_SOON}, {T_R_PONG, AB_GLYPH_PONG, A_SOON}, {T_R_ECHO, AB_GLYPH_ECHO, A_ECHO},
    {T_R_DRAGON, AB_GLYPH_RADAR, A_DRAGON}, {T_R_MAZE, AB_GLYPH_GAMES, A_SOON}, {T_R_SPINNER, AB_GLYPH_GAMES, A_SPINNER},
    {T_R_BUBBLES, AB_GLYPH_GAMES, A_SOON}, {T_R_TETRIS, AB_GLYPH_GAMES, A_SOON},   /* 0.6.0-e: PokePET left Games: its care loop lives in each office */
    {T_LK_N_DICE, AB_GLYPH_GAMES, A_DICE},   /* 0.6.0-b (t417u): Dados moved here from the lock cycle */
};
#else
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
#endif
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

#if AB_V6_FLOW
static int s_sub_idx[GAMES - FOCUS + 1], s_back, s_soon_name, s_soon_glyph;
static lv_obj_t *s_ap_btn;
static bool s_approval_pending;
static uint32_t s_gyro_tick;
static ab_gyro_nav_t s_gnav;

static bool is_submenu() { return s_level >= FOCUS && s_level <= GAMES; }

static bool is_selector() { return s_level == MAIN || s_level == STYLES || s_level == AGENTS || is_submenu(); }

static const Stop *menu_stops(int *n)
{
    switch (s_level) {
    case MAIN: *n = kMainN; return kMain;
    case FOCUS: *n = sizeof(kFocus) / sizeof(kFocus[0]); return kFocus;
    case DESKTOP: *n = sizeof(kDesktop) / sizeof(kDesktop[0]); return kDesktop;
    case MCP: *n = sizeof(kMcp) / sizeof(kMcp[0]); return kMcp;
    case CLOCKS: *n = sizeof(kClocks) / sizeof(kClocks[0]); return kClocks;
    case GAMES: *n = sizeof(kGames) / sizeof(kGames[0]); return kGames;
    default: *n = 0; return nullptr;
    }
}
#endif
#if AB_AGENT_OFFICE
static constexpr int kOffN = 4;
static int s_off_i;
static lv_obj_t *s_stat_row[4], *s_stat_fill[4], *s_stat_lbl[4], *s_off_dot[kOffN], *s_off_page;

bool office_xiaozhi()
{
    if (s_level != OFFICE) { return false; }
    const ab_pet_t *p = ab_pet(s_idx_ag);
    return p && p->id && !strcmp(p->id, voice::home_agent());
}
#endif
#if AB_V6_FLOW
/* 0.6.0-a world: Patio, agent offices drawn from the sheets, PokePET (ab_world_ui) */
static bool s_from_patio;
static int s_world_back = MAIN;
static ab_pokepet_t s_pp;
static uint32_t s_pp_tick, s_pp_saved_at;
static void pp_save()   /* 0.6.0-d: nvs_ext key "pokepet" (ab_pp_pack); 0.8.8: only update last after write succeeds */
{
    s_pp_saved_at = lv_tick_get();
    static uint32_t last;
    const uint32_t v = ab_pp_pack(&s_pp);
    if (v == last) { return; }   /* no flash write when nothing changed */
    if (sys::ext_set_int("pokepet", (int32_t)v)) { last = v; } else { ESP_UTILS_LOGW("PokePET state not saved"); }
}
static bool is_world() { return s_level == PATIO || s_level == POKEPET || s_level == OFFICE || s_level == CHAT; }
/* 0.6.0-e / 0.8.8: every agent office keeps its own pet care ("pp_<id>") + XP/level progress ("px_<id>"). */
static constexpr int kCareMax = 24;
static ab_pokepet_t s_care[kCareMax];
static uint32_t s_care_saved[kCareMax];
static ab_pp_progress_t s_care_prog[kCareMax];
static uint32_t s_care_prog_saved[kCareMax];
static uint32_t s_care_dirty_mask;
static uint32_t s_feed_all_at;
static bool s_care_ready;
static uint32_t pp_now_sec()
{
    if (sys::time_synced()) {
        const time_t t = time(nullptr);
        if (t > 1700000000) { return (uint32_t)t; }
    }
    return 1u + (lv_tick_get() / 1000u);
}
static void care_key(int i, char *k, size_t n)
{
    const ab_pet_t *p = ab_pet(i);
    snprintf(k, n, "pp_%.11s", p && p->id ? p->id : "x");   /* keep 0.8.7 pp_<id> key format untouched */
}
static void prog_key(int i, char *k, size_t n)
{
    const ab_pet_t *p = ab_pet(i);
    ab_pp_key("px_", p ? p->id : nullptr, k, n);
}
static ab_pokepet_t *care_of(int i) { return (s_care_ready && i >= 0 && i < kCareMax && i < ab_pets_count()) ? &s_care[i] : nullptr; }
static ab_pp_progress_t *prog_of(int i) { return (s_care_ready && i >= 0 && i < kCareMax && i < ab_pets_count()) ? &s_care_prog[i] : nullptr; }
static void care_save(int i)
{
    ab_pokepet_t *c = care_of(i);
    if (!c) { return; }
    const uint32_t v = ab_pp_pack_care(c);
    if (v != s_care_saved[i]) {
        char k[16]; care_key(i, k, sizeof k);
        if (sys::ext_set_int(k, (int32_t)v)) { s_care_saved[i] = v; } else { ESP_UTILS_LOGW("office care not saved"); }
    }
    ab_pp_progress_t *pr = prog_of(i);
    if (pr) {
        const uint32_t pv = ab_pp_pack_prog(pr);
        if (pv != s_care_prog_saved[i]) {
            char pk[16]; prog_key(i, pk, sizeof pk);
            if (sys::ext_set_int(pk, (int32_t)pv)) { s_care_prog_saved[i] = pv; } else { ESP_UTILS_LOGW("office xp not saved"); }
        }
    }
    if (i >= 0 && i < 32) { s_care_dirty_mask &= ~(1u << (unsigned)i); }
}
static void care_flush_one()
{
    if (!s_care_dirty_mask || !s_care_ready) { return; }
    const int n = ab_pets_count() < kCareMax ? ab_pets_count() : kCareMax;
    for (int i = 0; i < n && i < 32; i++) {
        if ((s_care_dirty_mask >> (unsigned)i) & 1u) { care_save(i); return; }
    }
    s_care_dirty_mask = 0;
}
static void care_init()
{
    const int n = ab_pets_count() < kCareMax ? ab_pets_count() : kCareMax;
    for (int i = 0; i < n; i++) {
        ab_pp_init(&s_care[i], i);
        char k[16]; care_key(i, k, sizeof k);
        const uint32_t v = (uint32_t)sys::ext_int(k, 0);
        ab_pp_unpack_care(&s_care[i], v);
        s_care_saved[i] = v;

        ab_pp_prog_init(&s_care_prog[i]);
        char pk[16]; prog_key(i, pk, sizeof pk);
        const uint32_t pv = (uint32_t)sys::ext_int(pk, 0);
        ab_pp_unpack_prog(&s_care_prog[i], pv);
        s_care_prog_saved[i] = pv;
    }
    const uint32_t fa = (uint32_t)sys::ext_int("pp_all_at", 0);
    s_feed_all_at = (fa <= pp_now_sec()) ? fa : 0u;
    s_care_dirty_mask = 0;
    s_care_ready = true;
}
#endif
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
#if AB_V6_FLOW
int count()
{
    int n;
    if (menu_stops(&n)) { return n; }
    if (s_level == STYLES) { return style_count(); }
    return s_level == AGENTS ? ab_pets_count() : 1;
}
#else
int count() { return s_level == MAIN ? kMainN : (s_level == STYLES ? style_count() : ab_pets_count()); }
#endif
#if AB_V6_FLOW
int index()
{
    if (is_submenu()) { return s_sub_idx[s_level - FOCUS]; }
    return s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag);
}
#else
int index() { return s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag); }
#endif
int level() { return s_level; }
bool visible() { return s_vis; }
const char *name()
{
#if AB_V6_FLOW
    int n;
    const Stop *m = menu_stops(&n);
    if (m) { return tr(m[index()].name); }
    if (s_level == SOON) { return tr(s_soon_name); }
    if (s_level == HUB) { return tr(T_R_SIN_HUB); }
#else
    if (s_level == MAIN) { return stop_name(kMain[s_idx_main].name); }
#endif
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
#if AB_AGENT_OFFICE
        if (s_level == OFFICE) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
#endif
        if (i >= n || s_level == CARD) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
        const bool on = i == index();
#if AB_V6_FLOW
        if (n < 2) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
        const float span = n > 14 ? 320.0f / (n - 1) : kStepDeg;
        const float a = (-90.0f + (i - (n - 1) / 2.0f) * span) * (float)M_PI / 180.0f;
#else
        const float a = (-90.0f + (i - (n - 1) / 2.0f) * (320.0f / (n - 1))) * (float)M_PI / 180.0f;
#endif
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

#if AB_AGENT_OFFICE
static int stat_of(int pet, int which)
{
    unsigned h = 2166136261u;
    const ab_pet_t *p = ab_pet(pet);
    const char *id = p && p->id ? p->id : "x";
    while (*id) { h = (h ^ (unsigned char)*id++) * 16777619u; }
    h ^= (unsigned)which * 2654435761u;
    return 38 + (int)(h % 53);
}

static void set_office_visible(bool on)
{
    for (int i = 0; i < 4; i++) {
        if (on) {
            lv_obj_remove_flag(s_stat_row[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_stat_lbl[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_stat_row[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_stat_lbl[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    for (int i = 0; i < kOffN; i++) {
        if (on) { lv_obj_remove_flag(s_off_dot[i], LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_add_flag(s_off_dot[i], LV_OBJ_FLAG_HIDDEN); }
    }
    if (on) { lv_obj_remove_flag(s_off_page, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_off_page, LV_OBJ_FLAG_HIDDEN); }
}

static void paint_office()
{
    const int pet = s_idx_ag;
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
#endif
#if AB_V6_FLOW
static int stat_of(int pet, int which);
static const char *pp_status()
{
    static const int k[] = {T_PP_OK, T_PP_HUNGRY, T_PP_TIRED, T_PP_SAD, T_PP_HAPPY, T_PP_SLEEP, T_PP_FULL, T_PP_ATE, T_PP_LOVED, T_PP_PLAYED, T_PP_MESSY, T_PP_TIDIED};
    return tr(k[ab_pp_mood(&s_pp)]);
}
static const char *care_status(const ab_pokepet_t *c)
{
    static const int k[] = {T_PP_OK, T_PP_HUNGRY, T_PP_TIRED, T_PP_SAD, T_PP_HAPPY, T_PP_SLEEP, T_PP_FULL, T_PP_ATE, T_PP_LOVED, T_PP_PLAYED, T_PP_MESSY, T_PP_TIDIED};
    return c ? tr(k[ab_pp_mood(c)]) : "";
}
static void care_refresh()
{
    ab_pokepet_t *c = care_of(s_idx_ag);
    if (c) { ab_wui_office_care(c, care_status(c)); }
    ab_pp_progress_t *pr = prog_of(s_idx_ag);
    if (pr) { ab_wui_office_prog(ab_pp_level(pr->xp), ab_pp_level_xp(pr->xp)); }
}
static const char *pet_name(int idx)
{
    const ab_pet_t *p = ab_pet(idx);
    if (p && p->id && !strcmp(p->id, "mascota")) { return tr(T_R_YOUR_PET); }
    return p && p->name ? p->name : "";
}
static void pp_refresh() { ab_wui_pokepet_refresh(pp_status(), pet_name(s_pp.skin)); }
static void paint_world()
{
    ab_wui_set_accent(sys::accent());
#ifdef AB_PATIO_FEED
    if (s_level == CHAT) { ab_wui_show_chat(s_idx_ag, pet_name(s_idx_ag)); return; }
#endif
    if (s_level == PATIO) {
        ab_wui_show_patio(ab_wui_patio_sel(), tr(T_W_PATIO_TITLE), tr(T_W_PATIO_HINT), tr(T_W_DOOR));
    } else if (s_level == POKEPET) {
        ab_wui_show_pokepet(&s_pp, tr(T_PP_TITLE), tr(T_PP_HINT));
        pp_refresh();
    } else {
        const int pet = s_idx_ag;
        const ab_pet_t *p = ab_pet(pet);
        const char *room = p ? ab_world_office_name(p->id) : nullptr;
        char pill[96];
        if (room) { snprintf(pill, sizeof(pill), "%s \xC2\xB7 %s", pet_name(pet), room); }
        else { snprintf(pill, sizeof(pill), "%s", pet_name(pet)); }
        const ab_pokepet_t *c = care_of(pet);
        const int st[4] = {c ? ab_pp_pct(c->food) : stat_of(pet, 0), c ? ab_pp_pct(c->mood) : stat_of(pet, 1),
                           c ? ab_pp_pct(c->energy) : stat_of(pet, 2), c ? ab_pp_pct(c->order) : stat_of(pet, 3)};
        char ini[2] = {0, 0};
        if (p && p->name && p->name[0] >= 'A' && p->name[0] <= 'z') { ini[0] = p->name[0] >= 'a' ? (char)(p->name[0] - 32) : p->name[0]; }
        const ab_hub_ops_t *ho = ab_hub_ops();
        const bool live_ag = (ho && ho->agent_mask && pet >= 0 && pet < 16 && ((ho->agent_mask() >> pet) & 1u));
        const char *sub_txt = live_ag
            ? (language() == LANG_EN ? "Live \xC2\xB7 Mac" : "En vivo \xC2\xB7 Mac")
            : tr(T_W_ERRANDS);
        ab_wui_show_office(pet, pill, sub_txt, st, s_approval_pending, ini);
        care_refresh();
    }
}
#endif
static void paint()
{
    if (!s_root) { return; }
#if AB_V6_FLOW
    if (is_world()) {
        for (int i = 0; i < kMaxStops; i++) { lv_obj_add_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN); }
        paint_world();
        return;
    }
    ab_wui_hide();
#endif
#if AB_V6_FLOW || AB_AGENT_OFFICE
    const bool card = s_level == CARD || s_level == OFFICE || s_level == SOON || s_level == HUB;
#else
    const bool card = s_level == CARD;
#endif
    if (card) { lv_obj_remove_flag(s_card, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < 4; i++) { lv_obj_add_flag(s_quad[i], LV_OBJ_FLAG_HIDDEN); }
    lv_obj_set_style_border_color(s_prev, lv_color_hex(0x2A2F38), 0);
    for (int i = 0; i < 2; i++) { lv_obj_add_flag(s_pv[i], LV_OBJ_FLAG_HIDDEN); }
#if AB_V6_FLOW
    if (s_vis && s_level == MAIN && s_approval_pending) { lv_obj_remove_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN); }
#endif
#if AB_AGENT_OFFICE
    set_office_visible(s_level == OFFICE);
    if (s_level == OFFICE) {
        paint_office();
        paint_dots();
        return;
    }
#endif
#if AB_V6_FLOW
    if (s_level == SOON || s_level == HUB) {
        lv_obj_remove_flag(s_card_st, LV_OBJ_FLAG_HIDDEN);
        ab_glyph_ensure(s_level == HUB ? AB_GLYPH_HUB : s_soon_glyph);
        lv_image_set_src(s_card_img, &ab_glyph[s_level == HUB ? AB_GLYPH_HUB : s_soon_glyph]);
        lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -40);
        lv_label_set_text(s_card_name, s_level == HUB ? tr(T_R_SIN_HUB) : tr(T_R_SOON));
        lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 318);
        lv_label_set_text(s_card_st, s_level == HUB ? tr(T_R_HUB_HINT) : (s_soon_name >= 0 ? tr(s_soon_name) : ""));
        lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 400);
        lv_label_set_text(s_card_h, tr(T_R_SOON_HINT));
        lv_label_set_text(s_name, s_level == HUB ? tr(T_R_SIN_HUB) : tr(T_R_SOON));
        paint_dots();
        return;
    }
    if (is_submenu()) {
        int n;
        const Stop *menu = menu_stops(&n);
        const Stop &item = menu[index()];
        ab_glyph_ensure(item.glyph);
        lv_image_set_src(s_img, &ab_glyph[item.glyph]);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        if (s_level == DESKTOP) { lv_label_set_text_fmt(s_hint, tr(T_D_MENU_HINT), tr(T_R_DESKTOP), index() + 1, n); }   /* "Desktop N/10 · toca abre" */
        else { lv_label_set_text_fmt(s_hint, tr(T_R_MENU_HINT), tr(item.name), index() + 1, n); }
        lv_label_set_text(s_name, name());
        paint_dots();
        return;
    }
#endif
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
            ab_glyph_ensure(s.glyph);
            lv_image_set_src(s_img, &ab_glyph[s.glyph]);
            lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        }
#if AB_V6_FLOW
        lv_label_set_text(s_hint, s.act == A_FOCUS ? tr(T_R_INCL_BREATH) : tr(T_R_HINT));
#else
        lv_label_set_text(s_hint, tr(T_R_HINT));
#endif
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
#if AB_V6_FLOW
        lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 388);
#endif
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
    lv_obj_move_foreground(s_toast);   /* above the world layer */
    if (s_toast_tm) { lv_timer_reset(s_toast_tm); return; }
    s_toast_tm = lv_timer_create([](lv_timer_t *t) { lv_timer_delete(t); s_toast_tm = nullptr; lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN); }, 1400, nullptr);
}

#if AB_V6_FLOW
static void step_ex(int d, bool tick)
{
    if (!approve_visible() && s_level == PATIO) { ab_wui_patio_step(d); if (tick) { ab_sfx_play(AB_SFX_TICK); } return; }
    if (!approve_visible() && s_level == POKEPET) {   /* bezel: change skin (any roster pet, clamped) */
        const int n = s_pp.skin + d;
        if (n < 0 || n >= ab_pets_count()) { return; }
        s_pp.skin = n;
        if (tick) { ab_sfx_play(AB_SFX_TICK); }
        pp_refresh();
        return;
    }
    if (approve_visible() || !is_selector()) { return; }
    int &i = is_submenu() ? s_sub_idx[s_level - FOCUS] : (s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag));
    const int n = i + d;
    if (n < 0 || n >= count()) { ESP_UTILS_LOGI("ring: end stop"); return; }
    i = n;
    if (tick) { ab_sfx_play(AB_SFX_TICK); }
    paint();
}
void step(int d) { step_ex(d, true); }
#else
void step(int d)
{
    if (approve_visible()) { return; }
    if (s_level == CARD) { return; }
#if AB_AGENT_OFFICE
    if (s_level == OFFICE) { return; }
#endif
    int &i = s_level == MAIN ? s_idx_main : (s_level == STYLES ? s_idx_st : s_idx_ag);
    const int n = i + d;
    if (n < 0 || n >= count()) { ESP_UTILS_LOGI("ring: end stop"); return; }   /* no wrap */
    i = n;
    ab_sfx_play(AB_SFX_TICK);   /* 0.4.8: the approved PSP-style scroll tick on every ring step (t1198u) */
    paint();
}
#endif

static void start_app(systems::base::App *app)
{
    if (!s_phone || !app) { return; }
    systems::base::Context::AppEventData ev = {app->getId(), systems::base::Context::AppEventType::START, nullptr};
    s_phone->sendAppEvent(&ev);
}

#if AB_V6_FLOW
static void enter(int level)
{
    s_level = level;
    ab_sfx_play(level == GAMES ? AB_SFX_APP_GAMES : AB_SFX_CATEGORY);   /* 0.5.8: Juegos has its own open sound */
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
#endif
#if AB_AGENT_OFFICE
#if AB_V6_FLOW
static void agent_talk()
{
    const ab_pet_t *p = ab_pet(s_idx_ag);
    const char *id = (p && p->id && p->id[0]) ? p->id : "xiaozhi";
    const char *nm = pet_name(s_idx_ag);
    voice::start_agent(voice::FROM_RING, id, (nm && nm[0]) ? nm : id);
}
static void office_cycle(int d)   /* t422u: next / previous office in patio door order, wrapping over the 16 */
{
    const int n = ab_wui_door_count();
    if (n <= 0) { return; }
    int cur = 0;
    for (int i = 0; i < n; i++) { if (ab_wui_pet_index(ab_wui_patio_door(i)) == s_idx_ag) { cur = i; break; } }
    care_save(s_idx_ag);   /* leaving this office */
    for (int k = 1; k <= n; k++) {
        const int i = ((cur + d * k) % n + n) % n;
        const int pi = ab_wui_pet_index(ab_wui_patio_door(i));
        if (pi >= 0) { s_idx_ag = pi; ESP_UTILS_LOGI("AbWorld office %s -> door %d of %d", d > 0 ? "next" : "prev", i + 1, n); break; }
    }
    s_off_i = 0;
    ab_sfx_play(AB_SFX_TICK);
    paint();
    ab_wui_office_slide(d);
}
static void world_tap(int x, int y)
{
    int arg = -1;
    const ab_wui_act_t a = ab_wui_tap(x, y, &arg);
    switch (a) {
    case AB_WUI_ACT_OPEN_OFFICE:
        if (arg < 0) { ab_sfx_play(AB_SFX_ERROR); return; }
        s_idx_ag = arg; s_from_patio = true; s_off_i = 0; s_level = OFFICE; ab_sfx_play(AB_SFX_CONFIRM); paint(); return;
    case AB_WUI_ACT_PREV: office_cycle(-1); return;
    case AB_WUI_ACT_NEXT: office_cycle(+1); return;
    case AB_WUI_ACT_STATS: ab_sfx_play(AB_SFX_TICK); ab_wui_office_stats_toggle(); return;
    case AB_WUI_ACT_AGENT:
        if (s_level == POKEPET) { if (arg >= 0 && arg < ab_pets_count()) { s_pp.skin = arg; ab_sfx_play(AB_SFX_TICK); pp_refresh(); } return; }
        agent_talk(); return;
#ifdef AB_PATIO_FEED
    case AB_WUI_ACT_DM: s_level = CHAT; paint(); return;
#endif
    case AB_WUI_ACT_TALK: agent_talk(); return;
    case AB_WUI_ACT_APPROVE: show_approve(); return;
    case AB_WUI_ACT_FEED_ALL: {
        if (!s_care_ready) { return; }
        const int n = ab_pets_count() < kCareMax ? ab_pets_count() : kCareMax;
        const uint32_t now_s = pp_now_sec();
        const uint32_t rem = ab_pp_feed_all_remaining(now_s, s_feed_all_at);
        char msg[72];
        if (rem > 0) {
            const uint32_t mins = (rem + 59u) / 60u;
            snprintf(msg, sizeof(msg), (language() == LANG_EN) ? "Wait %u min" : "Espera %u min", (unsigned)mins);
            ab_sfx_play(AB_SFX_ERROR);
            ab_wui_patio_feed_fx(0, msg);
            return;
        }
        const ab_pp_feed_all_result_t r = ab_pp_feed_all(s_care, s_care_prog, n, &s_feed_all_at, now_s);
        if (r.fed > 0) {
            s_care_dirty_mask |= r.fed_mask;
            sys::ext_set_int("pp_all_at", (int32_t)s_feed_all_at);
            ab_sfx_play(AB_SFX_CONFIRM);
            if (r.asleep > 0) {
                if ((language() == LANG_EN)) { snprintf(msg, sizeof(msg), "%d fed · %d full · %d sleep", r.fed, r.full, r.asleep); }
                else { snprintf(msg, sizeof(msg), "%d comieron · %d llenos · %d dorm.", r.fed, r.full, r.asleep); }
            } else if (r.full > 0) {
                if ((language() == LANG_EN)) { snprintf(msg, sizeof(msg), "%d fed · %d full", r.fed, r.full); }
                else { snprintf(msg, sizeof(msg), "%d comieron · %d llenos", r.fed, r.full); }
            } else {
                if ((language() == LANG_EN)) { snprintf(msg, sizeof(msg), "%d pets fed!", r.fed); }
                else { snprintf(msg, sizeof(msg), "¡%d comieron!", r.fed); }
            }
        } else {
            ab_sfx_play(AB_SFX_TICK);
            snprintf(msg, sizeof(msg), (language() == LANG_EN) ? "All full or sleeping" : "Todos llenos o dormidos");
        }
        ESP_UTILS_LOGI("AbWorld feed_all: fed=%d full=%d asleep=%d xp=%u", r.fed, r.full, r.asleep, (unsigned)r.xp_total);
        ab_wui_patio_feed_fx(r.fed_mask, msg);
        return;
    }
    case AB_WUI_ACT_FEED: case AB_WUI_ACT_PLAY: case AB_WUI_ACT_NAP: case AB_WUI_ACT_CARESS: case AB_WUI_ACT_TIDY: {
        ab_pokepet_t *c = s_level == OFFICE ? care_of(s_idx_ag) : (s_level == POKEPET ? &s_pp : nullptr);
        ab_pp_progress_t *pr = s_level == OFFICE ? prog_of(s_idx_ag) : nullptr;
        if (!c) { ab_sfx_play(AB_SFX_APPROVE); return; }
        bool ok = false;
        if (a == AB_WUI_ACT_FEED) {
            ok = ab_pp_feed(c); ab_sfx_play(ok ? AB_SFX_CONFIRM : AB_SFX_ERROR);
            if (ok) { ab_wui_trigger_eat(); if (pr) { ab_pp_xp_add(pr, AB_PP_XP_FEED); } }
        } else if (a == AB_WUI_ACT_PLAY) {
            ok = ab_pp_play(c); ab_sfx_play(ok ? AB_SFX_APPROVE : AB_SFX_ERROR);
            if (ok && pr) { ab_pp_xp_add(pr, AB_PP_XP_PLAY); }
        } else if (a == AB_WUI_ACT_NAP) {
            ok = ab_pp_nap(c, !c->asleep); ab_sfx_play(ok ? AB_SFX_TICK : AB_SFX_ERROR);
        } else if (a == AB_WUI_ACT_TIDY) {
            ok = ab_pp_tidy(c); ab_sfx_play(ok ? AB_SFX_CONFIRM : AB_SFX_ERROR);
            if (ok && pr) { ab_pp_xp_add(pr, AB_PP_XP_ORDER); }
        } else {
            ok = ab_pp_caress(c);
            if (ok) { ab_sfx_play(AB_SFX_APPROVE); if (pr) { ab_pp_xp_caress(pr, lv_tick_get()); } }
        }
        if (ok && s_level == OFFICE && s_idx_ag >= 0 && s_idx_ag < 32) { s_care_dirty_mask |= (1u << (unsigned)s_idx_ag); }
        ESP_UTILS_LOGI("AbWorld care %d act %d -> %s (food %d mood %d energy %d order %d%s)", s_level == OFFICE ? s_idx_ag : -1, (int)a,
                       ok ? "ok" : "refused", ab_pp_pct(c->food), ab_pp_pct(c->mood), ab_pp_pct(c->energy), ab_pp_pct(c->order), c->asleep ? " asleep" : "");
        if (s_level == OFFICE) { care_refresh(); } else { pp_refresh(); }
        return;
    }
    default: return;
    }
}
#endif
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
#endif
void open()
{
    if (approve_visible()) { return; }
#if AB_AGENT_OFFICE
    if (s_level == OFFICE) { office_tap(); return; }
#endif
#if AB_V6_FLOW
    if (s_level == SOON || s_level == HUB) { back(); return; }
#endif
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
#if AB_AGENT_OFFICE
#if AB_V6_FLOW
        s_from_patio = false;
#endif
        s_off_i = 0; s_level = OFFICE; ab_sfx_play(AB_SFX_CONFIRM); paint(); return;
#else
        const ab_pet_t *pet = ab_pet(s_idx_ag);
        if (pet && pet->id && !strcmp(pet->id, voice::home_agent())) { voice::start(voice::FROM_RING); return; }   /* xiaozhi talks */
        s_level = CARD; ab_sfx_play(AB_SFX_CONFIRM); paint(); return;
#endif
    }
#if AB_V6_FLOW
    int n;
    const Stop *menu = menu_stops(&n);
    if (!menu) { return; }
    const Stop &item = menu[index()];
    switch (item.act) {
#else
    switch (kMain[s_idx_main].act) {
#endif
    case A_SETTINGS: ab_sfx_play(AB_SFX_APP_SETTINGS); start_app(SettingsApp::requestInstance()); break;
#if AB_V6_FLOW
    case A_CLOCK: enter(CLOCKS); break;                           /* 0.5.9-e: Reloj + Alarma */
    case A_CLOCK_VIEW: lock::show_screen(sys::LOCK_ANALOG); break; /* same screens as the lock carousel */
    case A_ALARM: ab_sfx_play(AB_SFX_CATEGORY); alarm::open(); break;
#else
    case A_CLOCK: lock::show_screen(sys::LOCK_ANALOG); break;     /* same screens as the lock carousel */
#endif
    case A_USAGE: uso::open(); break;   /* 0.5.9-d: the Uso app (sheet 15); the lock carousel keeps its Uso view */
    case A_AGENTS: s_level = AGENTS; ab_sfx_play(AB_SFX_APP_AGENTS); paint(); break;
    case A_FACES: s_level = STYLES; s_idx_st = sys::face_style() < style_count() ? sys::face_style() : 0; ab_sfx_play(AB_SFX_APP_FACES); paint(); break;
    case A_MUSIC: ab_sfx_play(AB_SFX_APP_MUSIC); music::open(); break;
    case A_ESCUCHAR: ab_sfx_play(AB_SFX_APP_LISTEN); escuchar::open(); break;
#if AB_V6_FLOW
    case A_FOCUS: enter(FOCUS); break;
    case A_DESKTOP: enter(DESKTOP); break;
    case A_MCP: enter(MCP); break;
    case A_GAMES: enter(GAMES); break;
    case A_HUB: open_hub(); break;
    case A_PATIO: s_world_back = s_level; s_level = PATIO; ab_sfx_play(AB_SFX_CATEGORY); paint(); break;
    case A_DICE: dice::open(); break;
    case A_ECHO: game::open_echo(); break;
    case A_SPINNER: game::open_spinner(); break;
    case A_DRAGON: radar::open(); break;
    case A_CALC: calc::open(); break;
    case A_MANDO: mando::open(); break;
    case A_POKEPET: s_world_back = s_level; s_level = POKEPET; ab_sfx_play(AB_SFX_APP_GAMES); paint(); break;
    case A_DESK: {
        const int i = index();
        const int di = i > 6 ? i - 1 : i;   /* index 6 in kDesktop is Control remoto (A_MANDO) */
        const bool live = true;   /* 0.6.7-a: all 12 Desktop stops wired to real Mac Hub */
        ab_sfx_play(live ? AB_SFX_CONFIRM : AB_SFX_ERROR);
        desk::open(di);
        break;
    }
    case A_FOCUS_TIMER: ab_sfx_play(AB_SFX_APP_FOCUS); focus::open(focus::FOCUS); break;
    case A_BREATH: ab_sfx_play(AB_SFX_APP_FOCUS); focus::open(focus::BREATH); break;
    default: open_soon(item.name, item.glyph); break;
#else
    default: ab_sfx_play(AB_SFX_ERROR); toast(tr(T_R_SOON)); break;
#endif
    }
}

void back()
{
    if (approve_visible()) { hide_approve(); return; }
    if (s_level == CARD) { s_level = AGENTS; }
#if AB_V6_FLOW
    else if (s_level == CHAT) { s_level = OFFICE; }
    else if (s_level == OFFICE) { care_save(s_idx_ag); s_level = s_from_patio ? PATIO : AGENTS; }
    else if (s_level == PATIO || s_level == POKEPET) {
        if (s_level == POKEPET) { pp_save(); }
        s_level = s_world_back;
    }
#elif AB_AGENT_OFFICE
    else if (s_level == OFFICE) { s_level = AGENTS; }
#endif
#if AB_V6_FLOW
    else if (s_level == SOON || s_level == HUB) { s_level = s_back; }
    else if (is_submenu()) { s_level = MAIN; }
#endif
    else if (s_level == AGENTS || s_level == STYLES) { s_level = MAIN; }
    else { return; }
    ab_sfx_play(AB_SFX_BACK);
    paint();
}
void open_patio()
{
#if AB_V6_FLOW
    if (approve_visible()) { return; }
    if (!is_world()) { s_world_back = MAIN; }
    s_level = PATIO;
    ab_sfx_play(AB_SFX_CATEGORY);
    paint();
#endif
}
void refresh() { paint(); }
void home() { hide_approve(); s_level = MAIN; paint(); }
void reset()
{
#if AB_V6_FLOW
    for (auto &i : s_sub_idx) { i = 0; }
#endif
    hide_approve();
    s_level = MAIN;
    s_idx_main = 0;
    s_idx_ag = 0;
    paint();
}

void on_gesture(int dx, int dy, int dt_ms)
{
    if (!s_vis || approve_visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
#if AB_V6_FLOW
    if (is_world()) {
        if (dy >= kSwipeMin && ay > ax) { back(); }
        else if (ax >= kSwipeMin && ax > ay) { if (s_level != OFFICE && s_level != CHAT) { step(dx < 0 ? 1 : -1); } }
        else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { world_tap(s_p0.x, s_p0.y); }
        return;
    }
#endif
#if AB_AGENT_OFFICE
    if (s_level == OFFICE) {
        if (dy >= kSwipeMin && ay > ax) { back(); }
        else if (ax >= kSwipeMin && ax > ay) {
            const int n = s_off_i + (dx < 0 ? 1 : -1);
            if (n >= 0 && n < kOffN) { s_off_i = n; ab_sfx_play(AB_SFX_TICK); paint(); }
        } else if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { open(); }
        return;
    }
#endif
#if AB_V6_FLOW
    if (s_level == SOON || s_level == HUB) {
        if ((dy >= kSwipeMin && ay > ax) || (ax < kTapMax && ay < kTapMax && dt_ms < 700)) { back(); }
        return;
    }
#endif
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
#if AB_V6_FLOW
        s_bezel = s_bezel && (is_selector() || s_level == PATIO || s_level == POKEPET);
#elif AB_AGENT_OFFICE
        s_bezel = s_bezel && s_level != OFFICE;
#endif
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
    else {
#if AB_V6_FLOW
        if (s_level == CHAT) { ab_wui_hide(); }
#endif
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }
}

/* Home = no app in the foreground. Brookesia's own Home gesture / BOOT Home pause the app, so the ring comes back by itself. */
#if AB_V6_FLOW
static void gyro_poll()
{
    const uint32_t now = lv_tick_get();
    float dt = s_gyro_tick ? (float)lv_tick_elaps(s_gyro_tick) / 1000.0f : 0.05f;
    s_gyro_tick = now;
    const float bias = sys::gyro_bias_dps(), dead = sys::gyro_dead_dps();
    if (s_gnav.bias != bias || s_gnav.dead != dead) { ab_gyro_nav_init(&s_gnav, bias, dead); }
    if (dt <= 0.0f || dt > 0.25f) { dt = 0.05f; }
    /* 0.8.9.1: pause ring gyro navigation while any full-screen overlay/app is open. */
    const bool overlay_open = game::visible() || dice::visible() || calc::visible() || radar::visible()
        || mando::visible() || music::visible() || focus::visible() || uso::visible()
        || escuchar::visible() || alarm::visible() || ask::visible() || power::visible();
    const bool desk_gyro = desk::gyro_nav_allowed();
    const bool want = ab_gyro_nav_should_run(
        desk_gyro ? 1 : 0,
        desk::visible() ? 1 : 0,
        s_vis ? 1 : 0,
        (is_selector() || s_level == PATIO || s_level == POKEPET) ? 1 : 0,
        overlay_open ? 1 : 0,
        approve_visible() ? 1 : 0,
        lock::locked() ? 1 : 0,
        sys::gyro_enabled() ? 1 : 0,
        sys::gyro_nav() ? 1 : 0) != 0;
    float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
    const bool ok = want && ab_imu_ok() && ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz);
    const int steps = ab_gyro_nav_feed(&s_gnav, ax, ay, az, gz, dt, ok ? 1 : 0);
    const bool tick = sys::gyro_tick() || ab_sfx_enabled();
    if (steps != 0) { lv_display_trigger_activity(nullptr); }   /* 0.5.9-b: a turn of the body is activity (no dimming under the hand) */
    if (desk_gyro) {
        if (steps > 0) { for (int i = 0; i < steps; i++) { desk::step(+1); } }
        else if (steps < 0) { for (int i = 0; i < -steps; i++) { desk::step(-1); } }
        return;
    }
    if (steps > 0) { for (int i = 0; i < steps; i++) { step_ex(+1, tick); } }
    else if (steps < 0) { for (int i = 0; i < -steps; i++) { step_ex(-1, tick); } }
}
#endif
static void poll_cb(lv_timer_t *)
{
    set_visible(s_phone && s_phone->getManager().getActiveApp() == nullptr);
#if AB_V6_FLOW
    {   /* PokePET lives on in the background: one tick per second, asleep under the lock or at night */
        const uint32_t now = lv_tick_get();
        if (!s_pp_tick) { s_pp_tick = now; }
        const uint32_t el = lv_tick_diff(now, s_pp_tick);
        if (el >= 1000) {
            s_pp_tick = now;
            time_t t = time(nullptr); struct tm lt; localtime_r(&t, &lt);
            const int hr = lt.tm_year >= 124 ? lt.tm_hour : -1;
            ab_pp_tick(&s_pp, el, lock::locked(), hr);
            for (int i = 0; s_care_ready && i < kCareMax && i < ab_pets_count(); i++) { ab_pp_tick(&s_care[i], el, lock::locked(), hr); }
            if (s_vis && s_level == POKEPET) { pp_refresh(); }
            if (s_vis && s_level == OFFICE) { care_refresh(); }
            care_flush_one();
            if (lv_tick_diff(now, s_pp_saved_at) >= 600000) {
                pp_save();
                for (int i = 0; s_care_ready && i < kCareMax && i < ab_pets_count(); i++) { care_save(i); }
            }
        }
    }
    gyro_poll();
    if (const ab_hub_ops_t *ho = ab_hub_ops(); ho && ho->voice_poll) {
        char url[96], aid[24], anm[32];
        if (ho->voice_poll(url, sizeof url, aid, sizeof aid, anm, sizeof anm)) {
            if (url[0]) { ab_xz_set_hub_gateway(url); }
            if (aid[0]) { voice::set_agent(aid, anm[0] ? anm : aid); }
        }
    }
#endif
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
        ab_sfx_play(AB_SFX_APPROVE);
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

#if AB_V6_FLOW
void set_approval_pending(bool pending)
{
    s_approval_pending = pending;
    if (!pending && approve_visible()) { hide_approve(); }
    if (s_ap_btn) { paint(); }
}
#endif
void hide_approve()
{
#if AB_V6_FLOW
    if (approve_visible()) { s_approval_pending = false; }
    if (s_ap_btn) { lv_obj_add_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN); }
#endif
    if (!s_ap_root) { return; }
    if (s_ap_tm) { lv_timer_delete(s_ap_tm); s_ap_tm = nullptr; }
    lv_obj_add_flag(s_ap_root, LV_OBJ_FLAG_HIDDEN);
}
void show_approve()
{
    if (!s_root) { return; }
    if (!s_ap_root) { make_approve(); }
    hide_approve();
#if AB_V6_FLOW
    s_approval_pending = true;
#endif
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
#if AB_V6_FLOW
    ab_gyro_nav_init(&s_gnav, sys::gyro_bias_dps(), sys::gyro_dead_dps());
#endif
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

#if AB_V6_FLOW
    s_ap_btn = lv_button_create(s_root);
    lv_obj_add_flag(s_ap_btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(s_ap_btn, 44, 44);
    lv_obj_set_style_radius(s_ap_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ap_btn, lv_color_hex(0x1A2230), 0);
    lv_obj_set_style_shadow_width(s_ap_btn, 0, 0);
    lv_obj_set_pos(s_ap_btn, 378, 86);
    lv_obj_t *ap_sym = txt(s_ap_btn, LV_SYMBOL_OK, &lv_font_montserrat_22, 0x2EE6A6);
    lv_obj_center(ap_sym);
    lv_obj_add_event_cb(s_ap_btn, [](lv_event_t *) { show_approve(); }, LV_EVENT_CLICKED, nullptr);
#endif
    /* agent card: the pet big, its name, what is still missing (connecting each agent is phase 3) */
    s_card = box(s_root, 466, 466, 0x000000, 0);
    s_card_img = image(s_card);
    lv_obj_align(s_card_img, LV_ALIGN_CENTER, 0, -40);
    s_card_name = txt(s_card, "", &ab_font_hanken_30, 0xFFFFFF);
    lv_obj_align(s_card_name, LV_ALIGN_TOP_MID, 0, 318);
    s_card_st = txt(s_card, "", &ab_font_hanken_16, 0x9CA3AF);
    lv_obj_align(s_card_st, LV_ALIGN_TOP_MID, 0, 360);
    s_card_h = txt(s_card, "", &ab_font_hanken_14, 0x6B7280);
#if AB_V6_FLOW || AB_AGENT_OFFICE
    lv_obj_set_width(s_card_st, 320);
    lv_label_set_long_mode(s_card_st, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_card_st, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 400);
#else
    lv_obj_align(s_card_h, LV_ALIGN_TOP_MID, 0, 388);
#endif
#if AB_AGENT_OFFICE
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
#endif
    lv_obj_add_flag(s_card, LV_OBJ_FLAG_HIDDEN);
#if AB_V6_FLOW
    ab_wui_init(s_root);   /* last child: covers the ring when a world screen is up; never clickable, the ring routes input */
    ab_pp_init(&s_pp, ab_pet_mine());
    ab_pp_unpack(&s_pp, (uint32_t)sys::ext_int("pokepet", 0));   /* 0.6.0-d: the pet survives reboots (food/energy/mood/skin) */
    if (s_pp.skin < 0 || s_pp.skin >= ab_pets_count()) { s_pp.skin = ab_pet_mine(); }
    care_init();
#endif

    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_vis = false;
#if AB_V6_FLOW
    s_poll = lv_timer_create(poll_cb, 50, nullptr);
#else
    s_poll = lv_timer_create(poll_cb, 100, nullptr);
#endif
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
