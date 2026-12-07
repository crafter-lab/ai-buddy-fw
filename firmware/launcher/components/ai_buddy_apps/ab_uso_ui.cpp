/* ai-buddy 0.5.9-d: Uso (see ab_uso_ui.hpp). Project code, example data only. */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbUso"
#include "esp_lib_utils.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#include "ab_uso_ui.hpp"
#include "ab_hub_hook.h"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_system.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_digits_64)

namespace ai_buddy::uso {

static constexpr uint32_t kText = 0xF5F5F7, kDim = 0x8B95A7, kFaint = 0x262B33, kCard = 0x141A24, kAmber = 0xF59E0B, kRed = 0xEF4444, kOrange = 0xFFB020;
static constexpr int kC = 233, kSwipeMin = 70, kTapMax = 20, kBezelMin = 150;
static constexpr float kStepDeg = 24.0f;

static const Agent kA[] = {
    {"Claude Code", 0xD97757, 74, "$19,40", 38, "l\xC3\xADmite 5 h \xC2\xB7 renueva 1 h 40 m", "5 h limit \xC2\xB7 resets in 1 h 40 m", "6,9 M tok", 52, "Hub Mac"},
    {"Grok Bot", 0xF5F5F7, 58, "$11,20", 29, "cuota xAI \xC2\xB7 ciclo diario", "xAI quota \xC2\xB7 daily cycle", "5,3 M tok", 41, "caja"},
    {"Orca", 0x9CA3AF, 34, "$6,10", 16, "cuota mensual", "monthly quota", "2,2 M tok", 27, "Hub Mac"},
    {"Meta Muse", 0x6EC6F0, 24, "$3,10", 9, "cuota mensual \xC2\xB7 privado", "monthly quota \xC2\xB7 private", "1,6 M tok", 18, "Hub Mac"},
    {"Codex", 0x7C9CF5, 21, "$1,40", 4, "cuota mensual", "monthly quota", "0,9 M tok", 15, "Hub Mac"},
    {"Antigravity", 0x3B82F6, 14, "$0,90", 2, "cuota mensual", "monthly quota", "0,6 M tok", 9, "Hub Mac"},
    {"Hermes", 0xA78BFA, 9, "$0,50", 1, "local", "local", "0,4 M tok", 6, "caja"},
    {"xiaozhi", 0x8B7FD6, 12, "gratis", 1, "voz local / cloud", "voice local / cloud", "0,3 M tok", 8, "aparato"},
};
static constexpr int kN = (int)(sizeof kA / sizeof kA[0]);
int agent_count() { return kN; }
const Agent &agent(int i) { return kA[(i % kN + kN) % kN]; }

enum View : int { V_TOTAL, V_AGENT, V_PROV, V_PICK, V_DETAIL, V_WARN, V_LIMIT, V_NOHUB };
static lv_obj_t *s_root, *s_x, *s_cv;
static int s_view = V_TOTAL, s_sel = 0;
static lv_point_t s_p0; static bool s_drag, s_bezel, s_bezel_moved; static float s_ang_acc, s_ang_last, s_ang_total;
static ab_hub_uso_t *s_uso_ptr;
static ab_hub_uso_t *uso_mem()
{
    if (!s_uso_ptr) {
#ifdef ESP_PLATFORM
        s_uso_ptr = (ab_hub_uso_t *)heap_caps_calloc(1, sizeof(ab_hub_uso_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        s_uso_ptr = (ab_hub_uso_t *)calloc(1, sizeof(ab_hub_uso_t));
#endif
    }
    return s_uso_ptr;
}
#define s_uso_cur (*uso_mem())
static bool s_uso_live_mode;
static lv_timer_t *s_uso_tmr;

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
static const char *L(const char *es, const char *en) { return language() == LANG_EN ? en : es; }
static void paint();

static lv_obj_t *xt(const lv_font_t *f, uint32_t c, const char *t, int y, lv_obj_t *p = nullptr, lv_align_t al = LV_ALIGN_TOP_MID, int x = 0)
{
    lv_obj_t *l = lv_label_create(p ? p : s_x);
    lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, t); lv_obj_align(l, al, x, y);
    return l;
}
static lv_obj_t *xbox(lv_obj_t *p, int w, int h, uint32_t bg, int radius)
{
    lv_obj_t *o = lv_obj_create(p ? p : s_x);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h); lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}
static void hdr(const char *h, const char *sub, uint32_t subc, int y = 92)
{
    lv_obj_t *a = xt(&ab_font_hanken_14, kDim, h, y); lv_obj_set_style_text_letter_space(a, 2, 0);
    if (sub) { xt(&ab_font_hanken_14, subc, sub, y + 22); }
}
static void dots(int n, int cur, int y = 412)
{
    for (int i = 0; i < n; i++) {
        lv_obj_t *d = xbox(nullptr, 7, 7, i == cur ? sys::accent() : 0x3A3A3A, 4);
        lv_obj_align(d, LV_ALIGN_TOP_MID, (i - (n - 1) / 2.0f) * 14, y);
    }
}
static void big_pct(int pct, uint32_t col, int y)   /* digits font + "%" in Hanken (the digits font has no %) */
{
    char b[8]; snprintf(b, sizeof b, "%d", pct);
    lv_obj_t *n = xt(&ab_font_digits_64, col, b, y);
    lv_obj_t *p = xt(&ab_font_hanken_30, col, "%", y + 22);
    lv_obj_update_layout(n);
    lv_obj_align_to(p, n, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -8);
}
static void row(lv_obj_t *p, int y, uint32_t dot, const char *name, const char *sub, const char *right, const char *right2, int bar, uint32_t barc)
{
    lv_obj_t *r = xbox(p, 300, sub ? 46 : 40, kCard, 10);
    lv_obj_align(r, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_t *d = xbox(r, 12, 12, dot, 6); lv_obj_align(d, LV_ALIGN_LEFT_MID, 12, 0);
    xt(&ab_font_hanken_14, kText, name, sub ? 5 : 3, r, LV_ALIGN_TOP_LEFT, 32);
    if (sub) { xt(&ab_font_hanken_14, kDim, sub, 24, r, LV_ALIGN_TOP_LEFT, 32); }
    xt(&ab_font_hanken_14, kText, right, sub ? 5 : 3, r, LV_ALIGN_TOP_RIGHT, -12);
    if (right2) { xt(&ab_font_hanken_14, kDim, right2, 24, r, LV_ALIGN_TOP_RIGHT, -12); }
    lv_obj_t *tr = xbox(r, 70, 5, 0x2B3340, 3); lv_obj_align(tr, LV_ALIGN_LEFT_MID, sub ? 126 : 140, sub ? 0 : 10);
    lv_obj_t *br = xbox(tr, 70 * bar / 100, 5, barc, 3); lv_obj_align(br, LV_ALIGN_LEFT_MID, 0, 0);
}

static uint32_t s_ring_col; static int s_ring_pct; static int s_ring_kind;   /* 0 none, 1 arc, 2 full ring */
static void draw_cv(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    if (s_ring_kind == 1) {   /* track + value arc, from the bottom-left (135 deg) clockwise over 270 deg */
        lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
        a.center.x = kC; a.center.y = kC; a.radius = 206; a.width = 12; a.rounded = 1;
        a.start_angle = 135; a.end_angle = 45; a.color = lv_color_hex(0x23272E); lv_draw_arc(layer, &a);
        if (s_ring_pct > 0) { a.end_angle = 135 + s_ring_pct * 270 / 100; a.color = lv_color_hex(s_ring_col); lv_draw_arc(layer, &a); }
    } else if (s_ring_kind == 2) {
        lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
        a.center.x = kC; a.center.y = kC; a.radius = 200; a.width = 4; a.start_angle = 0; a.end_angle = 360; a.color = lv_color_hex(s_ring_col);
        lv_draw_arc(layer, &a);
    } else if (s_ring_kind == 3) {   /* agent picker: the big coloured circle and the 8 position marks */
        lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
        a.center.x = kC; a.center.y = 216; a.radius = 74; a.width = 4; a.start_angle = 0; a.end_angle = 360; a.color = lv_color_hex(s_ring_col);
        lv_draw_arc(layer, &a);
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = LV_RADIUS_CIRCLE; r.bg_color = lv_color_hex(s_ring_col);
        lv_area_t c = {kC - 34, 216 - 34, kC + 34, 216 + 34}; lv_draw_rect(layer, &r, &c);
        for (int i = 0; i < kN; i++) {
            const int32_t ang = -90 + (i - s_sel) * 24;
            const int32_t sn = lv_trigo_sin(ang), cs = lv_trigo_cos(ang);
            lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.radius = LV_RADIUS_CIRCLE;
            d.bg_color = lv_color_hex(i == s_sel ? sys::accent() : 0x4B5563);
            const int x = kC + (cs * 196 >> LV_TRIGO_SHIFT), y = kC + (sn * 196 >> LV_TRIGO_SHIFT), q = i == s_sel ? 6 : 3;
            lv_area_t ar = {x - q, y - q, x + q, y + q}; lv_draw_rect(layer, &d, &ar);
        }
    } else if (s_ring_kind == 4) {   /* warning triangle (limit) */
        lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t); t.color = lv_color_hex(kRed);
        t.p[0].x = kC; t.p[0].y = 96; t.p[1].x = kC - 26; t.p[1].y = 142; t.p[2].x = kC + 26; t.p[2].y = 142; lv_draw_triangle(layer, &t);
        t.color = lv_color_black(); t.p[0].x = kC; t.p[0].y = 106; t.p[1].x = kC - 18; t.p[1].y = 137; t.p[2].x = kC + 18; t.p[2].y = 137; lv_draw_triangle(layer, &t);
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.bg_color = lv_color_hex(kRed); r.radius = 2;
        lv_area_t a1 = {kC - 2, 114, kC + 2, 128}; lv_draw_rect(layer, &r, &a1);
        lv_area_t a2 = {kC - 2, 131, kC + 2, 134}; lv_draw_rect(layer, &r, &a2);
        lv_draw_arc_dsc_t a; lv_draw_arc_dsc_init(&a);
        a.center.x = kC; a.center.y = kC; a.radius = 200; a.width = 4; a.start_angle = 0; a.end_angle = 360; a.color = lv_color_hex(0xC0392B);
        lv_draw_arc(layer, &a);
    } else if (s_ring_kind == 5) {   /* sin hub: a dim monitor */
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = 10; r.bg_opa = LV_OPA_TRANSP; r.border_width = 8; r.border_color = lv_color_hex(0x6B7280);
        lv_area_t a = {kC - 44, 96, kC + 44, 156}; lv_draw_rect(layer, &r, &a);
        lv_draw_rect_dsc_t s; lv_draw_rect_dsc_init(&s); s.bg_color = lv_color_hex(0x6B7280); s.radius = 3;
        lv_area_t st = {kC - 5, 156, kC + 5, 170}; lv_draw_rect(layer, &s, &st);
        lv_area_t ft = {kC - 26, 168, kC + 26, 175}; lv_draw_rect(layer, &s, &ft);
    }
}

static void paint()
{
    if (!s_root) { return; }
    lv_obj_clean(s_x);
    s_ring_kind = 0;
    char b[96];
    const Agent &a = agent(s_sel);
    switch (s_view) {
    case V_TOTAL: {
        const ab_hub_ops_t *ho = ab_hub_ops();
        const bool live = s_uso_live_mode && ho && ho->uso_poll && s_uso_cur.valid;
        const int pct = live ? s_uso_cur.tot_pct : 68;
        s_ring_kind = 1; s_ring_pct = pct; s_ring_col = live && pct >= 90 ? kAmber : sys::accent();
        lv_obj_t *ch = xbox(nullptr, 130, 22, live ? 0x0F2A22 : 0x2A2110, 11); lv_obj_align(ch, LV_ALIGN_TOP_MID, 0, 72);
        xt(&ab_font_hanken_14, live ? 0x22C55E : kAmber, live ? L("En vivo \xC2\xB7 Mac", "Live \xC2\xB7 Mac") : L("Pr\xC3\xB3ximamente", "Coming soon"), 0, ch, LV_ALIGN_CENTER, 0);
        hdr(L("USO ACUMULADO \xC2\xB7 MES", "USAGE \xC2\xB7 MONTH"), nullptr, 0, 104);
        big_pct(pct, kText, 128);
        xt(&ab_font_hanken_14, sys::accent(), L("de cuota mensual", "of the monthly quota"), 206);
        lv_obj_t *c1 = xbox(nullptr, 120, 52, kCard, 10); lv_obj_align(c1, LV_ALIGN_TOP_MID, -66, 236);
        xt(&ab_font_hanken_16, kText, (live && s_uso_cur.tot_tok[0]) ? s_uso_cur.tot_tok : "18,4 M", 6, c1);
        xt(&ab_font_hanken_14, kDim, live ? L("tokens 30 d", "tokens 30 d") : L("tokens \xC2\xB7 Ejemplo", "tokens \xC2\xB7 Example"), 28, c1);
        lv_obj_t *c2 = xbox(nullptr, 120, 52, kCard, 10); lv_obj_align(c2, LV_ALIGN_TOP_MID, 66, 236);
        xt(&ab_font_hanken_16, kText, (live && s_uso_cur.tot_cost[0]) ? s_uso_cur.tot_cost : "$42,80", 6, c2);
        xt(&ab_font_hanken_14, kDim, live ? L("costo est.", "est. cost") : L("costo est. \xC2\xB7 Ej.", "est. cost \xC2\xB7 Ex."), 28, c2);
        if (live) {
            snprintf(b, sizeof b, L("%d agentes activos \xC2\xB7 0 llaves aqu\xC3\xAD", "%d active agents \xC2\xB7 0 keys here"), s_uso_cur.active_n);
            xt(&ab_font_hanken_14, sys::accent(), b, 304);
            xt(&ab_font_hanken_14, 0x6B7280, L("desliza: vistas \xC2\xB7 Hub Mac en vivo", "swipe: views \xC2\xB7 Mac Hub live"), 328);
        } else {
            xt(&ab_font_hanken_14, sys::accent(), L("dic \xC2\xB7 5 agentes \xC2\xB7 Ejemplo", "Dec \xC2\xB7 5 agents \xC2\xB7 Example"), 304);
            xt(&ab_font_hanken_14, 0x6B7280, L("desliza: vistas \xC2\xB7 sin hub todav\xC3\xAD" "a", "swipe: views \xC2\xB7 no hub yet"), 328);
        }
        dots(3, 0, 380);
        break;
    }
    case V_AGENT: {
        const ab_hub_ops_t *ho = ab_hub_ops();
        const bool live = s_uso_live_mode && ho && ho->uso_poll && s_uso_cur.valid;
        hdr(L("POR AGENTE \xC2\xB7 MES", "BY AGENT \xC2\xB7 MONTH"),
            live ? L("toca: anillo \xC2\xB7 en vivo", "tap: ring \xC2\xB7 live") : L("toca: abrir anillo \xC2\xB7 Ejemplo", "tap: open the ring \xC2\xB7 Example"),
            sys::accent(), 82);
        static const int kIdx[4] = {0, 1, 2, 3};
        for (int i = 0; i < 5; i++) {
            char sh[16];
            if (i < 4) {
                const int idx = kIdx[i];
                const Agent &g = kA[idx];
                const int share = live ? s_uso_cur.a_share[idx] : g.share;
                const char *cost = (live && s_uso_cur.a_cost[idx][0]) ? s_uso_cur.a_cost[idx] : g.cost;
                snprintf(sh, sizeof sh, "%d %%", share);
                row(nullptr, 130 + i * 50, g.col, g.name, nullptr, cost, sh, (share * 2) > 100 ? 100 : (share * 2), g.col);
            } else {
                row(nullptr, 130 + i * 50, 0x8B7FD6, L("Resto (4)", "Others (4)"), nullptr, live ? "local" : "$3,00", live ? "-" : "8 %", 16, 0x8B7FD6);
            }
        }
        dots(3, 1, 392);
        break;
    }
    case V_PROV: {
        hdr(L("POR PROVEEDOR \xC2\xB7 MES", "BY PROVIDER \xC2\xB7 MONTH"), L("conectores del Hub \xC2\xB7 Ejemplo", "Hub connectors \xC2\xB7 Example"), 0x60A5FA, 82);
        struct P { const char *n, *s, *c, *pc; int bar; uint32_t col; };
        const P kP[5] = {{"Anthropic", "Claude \xC2\xB7 Orca", "$19,40", "74 %", 74, 0xD97757}, {"xAI", L("Grok Bot (caja)", "Grok Bot (box)"), "$11,20", "58 %", 58, 0xF5F5F7},
                         {"OpenAI", "Codex \xC2\xB7 Meta M.", "$8,60", "42 %", 42, 0x7C9CF5}, {"Google", "Antigravity", "$3,60", "21 %", 21, 0x3B82F6},
                         {"xiaozhi", L("voz local/cloud", "voice local/cloud"), L("gratis", "free"), "12 %", 12, 0x8B7FD6}};
        for (int i = 0; i < 5; i++) { row(nullptr, 128 + i * 52, kP[i].col, kP[i].n, kP[i].s, kP[i].c, kP[i].pc, kP[i].bar, kP[i].col); }
        dots(3, 2, 400);
        break;
    }
    case V_PICK: {
        s_ring_kind = 3; s_ring_col = a.col;
        snprintf(b, sizeof b, L("Uso \xC2\xB7 %d/%d", "Usage \xC2\xB7 %d/%d"), s_sel + 1, kN);
        xt(&ab_font_hanken_14, kAmber, b, 108);
        xt(&ab_font_hanken_22, kText, a.name, 306);
        xt(&ab_font_hanken_14, kDim, L("gira 24\xC2\xB0 \xC2\xB7 tope \xC2\xB7 toca detalle", "turn 24\xC2\xB0 \xC2\xB7 end stop \xC2\xB7 tap detail"), 344);
        break;
    }
    case V_DETAIL: {
        const ab_hub_ops_t *ho = ab_hub_ops();
        const bool live = s_uso_live_mode && ho && ho->uso_poll && s_uso_cur.valid && s_sel >= 0 && s_sel < 8;
        const int pct = live ? s_uso_cur.a_pct[s_sel] : a.pct;
        s_ring_kind = 1; s_ring_pct = pct; s_ring_col = a.col;
        snprintf(b, sizeof b, L("USO \xC2\xB7 %s", "USAGE \xC2\xB7 %s"), a.name);
        for (char *q = b; *q; q++) { if (*q >= 'a' && *q <= 'z') { *q = (char)(*q - 32); } }
        hdr(b, nullptr, 0, 82);
        lv_obj_t *mk = xbox(nullptr, 26, 26, a.col, 13); lv_obj_align(mk, LV_ALIGN_TOP_MID, 0, 110);
        big_pct(pct, kText, 146);
        xt(&ab_font_hanken_14, kText, L(a.quota_es, a.quota_en), 222);
        lv_obj_t *c = xbox(nullptr, 230, 50, kCard, 10); lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 250);
        if (live) {
            const char *tok = s_uso_cur.a_tok[s_sel][0] ? s_uso_cur.a_tok[s_sel] : "-";
            const char *cost = s_uso_cur.a_cost[s_sel][0] ? s_uso_cur.a_cost[s_sel] : "-";
            snprintf(b, sizeof b, "%s \xC2\xB7 %s \xC2\xB7 %s", tok, cost, L("En vivo", "Live"));
            xt(&ab_font_hanken_14, kText, b, 6, c);
            const char *stl = s_uso_cur.a_st[s_sel] == 1 ? L("activo en Mac", "active on Mac")
                            : s_uso_cur.a_st[s_sel] == 2 ? L("esperando toque", "waiting tap")
                                                         : L("en reposo", "idle");
            snprintf(b, sizeof b, "%s \xC2\xB7 v\xC3\xAD" "a %s", stl, a.via);
            xt(&ab_font_hanken_14, kDim, b, 27, c);
        } else {
            snprintf(b, sizeof b, "%s \xC2\xB7 %s \xC2\xB7 %s", a.tok, a.cost, L("Ejemplo", "Example"));
            xt(&ab_font_hanken_14, kText, b, 6, c);
            snprintf(b, sizeof b, L("semana: %d %% \xC2\xB7 v\xC3\xAD" "a %s", "week: %d %% \xC2\xB7 via %s"), a.week, a.via);
            xt(&ab_font_hanken_14, kDim, b, 27, c);
        }
        xt(&ab_font_hanken_14, sys::accent(), L("gira 24\xC2\xB0: otro agente", "turn 24\xC2\xB0: other agent"), 318);
        break;
    }
    case V_WARN: {
        s_ring_kind = 2; s_ring_col = 0xA16207;
        xt(&ab_font_hanken_14, kAmber, L("AVISO DE USO", "USAGE WARNING"), 104);
        lv_obj_t *mk = xbox(nullptr, 40, 40, 0xD97757, 20); lv_obj_align(mk, LV_ALIGN_TOP_MID, 0, 136);
        xt(&ab_font_hanken_30, kOrange, L("Claude al 90 %", "Claude at 90 %"), 196);
        xt(&ab_font_hanken_14, kText, L("quedan ~25 min \xC2\xB7 $4,20 disp.", "~25 min left \xC2\xB7 $4.20 avail."), 240);
        lv_obj_t *c = xbox(nullptr, 230, 30, kCard, 8); lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 270);
        xt(&ab_font_hanken_14, kAmber, L("umbral Hub: 80 / 90 % \xC2\xB7 Ejemplo", "Hub threshold: 80 / 90 % \xC2\xB7 Example"), 0, c, LV_ALIGN_CENTER, 0);
        xt(&ab_font_hanken_14, kDim, L("aviso tambi\xC3\xA9n en Bloqueo y Home", "also shown on Lock and Home"), 318);
        break;
    }
    case V_LIMIT: {
        s_ring_kind = 4;
        xt(&ab_font_hanken_14, kRed, L("L\xC3\x8DMITE ALCANZADO", "LIMIT REACHED"), 158);
        xt(&ab_font_hanken_22, kText, "Anthropic 100 %", 184);
        xt(&ab_font_hanken_14, kDim, L("se renueva a las 18:00 \xC2\xB7 Ejemplo", "resets at 18:00 \xC2\xB7 Example"), 218);
        lv_obj_t *c = xbox(nullptr, 240, 46, kCard, 8); lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 248);
        xt(&ab_font_hanken_14, sys::accent(), L("xiaozhi y otros agentes siguen", "xiaozhi and other agents go on"), 5, c);
        xt(&ab_font_hanken_14, kDim, L("Pr\xC3\xB3ximamente \xC2\xB7 regla sin solo color", "Coming soon \xC2\xB7 not colour alone"), 25, c);
        xt(&ab_font_hanken_14, sys::accent(), L("toca: ver proveedores", "tap: see providers"), 312);
        break;
    }
    case V_NOHUB: default: {
        s_ring_kind = 5;
        xt(&ab_font_hanken_30, kText, L("Sin hub", "No hub"), 196);
        xt(&ab_font_hanken_14, kDim, L("Mac y caja no responden", "Mac and box do not answer"), 238);
        lv_obj_t *c = xbox(nullptr, 230, 26, kCard, 8); lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 264);
        xt(&ab_font_hanken_14, kAmber, L("\xC3\xBAltimo dato: hace 3 h \xC2\xB7 Ejemplo", "last data: 3 h ago \xC2\xB7 Example"), 0, c, LV_ALIGN_CENTER, 0);
        lv_obj_t *bt = xbox(nullptr, 180, 38, sys::accent(), 19); lv_obj_align(bt, LV_ALIGN_TOP_MID, 0, 304);
        xt(&ab_font_hanken_16, 0x001018, L("Emparejar Mac", "Pair the Mac"), 0, bt, LV_ALIGN_CENTER, 0);
        xt(&ab_font_hanken_14, 0x6B7280, L("no borra ni inventa ceros", "never erases or makes up zeros"), 354);
        break;
    }
    }
    lv_obj_invalidate(s_cv);
}

