/* ai-buddy world screens (see ab_world_ui.h). Geometry measured on the contact sheets: sheet 10 (office screen, «8. Patio»),
 * sheet 11 (offices_sheet v5, 120x120 offices drawn 4x, patio 240x160 drawn 3x), sheet 18 entry 9 (PokePET). The pictures are
 * upscaled by integer nearest neighbour into one 466x466 RGB565 view buffer (PSRAM), so pixels stay square and crisp. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ab_world_ui.h"
#include "ab_world.h"
#include "ab_pets.h"
#include "ab_sys_c.h"
#include "ab_auto_face.h"
#include "ab_lockface.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#ifdef AB_PATIO_FEED
#include "ab_patio_feed.h"
const char *ab_i18n_patio_needs_c(void);   /* Phase C: "N te necesitan" / "N need you" */
#endif
void lv_image_cache_drop(const void *src);   /* lv_image_cache.h is not part of lvgl.h for C units */

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)

#define S 466
#define C 233
static const uint32_t kAmber = 0xFFB020, kTrack = 0x2A2B30;

static lv_obj_t *s_root, *s_view, *s_title, *s_hint;
static lv_image_dsc_t s_view_dsc;
static uint16_t *s_vbuf, *s_wbg, *s_wbuf, *s_obuf;
static ab_wui_scene_t s_scene;
static uint32_t s_acc = 0x2EE6A6;
static lv_timer_t *s_anim;
/* patio */
static int s_sel, s_ox, s_ox_target;
/* 0.6.0-d (Ignacio t426u): on the lock/home Patio page the camera drifts by itself (no manual pan: left/right swipes always
 * page). Phase in radians, advanced by frame time (clamped) so a pause/resume never jumps. */
static bool s_drift; static float s_drift_ph; static uint32_t s_drift_last;
#define DRIFT_PERIOD_MS 48000.0f
static lv_obj_t *s_door_hl, *s_door_chip, *s_door_chip_l, *s_pet_ring, *s_bubble, *s_bubble_l, *s_bubble_tip;
/* 0.8.8: Patio collective feed-all button (2-tap confirm) + summary toast + collective animation */
static lv_obj_t *s_feed_btn, *s_feed_btn_l, *s_patio_toast;
static bool s_feed_confirm;
static uint32_t s_feed_confirm_at, s_feed_all_start, s_feed_all_mask, s_patio_toast_until;
/* 0.8.8: PokePET v2 office tidy chip, level/XP pill+bar, eating animation & procedural crumbs */
static lv_obj_t *s_pp_tidy, *s_pp_lvl, *s_pp_xp_bg, *s_pp_xp_fill;
static lv_obj_t *s_eat_morsel, *s_eat_crumb[3], *s_eat_pop;
static uint32_t s_eat_start;
static ab_pet_expr_t s_off_expr = AB_PEX_REST, s_pp_expr = AB_PEX_REST;
static uint32_t s_off_lvl = 1, s_off_xp = 0;
/* 0.9.3: 4-tab Agent Office mode bar (Hablar · Encargos · Uso · Aprobar) + panel card */
static ab_office_tab_t s_off_tab = AB_OFF_TAB_HABLAR;
static lv_obj_t *s_tab_btn[AB_OFF_TAB_COUNT], *s_tab_lbl[AB_OFF_TAB_COUNT];
static lv_obj_t *s_tab_card, *s_tab_title, *s_tab_body, *s_tab_bar_bg, *s_tab_bar_fill;
static lv_obj_t *s_tab_apr_ok, *s_tab_apr_no;
static char s_tab_apr_id[48];
#ifdef AB_PATIO_FEED
/* Phase C: "needs you" chip (patio, under the title) and the office status dot / unread-DM badge */
static lv_obj_t *s_needs, *s_off_dot, *s_off_dm, *s_off_dml;
static lv_obj_t *s_needs_l;
static ab_patio_feed_t s_feed_view;
static uint32_t s_feed_view_gen;
/* Latest feed for the world layer: re-snaps only when the poller fetched new data. */
static const ab_patio_feed_t *patio_feed_view(void)
{
    const uint32_t g = ab_patio_feed_generation();
    if (g != s_feed_view_gen && ab_patio_feed_snapshot(&s_feed_view)) { s_feed_view_gen = g; }
    return s_feed_view.valid ? &s_feed_view : NULL;
}
#endif
/* A small filled disc with a dark rim in the RGB565 world buffer (Patio status dot / DM badge / feed FX). */
static void patio_disc(uint16_t *w, int cx, int cy, int r, uint32_t rgb)
{
    const uint16_t fill = (uint16_t)(((rgb >> 19) & 31) << 11 | ((rgb >> 10) & 63) << 5 | ((rgb >> 3) & 31));
    const uint16_t rim = (uint16_t)(fill >> 2);
    for (int dy = -r - 1; dy <= r + 1; dy++) {
        int y = cy + dy;
        if (y < 0 || y >= AB_PATIO_H) { continue; }
        for (int dx = -r - 1; dx <= r + 1; dx++) {
            int x = cx + dx;
            if (x < 0 || x >= AB_PATIO_W) { continue; }
            const int d2 = dx * dx + dy * dy;
            if (d2 <= r * r) { w[y * AB_PATIO_W + x] = fill; }
            else if (d2 <= (r + 1) * (r + 1)) { w[y * AB_PATIO_W + x] = rim; }
        }
    }
}
static void hide(lv_obj_t *o, bool h);
#ifdef AB_PATIO_FEED
static void patio_needs_paint(void)
{
    const ab_patio_feed_t *fv = patio_feed_view();
    if (fv && fv->needs_owner_total > 0) {
        lv_label_set_text_fmt(s_needs_l, ab_i18n_patio_needs_c(), fv->needs_owner_total > 99 ? 99 : fv->needs_owner_total);
        hide(s_needs, false);
        lv_obj_update_layout(s_needs);
        lv_obj_set_pos(s_needs, C - lv_obj_get_width(s_needs) / 2, 105 - lv_obj_get_height(s_needs) / 2);
    } else {
        hide(s_needs, true);
    }
}
static void office_feed_paint(int idx)
{
    const ab_patio_feed_t *fv = patio_feed_view();
    const ab_pet_t *p = ab_pet(idx);
    int fi = fv && p ? ab_patio_feed_find_pet(fv, p->id) : -1;
    if (fi >= 0) {
        const ab_patio_agent_t *ag = &fv->agents[fi];
        lv_obj_set_style_bg_color(s_off_dot, lv_color_hex(ab_patio_status_rgb(ag->status)), 0);
        hide(s_off_dot, false);
        if (ag->unread_dms_owner > 0) {
            lv_label_set_text_fmt(s_off_dml, "%d", ag->unread_dms_owner > 99 ? 99 : ag->unread_dms_owner);
            hide(s_off_dm, false);
        } else {
            hide(s_off_dm, true);
        }
    } else {
        hide(s_off_dot, true);
        hide(s_off_dm, true);
    }
}
#endif
static const char *s_door_fmt = "%d";
static char s_hint_fmt[48];
/* office */
static lv_obj_t *s_arrow[2];   /* 0.6.0-b: previous / next office */
static lv_obj_t *s_off_pet, *s_off_shadow, *s_off_arc, *s_sub, *s_badge, *s_btn[4], *s_btn_l[4], *s_stat_l[4];
static lv_image_dsc_t s_off_dsc;
static int s_off_idx = -1, s_off_stats[4];
static bool s_stats_on;
/* pokepet */
static lv_obj_t *s_pp_pet, *s_pp_arc, *s_pp_status, *s_pp_name, *s_pp_chip[4], *s_pp_chip_img[4], *s_pp_bowl, *s_pp_z, *s_pp_ball, *s_pp_moon, *s_pp_moon_cut;
static lv_image_dsc_t s_pp_dsc, s_pp_chip_dsc[4];
static ab_pokepet_t *s_pp;
static int s_pp_skin_drawn = -1, s_pp_chip_first = -1;

static void *big_alloc(size_t n)
{
#ifdef ESP_PLATFORM
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : NULL;
#else
    return malloc(n);
#endif
}

static lv_obj_t *mk_box(lv_obj_t *p, int w, int h, uint32_t c, int r)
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
static lv_obj_t *mk_label(lv_obj_t *p, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, "");
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}
/* a pill: label with its own background (sheet 10 title pills) */
static lv_obj_t *mk_pill(lv_obj_t *p, uint32_t bg, lv_opa_t opa, uint32_t fg, uint32_t border)
{
    lv_obj_t *l = mk_label(p, &ab_font_hanken_14, fg);
    lv_obj_set_style_bg_color(l, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(l, opa, 0);
    lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(l, 14, 0);
    lv_obj_set_style_pad_ver(l, 6, 0);
    if (border) { lv_obj_set_style_border_color(l, lv_color_hex(border), 0); lv_obj_set_style_border_width(l, 2, 0); }
    return l;
}
/* stat arcs without lv_arc (CONFIG_LV_USE_ARC=n since 0.5.5): one full-screen object per scene, lv_draw_arc in DRAW_MAIN */
typedef struct { int16_t a0, a1; uint32_t c; int val; } arcseg_t;
typedef struct { int radius, width, n; arcseg_t seg[4]; } arcset_t;
static arcset_t s_off_arcs = {221, 9, 4, {{203, 228, 0xFFB124, 0}, {238, 263, 0xFF508F, 0}, {273, 298, 0x5CF08A, 0}, {308, 333, 0x7FD8FF, 0}}};
static arcset_t s_pp_arcs = {221, 8, 2, {{229, 268, 0xFFB124, 0}, {272, 311, 0x5CF08A, 0}}};
static void arcs_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    const arcset_t *set = (const arcset_t *)lv_obj_get_user_data(o);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = (a.x1 + a.x2 + 1) / 2; d.center.y = (a.y1 + a.y2 + 1) / 2;
    d.radius = (uint16_t)set->radius; d.width = set->width; d.rounded = 1;
    for (int i = 0; i < set->n; i++) {
        const arcseg_t *g = &set->seg[i];
        d.color = lv_color_hex(kTrack); d.start_angle = g->a0; d.end_angle = g->a1; lv_draw_arc(layer, &d);
        if (g->val > 0) { d.color = lv_color_hex(g->c); d.end_angle = g->a0 + (g->a1 - g->a0) * (g->val > 100 ? 100 : g->val) / 100; lv_draw_arc(layer, &d); }
    }
}
static lv_obj_t *mk_arcs(lv_obj_t *p, arcset_t *set)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, S, S);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_user_data(o, set);
    lv_obj_add_event_cb(o, arcs_draw, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}
static lv_obj_t *mk_image(lv_obj_t *p)
{
    lv_obj_t *i = lv_image_create(p);
    lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    return i;
}
static void hide(lv_obj_t *o, bool h) { if (h) { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); } }
static void set_pet_ex(lv_obj_t *img, int idx, ab_pet_expr_t ex, int scale, int max_px, lv_image_dsc_t *dsc)
{
    if (ab_pet_render_ex(idx, ex, scale, max_px, dsc)) { lv_image_cache_drop(dsc); lv_image_set_src(img, dsc); lv_obj_invalidate(img); }
}
static void set_pet(lv_obj_t *img, int idx, int scale, int max_px, lv_image_dsc_t *dsc)
{
    set_pet_ex(img, idx, AB_PEX_REST, scale, max_px, dsc);
}