void hide()
{
    if (!visible()) { return; }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clean(s_x);   /* freed on exit */
}
static void go(int v) { s_view = v; ab_sfx_play(AB_SFX_TICK); paint(); }
static void rotate(int d)
{
    if (s_view != V_PICK && s_view != V_DETAIL) { return; }
    const int n = s_sel + d;
    if (n < 0 || n >= kN) { ab_sfx_play(AB_SFX_ERROR); return; }   /* end stop, as on the sheet */
    s_sel = n; ab_sfx_play(AB_SFX_TICK); paint();
}
static float angle_of(const lv_point_t &p) { return atan2f((float)(p.y - kC), (float)(p.x - kC)) * 180.0f / (float)M_PI; }
static void bezel_track(const lv_point_t &p)
{
    const float a = angle_of(p);
    float d = a - s_ang_last;
    if (d > 180) { d -= 360; } else if (d < -180) { d += 360; }
    s_ang_last = a; s_ang_acc += d; s_ang_total += d;
    while (s_ang_acc >= kStepDeg) { s_ang_acc -= kStepDeg; s_bezel_moved = true; rotate(+1); }
    while (s_ang_acc <= -kStepDeg) { s_ang_acc += kStepDeg; s_bezel_moved = true; rotate(-1); }
}
static void gesture(int dx, int dy, int dt_ms)
{
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (dy >= kSwipeMin && ay > ax) {   /* back one level, then close */
        if (s_view == V_DETAIL) { go(V_PICK); }
        else if (s_view == V_PICK) { go(V_AGENT); }
        else { ab_sfx_play(AB_SFX_BACK); hide(); }
        return;
    }
    if (ax >= kSwipeMin && ax > ay && s_view <= V_PROV) { go((s_view + (dx < 0 ? 1 : 2)) % 3); return; }
    if (ax < kTapMax && ay < kTapMax && dt_ms < 700) {
        if (s_view == V_AGENT) { go(V_PICK); }
        else if (s_view == V_PICK) { go(V_DETAIL); }
        else if (s_view == V_LIMIT) { go(V_PROV); }
        else if (s_view == V_WARN || s_view == V_NOHUB) { go(V_TOTAL); }
    }
}
static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    static uint32_t t0;
    if (code == LV_EVENT_PRESSED) {
        s_p0 = p; t0 = lv_tick_get(); s_drag = true;
        const int rx = p.x - kC, ry = p.y - kC;
        s_bezel = (s_view == V_PICK || s_view == V_DETAIL) && (rx * rx + ry * ry) >= kBezelMin * kBezelMin;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_RELEASED && s_drag) {
        s_drag = false;
        if (s_bezel) {
            bezel_track(p);
            const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) { return; }
        }
        gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(t0));
    }
}
static void build()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);
    s_cv = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_cv); lv_obj_set_size(s_cv, 466, 466);
    lv_obj_remove_flag(s_cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cv, draw_cv, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_x = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_x); lv_obj_set_size(s_x, 466, 466);
    lv_obj_remove_flag(s_x, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}
static void uso_tick(lv_timer_t *)
{
    if (!visible() || !s_uso_live_mode) { return; }
    const ab_hub_ops_t *ho = ab_hub_ops();
    if (!ho || !ho->uso_poll) { return; }
    ab_hub_uso_t u = {};
    if (ho->uso_poll(&u)) {
        s_uso_cur = u;
        paint();
    }
}
void open()
{
    if (!s_root) { build(); }
    s_view = V_TOTAL; s_sel = 0; s_uso_live_mode = true;
    const ab_hub_ops_t *ho = ab_hub_ops();
    if (ho && ho->uso_poll) {
        ab_hub_uso_t u = {};
        ho->uso_poll(&u);
        if (u.valid) { s_uso_cur = u; }
        if (ho->uso_req && ho->state() == AB_HUB_SESSION) { ho->uso_req(); }
        if (!s_uso_tmr) { s_uso_tmr = lv_timer_create(uso_tick, 500, nullptr); }
    }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
    ESP_UTILS_LOGI("uso: open (%s)", s_uso_cur.valid ? "live" : "example");
}
void sim_view(int view, int ag)
{
    if (!s_root) { build(); }
    s_uso_live_mode = false;
    s_view = view; s_sel = ag < 0 ? 0 : ag >= kN ? kN - 1 : ag;
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
}

} // namespace ai_buddy::uso