int ab_wui_pet_index(const char *id)
{
    if (!id) { return -1; }
    for (int i = 0; i < ab_pets_count(); i++) {
        const ab_pet_t *p = ab_pet(i);
        if (!p || !p->id) { continue; }
        if (!strcmp(p->id, id)) { return i; }
        if (!strcmp(id, "theveller") && !strcmp(p->id, "mascota")) { return i; }
        if (!strcmp(id, "mascota") && !strcmp(p->id, "theveller")) { return i; }
    }
    return -1;
}
const char *ab_wui_patio_door(int i)
{
    const ab_world_pack_t *pk = ab_world_pack();
    return pk && i >= 0 && i < pk->n_doors ? pk->doors[i] : NULL;
}
static int door_n(void) { const ab_world_pack_t *pk = ab_world_pack(); return pk ? pk->n_doors : 0; }
static int bot_of(const char *id)
{
    const ab_world_pack_t *pk = ab_world_pack();
    if (!pk || !id) { return -1; }
    for (int i = 0; i < pk->n_bots; i++) { if (!strcmp(pk->bots[i].id, id)) { return i; } }
    return -1;
}

/* ---- view buffer (0.7.0: division-free row-cached upscaler for 30+ FPS Patio) ---- */
static void view_fill(uint16_t c) { for (int i = 0; i < S * S; i++) { s_vbuf[i] = c; } }
static void view_up(const uint16_t *src, int sw, int sh, int k, int ox, int crop)
{
    uint16_t line[S];
    int last_sy = -1;
    const int k_max = sw - 1;
    for (int y = 0; y < S; y++) {
        int sy = (y + crop) / k;
        if (sy >= sh) { sy = sh - 1; }
        if (sy != last_sy) {
            last_sy = sy;
            const uint16_t *row = src + sy * sw;
            int sx = ox + (crop / k);
            int rem = k - (crop % k);
            uint16_t px = row[sx < 0 ? 0 : (sx > k_max ? k_max : sx)];
            int x = 0;
            while (x < S) {
                int run = rem;
                if (x + run > S) { run = S - x; }
                for (int r = 0; r < run; r++) { line[x++] = px; }
                sx++;
                px = row[sx < 0 ? 0 : (sx > k_max ? k_max : sx)];
                rem = k;
            }
        }
        memcpy(s_vbuf + y * S, line, sizeof(line));
    }
    lv_image_cache_drop(&s_view_dsc);
    lv_obj_invalidate(s_view);
}

/* ---- patio ---- */
static int to_sx(float wx) { return (int)lroundf((wx - s_ox) * 3.0f) - 7; }
static int to_sy(float wy) { return (int)lroundf(wy * 3.0f) - 7; }

typedef struct { int i, x, y; bool f; } bot_pos_t;
static int cmp_y(const void *a, const void *b) { return ((const bot_pos_t *)a)->y - ((const bot_pos_t *)b)->y; }

static void patio_draw(void)
{
    const ab_world_pack_t *pk = ab_world_pack();
    if (!pk || !s_wbg) { view_fill(0x2124); return; }
    const uint32_t ms = lv_tick_get();
    memcpy(s_wbuf, s_wbg, AB_PATIO_W * AB_PATIO_H * 2);
    bot_pos_t b[24]; int n = pk->n_bots < 24 ? pk->n_bots : 24;
    for (int i = 0; i < n; i++) { b[i].i = i; ab_world_bot_at(i, ms, &b[i].x, &b[i].y, &b[i].f); }
    qsort(b, n, sizeof(b[0]), cmp_y);
    const uint32_t fx_el = s_feed_all_start ? lv_tick_diff(ms, s_feed_all_start) : 99999u;
    if (s_feed_all_start && fx_el >= 1800u) { s_feed_all_start = 0; s_feed_all_mask = 0; }
    for (int i = 0; i < n; i++) {
        const int pi = ab_wui_pet_index(pk->bots[b[i].i].id);
        int hop = 0;
        const bool fed_fx = s_feed_all_start && pi >= 0 && pi < 32 && ((s_feed_all_mask >> (unsigned)pi) & 1u);
        if (fed_fx) {
            const uint32_t st = (uint32_t)(i * 40);
            if (fx_el > st && fx_el < st + 1300u) {
                const uint32_t t = fx_el - st;
                if ((t >= 200u && t < 420u) || (t >= 520u && t < 740u) || (t >= 850u && t < 1100u)) { hop = -3; }
            }
        }
        ab_world_blit_pet(s_wbuf, pi, b[i].x, b[i].y + hop, b[i].f);
        if (fed_fx) {
            const uint32_t st = (uint32_t)(i * 40);
            if (fx_el > st + 150u && fx_el < st + 750u) {
                patio_disc(s_wbuf, b[i].x + (b[i].f ? -8 : 8), b[i].y - 4, 1, 0xFFB124); /* golden food morsel */
            }
            if (fx_el > st + 650u && fx_el < st + 1350u) {
                const int lift = (int)((fx_el - st - 650u) / 80u);
                patio_disc(s_wbuf, b[i].x, b[i].y - 24 - lift, 2, 0xFF508F); /* rising heart */
            }
        }
    }
#ifdef AB_PATIO_FEED
    /* Phase C: agent status dots and unread-DM badges above the bots (only when a feed snapshot exists) */
    const ab_patio_feed_t *fv = patio_feed_view();
    if (fv) {
        for (int i = 0; i < n; i++) {
            const int pi = ab_wui_pet_index(pk->bots[b[i].i].id);
            const int fi = ab_patio_feed_find_pet(fv, pi >= 0 ? pk->bots[b[i].i].id : NULL);
            if (fi < 0) { continue; }
            const ab_patio_agent_t *ag = &fv->agents[fi];
            const int hx = b[i].x, hy = b[i].y - 27;   /* head line */
            patio_disc(s_wbuf, hx, hy, 2, ab_patio_status_rgb(ag->status));
            if (ag->unread_dms_owner > 0) {
                patio_disc(s_wbuf, hx + 7, hy, 2, 0xFFFFFF);   /* white disc, dark rim: unread DM */
            }
        }
    }
#endif
    view_up(s_wbuf, AB_PATIO_W, AB_PATIO_H, 3, s_ox, 7);
    /* selection: door outline + chip, the agent's bot with its accent ring and name bubble */
    const float dx = AB_PATIO_DOOR_X(s_sel);
    lv_obj_set_pos(s_door_hl, to_sx(dx) - 6, to_sy(34) - 6);
    lv_label_set_text_fmt(s_door_chip_l, s_door_fmt, s_sel + 1);
    lv_obj_update_layout(s_door_chip);
    const int cw = lv_obj_get_width(s_door_chip);
    int cx = to_sx(dx) - 10 - cw; if (cx < 40) { cx = to_sx(dx) + 40; }
    lv_obj_set_pos(s_door_chip, cx, to_sy(34) + 8);
    const int bi = bot_of(ab_wui_patio_door(s_sel));
    if (bi >= 0) {
        int x, y; bool f; ab_world_bot_at(bi, ms, &x, &y, &f);
        const int px = to_sx((float)x), py = to_sy((float)y);
        lv_obj_set_pos(s_pet_ring, px - 30, py - 6);
        const ab_pet_t *p = ab_pet(ab_wui_pet_index(pk->bots[bi].id));
        lv_label_set_text(s_bubble_l, p && p->name ? p->name : "");
        lv_obj_update_layout(s_bubble);
        const int bw = lv_obj_get_width(s_bubble), bh = lv_obj_get_height(s_bubble);
        lv_obj_set_pos(s_bubble, px - bw / 2, py - 66 - bh);
        lv_obj_set_pos(s_bubble_tip, px - 5, py - 66);
        const bool vis = px > 20 && px < S - 20;
        hide(s_pet_ring, !vis); hide(s_bubble, !vis); hide(s_bubble_tip, !vis);
    } else { hide(s_pet_ring, true); hide(s_bubble, true); hide(s_bubble_tip, true); }
    if (s_feed_confirm && lv_tick_diff(ms, s_feed_confirm_at) >= 4000u) {
        s_feed_confirm = false;
        lv_label_set_text(s_feed_btn_l, "Dar comida");
        lv_obj_set_style_bg_color(s_feed_btn, lv_color_hex(0x131922), 0);
        lv_obj_set_style_text_color(s_feed_btn_l, lv_color_hex(0xFFFFFF), 0);
    }
    if (s_patio_toast_until && (int32_t)lv_tick_diff(ms, s_patio_toast_until) >= 0) {
        s_patio_toast_until = 0;
        hide(s_patio_toast, true);
    }
    hide(s_feed_btn, s_drift || s_scene != AB_WUI_PATIO);
    if (s_drift) { hide(s_door_hl, true); hide(s_door_chip, true); hide(s_pet_ring, true); hide(s_bubble, true); hide(s_bubble_tip, true); hide(s_patio_toast, true); }
}

#ifdef AB_PATIO_FEED
/* The ring still receives chip taps. Only the thread captures vertical drags.
 * Its 352 px width fits even at y=108, the narrowest point of this band. */
static lv_obj_t *s_chat, *s_chat_entry, *s_chat_name, *s_chat_dot, *s_health, *s_thread, *s_empty, *s_tts_btn, *s_tts_spk, *s_tts_stop;
static lv_obj_t *s_reply[6], *s_reply_l[6], *s_bubbles[AB_PATIO_DM_LIMIT];
static const char *const replies[] = {"Voz", "Status?", "Next", "OK", "Ping", "Refresh"};
static const char *s_agent;
static ab_patio_dm_t *s_dm;
static uint32_t s_revision, s_chat_tick, s_rejected;
static bool s_first, s_auto_tts_pending;
static char s_last_tts_msg_id[AB_PATIO_DM_ID_MAX];
static char s_latest_agent_msg_id[AB_PATIO_DM_ID_MAX];

/* 0.9.4: procedural speech-bubble glyph (rounded body, tail, three dots) built from LVGL boxes. No bitmap arrays. */
static void bubble_icon(lv_obj_t *parent, uint32_t rgb, int x, int y)
{
    lv_obj_t *body = mk_box(parent, 18, 13, rgb, 5);
    lv_obj_set_pos(body, x, y);
    lv_obj_t *tail = mk_box(parent, 5, 5, rgb, 1);
    lv_obj_set_pos(tail, x + 3, y + 10);
    for (int k = 0; k < 3; k++) {
        lv_obj_t *dot = mk_box(body, 3, 3, 0x0B1412, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(dot, 3 + k * 5, 5);
    }
}

/* 0.9.4: the chat TTS button drew LV_SYMBOL_VOLUME_MAX / LV_SYMBOL_STOP with the Hanken 16 font, which has no
 * FontAwesome symbol glyphs, so it showed a blank box. Procedural speaker (play) and square (stop), no bitmaps. */
static lv_obj_t *tts_speaker_icon(lv_obj_t *parent, uint32_t rgb)
{
    lv_obj_t *box = mk_box(parent, 22, 16, rgb, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_center(box);
    lv_obj_t *base = mk_box(box, 4, 6, rgb, 1);
    lv_obj_set_pos(base, 1, 5);
    static const lv_point_precise_t kCone[] = {{5, 5}, {10, 1}, {10, 15}, {5, 11}, {5, 5}};
    static const lv_point_precise_t kWave1[] = {{13, 5}, {15, 8}, {13, 11}};
    static const lv_point_precise_t kWave2[] = {{17, 2}, {20, 8}, {17, 14}};
    const lv_point_precise_t *pts[] = {kCone, kWave1, kWave2};
    const uint32_t cnt[] = {5, 3, 3};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *l = lv_line_create(box);
        lv_line_set_points(l, pts[i], cnt[i]);
        lv_obj_set_style_line_width(l, 2, 0);
        lv_obj_set_style_line_color(l, lv_color_hex(rgb), 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
    return box;
}

static void chat_init(void)
{
    s_dm = big_alloc(sizeof *s_dm);
    s_chat_entry = mk_box(s_root, 70, 34, 0x103C34, 17);
    lv_obj_set_pos(s_chat_entry, 324, 144);
    lv_obj_set_width(s_chat_entry, 84);
    lv_obj_set_pos(s_chat_entry, 312, 144);
    lv_obj_t *label = mk_label(s_chat_entry, &ab_font_hanken_16, 0x74FAD1);
    lv_label_set_text(label, "Chat");
    lv_obj_align(label, LV_ALIGN_RIGHT_MID, -9, 0);
    bubble_icon(s_chat_entry, 0x74FAD1, 8, 11);   /* 0.9.4: chat / Beeper bubble glyph (was text only) */

    s_chat = mk_box(s_root, S, 390, 0, 0);
    lv_obj_set_pos(s_chat, 0, 40);
    s_chat_name = mk_label(s_chat, &ab_font_hanken_22, 0xFFFFFF);
    lv_obj_set_width(s_chat_name, 244);
    lv_label_set_long_mode(s_chat_name, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_chat_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_chat_name, LV_ALIGN_TOP_MID, 0, 8);
    s_tts_btn = mk_box(s_chat, 44, 32, 0x134E4A, 16);
    lv_obj_set_pos(s_tts_btn, 354, 8);
    s_tts_spk = tts_speaker_icon(s_tts_btn, 0x8FFFE0);
    s_tts_stop = mk_box(s_tts_btn, 11, 11, 0xFFFFFF, 2);
    lv_obj_center(s_tts_stop);
    hide(s_tts_stop, true);
    hide(s_tts_btn, true);
    s_chat_dot = mk_box(s_chat, 10, 10, kAmber, 5);
    s_health = mk_label(s_chat, &ab_font_hanken_16, 0xD1DEE7);
    lv_obj_align(s_health, LV_ALIGN_TOP_MID, 7, 40);
    s_thread = mk_box(s_chat, 352, 210, 0x070A0E, 14);
    lv_obj_set_pos(s_thread, 57, 68);
    lv_obj_add_flag(s_thread, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(s_thread, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_thread, LV_SCROLLBAR_MODE_ACTIVE);
    s_empty = mk_label(s_thread, &ab_font_hanken_16, 0xADBAC9);
    lv_obj_center(s_empty);
    for (int i = 0; i < AB_PATIO_DM_LIMIT; i++) {
        lv_obj_t *b = s_bubbles[i] = mk_label(s_thread, &ab_font_hanken_16, 0xFFFFFF);
        lv_obj_set_style_max_width(b, 284, 0);
        lv_obj_set_style_pad_hor(b, 13, 0);
        lv_obj_set_style_pad_ver(b, 8, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(b, 14, 0);
        lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
    }
    for (int i = 0; i < 6; i++) {
        int col = i % 3;
        uint32_t bg = i == 0 ? 0x134E4A : i == 5 ? 0x242B36 : 0x103C34;
        lv_obj_t *chip = s_reply[i] = mk_box(s_chat, 92, 31, bg, 16);
        lv_obj_set_pos(chip, 87 + 100 * col, 288 + 33 * (i / 3));
        label = s_reply_l[i] = mk_label(chip, &ab_font_hanken_16, i == 5 ? 0xDFE9F4 : 0x8FFFE0);
        lv_label_set_text(label, replies[i]);
        lv_obj_center(label);
    }
    label = mk_label(s_chat, &ab_font_hanken_14, 0xAEB9C9);
    lv_label_set_text(label, "Swipe down to go back");
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 364);
}

static void chat_paint(void)
{
    ab_patio_status_t st;
    s_chat_tick = lv_tick_get();
    if (!s_dm || !ab_patio_dm_snapshot(s_dm, &st) || strcmp(s_dm->agent, s_agent)) {
        return;
    }
    ab_patio_voice_status_t vst;
    ab_patio_voice_snapshot(&vst);
    ab_patio_tts_status_t tst;
    ab_patio_tts_get_status(&tst);
    bool tts_active = tst.state == AB_PATIO_TTS_FETCHING || tst.state == AB_PATIO_TTS_PLAYING;
    if (vst.state == AB_PATIO_VOICE_DONE) {
        s_auto_tts_pending = true;
    }
    /* Find latest agent message id for replay & auto-play */
    s_latest_agent_msg_id[0] = 0;
    for (int i = s_dm->n - 1; i >= 0; i--) {
        if (s_dm->msg[i].sender == AB_PATIO_DM_AGENT && s_dm->msg[i].id[0]) {
            snprintf(s_latest_agent_msg_id, sizeof s_latest_agent_msg_id, "%s", s_dm->msg[i].id);
            break;
        }
    }
    if (s_auto_tts_pending && s_latest_agent_msg_id[0] && strcmp(s_latest_agent_msg_id, s_last_tts_msg_id) != 0 && !s_dm->thinking) {
        snprintf(s_last_tts_msg_id, sizeof s_last_tts_msg_id, "%s", s_latest_agent_msg_id);
        s_auto_tts_pending = false;
        ab_patio_tts_request(s_agent, s_latest_agent_msg_id);
    }
    if (s_tts_btn && s_tts_spk && s_tts_stop) {
        bool show_tts = tts_active || s_latest_agent_msg_id[0] != 0;
        hide(s_tts_btn, !show_tts);
        lv_obj_set_style_bg_color(s_tts_btn, lv_color_hex(tts_active ? 0x991B1B : 0x134E4A), 0);
        hide(s_tts_spk, tts_active);    /* 0.9.4: speaker while idle, square while reading aloud */
        hide(s_tts_stop, !tts_active);
    }
    bool vrec = vst.state == AB_PATIO_VOICE_RECORDING;
    bool vup = vst.state == AB_PATIO_VOICE_UPLOADING;
    bool has_err = st.send_failed || s_dm->last_error[0] != 0 || vst.state == AB_PATIO_VOICE_ERROR;
    lv_obj_set_style_bg_color(s_reply[0], lv_color_hex(vrec ? 0x991B1B : vup ? 0x78350F : 0x134E4A), 0);
    if (vrec) {
        lv_label_set_text(s_reply_l[0], "Enviar");
        lv_label_set_text(s_reply_l[5], "Cancelar");
    } else {
        lv_label_set_text(s_reply_l[0], vup ? "Subiendo" : "Voz");
        lv_label_set_text(s_reply_l[5], "Refresh");
    }
    lv_label_set_text(s_reply_l[4], has_err ? "Retry" : "Ping");

    const char *health = ab_patio_health_name(st.health);
    if (st.dm_http == 404 && st.wifi && st.health != AB_PATIO_AUTH_ERROR) {
        health = "Unsupported";
    } else if (st.dm_http >= 400 && st.health == AB_PATIO_ONLINE) {
        health = "DM error";
    } else if (s_dm->stale && st.health == AB_PATIO_ONLINE) {
        health = "Stale";
    }
    char line[64];
    uint32_t dot_rgb = kAmber;
    if (vrec) {
        unsigned sec = (unsigned)(vst.elapsed_ms / 1000u);
        snprintf(line, sizeof line, "Grabando 0:%02u · %d%%", sec, vst.level);
        dot_rgb = 0xEF4444;
    } else if (vup) {
        snprintf(line, sizeof line, "Transcribiendo...");
        dot_rgb = kAmber;
    } else if (tst.state == AB_PATIO_TTS_FETCHING) {
        snprintf(line, sizeof line, "Preparando voz...");
        dot_rgb = kAmber;
    } else if (tst.state == AB_PATIO_TTS_PLAYING) {
        snprintf(line, sizeof line, "Hablando · Toca Stop");
        dot_rgb = 0x2EE6A6;
    } else if (vst.state == AB_PATIO_VOICE_ERROR && vst.error[0]) {
        snprintf(line, sizeof line, "Voz: %.24s", vst.error);
        dot_rgb = 0xEF4444;
    } else if (s_dm->thinking) {
        snprintf(line, sizeof line, "%.16s · Pensando...", s_dm->backend[0] ? s_dm->backend : "Agente");
        dot_rgb = kAmber;
    } else if (st.health == AB_PATIO_BACKOFF || st.health == AB_PATIO_WIFI_DOWN) {
        snprintf(line, sizeof line, "Offline · Abre AI Buddy");
        dot_rgb = 0x6B7280;
    } else {
        const char *delivery = s_rejected && lv_tick_elaps(s_rejected) < 1800 ? " / Not queued"
                               : st.queued                                    ? " / Queued"
                               : st.send_failed                               ? " / Failed"
                               : st.sent                                      ? " / Sent"
                                                                              : "";
        if (s_dm->backend[0] && !strcmp(health, "Online")) {
            snprintf(line, sizeof line, "%.16s%s%s", s_dm->backend,
                     (s_dm->has_reachable && !s_dm->reachable) ? " (off)" : "", delivery);
            dot_rgb = (!s_dm->has_reachable || s_dm->reachable) ? 0x2EE6A6 : 0x6B7280;
        } else {
            snprintf(line, sizeof line, "%s%s", health, delivery);
            dot_rgb = !strcmp(health, "Online") ? 0x2EE6A6 : kAmber;
        }
    }
    if (strcmp(line, lv_label_get_text(s_health))) {
        lv_label_set_text(s_health, line);
        lv_obj_update_layout(s_health);
        lv_obj_align_to(s_chat_dot, s_health, LV_ALIGN_OUT_LEFT_MID, -7, 0);
        lv_obj_set_style_bg_color(s_chat_dot, lv_color_hex(dot_rgb), 0);
    }
    if (!s_first && st.revision == s_revision) {
        return;
    }
    s_first = false;
    s_revision = st.revision;
    hide(s_empty, s_dm->n != 0);
    lv_label_set_text(s_empty, s_dm->valid ? "No messages yet" : "No messages loaded");
    int y = 6;
    lv_obj_scroll_to_y(s_thread, 0, LV_ANIM_OFF);
    for (int i = 0; i < AB_PATIO_DM_LIMIT; i++) {
        lv_obj_t *b = s_bubbles[i];
        hide(b, i >= s_dm->n);
        if (i >= s_dm->n) {
            lv_label_set_text(b, "");
            continue;
        }
        const ab_patio_dm_msg_t *m = &s_dm->msg[i];
        bool owner = m->sender == AB_PATIO_DM_OWNER;
        lv_label_set_text_fmt(b, "%s%s%s", m->via_voice ? "[Voz] " : "", m->body, m->truncated ? "..." : "");
        lv_obj_set_style_bg_color(b, lv_color_hex(owner ? 0x09604E : 0x243043), 0);
        lv_obj_update_layout(b);
        lv_obj_set_pos(b, owner ? 344 - lv_obj_get_width(b) : 8, y);
        y += lv_obj_get_height(b) + 6;
    }
    lv_obj_update_layout(s_thread);
    if (s_dm->n) {
        lv_obj_scroll_to_view(s_bubbles[s_dm->n - 1], LV_ANIM_OFF);
    }
}
#endif

static void anim_cb(lv_timer_t *t)
{
    (void)t;
    if (ab_energy_is_sleeping()) { s_drift_last = 0; return; }   /* 0.7.0: save battery while screen is dark/off */
#ifdef AB_PATIO_FEED
    if (s_scene == AB_WUI_CHAT && lv_tick_elaps(s_chat_tick) >= 250) { chat_paint(); }
    if (ab_patio_feed_generation() != s_feed_view_gen) {
        if (s_scene == AB_WUI_PATIO) { patio_needs_paint(); }
        if (s_scene == AB_WUI_OFFICE) { office_feed_paint(s_off_idx); }
    }
#endif
    if (s_scene == AB_WUI_PATIO && s_drift) {
        const uint32_t now = lv_tick_get();
        uint32_t el = s_drift_last ? lv_tick_diff(now, s_drift_last) : 0; if (el > 500) { el = 500; }
        s_drift_last = now;
        s_drift_ph += 6.2831853f * (float)el / DRIFT_PERIOD_MS;
        if (s_drift_ph > 6.2831853f) { s_drift_ph -= 6.2831853f; }
        const float mx = (float)(AB_PATIO_W - AB_PATIO_VIEW);
        s_ox = s_ox_target = (int)lroundf(mx * 0.5f * (1.0f - cosf(s_drift_ph)));   /* cosine ping-pong: eases at both ends */
        patio_draw();
    } else if (s_scene == AB_WUI_PATIO) {
        if (s_ox != s_ox_target) {   /* ease the pan: a third of the way per frame, at least one world px */
            int d = (s_ox_target - s_ox) / 3; if (!d) { d = s_ox_target > s_ox ? 1 : -1; }
            s_ox += d;
        }
        patio_draw();
    } else if ((s_scene == AB_WUI_POKEPET || s_scene == AB_WUI_OFFICE) && s_pp) {
        const uint32_t now = lv_tick_get();
        const bool of = s_scene == AB_WUI_OFFICE;
        const ab_pp_mood_t md = ab_pp_mood(s_pp);
        const bool asleep = s_pp->asleep;
        const bool played = md == AB_PP_PLAYED;
        const uint32_t eat_el = s_eat_start ? lv_tick_diff(now, s_eat_start) : 99999u;
        if (s_eat_start && eat_el >= 1300u) {
            s_eat_start = 0;
            hide(s_eat_morsel, true); hide(s_eat_pop, true);
            for (int k = 0; k < 3; k++) { hide(s_eat_crumb[k], true); }
        }
        /* Pick expression: eating -> sleep -> love -> happy -> periodic blink -> rest */
        ab_pet_expr_t ex = AB_PEX_REST;
        if (asleep) { ex = AB_PEX_SLEEP; }
        else if (s_eat_start) {
            ex = (eat_el >= 350u && eat_el < 520u) ? AB_PEX_BLINK : (eat_el >= 520u ? AB_PEX_HAPPY : AB_PEX_REST);
        } else if (md == AB_PP_LOVED) { ex = AB_PEX_LOVE; }
        else if (md == AB_PP_PLAYED || md == AB_PP_ATE || md == AB_PP_TIDIED || md == AB_PP_HAPPY) { ex = AB_PEX_HAPPY; }
        else if ((now % 4200u) < 140u) { ex = AB_PEX_BLINK; }

        if (of) {
            if (ex != s_off_expr && s_off_idx >= 0) { s_off_expr = ex; set_pet_ex(s_off_pet, s_off_idx, ex, 6, 144, &s_off_dsc); }
            int bob = asleep ? 0 : played ? (((now / 200u) & 1u) ? -12 : 0) : (((now / 700u) & 1u) ? -2 : 0);
            int lean = 0;
            if (s_eat_start) {
                if (eat_el < 150u) { lean = 6; }
                else if (eat_el < 700u) { lean = 8; bob = (((eat_el / 160u) & 1u) ? 5 : -2); }
                else if (eat_el < 1050u) { bob = -6; }
            }
            lv_obj_set_pos(s_off_pet, C - 72 + lean, 269 - 72 + bob);
        } else {
            if (ex != s_pp_expr) { s_pp_expr = ex; set_pet_ex(s_pp_pet, s_pp->skin, ex, 7, 168, &s_pp_dsc); }
            int bob = asleep ? 0 : played ? (((now / 200u) & 1u) ? -14 : 0) : (((now / 600u) & 1u) ? -4 : 0);
            int lean = 0;
            if (s_eat_start) {
                if (eat_el < 150u) { lean = 6; }
                else if (eat_el < 700u) { lean = 8; bob = (((eat_el / 160u) & 1u) ? 6 : -2); }
                else if (eat_el < 1050u) { bob = -8; }
            }
            lv_obj_set_pos(s_pp_pet, C - 84 + lean, 196 - 84 + bob);
        }

        /* Procedural eating morsel, crumbs, and rising heart/+30 pop */
        if (s_eat_start) {
            const int bx = of ? (C + 88) : (C + 106);
            const int by = of ? 324 : 256;
            hide(s_eat_morsel, !(eat_el >= 150u && eat_el < 650u));
            lv_obj_set_pos(s_eat_morsel, bx, by - (eat_el >= 350u ? 4 : 0));
            const bool crumbs = (eat_el >= 700u && eat_el < 1050u);
            for (int k = 0; k < 3; k++) {
                hide(s_eat_crumb[k], !crumbs);
                if (crumbs) {
                    const int dt = (int)(eat_el - 700u) / 14;
                    const int dx = (k - 1) * (10 + dt / 2);
                    const int dy = -12 - dt + (k == 1 ? -6 : 0);
                    lv_obj_set_pos(s_eat_crumb[k], bx + dx, by + dy);
                }
            }
            const bool pop = (eat_el >= 850u && eat_el < 1300u);
            hide(s_eat_pop, !pop);
            if (pop) {
                const int lift = (int)(eat_el - 850u) / 12;
                lv_obj_set_pos(s_eat_pop, C + 32, (of ? 210 : 140) - lift);
            }
        }
    }
}

static void show_only(ab_wui_scene_t sc)
{
#ifdef AB_PATIO_FEED
    if (s_scene == AB_WUI_CHAT && sc != AB_WUI_CHAT) { ab_patio_voice_cancel(); ab_patio_dm_close(); }
    hide(s_chat, sc != AB_WUI_CHAT);
    hide(s_chat_entry, sc != AB_WUI_OFFICE);
    hide(s_title, sc == AB_WUI_CHAT);
#endif
    s_scene = sc;
    hide(s_root, sc == AB_WUI_NONE);
    const bool pa = sc == AB_WUI_PATIO, of = sc == AB_WUI_OFFICE, pp = sc == AB_WUI_POKEPET;
    hide(s_view, !(pa || of));
    hide(s_door_hl, !pa); hide(s_door_chip, !pa); hide(s_pet_ring, !pa); hide(s_bubble, !pa); hide(s_bubble_tip, !pa);
#ifdef AB_PATIO_FEED
    hide(s_needs, !pa); hide(s_off_dot, !of); hide(s_off_dm, !of);
#endif
    hide(s_off_pet, !of); hide(s_off_shadow, !of); hide(s_sub, !of); hide(s_badge, !of);
    hide(s_off_arc, !of);
    for (int i = 0; i < 4; i++) { hide(s_btn[i], !of); hide(s_stat_l[i], !(of && s_stats_on)); }
    for (int i = 0; i < 2; i++) { if (s_arrow[i]) { hide(s_arrow[i], !of); } }
    if (!of) { lv_anim_delete(s_view, NULL); lv_obj_set_style_translate_x(s_view, 0, 0); lv_anim_delete(s_off_pet, NULL); lv_obj_set_style_translate_x(s_off_pet, 0, 0); }
    hide(s_pp_pet, !pp); hide(s_pp_status, !pp); hide(s_pp_name, !pp); hide(s_pp_bowl, !(pp || of)); hide(s_pp_z, true); hide(s_pp_ball, !(pp || of)); hide(s_pp_moon, !(pp || of));
    hide(s_pp_tidy, !of); hide(s_pp_lvl, !of); hide(s_pp_xp_bg, !(of && s_stats_on));
    for (int i = 0; i < AB_OFF_TAB_COUNT; i++) { hide(s_tab_btn[i], !of); }
    hide(s_tab_card, true);
    hide(s_feed_btn, !(pa && !s_drift)); hide(s_patio_toast, true);
    s_feed_confirm = false; s_eat_start = 0;
    hide(s_eat_morsel, true); hide(s_eat_pop, true); for (int k = 0; k < 3; k++) { hide(s_eat_crumb[k], true); }
    if (of) {   /* 0.6.0-e: the care loop lives in the office: bowl right of the pet's feet, ball left, moon top-left */
        lv_obj_set_pos(s_pp_bowl, C + 66, 326); lv_obj_set_pos(s_pp_ball, C - 118, 292); lv_obj_set_pos(s_pp_moon, C - 140, 140);
        lv_obj_set_pos(s_pp_z, C + 58, 196);
    } else if (pp) {
        lv_obj_set_pos(s_pp_bowl, C + 84, 258); lv_obj_set_pos(s_pp_ball, C - 134, 238); lv_obj_set_pos(s_pp_moon, C + 88, 190);
        lv_obj_set_pos(s_pp_z, C + 70, 120);
    }
    hide(s_pp_arc, !pp);
    for (int i = 0; i < 4; i++) { hide(s_pp_chip[i], !pp); }
    hide(s_hint, sc == AB_WUI_OFFICE || sc == AB_WUI_CHAT);
    lv_obj_set_style_bg_opa(s_title, 230, 0); lv_obj_set_style_text_color(s_title, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(s_hint, 220, 0); lv_obj_set_style_text_color(s_hint, lv_color_hex(s_acc), 0);
    if (s_anim) { if (sc == AB_WUI_NONE) { lv_timer_pause(s_anim); } else { lv_timer_resume(s_anim); } }
}

void ab_wui_init(lv_obj_t *parent)
{
    if (s_root) { return; }
    s_vbuf = big_alloc(S * S * 2);
    s_wbg = big_alloc(AB_PATIO_W * AB_PATIO_H * 2);
    s_wbuf = big_alloc(AB_PATIO_W * AB_PATIO_H * 2);
    s_obuf = big_alloc(120 * 120 * 2);
    s_root = mk_box(parent, S, S, 0x000000, 0);
    lv_obj_set_pos(s_root, 0, 0);
    s_view = mk_image(s_root);
    if (s_vbuf) {
        memset(&s_view_dsc, 0, sizeof(s_view_dsc));
        s_view_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        s_view_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        s_view_dsc.header.w = S; s_view_dsc.header.h = S; s_view_dsc.header.stride = S * 2;
        s_view_dsc.data = (const uint8_t *)s_vbuf; s_view_dsc.data_size = S * S * 2;
        view_fill(0);
        lv_image_set_src(s_view, &s_view_dsc);
    }
    lv_obj_set_pos(s_view, 0, 0);
    if (s_wbg && ab_world_pack() && ab_world_pack()->patio && !ab_world_decode(ab_world_pack()->patio, s_wbg)) { memset(s_wbg, 0, AB_PATIO_W * AB_PATIO_H * 2); }

    /* patio overlays (sheet 10 «8. Patio») */
    s_door_hl = mk_box(s_root, 42, 78, 0, 6);
    lv_obj_set_style_bg_opa(s_door_hl, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_door_hl, 3, 0);
    s_door_chip = mk_box(s_root, LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0x0B1A16, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(s_door_chip, 2, 0);
    lv_obj_set_style_pad_hor(s_door_chip, 12, 0); lv_obj_set_style_pad_ver(s_door_chip, 4, 0);
    s_door_chip_l = mk_label(s_door_chip, &ab_font_hanken_14, 0xFFFFFF);
    s_pet_ring = mk_box(s_root, 60, 18, 0, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(s_pet_ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_pet_ring, 3, 0);
    s_bubble = mk_box(s_root, LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0xFFFFFF, 12);
    lv_obj_set_style_pad_hor(s_bubble, 16, 0); lv_obj_set_style_pad_ver(s_bubble, 6, 0);
    s_bubble_l = mk_label(s_bubble, &ab_font_hanken_14, 0x111111);
    s_bubble_tip = mk_box(s_root, 10, 8, 0xFFFFFF, 0);
    lv_obj_set_style_transform_rotation(s_bubble_tip, 450, 0);

    /* Phase C: the "needs you" chip (Patio, under the title) and the office status dot / unread-DM badge */
#ifdef AB_PATIO_FEED
    s_needs = mk_box(s_root, LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0x0B1A16, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(s_needs, 2, 0);
    lv_obj_set_style_border_color(s_needs, lv_color_hex(kAmber), 0);
    lv_obj_set_style_pad_hor(s_needs, 12, 0); lv_obj_set_style_pad_ver(s_needs, 4, 0);
    s_needs_l = mk_label(s_needs, &ab_font_hanken_14, kAmber);
    s_off_dot = mk_box(s_root, 14, 14, 0x6B7280, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(s_off_dot, 2, 0);
    lv_obj_set_style_border_color(s_off_dot, lv_color_hex(0x0B0C0E), 0);
    s_off_dm = mk_box(s_root, LV_SIZE_CONTENT, LV_SIZE_CONTENT, kAmber, LV_RADIUS_CIRCLE);
    lv_obj_set_style_pad_hor(s_off_dm, 8, 0); lv_obj_set_style_pad_ver(s_off_dm, 3, 0);
    s_off_dml = mk_label(s_off_dm, &ab_font_hanken_14, 0x1A1200);
#endif

    /* office (sheet 10 office screen) */
    s_off_shadow = mk_box(s_root, 102, 16, 0x000000, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(s_off_shadow, 89, 0);
    lv_obj_set_pos(s_off_shadow, C - 51, 335);
    s_off_pet = mk_image(s_root);
    lv_obj_set_pos(s_off_pet, C - 72, 269 - 72);
    static const uint32_t kc[4] = {0xFFB124, 0xFF508F, 0x5CF08A, 0x7FD8FF};
    s_off_arc = mk_arcs(s_root, &s_off_arcs);
    for (int i = 0; i < 4; i++) {
        s_stat_l[i] = mk_label(s_root, &ab_font_hanken_14, kc[i]);
    }
    s_sub = mk_pill(s_root, 0x000000, 150, kAmber, kAmber);
    s_badge = mk_box(s_root, 35, 35, kAmber, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_badge, 284, 172);
    lv_obj_t *bang = mk_label(s_badge, &ab_font_hanken_16, 0x1A1200);
    lv_label_set_text(bang, "!"); lv_obj_center(bang);
    static const float kBtnA[4] = {127.5f, 102.0f, 78.0f, 52.5f};
    static const char *const kBtnT[4] = {"", "", "...", LV_SYMBOL_OK};
    for (int i = 0; i < 4; i++) {
        const int d = i == 3 ? 46 : 42;
        const float a = kBtnA[i] * 3.14159265f / 180.0f;
        s_btn[i] = mk_box(s_root, d, d, i == 3 ? 0x2EE6A6 : 0x15171B, LV_RADIUS_CIRCLE);   /* sheet 10: the approve button is filled with the accent */
        lv_obj_set_style_border_width(s_btn[i], i == 3 ? 2 : 1, 0);
        lv_obj_set_style_border_color(s_btn[i], lv_color_hex(i == 3 ? 0x2EE6A6 : 0x2A2D33), 0);
        lv_obj_set_pos(s_btn[i], (int)lroundf(C + 176 * cosf(a)) - d / 2, (int)lroundf(C + 176 * sinf(a)) - d / 2);
        s_btn_l[i] = mk_label(s_btn[i], i == 3 ? &lv_font_montserrat_22 : &ab_font_hanken_16, i == 3 ? 0x06201A : 0xE5E7EB);
        if (i == 0) {   /* stats: three bars of the sheet's stat colours */
            for (int k = 0; k < 3; k++) { lv_obj_t *bar = mk_box(s_btn[i], 6 + k * 4, 4, k == 0 ? 0xFFB124 : (k == 1 ? 0xFF508F : 0x5CF08A), 2); lv_obj_set_pos(bar, 10, 11 + k * 7); }
        }
        lv_label_set_text(s_btn_l[i], kBtnT[i]);
        lv_obj_center(s_btn_l[i]);
#ifdef AB_PATIO_FEED
        if (i == 2) {   /* 0.9.4: the Talk button showed a bare "..." that read as a missing icon */
            lv_label_set_text(s_btn_l[i], "");
            bubble_icon(s_btn[i], 0xE5E7EB, 12, 13);
        }
#endif
    }

    /* 0.6.0-b (Ignacio t422u): office edge arrows, 44 px tap targets, sheet-11 dark chip + amber glyph */
    for (int i = 0; i < 2; i++) {
        s_arrow[i] = mk_box(s_root, 44, 44, 0x15171B, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(s_arrow[i], 210, 0);
        lv_obj_set_style_border_width(s_arrow[i], 1, 0);
        lv_obj_set_style_border_color(s_arrow[i], lv_color_hex(0x2A2D33), 0);
        lv_obj_set_pos(s_arrow[i], i == 0 ? 12 : S - 12 - 44, C - 22);
        lv_obj_t *g = mk_label(s_arrow[i], &lv_font_montserrat_22, 0xFFB124);
        lv_label_set_text(g, i == 0 ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT);
        lv_obj_center(g);
    }

    /* PokePET (sheet 18 entry 9) */
    s_pp_arc = mk_arcs(s_root, &s_pp_arcs);
    s_pp_status = mk_label(s_root, &ab_font_hanken_14, 0x2EE6A6);
    s_pp_pet = mk_image(s_root);
    lv_obj_set_pos(s_pp_pet, C - 84, 196 - 84);
    s_pp_z = mk_label(s_root, &ab_font_hanken_16, 0x9CA3AF);
    lv_label_set_text(s_pp_z, "z z");
    lv_obj_set_pos(s_pp_z, C + 70, 120);
    s_pp_name = mk_label(s_root, &ab_font_hanken_22, 0xFFFFFF);
    /* the bowl: a small dish at the pet's feet, right side; tap = feed */
    s_pp_bowl = mk_box(s_root, 44, 18, 0x3A3B45, 9);
    lv_obj_set_pos(s_pp_bowl, C + 84, 258);
    lv_obj_t *food = mk_box(s_pp_bowl, 30, 6, 0xC98A3D, 3);
    lv_obj_set_pos(food, 7, 2);
    /* 0.6.0-d: the ball (left of the pet, tap = play) and the moon (above the bowl, tap = bed / wake up); own vector art,
     * 44 px tap targets */
    s_pp_ball = mk_box(s_root, 40, 40, 0xFFB124, LV_RADIUS_CIRCLE);   /* a plain yellow ball with a highlight (not a sign) */
    lv_obj_set_pos(s_pp_ball, C - 134, 238);
    lv_obj_set_style_border_color(s_pp_ball, lv_color_hex(0xC97F12), 0);
    lv_obj_set_style_border_width(s_pp_ball, 2, 0);
    lv_obj_t *shine = mk_box(s_pp_ball, 10, 10, 0xFFF3D6, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(shine, 8, 7);
    s_pp_moon = mk_box(s_root, 44, 44, 0x151B27, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_pp_moon, C + 88, 190);
    lv_obj_set_style_border_color(s_pp_moon, lv_color_hex(0x2A2D33), 0);
    lv_obj_set_style_border_width(s_pp_moon, 1, 0);
    lv_obj_t *disc = mk_box(s_pp_moon, 24, 24, 0xE8E3C8, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(disc, 10, 10);
    s_pp_moon_cut = mk_box(s_pp_moon, 22, 22, 0x151B27, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_pp_moon_cut, 18, 6);
    for (int i = 0; i < 4; i++) {
        s_pp_chip[i] = mk_box(s_root, 52, 52, 0x151B27, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(s_pp_chip[i], 133 + i * 66 - 26, 350 - 26);
        lv_obj_set_style_border_color(s_pp_chip[i], lv_color_hex(0x2A2D33), 0);
        lv_obj_set_style_border_width(s_pp_chip[i], 1, 0);
        s_pp_chip_img[i] = mk_image(s_pp_chip[i]);
        lv_obj_center(s_pp_chip_img[i]);
    }

    /* 0.8.8: Patio collective feed-all button (bottom center, above global swipe strip) & summary toast */
    s_feed_btn = mk_box(s_root, 184, 38, 0x131922, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_feed_btn, C - 92, 382);
    lv_obj_set_style_border_width(s_feed_btn, 2, 0);
    lv_obj_set_style_border_color(s_feed_btn, lv_color_hex(s_acc), 0);
    lv_obj_t *fb_ico = mk_box(s_feed_btn, 14, 10, 0xFFB124, 4);
    lv_obj_set_pos(fb_ico, 14, 12);
    s_feed_btn_l = mk_label(s_feed_btn, &ab_font_hanken_14, 0xFFFFFF);
    lv_label_set_text(s_feed_btn_l, "Dar comida");
    lv_obj_align(s_feed_btn_l, LV_ALIGN_CENTER, 8, 0);
    s_patio_toast = mk_pill(s_root, 0x102820, 240, 0x74FAD1, 0x2EE6A6);

    /* 0.8.8: PokePET v2 office tidy chip (Order), level pill, XP bar, and eating animation primitives */
    s_pp_tidy = mk_box(s_root, 68, 28, 0x13222B, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_pp_tidy, C - 148, 232);
    lv_obj_set_style_border_width(s_pp_tidy, 1, 0);
    lv_obj_set_style_border_color(s_pp_tidy, lv_color_hex(0x7FD8FF), 0);
    lv_obj_t *tl = mk_label(s_pp_tidy, &ab_font_hanken_14, 0x7FD8FF);
    lv_label_set_text(tl, "Orden");
    lv_obj_center(tl);

    s_pp_lvl = mk_pill(s_root, 0x121822, 220, 0xFFD60A, 0x2A3240);
    s_pp_xp_bg = mk_box(s_root, 110, 6, 0x202733, 3);
    lv_obj_set_pos(s_pp_xp_bg, C - 55, 166);
    s_pp_xp_fill = mk_box(s_pp_xp_bg, 0, 6, 0xFFD60A, 3);

    s_eat_morsel = mk_box(s_root, 14, 10, 0xFFB124, LV_RADIUS_CIRCLE);
    for (int k = 0; k < 3; k++) { s_eat_crumb[k] = mk_box(s_root, 6, 6, 0xFFD60A, LV_RADIUS_CIRCLE); }
    s_eat_pop = mk_pill(s_root, 0x2E1320, 235, 0xFF7AA8, 0xFF508F);
    lv_label_set_text(s_eat_pop, "+30");

    /* 0.9.3: 4-tab Agent Office mode bar (Hablar · Encargos · Uso · Aprobar) */
    /* 0.9.4: the 284 px bar at y 28..54 ran past the round bezel (half chord at y 28 is ~111 px, so x < 122 or > 344
     * is clipped). Narrower pills, 3 px gaps, y 36..62: half chord at y 36 is ~124 px, bar spans x 113..356 (right edge distance to centre ~232 px < 233 px radius). */
    static const int k_tab_w[AB_OFF_TAB_COUNT] = {56, 72, 42, 64};
    int tx = C - 120;
    for (int i = 0; i < AB_OFF_TAB_COUNT; i++) {
        s_tab_btn[i] = mk_box(s_root, k_tab_w[i], 26, 0x131922, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(s_tab_btn[i], tx, 36);
        lv_obj_set_style_border_width(s_tab_btn[i], 1, 0);
        lv_obj_set_style_border_color(s_tab_btn[i], lv_color_hex(0x2A3240), 0);
        s_tab_lbl[i] = mk_label(s_tab_btn[i], &ab_font_hanken_14, 0xD8E0EA);
        lv_label_set_text(s_tab_lbl[i], ab_office_tab_label((ab_office_tab_t)i));
        lv_obj_center(s_tab_lbl[i]);
        tx += k_tab_w[i] + 3;
    }
    s_tab_card = mk_box(s_root, 324, 210, 0x0F151E, 18);
    lv_obj_set_pos(s_tab_card, C - 162, 132);
    lv_obj_set_style_bg_opa(s_tab_card, 240, 0);
    lv_obj_set_style_border_width(s_tab_card, 2, 0);
    lv_obj_set_style_border_color(s_tab_card, lv_color_hex(0x2A3240), 0);
    s_tab_title = mk_label(s_tab_card, &ab_font_hanken_16, 0xFFFFFF);
    lv_obj_set_pos(s_tab_title, 16, 12);
    s_tab_body = mk_label(s_tab_card, &ab_font_hanken_14, 0xD8E0EA);
    lv_obj_set_width(s_tab_body, 292);
    lv_label_set_long_mode(s_tab_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_tab_body, 16, 40);
    s_tab_bar_bg = mk_box(s_tab_card, 220, 10, 0x202733, 5);
    lv_obj_set_pos(s_tab_bar_bg, 16, 138);
    s_tab_bar_fill = mk_box(s_tab_bar_bg, 0, 10, 0x2EE6A6, 5);
    s_tab_apr_ok = mk_box(s_tab_card, 124, 36, 0x16A34A, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_tab_apr_ok, 16, 158);
    lv_obj_t *ok_l = mk_label(s_tab_apr_ok, &ab_font_hanken_14, 0xFFFFFF);
    lv_label_set_text(ok_l, "Aprobar"); lv_obj_center(ok_l);
    s_tab_apr_no = mk_box(s_tab_card, 124, 36, 0xDC2626, LV_RADIUS_CIRCLE);
    lv_obj_set_pos(s_tab_apr_no, 184, 158);
    lv_obj_t *no_l = mk_label(s_tab_apr_no, &ab_font_hanken_14, 0xFFFFFF);
    lv_label_set_text(no_l, "Denegar"); lv_obj_center(no_l);

    /* shared: title pill top, hint pill bottom */
    s_title = mk_pill(s_root, 0x101114, 230, 0xFFFFFF, 0);
    s_hint = mk_pill(s_root, 0x101114, 220, 0x2EE6A6, 0);
#ifdef AB_PATIO_FEED
    chat_init();
#endif
    /* 0.7.0: 33 ms (~30 FPS) smooth Patio & sprite animation (pauses automatically when screen is dark/off) */
    s_anim = lv_timer_create(anim_cb, 33, NULL);
    show_only(AB_WUI_NONE);
}

static lv_obj_t *s_home_parent;
static bool s_borrowed;
void ab_wui_hide(void) { if (s_root && !s_borrowed) { show_only(AB_WUI_NONE); } }
void ab_wui_attach(lv_obj_t *parent)
{
    if (!s_root || !parent) { return; }
    if (!s_borrowed) { s_home_parent = lv_obj_get_parent(s_root); }
    s_borrowed = true;
    if (lv_obj_get_parent(s_root) != parent) { lv_obj_set_parent(s_root, parent); }
    lv_obj_move_foreground(s_root);
}
void ab_wui_detach(void)
{
    if (!s_root || !s_borrowed) { return; }
    s_borrowed = false;
    s_drift = false;
    show_only(AB_WUI_NONE);
    if (s_home_parent) { lv_obj_set_parent(s_root, s_home_parent); lv_obj_move_foreground(s_root); }
    if (s_anim) { lv_timer_set_period(s_anim, 125); }
}
bool ab_wui_borrowed(void) { return s_borrowed; }
void ab_wui_set_frame_ms(int ms) { if (s_anim && ms > 0) { lv_timer_set_period(s_anim, (uint32_t)ms); } }
void ab_wui_pause(bool paused)
{
    if (!s_anim) { return; }
    if (paused) { lv_timer_pause(s_anim); } else if (s_scene != AB_WUI_NONE) { lv_timer_resume(s_anim); }
}
ab_wui_scene_t ab_wui_scene(void) { return s_scene; }

void ab_wui_set_accent(uint32_t rgb)
{
    s_acc = rgb;
    if (!s_root) { return; }
    lv_obj_set_style_border_color(s_door_hl, lv_color_hex(rgb), 0);
    lv_obj_set_style_border_color(s_door_chip, lv_color_hex(rgb), 0);
    lv_obj_set_style_text_color(s_door_chip_l, lv_color_hex(rgb), 0);
    lv_obj_set_style_border_color(s_pet_ring, lv_color_hex(rgb), 0);
    lv_obj_set_style_text_color(s_hint, lv_color_hex(rgb), 0);
    if (s_feed_btn) { lv_obj_set_style_border_color(s_feed_btn, lv_color_hex(rgb), 0); }
    lv_obj_set_style_bg_color(s_btn[3], lv_color_hex(rgb), 0);
    lv_obj_set_style_border_color(s_btn[3], lv_color_hex(rgb), 0);
    for (int i = 0; i < 4; i++) { lv_obj_set_style_border_color(s_pp_chip[i], lv_color_hex(0x2A2D33), 0); }
}

static void place_title(const char *t, int cy)
{
    lv_label_set_text(s_title, t ? t : "");
    hide(s_title, !t || !*t);
    lv_obj_update_layout(s_title);
    lv_obj_set_pos(s_title, C - lv_obj_get_width(s_title) / 2, cy - lv_obj_get_height(s_title) / 2);
}
static int s_hint_y = 418;
static void place_hint(const char *t)
{
    lv_label_set_text(s_hint, t ? t : "");
    lv_obj_update_layout(s_hint);
    lv_obj_set_pos(s_hint, C - lv_obj_get_width(s_hint) / 2, s_hint_y - lv_obj_get_height(s_hint) / 2);
}

/* ---- patio API ---- */
static void patio_hint(void)
{
    if (!s_drift) { hide(s_hint, true); return; }
    char b[64]; snprintf(b, sizeof(b), s_hint_fmt, s_sel + 1);
    place_hint(b);
}
void ab_wui_show_patio(int sel, const char *title, const char *hint_fmt, const char *door_fmt)
{
    if (!s_root) { return; }
    const int n = door_n();
    s_sel = n ? ((sel % n) + n) % n : 0;
    s_door_fmt = door_fmt ? door_fmt : "%d";
    snprintf(s_hint_fmt, sizeof(s_hint_fmt), "%s", hint_fmt ? hint_fmt : "");
    s_ox = s_ox_target = ab_world_pan_for((int)AB_PATIO_DOOR_X(s_sel) + 5);
    show_only(AB_WUI_PATIO);
    ab_wui_set_accent(s_acc);
    place_title(title, 75);
    patio_hint();
    patio_draw();
#ifdef AB_PATIO_FEED
    patio_needs_paint();
#endif
}
void ab_wui_patio_step(int d)
{
    const int n = door_n();
    if (!n) { return; }
    if (s_feed_confirm) {
        s_feed_confirm = false;
        lv_label_set_text(s_feed_btn_l, "Dar comida");
        lv_obj_set_style_bg_color(s_feed_btn, lv_color_hex(0x131922), 0);
        lv_obj_set_style_text_color(s_feed_btn_l, lv_color_hex(0xFFFFFF), 0);
    }
    s_sel = ((s_sel + d) % n + n) % n;
    s_ox_target = ab_world_pan_for((int)AB_PATIO_DOOR_X(s_sel) + 5);
    patio_hint();
    patio_draw();
}
int ab_wui_patio_sel(void) { return s_sel; }
void ab_wui_patio_drift(bool on)
{
    if (on && !s_drift) {
        const float mx = (float)(AB_PATIO_W - AB_PATIO_VIEW);
        float c = mx > 0 ? 1.0f - 2.0f * (float)s_ox / mx : 1.0f; if (c > 1.0f) { c = 1.0f; } if (c < -1.0f) { c = -1.0f; }
        s_drift_ph = acosf(c); s_drift_last = 0;   /* start where the camera already is */
    }
    s_drift = on;
    if (s_scene == AB_WUI_PATIO) { patio_draw(); }
}

/* ---- office API ---- */
static void office_stats_paint(void)
{
    for (int i = 0; i < 4; i++) {
        s_off_arcs.seg[i].val = s_off_stats[i];
        lv_label_set_text_fmt(s_stat_l[i], "%d", s_off_stats[i]);
        const float a = (203 + i * 35 + 12.5f) * 3.14159265f / 180.0f;
        lv_obj_update_layout(s_stat_l[i]);
        lv_obj_set_pos(s_stat_l[i], (int)lroundf(C + 192 * cosf(a)) - lv_obj_get_width(s_stat_l[i]) / 2,
                       (int)lroundf(C + 192 * sinf(a)) - lv_obj_get_height(s_stat_l[i]) / 2);
        hide(s_stat_l[i], !(s_scene == AB_WUI_OFFICE && s_stats_on));
    }
    lv_obj_invalidate(s_off_arc);
}
static void office_tab_paint(void)
{
    if (!s_root || s_scene != AB_WUI_OFFICE) { return; }
    const bool show_card = (s_off_tab != AB_OFF_TAB_HABLAR);
    for (int i = 0; i < AB_OFF_TAB_COUNT; i++) {
        const bool active = ((int)s_off_tab == i);
        hide(s_tab_btn[i], false);
        lv_obj_set_style_bg_color(s_tab_btn[i], lv_color_hex(active ? s_acc : 0x131922), 0);
        lv_obj_set_style_border_color(s_tab_btn[i], lv_color_hex(active ? s_acc : 0x2A3240), 0);
        lv_obj_set_style_text_color(s_tab_lbl[i], lv_color_hex(active ? 0x06100C : 0xD8E0EA), 0);
        lv_obj_move_foreground(s_tab_btn[i]);
    }
    hide(s_tab_card, !show_card);
    s_tab_apr_id[0] = 0;
    if (!show_card) { return; }
    const ab_pet_t *p = ab_pet(s_off_idx);
    lv_label_set_text(s_tab_title, ab_office_tab_label(s_off_tab));
    hide(s_tab_bar_bg, s_off_tab != AB_OFF_TAB_USO);
    hide(s_tab_apr_ok, true);
    hide(s_tab_apr_no, true);
    char buf[260];
    buf[0] = 0;
#ifdef AB_PATIO_FEED
    const ab_patio_feed_t *f = patio_feed_view();
    const char *ag_id = p ? ab_patio_agent_id_for_pet(p->id) : NULL;
    const int fi = (f && p) ? ab_patio_feed_find_pet(f, p->id) : -1;
    if (s_off_tab == AB_OFF_TAB_ENCARGOS) {
        int found = 0;
        size_t pos = 0;
        if (f && ag_id) {
            for (int i = 0; i < f->n_posts && found < 3; i++) {
                if (!strcmp(f->posts[i].author_agent_id, ag_id)) {
                    int w = snprintf(buf + pos, sizeof(buf) - pos, "%s- %.58s", found ? "\n" : "", f->posts[i].body);
                    if (w > 0 && pos + (size_t)w < sizeof(buf)) { pos += (size_t)w; }
                    found++;
                }
            }
        }
        if (!found) { snprintf(buf, sizeof buf, f ? "Sin encargos recientes." : "Hub sin conexion (offline)."); }
    } else if (s_off_tab == AB_OFF_TAB_USO) {
        if (f && fi >= 0 && f->agents[fi].has_usage) {
            const ab_patio_agent_t *ag = &f->agents[fi];
            snprintf(buf, sizeof buf, "Cuota: %u%%\nTokens: %s\nCosto: %s",
                     (unsigned)ag->usage_pct,
                     ag->tokens_label[0] ? ag->tokens_label : "0 tok",
                     ag->cost_label[0] ? ag->cost_label : "$0.00");
            lv_obj_set_width(s_tab_bar_fill, (int32_t)(220u * (unsigned)ag->usage_pct / 100u));
        } else {
            snprintf(buf, sizeof buf, "Sin datos de uso (offline).\nAbre AI Buddy en tu Mac.");
            lv_obj_set_width(s_tab_bar_fill, 0);
        }
    } else if (s_off_tab == AB_OFF_TAB_APROBAR) {
        ab_patio_approval_t apr;
        bool has_apr = ab_patio_approval_snapshot(&apr) && apr.valid &&
                       (!ag_id || !apr.agent_id[0] || !strcmp(apr.agent_id, ag_id));
        if (has_apr) {
            snprintf(s_tab_apr_id, sizeof s_tab_apr_id, "%s", apr.id);
            snprintf(buf, sizeof buf, "[%s] %s\n%.96s\nExpira: %us (solo toque)",
                     apr.risk[0] ? apr.risk : "medium", apr.action, apr.summary, (unsigned)apr.remaining_sec);
            hide(s_tab_apr_ok, false);
            hide(s_tab_apr_no, false);
        } else {
            snprintf(buf, sizeof buf, "Sin aprobaciones pendientes.\nSolo toque fisico aprueba.");
        }
    }
#else
    snprintf(buf, sizeof buf, "Patio offline.");
#endif
    lv_label_set_text(s_tab_body, buf);
    lv_obj_move_foreground(s_tab_card);
    for (int i = 0; i < AB_OFF_TAB_COUNT; i++) { lv_obj_move_foreground(s_tab_btn[i]); }
}

void ab_wui_show_office(int idx, const char *pill, const char *sub, const int stats[4], bool alert, const char *initial)
{
    if (!s_root) { return; }
    const ab_pet_t *p = ab_pet(idx);
    const ab_world_img_t *img = p ? ab_world_office(p->id) : NULL;
    s_stats_on = false;
    show_only(AB_WUI_OFFICE);
    ab_wui_set_accent(s_acc);
    if (img && s_obuf && ab_world_decode(img, s_obuf)) { view_up(s_obuf, 120, 120, 4, 0, 7); }
    else { view_fill(0x2124); lv_obj_invalidate(s_view); }
    if (idx != s_off_idx || s_off_expr != AB_PEX_REST) { s_off_expr = AB_PEX_REST; set_pet(s_off_pet, idx, 6, 144, &s_off_dsc); s_off_idx = idx; }
    lv_obj_set_style_image_opa(s_off_pet, LV_OPA_COVER, 0);
    for (int i = 0; i < 4; i++) { s_off_stats[i] = stats ? stats[i] : 50; }
    office_stats_paint();
    place_title(pill, 75);
    hide(s_sub, !sub || !*sub);
    if (sub && *sub) {
        lv_label_set_text(s_sub, sub);
        lv_obj_update_layout(s_sub);
        lv_obj_set_pos(s_sub, C - lv_obj_get_width(s_sub) / 2, 115 - lv_obj_get_height(s_sub) / 2);
    }
    hide(s_badge, !alert);
    lv_label_set_text(s_btn_l[1], initial ? initial : "");
    lv_obj_center(s_btn_l[1]);
#ifdef AB_PATIO_FEED
    /* Phase C: live status dot and unread-DM badge for this agent (from the web feed, when mapped) */
    lv_obj_set_pos(s_off_dot, C + 88, 208);
    lv_obj_set_pos(s_off_dm, C + 104, 190);
    hide(s_chat_entry, !s_dm || !p || !ab_patio_agent_id_for_pet(p->id));
    office_feed_paint(idx);
    const ab_patio_feed_t *live_f = patio_feed_view();
    if (live_f && p) {
        const int fi = ab_patio_feed_find_pet(live_f, p->id);
        if (fi >= 0 && ab_patio_tamagotchi_apply(&live_f->agents[fi], s_off_stats)) {
            office_stats_paint();
        }
    }
#endif
    s_off_tab = AB_OFF_TAB_HABLAR;
    office_tab_paint();
}
void ab_wui_office_care(ab_pokepet_t *pp, const char *status)
{
    if (!s_root || s_scene != AB_WUI_OFFICE || !pp) { return; }
    s_pp = pp;
    s_off_stats[0] = ab_pp_pct(pp->food); s_off_stats[1] = ab_pp_pct(pp->mood);
    s_off_stats[2] = ab_pp_pct(pp->energy); s_off_stats[3] = ab_pp_pct(pp->order);
    office_stats_paint();
    if (status && *status) {
        hide(s_sub, false);
        lv_label_set_text(s_sub, status);
        lv_obj_update_layout(s_sub);
        lv_obj_set_pos(s_sub, C - lv_obj_get_width(s_sub) / 2, 115 - lv_obj_get_height(s_sub) / 2);
    }
    hide(s_pp_z, !pp->asleep);
    lv_obj_set_style_image_opa(s_off_pet, pp->asleep ? 150 : LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_pp_moon, lv_color_hex(pp->asleep ? s_acc : 0x2A2D33), 0);
    lv_obj_set_style_border_width(s_pp_moon, pp->asleep ? 3 : 1, 0);
    lv_obj_set_style_bg_opa(s_pp_ball, pp->asleep ? 110 : LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(s_pp_tidy, (pp->asleep || pp->order >= 95.0f) ? 110 : LV_OPA_COVER, 0);
    lv_obj_move_foreground(s_pp_bowl); lv_obj_move_foreground(s_pp_ball); lv_obj_move_foreground(s_pp_moon); lv_obj_move_foreground(s_pp_tidy); lv_obj_move_foreground(s_pp_z);
    lv_obj_move_foreground(s_title);
}
void ab_wui_office_stats_toggle(void)
{
    s_stats_on = !s_stats_on;
    office_stats_paint();
    hide(s_pp_xp_bg, !(s_scene == AB_WUI_OFFICE && s_stats_on));
}
void ab_wui_office_prog(uint32_t level, uint32_t xp_in_level)
{
    s_off_lvl = level ? level : 1u;
    s_off_xp = xp_in_level > 100u ? 100u : xp_in_level;
    if (!s_root || s_scene != AB_WUI_OFFICE) { return; }
    lv_label_set_text_fmt(s_pp_lvl, "Nv. %u", (unsigned)s_off_lvl);
    hide(s_pp_lvl, false);
    lv_obj_update_layout(s_pp_lvl);
    lv_obj_set_pos(s_pp_lvl, C - lv_obj_get_width(s_pp_lvl) / 2, 146 - lv_obj_get_height(s_pp_lvl) / 2);
    lv_obj_set_width(s_pp_xp_fill, (int32_t)(110u * s_off_xp / 100u));
    hide(s_pp_xp_bg, !s_stats_on);
    lv_obj_move_foreground(s_pp_lvl);
}
void ab_wui_trigger_eat(void)
{
    s_eat_start = lv_tick_get();
    if (!s_eat_start) { s_eat_start = 1; }
}
void ab_wui_patio_feed_fx(uint32_t fed_mask, const char *summary)
{
    if (!s_root) { return; }
    const uint32_t now = lv_tick_get();
    if (fed_mask) { s_feed_all_start = now ? now : 1u; s_feed_all_mask = fed_mask; }
    if (summary && *summary) {
        lv_label_set_text(s_patio_toast, summary);
        hide(s_patio_toast, false);
        lv_obj_update_layout(s_patio_toast);
        lv_obj_set_pos(s_patio_toast, C - lv_obj_get_width(s_patio_toast) / 2, 344 - lv_obj_get_height(s_patio_toast) / 2);
        lv_obj_move_foreground(s_patio_toast);
        s_patio_toast_until = now + 2600u;
    }
}
int ab_wui_door_count(void) { return door_n(); }
static void slide_cb(void *o, int32_t v) { lv_obj_set_style_translate_x((lv_obj_t *)o, v, 0); }
void ab_wui_office_slide(int d)
{
    if (!s_root || s_scene != AB_WUI_OFFICE) { return; }
    lv_obj_t *objs[2] = {s_view, s_off_pet};
    for (int i = 0; i < 2; i++) {
        lv_anim_delete(objs[i], slide_cb);
        lv_anim_t a; lv_anim_init(&a);
        lv_anim_set_var(&a, objs[i]); lv_anim_set_exec_cb(&a, slide_cb);
        lv_anim_set_values(&a, d * (i ? 120 : 72), 0);   /* the pet travels a bit further than the room: light parallax */
        lv_anim_set_duration(&a, 150); lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
}

/* ---- PokePET API ---- */
static void pp_chips(void)
{
    const int n = ab_pets_count();
    if (n <= 0) { return; }
    int first = s_pp->skin - 1;
    if (first < 0) { first = 0; }
    if (first > n - 4) { first = n - 4 < 0 ? 0 : n - 4; }
    for (int i = 0; i < 4; i++) {
        const int k = first + i;
        hide(s_pp_chip[i], k >= n);
        if (k >= n) { continue; }
        if (first != s_pp_chip_first) { set_pet(s_pp_chip_img[i], k, 2, 48, &s_pp_chip_dsc[i]); lv_obj_center(s_pp_chip_img[i]); }
        const bool on = k == s_pp->skin;
        lv_obj_set_style_border_color(s_pp_chip[i], lv_color_hex(on ? s_acc : 0x2A2D33), 0);
        lv_obj_set_style_border_width(s_pp_chip[i], on ? 3 : 1, 0);
        lv_obj_set_style_bg_color(s_pp_chip[i], lv_color_hex(on ? 0x0B2B21 : 0x151B27), 0);
    }
    s_pp_chip_first = first;
}
void ab_wui_show_pokepet(ab_pokepet_t *pp, const char *title, const char *hint)
{
    if (!s_root || !pp) { return; }
    s_pp = pp;
    show_only(AB_WUI_POKEPET);
    place_title(title, 48);
    lv_obj_set_style_bg_opa(s_title, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(s_title, lv_color_hex(0x9CA3AF), 0);
    s_hint_y = 400; place_hint(hint); s_hint_y = 418;
    lv_obj_set_style_bg_opa(s_hint, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(s_hint, lv_color_hex(0x6B7280), 0);
    s_pp_skin_drawn = -1; s_pp_chip_first = -1;
}
void ab_wui_pokepet_refresh(const char *status, const char *name)
{
    if (s_scene != AB_WUI_POKEPET || !s_pp) { return; }
    if (s_pp->skin != s_pp_skin_drawn) { set_pet(s_pp_pet, s_pp->skin, 7, 168, &s_pp_dsc); s_pp_skin_drawn = s_pp->skin; }
    s_pp_arcs.seg[0].val = ab_pp_pct(s_pp->food);
    s_pp_arcs.seg[1].val = ab_pp_pct(s_pp->mood);
    lv_obj_invalidate(s_pp_arc);
    lv_label_set_text(s_pp_status, status ? status : "");
    lv_obj_set_style_text_color(s_pp_status, lv_color_hex(s_acc), 0);
    lv_obj_update_layout(s_pp_status);
    lv_obj_set_pos(s_pp_status, C - lv_obj_get_width(s_pp_status) / 2, 75 - lv_obj_get_height(s_pp_status) / 2);
    lv_label_set_text(s_pp_name, name ? name : "");
    lv_obj_update_layout(s_pp_name);
    lv_obj_set_pos(s_pp_name, C - lv_obj_get_width(s_pp_name) / 2, 295 - lv_obj_get_height(s_pp_name) / 2);
    hide(s_pp_z, !s_pp->asleep);
    lv_obj_set_style_image_opa(s_pp_pet, s_pp->asleep ? 150 : LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_pp_moon, lv_color_hex(s_pp->asleep ? s_acc : 0x2A2D33), 0);   /* lit while it sleeps */
    lv_obj_set_style_border_width(s_pp_moon, s_pp->asleep ? 3 : 1, 0);
    lv_obj_set_style_bg_opa(s_pp_ball, s_pp->asleep ? 110 : LV_OPA_COVER, 0);
    pp_chips();
}

#ifdef AB_PATIO_FEED
void ab_wui_show_chat(int idx, const char *name)
{
    const ab_pet_t *p = ab_pet(idx);
    s_agent = p ? ab_patio_agent_id_for_pet(p->id) : NULL;
    if (!s_agent || !s_root) { return; }
    show_only(AB_WUI_CHAT);
    lv_label_set_text(s_chat_name, name);
    lv_label_set_text(s_health, "");
    hide(s_empty, true);
    for (int i = 0; i < AB_PATIO_DM_LIMIT; i++) { hide(s_bubbles[i], true); }
    s_first = true;
    s_rejected = 0;
    if (ab_patio_dm_open(s_agent)) { chat_paint(); }
    else { lv_label_set_text(s_health, "Unavailable"); }
    /* 0.9.4: opening an agent's chat also switches the watch face to that agent's face. */
    {
        const int code = ab_auto_face_style_for_agent(p ? p->id : s_agent);
        if (code >= 0) {
            ab_sys_set_face_style(code);
            if (code >= 3) { ab_lockface_set_style(AB_STYLE_SKIN, code - 3); }
            else { ab_lockface_set_style((ab_face_style_t)code, -1); }
        }
    }
}
#endif

/* ---- taps ---- */
static bool in_obj(lv_obj_t *o, int x, int y, int slop)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return false; }
    lv_area_t a; lv_obj_get_coords(o, &a);
    return x >= a.x1 - slop && x <= a.x2 + slop && y >= a.y1 - slop && y <= a.y2 + slop;
}
ab_wui_act_t ab_wui_tap(int x, int y, int *arg)
{
    if (arg) { *arg = -1; }
    switch (s_scene) {
    case AB_WUI_PATIO: {
        if (!s_drift && in_obj(s_feed_btn, x, y, 8)) {
            if (!s_feed_confirm) {
                s_feed_confirm = true;
                s_feed_confirm_at = lv_tick_get();
                lv_label_set_text(s_feed_btn_l, "Confirmar \xc2\xb7 Todos");
                lv_obj_set_style_bg_color(s_feed_btn, lv_color_hex(s_acc), 0);
                lv_obj_set_style_text_color(s_feed_btn_l, lv_color_hex(0x06100C), 0);
                return AB_WUI_ACT_NONE;
            }
            s_feed_confirm = false;
            lv_label_set_text(s_feed_btn_l, "Dar comida");
            lv_obj_set_style_bg_color(s_feed_btn, lv_color_hex(0x131922), 0);
            lv_obj_set_style_text_color(s_feed_btn_l, lv_color_hex(0xFFFFFF), 0);
            return AB_WUI_ACT_FEED_ALL;
        }
        if (s_feed_confirm) {
            s_feed_confirm = false;
            lv_label_set_text(s_feed_btn_l, "Dar comida");
            lv_obj_set_style_bg_color(s_feed_btn, lv_color_hex(0x131922), 0);
            lv_obj_set_style_text_color(s_feed_btn_l, lv_color_hex(0xFFFFFF), 0);
        }
        int d = ab_world_hit_door(s_ox, x, y);
        if (d < 0) {
            const int b = ab_world_hit_bot(s_ox, x, y, lv_tick_get());
            const ab_world_pack_t *pk = ab_world_pack();
            if (b >= 0 && pk) { for (int i = 0; i < pk->n_doors; i++) { if (!strcmp(pk->doors[i], pk->bots[b].id)) { d = i; } } }
        }
        if (d < 0) { d = s_sel; }
        s_sel = d;
        if (arg) { *arg = ab_wui_pet_index(ab_wui_patio_door(d)); }
        return AB_WUI_ACT_OPEN_OFFICE;
    }
#ifdef AB_PATIO_FEED
    case AB_WUI_CHAT: {
        if (s_tts_btn && !lv_obj_has_flag(s_tts_btn, LV_OBJ_FLAG_HIDDEN) && in_obj(s_tts_btn, x, y, 8)) {
            ab_patio_tts_status_t tst;
            ab_patio_tts_get_status(&tst);
            if (tst.state == AB_PATIO_TTS_FETCHING || tst.state == AB_PATIO_TTS_PLAYING) {
                ab_patio_tts_stop();
            } else if (s_latest_agent_msg_id[0]) {
                snprintf(s_last_tts_msg_id, sizeof s_last_tts_msg_id, "%s", s_latest_agent_msg_id);
                ab_patio_tts_request(s_agent, s_latest_agent_msg_id);
            }
            chat_paint();
            return AB_WUI_ACT_NONE;
        }
        ab_patio_voice_status_t vst;
        ab_patio_voice_snapshot(&vst);
        bool vrec = vst.state == AB_PATIO_VOICE_RECORDING;
        for (int i = 0; i < 6; i++) {
            if (!in_obj(s_reply[i], x, y, 0)) { continue; }
            if (i == 0) {
                if (vrec) { ab_patio_voice_stop(); }
                else { s_rejected = ab_patio_voice_start(s_agent) ? 0 : lv_tick_get(); }
            } else if (i == 5) {
                if (vrec) { ab_patio_voice_cancel(); }
                else { ab_patio_refresh(); }
            } else if (i == 4 && !strcmp(lv_label_get_text(s_reply_l[4]), "Retry")) {
                if (vst.state == AB_PATIO_VOICE_ERROR) {
                    s_rejected = ab_patio_voice_start(s_agent) ? 0 : lv_tick_get();
                } else {
                    s_rejected = ab_patio_dm_retry(s_agent) ? 0 : lv_tick_get();
                }
            } else if (!vrec) {
                s_rejected = ab_patio_dm_send(s_agent, replies[i]) ? 0 : lv_tick_get();
            }
            chat_paint();
            break;
        }
        return AB_WUI_ACT_NONE;
    }
#endif
    case AB_WUI_OFFICE:
        for (int i = 0; i < AB_OFF_TAB_COUNT; i++) {
            if (in_obj(s_tab_btn[i], x, y, 4)) {
                s_off_tab = ab_office_tab_set(i);
                office_tab_paint();
                return AB_WUI_ACT_NONE;
            }
        }
        if (s_off_tab != AB_OFF_TAB_HABLAR) {
#ifdef AB_PATIO_FEED
            if (s_off_tab == AB_OFF_TAB_APROBAR && s_tab_apr_id[0]) {
                if (in_obj(s_tab_apr_ok, x, y, 6)) {
                    ab_patio_approval_resolve(s_tab_apr_id, true);
                    s_tab_apr_id[0] = 0;
                    office_tab_paint();
                    return AB_WUI_ACT_NONE;
                }
                if (in_obj(s_tab_apr_no, x, y, 6)) {
                    ab_patio_approval_resolve(s_tab_apr_id, false);
                    s_tab_apr_id[0] = 0;
                    office_tab_paint();
                    return AB_WUI_ACT_NONE;
                }
            }
#endif
            if (s_arrow[0] && in_obj(s_arrow[0], x, y, 4)) { return AB_WUI_ACT_PREV; }
            if (s_arrow[1] && in_obj(s_arrow[1], x, y, 4)) { return AB_WUI_ACT_NEXT; }
            return AB_WUI_ACT_NONE;
        }
#ifdef AB_PATIO_FEED
        if (s_dm && (in_obj(s_chat_entry, x, y, 4) || in_obj(s_off_dm, x, y, 5))) { return AB_WUI_ACT_DM; }
#endif
        if (s_arrow[0] && in_obj(s_arrow[0], x, y, 4)) { return AB_WUI_ACT_PREV; }
        if (s_arrow[1] && in_obj(s_arrow[1], x, y, 4)) { return AB_WUI_ACT_NEXT; }
        if (in_obj(s_btn[0], x, y, 6)) { return AB_WUI_ACT_STATS; }
        if (in_obj(s_btn[1], x, y, 6)) { return AB_WUI_ACT_AGENT; }
        if (in_obj(s_btn[2], x, y, 6)) { return AB_WUI_ACT_TALK; }
        if (in_obj(s_btn[3], x, y, 6)) { return AB_WUI_ACT_APPROVE; }
        if (in_obj(s_badge, x, y, 6)) { return AB_WUI_ACT_APPROVE; }
        if (in_obj(s_pp_bowl, x, y, 14)) { return AB_WUI_ACT_FEED; }   /* 0.6.0-e: office care */
        if (in_obj(s_pp_ball, x, y, 8)) { return AB_WUI_ACT_PLAY; }
        if (in_obj(s_pp_moon, x, y, 8)) { return AB_WUI_ACT_NAP; }
        if (in_obj(s_pp_tidy, x, y, 8) || (s_stats_on && in_obj(s_stat_l[3], x, y, 14))) { return AB_WUI_ACT_TIDY; }
        return AB_WUI_ACT_CARESS;
    case AB_WUI_POKEPET:
        if (in_obj(s_pp_bowl, x, y, 14)) { return AB_WUI_ACT_FEED; }
        if (in_obj(s_pp_ball, x, y, 6)) { return AB_WUI_ACT_PLAY; }
        if (in_obj(s_pp_moon, x, y, 6)) { return AB_WUI_ACT_NAP; }
        for (int i = 0; i < 4; i++) {
            if (in_obj(s_pp_chip[i], x, y, 4) && s_pp && s_pp_chip_first >= 0) { if (arg) { *arg = s_pp_chip_first + i; } return AB_WUI_ACT_AGENT; }
        }
        return AB_WUI_ACT_CARESS;
    default:
        return AB_WUI_ACT_NONE;
    }
}
