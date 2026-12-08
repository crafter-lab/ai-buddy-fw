/* ai-buddy 0.5.8: Desktop on the device (see ab_desk_ui.hpp). Project code. */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "lvgl.h"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbDesk"
#include "esp_lib_utils.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#include "ab_desk_ui.hpp"
#include "ab_icons.h"
#include "ab_sfx.h"
#include "ab_i18n.hpp"
#include "ab_hub_hook.h"
#include "ab_qr.h"
#include "ab_imu.h"
#include "ab_system.hpp"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)
LV_FONT_DECLARE(ab_font_digits_64)

static const ab_hub_ops_t *s_hub_ops;   /* 0.6.1: set by main/link/ab_hub_dev.c when AB_HUB_LINK is on */
extern "C" void ab_hub_set_ops(const ab_hub_ops_t *ops) { s_hub_ops = ops; }
extern "C" const ab_hub_ops_t *ab_hub_ops(void) { return s_hub_ops; }

namespace ai_buddy::desk {

enum Scr : int { S_HUB, S_PAIR, S_QR, S_DIAL, S_TS, S_SOON,
                 /* 0.5.9-d (sheet 09): example screens, local only */
                 S_TRACK, S_POINT, S_TERM, S_READ, S_CHAT, S_CHATOK, S_HOME, S_HOMEACT, S_ENV, S_TSDOWN };
static constexpr uint32_t kTeal = 0x2EE6A6, kText = 0xF5F5F7, kDim = 0x8B95A7, kFaint = 0x2B3340, kRed = 0xEF4444, kGreen = 0x34D399, kAmber = 0xF59E0B;
static constexpr int kC = 233, kSwipeMin = 70, kTapMax = 20, kBezelMin = 150;
static constexpr float kStepDeg = 24.0f;

/* the example QR (29x29, version 3, encodes the text AIBUDDY-EXAMPLE-NOT-A-PAIRING-CODE): rows as bit masks, MSB = left module */
static constexpr int kQrN = 29;
static const uint32_t kQr[kQrN] = {
    0x1FDB3D7F, 0x104DD441, 0x1756795D, 0x174D4F5D, 0x174CEB5D, 0x10512141, 0x1FD5557F, 0x000E7100, 0x146CCF25, 0x1C1ECBCA, 0x05C520A6, 0x17A08A45, 0x0D48B9B2, 0x10A11232, 0x02E7DF47, 0x1E037430, 0x1469CD75, 0x0814CFE4, 0x1D502299, 0x023D8956, 0x1BF7BBF4, 0x001C111A, 0x1FD3DF53, 0x10457712, 0x1742CFF3, 0x174A4FD6, 0x175CE283, 0x10484B21, 0x1FD9F937
};

static lv_obj_t *s_root, *s_cv, *s_glyph, *s_hdr, *s_title, *s_sub, *s_foot, *s_hint, *s_warn, *s_btn, *s_btn_l, *s_chip, *s_chip_l, *s_big;
static lv_obj_t *s_dig[3], *s_card[3], *s_dot[3], *s_cn[3], *s_cs[3];
static int s_scr = S_HUB, s_stop;
static int s_code[3] = {0, 0, 0}, s_cur;
static int s_hub_seen = -1; static uint32_t s_pin_seen;
static inline int code_mod() { return s_hub_ops ? AB_HUB_SAS_MOD : 10; }   /* real pairing: 0..99 (PROTOCOL.md) */
static int s_bright = 72, s_vol = 44, s_dmode;
static lv_obj_t *s_x;                            /* 0.5.9-d: the example screens are rebuilt in here on every paint and freed on hide */
static int s_term_off, s_page, s_sent, s_opened;   /* terminal scroll, reader page, chat sent, lock opened (examples) */
static bool s_home_on[2] = {true, false}, s_muted;
static lv_point_t s_p0; static bool s_drag, s_bezel, s_bezel_moved; static float s_ang_acc, s_ang_last, s_ang_total;
/* 0.6.4-b: fast single-object Trackpad/Laser glow & Presentation timer/laser state */
static lv_obj_t *s_trk_glow, *s_trk_core, *s_pres_tmr_lbl;
static lv_point_t s_trk_last = {0, 0};
static int s_trk_acc_x, s_trk_acc_y;
static uint32_t s_trk_sent_ms, s_pres_sec, s_pres_tick_ms;
static bool s_pres_laser, s_pres_run, s_laser_down;
/* 0.6.5-a: real Tailscale (@net) & AI Environments (@env + persisted selection) */
static ab_hub_net_t s_net_cur;
static ab_hub_env_t s_env_cur = {0, 2, 0, 1, 0};
static int s_env_sel = -1;
/* 0.6.6-a .. 0.6.9-a: live Tunnel/QR state kept in PSRAM so internal SRAM stays >= 45 KB */
typedef struct {
    ab_hub_term_t term;
    ab_hub_read_t read;
    ab_hub_chat_t chat;
    ab_hub_home_t home;
    ab_qr_t dyn_qr;
} desk_live_t;
static desk_live_t *s_lv;
static desk_live_t *live_mem()
{
    if (!s_lv) {
#ifdef ESP_PLATFORM
        s_lv = (desk_live_t *)heap_caps_calloc(1, sizeof(desk_live_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        s_lv = (desk_live_t *)calloc(1, sizeof(desk_live_t));
#endif
    }
    return s_lv;
}
#define s_term_cur (live_mem()->term)
#define s_read_cur (live_mem()->read)
#define s_chat_cur (live_mem()->chat)
#define s_home_cur (live_mem()->home)
#define s_dyn_qr   (live_mem()->dyn_qr)
static int s_chat_qidx;
static int s_home_act_idx = 2;
static const char *chat_reply_text()
{
    static const char *kQuickEs[3] = {"S\xC3\xAD, voy en camino", "Ok, lo reviso ahora", "Te llamo en 10 min"};
    static const char *kQuickEn[3] = {"Yes, on my way", "Ok, checking now", "Call you in 10 min"};
    if (s_chat_qidx == 0 && s_chat_cur.valid && s_chat_cur.draft[0]) { return s_chat_cur.draft; }
    const int qi = (s_chat_qidx > 0 ? s_chat_qidx - 1 : 0) % 3;
    return language() == LANG_EN ? kQuickEn[qi] : kQuickEs[qi];
}
static void load_env_sel()
{
    if (s_env_sel < 0) {
        const int v = (int)sys::ext_int("ai_env", 0);
        s_env_sel = (v >= 0 && v < 4) ? v : 0;
    }
}

static void move_glow(int x, int y, bool red)
{
    if (!s_trk_glow || !s_trk_core) { return; }
    lv_obj_set_style_bg_color(s_trk_glow, lv_color_hex(red ? 0xFF2D2D : kTeal), 0);
    lv_obj_set_style_bg_color(s_trk_core, lv_color_hex(red ? 0xFF3B30 : 0xFFFFFF), 0);
    lv_obj_set_pos(s_trk_glow, x - 26, y - 26);
    lv_obj_remove_flag(s_trk_glow, LV_OBJ_FLAG_HIDDEN);
}
static void hide_glow()
{
    if (s_trk_glow) { lv_obj_add_flag(s_trk_glow, LV_OBJ_FLAG_HIDDEN); }
}

static void rotate(int d);
bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }
bool gyro_nav_allowed()
{
    if (!visible()) { return false; }
    return s_scr == S_DIAL || s_scr == S_TERM || s_scr == S_READ || s_scr == S_CHAT || s_scr == S_PAIR;
}
void step(int d)
{
    if (!gyro_nav_allowed()) { return; }
    rotate(d > 0 ? +1 : -1);
}
static void show(lv_obj_t *o, bool on) { if (on) { lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); } }
static void paint();

static uint32_t mix(uint32_t a, uint32_t b, int t)   /* t 0..255 */
{
    const int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255, br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    return (uint32_t)(((ar + (br - ar) * t / 255) << 16) | ((ag + (bg - ag) * t / 255) << 8) | (ab + (bb - ab) * t / 255));
}

static void draw_cv(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    if (s_scr == S_DIAL) {   /* 50 radial marks over 270 deg, the lit ones teal -> green */
        const int v = s_dmode ? s_vol : s_bright;
        const int lit = (v * 50 + 50) / 100;
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
        l.width = 5; l.round_start = 1; l.round_end = 1;
        for (int i = 0; i < 50; i++) {
            const int32_t ang = 135 + (i * 270) / 49;
            const int32_t s = lv_trigo_sin(ang), c = lv_trigo_cos(ang);
            const bool on = i < lit;
            const int r1 = on ? 176 : 184, r2 = 208;
            l.p1.x = kC + (c * r1 >> LV_TRIGO_SHIFT); l.p1.y = kC + (s * r1 >> LV_TRIGO_SHIFT);
            l.p2.x = kC + (c * r2 >> LV_TRIGO_SHIFT); l.p2.y = kC + (s * r2 >> LV_TRIGO_SHIFT);
            l.color = lv_color_hex(on ? mix(0x1AA37C, kTeal, i * 255 / 49) : kFaint);
            lv_draw_line(layer, &l);
        }
        if (!(s_hub_ops && s_hub_ops->ctl_send)) {
            lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t); t.color = lv_color_hex(kTeal);   /* sim sheet: arrows on the Brillo / Vol chip */
            t.p[0].x = kC - 70; t.p[0].y = 311; t.p[1].x = kC - 62; t.p[1].y = 305; t.p[2].x = kC - 62; t.p[2].y = 317; lv_draw_triangle(layer, &t);
            t.p[0].x = kC + 70; t.p[0].y = 311; t.p[1].x = kC + 62; t.p[1].y = 305; t.p[2].x = kC + 62; t.p[2].y = 317; lv_draw_triangle(layer, &t);
        }
    } else if (s_scr == S_PAIR) {   /* 40 faint marks, the turned position lit; a check under each confirmed digit */
        lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l);
        l.width = 4; l.round_start = 1; l.round_end = 1;
        const int pos = s_code[s_cur] * 40 / code_mod();   /* 10 digits (example) or 100 numbers over 40 marks */
        for (int i = 0; i < 40; i++) {
            const int32_t ang = i * 9 - 90;
            const int32_t s = lv_trigo_sin(ang), c = lv_trigo_cos(ang);
            const int d = (i - pos + 40) % 40;
            const bool lit = d == 0 || d == 1 || d == 39;
            const int r1 = lit ? 186 : 196, r2 = 210;
            l.p1.x = kC + (c * r1 >> LV_TRIGO_SHIFT); l.p1.y = kC + (s * r1 >> LV_TRIGO_SHIFT);
            l.p2.x = kC + (c * r2 >> LV_TRIGO_SHIFT); l.p2.y = kC + (s * r2 >> LV_TRIGO_SHIFT);
            l.color = lv_color_hex(lit ? kTeal : kFaint);
            lv_draw_line(layer, &l);
        }
        l.width = 4; l.color = lv_color_hex(kTeal);
        for (int i = 0; i < s_cur; i++) {
            const int cx = kC + (i - 1) * 76;   /* digit centre */
            l.p1.x = cx - 12; l.p1.y = 244; l.p2.x = cx - 3; l.p2.y = 253; lv_draw_line(layer, &l);
            l.p1.x = cx - 3; l.p1.y = 253; l.p2.x = cx + 13; l.p2.y = 235; lv_draw_line(layer, &l);
        }
    } else if (s_scr == S_TRACK) {   /* 0.6.4-b: static light dot grid + outer scroll rim (never redrawn while dragging) */
        lv_draw_arc_dsc_t rim; lv_draw_arc_dsc_init(&rim);
        rim.center.x = kC; rim.center.y = kC; rim.radius = 204; rim.width = 2; rim.start_angle = 0; rim.end_angle = 360;
        rim.color = lv_color_hex(0x1F2937);
        lv_draw_arc(layer, &rim);
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = LV_RADIUS_CIRCLE; r.bg_color = lv_color_hex(0x2E3848);
        for (int y = -3; y <= 3; y++) {
            for (int x = -3; x <= 3; x++) {
                const int px = kC + x * 44, py = kC + y * 44;
                if ((px - kC) * (px - kC) + (py - kC) * (py - kC) > 170 * 170) { continue; }
                lv_area_t a = {px - 2, py - 2, px + 2, py + 2};
                lv_draw_rect(layer, &r, &a);
            }
        }
    } else if (s_scr == S_POINT) {   /* 0.6.4-b: Presentation outer rim + static red laser crosshair when in laser mode */
        lv_draw_arc_dsc_t c; lv_draw_arc_dsc_init(&c);
        c.center.x = kC; c.center.y = kC; c.radius = 204; c.width = 2; c.start_angle = 0; c.end_angle = 360;
        c.color = lv_color_hex(s_pres_laser ? 0x5C1B1E : 0x1F2937);
        lv_draw_arc(layer, &c);
        if (s_pres_laser) {
            c.center.y = 226; c.radius = 96; c.color = lv_color_hex(0x4A1D20); lv_draw_arc(layer, &c);
            c.radius = 44; c.color = lv_color_hex(0x6B2529); lv_draw_arc(layer, &c);
            lv_draw_line_dsc_t l; lv_draw_line_dsc_init(&l); l.width = 2; l.round_start = 1; l.round_end = 1; l.color = lv_color_hex(0x991B1B);
            const int t[4][4] = {{kC, 226 - 114, kC, 226 - 78}, {kC, 226 + 78, kC, 226 + 114}, {kC - 114, 226, kC - 78, 226}, {kC + 78, 226, kC + 114, 226}};
            for (int i = 0; i < 4; i++) { l.p1.x = t[i][0]; l.p1.y = t[i][1]; l.p2.x = t[i][2]; l.p2.y = t[i][3]; lv_draw_line(layer, &l); }
        }
    } else if (s_scr == S_READ) {   /* example image only when no live hub reader backend */
        if (!(s_hub_ops && s_hub_ops->read_req)) {
            lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = 10; r.bg_color = lv_color_hex(0x1B2433);
            r.border_width = 2; r.border_color = lv_color_hex(0x3B4656);
            lv_area_t a = {kC - 120, 128, kC + 120, 196}; lv_draw_rect(layer, &r, &a);
            lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t); t.color = lv_color_hex(0x3B4656);
            t.p[0].x = kC - 70; t.p[0].y = 194; t.p[1].x = kC - 18; t.p[1].y = 146; t.p[2].x = kC + 34; t.p[2].y = 194; lv_draw_triangle(layer, &t);
            lv_draw_rect_dsc_t sun; lv_draw_rect_dsc_init(&sun); sun.radius = LV_RADIUS_CIRCLE; sun.bg_color = lv_color_hex(kTeal);
            lv_area_t sa = {kC + 52, 148, kC + 72, 168}; lv_draw_rect(layer, &sun, &sa);
        }
    } else if (s_scr == S_CHATOK || s_scr == S_HOMEACT) {   /* the physical-confirmation ring: amber (send) or red (sensitive action) */
        lv_draw_arc_dsc_t c; lv_draw_arc_dsc_init(&c);
        c.center.x = kC; c.center.y = kC; c.radius = 206; c.width = 4; c.start_angle = 0; c.end_angle = 360;
        c.color = lv_color_hex(s_scr == S_CHATOK ? 0xB7791F : 0xDC2626);
        lv_draw_arc(layer, &c);
        if (s_scr == S_HOMEACT) {   /* padlock */
            lv_draw_arc_dsc_t sh; lv_draw_arc_dsc_init(&sh); sh.center.x = kC; sh.center.y = 104; sh.radius = 14; sh.width = 5;
            sh.start_angle = 180; sh.end_angle = 360; sh.color = lv_color_hex(kAmber); lv_draw_arc(layer, &sh);
            lv_draw_rect_dsc_t b; lv_draw_rect_dsc_init(&b); b.radius = 5; b.bg_color = lv_color_hex(kAmber);
            lv_area_t ba = {kC - 20, 102, kC + 20, 132}; lv_draw_rect(layer, &b, &ba);
            lv_draw_rect_dsc_t k; lv_draw_rect_dsc_init(&k); k.radius = LV_RADIUS_CIRCLE; k.bg_color = lv_color_black();
            lv_area_t ka = {kC - 4, 112, kC + 4, 120}; lv_draw_rect(layer, &k, &ka);
        }
    } else if (s_scr == S_TSDOWN) {   /* 3x3 dots, the middle column dim: no tailnet */
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = LV_RADIUS_CIRCLE;
        for (int i = 0; i < 9; i++) {
            const int x = kC + (i % 3 - 1) * 20, y = 162 + (i / 3) * 20;
            r.bg_color = lv_color_hex((i == 4 || i == 1) ? 0x4B5563 : 0x9CA3AF);
            lv_area_t a = {x - 7, y - 7, x + 7, y + 7}; lv_draw_rect(layer, &r, &a);
        }
    } else if (s_scr == S_QR) {
        if (s_hub_ops && s_hub_ops->qr_payload && s_dyn_qr.valid) {
            const int mod = 4, quiet = 16, side = AB_QR_SIZE * mod + 2 * quiet;
            const int x0 = kC - side / 2, y0 = 74;
            lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r);
            r.bg_color = lv_color_white(); r.radius = 12;
            lv_area_t a = {x0, y0, x0 + side - 1, y0 + side - 1};
            lv_draw_rect(layer, &r, &a);
            r.bg_color = lv_color_black(); r.radius = 0;
            for (int y = 0; y < AB_QR_SIZE; y++) {
                for (int x = 0; x < AB_QR_SIZE; x++) {
                    if (!s_dyn_qr.mod[y][x]) { continue; }
                    lv_area_t m = {x0 + quiet + x * mod, y0 + quiet + y * mod, x0 + quiet + x * mod + mod - 1, y0 + quiet + y * mod + mod - 1};
                    lv_draw_rect(layer, &r, &m);
                }
            }
        } else {
            const int mod = 5, quiet = 12, side = kQrN * mod + 2 * quiet;
            const int x0 = kC - side / 2, y0 = 76;
            lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r);
            r.bg_color = lv_color_white(); r.radius = 10;
            lv_area_t a = {x0, y0, x0 + side - 1, y0 + side - 1};
            lv_draw_rect(layer, &r, &a);
            r.bg_color = lv_color_black(); r.radius = 0;
            for (int y = 0; y < kQrN; y++) {
                for (int x = 0; x < kQrN; x++) {
                    if (!((kQr[y] >> (kQrN - 1 - x)) & 1u)) { continue; }
                    lv_area_t m = {x0 + quiet + x * mod, y0 + quiet + y * mod, x0 + quiet + x * mod + mod - 1, y0 + quiet + y * mod + mod - 1};
                    lv_draw_rect(layer, &r, &m);
                }
            }
        }
    }
}

static lv_obj_t *lab(lv_obj_t *p, const lv_font_t *f, uint32_t c)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(l, "");
    return l;
}
static void put(lv_obj_t *l, const char *t, int y)
{
    lv_label_set_text(l, t);
    lv_obj_set_width(l, 340);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
}
static lv_obj_t *pill(lv_obj_t *p, int w, int h, uint32_t bg, lv_opa_t opa, lv_obj_t **lbl, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_bg_opa(b, opa, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    *lbl = lv_label_create(b);
    lv_obj_center(*lbl);
    return b;
}

static void hide_all()
{
    show(s_glyph, false); show(s_hdr, false); show(s_title, false); show(s_sub, false); show(s_foot, false); show(s_hint, false); show(s_warn, false);
    show(s_btn, false); show(s_chip, false); show(s_big, false);
    for (int i = 0; i < 3; i++) { show(s_dig[i], false); show(s_card[i], false); }
    hide_glow();
    s_pres_tmr_lbl = nullptr;
    if (s_x) { lv_obj_clean(s_x); }
}
static const char *L(const char *es, const char *en) { return language() == LANG_EN ? en : es; }
static lv_obj_t *xt(const lv_font_t *f, uint32_t c, const char *t, int x, int y, lv_align_t al = LV_ALIGN_TOP_MID)
{
    lv_obj_t *l = lv_label_create(s_x);
    lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_label_set_text(l, t); lv_obj_align(l, al, x, y);
    return l;
}
static lv_obj_t *xbox(int x, int y, int w, int h, uint32_t bg, uint32_t border, int radius)
{
    lv_obj_t *o = lv_obj_create(s_x);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h); lv_obj_align(o, LV_ALIGN_TOP_MID, x, y);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    if (border) { lv_obj_set_style_border_width(o, 2, 0); lv_obj_set_style_border_color(o, lv_color_hex(border), 0); }
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}
static lv_obj_t *in_t(lv_obj_t *p, const lv_font_t *f, uint32_t c, const char *t, lv_align_t al, int x, int y)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
    lv_label_set_text(l, t); lv_obj_align(l, al, x, y);
    return l;
}
static void hdr2(const char *h, const char *sub, uint32_t subc)   /* small spaced header + coloured status line, as on the sheet */
{
    lv_obj_t *a = xt(&ab_font_hanken_14, kDim, h, 0, 78); lv_obj_set_style_text_letter_space(a, 2, 0);
    if (sub) { xt(&ab_font_hanken_14, subc, sub, 0, 100); }
}
static void toggle(lv_obj_t *p, bool on)
{
    lv_obj_t *t = lv_obj_create(p); lv_obj_remove_style_all(t);
    lv_obj_set_size(t, 46, 26); lv_obj_align(t, LV_ALIGN_RIGHT_MID, -12, 0); lv_obj_set_style_radius(t, 13, 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(on ? 0x22C55E : 0x2B3340), 0); lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *k = lv_obj_create(t); lv_obj_remove_style_all(k);
    lv_obj_set_size(k, 20, 20); lv_obj_align(k, on ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, on ? -3 : 3, 0); lv_obj_set_style_radius(k, 10, 0);
    lv_obj_set_style_bg_color(k, lv_color_white(), 0); lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    lv_obj_remove_flag(k, LV_OBJ_FLAG_CLICKABLE);
}
static void paint_example()
{
    char b[64];
    switch (s_scr) {
    case S_TRACK:
        xt(&ab_font_hanken_14, kDim, "TRACKPAD", 0, 42);
        if (s_hub_ops && s_hub_ops->ptr_send) {
            const bool up = s_hub_ops->state() == AB_HUB_SESSION;
            xt(&ab_font_hanken_14, up ? kGreen : kAmber,
               up ? L("Mac conectado \xC2\xB7 desliza / toca", "Mac connected \xC2\xB7 slide / tap")
                  : L("Esperando al Mac...", "Waiting for Mac..."),
               0, 62);
            xt(&ab_font_hanken_14, 0x6B7280, L("borde: scroll \xC2\xB7 arriba abajo: salir", "rim: scroll \xC2\xB7 top swipe: exit"), 0, 396);
        } else {
            xt(&ab_font_hanken_14, kDim, L("plano \xC2\xB7 Ejemplo", "flat \xC2\xB7 Example"), 0, 394);
        }
        break;
    case S_POINT:
        if (s_pres_laser) {
            xt(&ab_font_hanken_14, kRed, L("L\xC3\x81SER ROJO", "RED LASER"), 0, 42);
            const bool up = s_hub_ops && s_hub_ops->state() == AB_HUB_SESSION;
            xt(&ab_font_hanken_14, up ? kDim : kAmber,
               up ? L("mant\xC3\xA9n y desliza \xC2\xB7 bisel: diapos", "hold & slide \xC2\xB7 rim: slides")
                  : L("Esperando al Mac...", "Waiting for Mac..."),
               0, 64);
            lv_label_set_text(s_chip_l, L("Diapositivas", "Slides"));
            lv_obj_set_size(s_chip, 168, 38); lv_obj_align(s_chip, LV_ALIGN_TOP_MID, 0, 368);
            show(s_chip, true);
        } else {
            const bool up = s_hub_ops && s_hub_ops->state() == AB_HUB_SESSION;
            xt(&ab_font_hanken_14, kDim, L("PRESENTACI\xC3\x93N", "PRESENTATION"), 0, 40);
            xt(&ab_font_hanken_14, up ? kGreen : kAmber,
               up ? L("Mac conectado", "Mac connected") : L("Esperando al Mac...", "Waiting for Mac..."),
               0, 60);
            lv_obj_t *tb = xbox(0, 86, 132, 36, 0x141A24, s_pres_run ? kTeal : 0x2B3544, 18);
            snprintf(b, sizeof b, "%02u:%02u%s", (unsigned)(s_pres_sec / 60), (unsigned)(s_pres_sec % 60), s_pres_run ? " \xC2\xB7" : "");
            s_pres_tmr_lbl = in_t(tb, &ab_font_hanken_16, s_pres_run ? kTeal : kText, b, LV_ALIGN_CENTER, 0, 0);
            lv_obj_t *prev_b = xbox(-94, 138, 134, 158, 0x141A24, 0x2B3544, 20);
            in_t(prev_b, &ab_font_hanken_30, kDim, "<", LV_ALIGN_CENTER, 0, -14);
            in_t(prev_b, &ab_font_hanken_14, kDim, L("Anterior", "Prev"), LV_ALIGN_CENTER, 0, 28);
            lv_obj_t *next_b = xbox(74, 138, 186, 158, 0x0F2A22, kTeal, 20);
            in_t(next_b, &ab_font_hanken_30, kTeal, ">", LV_ALIGN_CENTER, 0, -14);
            in_t(next_b, &ab_font_hanken_16, kText, L("Siguiente", "Next"), LV_ALIGN_CENTER, 0, 28);
            lv_obj_t *lz_b = xbox(-76, 314, 144, 42, 0x3A1215, kRed, 21);
            in_t(lz_b, &ab_font_hanken_14, 0xFCA5A5, L("L\xC3\xA1ser rojo", "Red laser"), LV_ALIGN_CENTER, 0, 0);
            lv_obj_t *bk_b = xbox(76, 314, 144, 42, 0x1B2433, 0x3B4656, 21);
            in_t(bk_b, &ab_font_hanken_14, kText, L("Negro (B)", "Black (B)"), LV_ALIGN_CENTER, 0, 0);
            xt(&ab_font_hanken_14, 0x6B7280, L("bisel: diapos \xC2\xB7 mant\xC3\xA9n Negro: Esc", "rim: slides \xC2\xB7 hold Black: Esc"), 0, 374);
        }
        break;
    case S_TERM: {
        if (s_hub_ops && s_hub_ops->term_cmd) {
            const bool up = s_hub_ops->state() == AB_HUB_SESSION;
            char th[48];
            snprintf(th, sizeof th, "TERMINAL \xC2\xB7 %s", (s_term_cur.valid && s_term_cur.hdr[0]) ? s_term_cur.hdr : "32x16");
            hdr2(th, up ? L("Mac conectado \xC2\xB7 bisel: scroll", "Mac connected \xC2\xB7 rim: scroll") : L("Esperando al Mac...", "Waiting for Mac..."), up ? kGreen : kAmber);
            lv_obj_t *bx = xbox(0, 120, 314, 186, 0x0B111A, 0x2B3544, 10);
            if (s_term_cur.valid && s_term_cur.n > 0) {
                const int max_off = s_term_cur.n > 7 ? s_term_cur.n - 7 : 0;
                const int first = s_term_off > max_off ? max_off : s_term_off;
                for (int i = 0; i < 7 && (first + i) < s_term_cur.n; i++) {
                    const char *ln = s_term_cur.lines[first + i];
                    uint32_t col = kText;
                    if (ln[0] == '#' || ln[0] == '[') col = kGreen;
                    else if (ln[0] == ' ' && (ln[1] == 'M' || ln[1] == '?')) col = kAmber;
                    in_t(bx, &ab_font_hanken_14, col, ln, LV_ALIGN_TOP_LEFT, 10, 8 + i * 24);
                }
            } else {
                in_t(bx, &ab_font_hanken_14, kDim, up ? L("Toca un comando abajo o\nejecuta desde AI Buddy.app", "Tap a command below or\nrun from AI Buddy.app") : L("Conecta tu Mac para\nabrir la terminal", "Connect your Mac to\nopen the terminal"), LV_ALIGN_CENTER, 0, 0);
            }
            static const char *kCmdLbl[4] = {"git", "ls", "ts", "sys"};
            for (int i = 0; i < 4; i++) {
                lv_obj_t *cb = xbox(-108 + i * 72, 318, 64, 34, 0x151B27, 0x2B3544, 17);
                in_t(cb, &ab_font_hanken_14, kTeal, kCmdLbl[i], LV_ALIGN_CENTER, 0, 0);
            }
            xt(&ab_font_hanken_14, 0x6B7280, L("toca comando \xC2\xB7 desliza abajo: salir", "tap cmd \xC2\xB7 swipe down: exit"), 0, 366);
        } else {
            hdr2("TERMINAL \xC2\xB7 32x16", tr(T_R_SOON), kTeal);
            lv_obj_t *bx = xbox(0, 128, 300, 196, 0x0B111A, 0x2B3544, 10);
            static const char *kLn[] = {"$ make -C hub test", "cc t_crypto.c -fsanitize", "[OK] x25519 + hmac 14/14", "[OK] python cross-check",
                                        "$ tailscale ping caja", "pong 38ms via DERP", "$ git status -s", " M hub/pair.c", "$ _"};
            static const uint32_t kCol[] = {kText, kDim, kGreen, kGreen, kText, 0x60A5FA, kText, kAmber, kText};
            const int n = (int)(sizeof kLn / sizeof kLn[0]), first = s_term_off % (n - 6);
            for (int i = 0; i < 7; i++) { in_t(bx, &ab_font_hanken_14, kCol[first + i], kLn[first + i], LV_ALIGN_TOP_LEFT, 12, 10 + i * 25); }
            xt(&ab_font_hanken_14, kDim, L("Ejemplo \xC2\xB7 gira 24\xC2\xB0: scroll", "Example \xC2\xB7 turn 24\xC2\xB0: scroll"), 0, 340);
        }
        break;
    }
    case S_READ: {
        if (s_hub_ops && s_hub_ops->read_req) {
            const bool up = s_hub_ops->state() == AB_HUB_SESSION;
            if (s_read_cur.valid) {
                snprintf(b, sizeof b, L("p\xC3\xA1g %d/%d \xC2\xB7 en vivo", "page %d/%d \xC2\xB7 live"), s_read_cur.page, s_read_cur.total);
                hdr2(L("LECTOR", "READER"), up ? b : L("Esperando al Mac...", "Waiting for Mac..."), up ? kGreen : kAmber);
                lv_obj_t *t = xt(&ab_font_hanken_16, kText, s_read_cur.title[0] ? s_read_cur.title : L("Lectura", "Reading"), 0, 122);
                lv_obj_set_width(t, 290); lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 122);
                lv_obj_t *bd = xt(&ab_font_hanken_14, kDim, s_read_cur.body[0] ? s_read_cur.body : L("Cargando p\xC3\xA1gina...", "Loading page..."), 0, 152);
                lv_obj_set_width(bd, 296); lv_obj_align(bd, LV_ALIGN_TOP_MID, 0, 152);
                if (s_read_cur.nlinks > 0) {
                    const int nl = s_read_cur.nlinks > 3 ? 3 : s_read_cur.nlinks;
                    const int bw = nl == 1 ? 220 : nl == 2 ? 136 : 94;
                    const int step = bw + 8;
                    const int start_x = -((nl - 1) * step) / 2;
                    for (int i = 0; i < nl; i++) {
                        char lb[28];
                        snprintf(lb, sizeof lb, "[%d] %.10s", i + 1, s_read_cur.links[i]);
                        lv_obj_t *lk = xbox(start_x + i * step, 292, bw, 32, 0x0F2A22, kTeal, 16);
                        in_t(lk, &ab_font_hanken_14, kText, lb, LV_ALIGN_CENTER, 0, 0);
                    }
                }
            } else {
                hdr2(L("LECTOR", "READER"), up ? L("Mac conectado \xC2\xB7 0 JS", "Mac connected \xC2\xB7 0 JS") : L("Esperando al Mac...", "Waiting for Mac..."), up ? kGreen : kAmber);
                lv_obj_t *msg = xt(&ab_font_hanken_16, kText, L("Elige un sitio abajo o\nabre una URL en tu Mac", "Pick a site below or\nopen a URL on your Mac"), 0, 178);
                lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_width(msg, 280); lv_obj_align(msg, LV_ALIGN_TOP_MID, 0, 178);
            }
            static const char *kSites[3] = {"HN", "Wiki", "Repo"};
            for (int i = 0; i < 3; i++) {
                lv_obj_t *sb = xbox(-84 + i * 84, 338, 76, 34, 0x151B27, 0x2B3544, 17);
                in_t(sb, &ab_font_hanken_14, kTeal, kSites[i], LV_ALIGN_CENTER, 0, 0);
            }
            xt(&ab_font_hanken_14, 0x6B7280, L("bisel: p\xC3\xA1g \xC2\xB7 toca enlace o sitio", "rim: page \xC2\xB7 tap link or site"), 0, 382);
        } else {
            hdr2(L("LECTOR", "READER"), tr(T_R_SOON), kTeal);
            xt(&ab_font_hanken_14, kDim, L("1 img m\xC3\xA1x \xC2\xB7 Ejemplo", "1 img max \xC2\xB7 Example"), 0, 200);
            static const char *kT[4] = {"Notas de arquitectura v6", "El puente BLE", "Tailscale y la caja", "Lo que falta"};
            static const char *kB[4] = {"El hub recorta el art\xC3\xAD" "culo y\nenv\xC3\xAD" "a texto limpio en bloques\ncortos con m\xC3\xA1ximo 1 imagen.",
                                        "El aparato no guarda llaves:\nel Mac firma y el aparato\nsolo muestra.",
                                        "La caja responde por la\ntailnet; si cae, xiaozhi\ny el Mac siguen.",
                                        "Hub, emparejar de verdad\ny las m\xC3\xA9tricas reales\n(fase 2 y fase 5)."};
            lv_obj_t *t = xt(&ab_font_hanken_16, kText, kT[s_page], -60, 224); lv_obj_set_width(t, 260); lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 224);
            lv_obj_t *bd = xt(&ab_font_hanken_14, kDim, kB[s_page], 0, 252); lv_obj_set_width(bd, 260); lv_obj_align(bd, LV_ALIGN_TOP_MID, 0, 252);
            snprintf(b, sizeof b, L("p\xC3\xA1g %d/4 \xC2\xB7 gira 24\xC2\xB0: avanzar", "page %d/4 \xC2\xB7 turn 24\xC2\xB0: next"), s_page + 1);
            xt(&ab_font_hanken_14, 0x6B7280, b, 0, 340);
        }
        break;
    }
    case S_CHAT: {
        if (s_hub_ops && s_hub_ops->chat_act) {
            const bool up = s_hub_ops->state() == AB_HUB_SESSION;
            const bool ro = !s_chat_cur.valid || s_chat_cur.read_only != 0;
            char sub[48];
            if (!up) {
                snprintf(sub, sizeof sub, "%s", L("Esperando al Mac...", "Waiting for Mac..."));
            } else if (ro && s_chat_cur.tot > 0) {
                snprintf(sub, sizeof sub, L("Lectura %d/%d \xC2\xB7 bisel: otro chat", "Read %d/%d \xC2\xB7 rim: next chat"), s_chat_cur.idx, s_chat_cur.tot);
            } else if (ro) {
                snprintf(sub, sizeof sub, "%s", L("Beeper MCP \xC2\xB7 Modo lectura", "Beeper MCP \xC2\xB7 Read mode"));
            } else {
                snprintf(sub, sizeof sub, "%s", L("Beeper MCP \xC2\xB7 bisel: respuesta", "Beeper MCP \xC2\xB7 rim: reply"));
            }
            hdr2("CHAT \xC2\xB7 BEEPER", sub, up ? kGreen : kAmber);
            if (ro) {
                lv_obj_t *m = xbox(0, 130, 304, 152, 0x141A24, kTeal, 16);
                in_t(m, &ab_font_hanken_16, kTeal, (s_chat_cur.valid && s_chat_cur.from[0]) ? s_chat_cur.from : "Beeper MCP", LV_ALIGN_TOP_LEFT, 14, 10);
                lv_obj_t *ml = in_t(m, &ab_font_hanken_14, kText,
                    (s_chat_cur.valid && s_chat_cur.msg[0]) ? s_chat_cur.msg
                    : L("Conecta tu token de Beeper MCP\nen AI Buddy.app para leer chats.", "Connect Beeper MCP token in\nAI Buddy.app to read chats."),
                    LV_ALIGN_TOP_LEFT, 14, 38);
                lv_obj_set_width(ml, 276);
                lv_obj_t *btn = xbox(0, 298, 212, 38, 0x1B2433, 0x3B4656, 19);
                in_t(btn, &ab_font_hanken_14, kTeal, L("Siguiente chat", "Next chat"), LV_ALIGN_CENTER, 0, 0);
                xt(&ab_font_hanken_14, 0x6B7280, L("Modo solo lectura \xC2\xB7 0 env\xC3\xADos", "Read-only mode \xC2\xB7 0 sends"), 0, 350);
            } else {
                lv_obj_t *m = xbox(-24, 128, 244, 56, 0x1B2433, 0, 14);
                in_t(m, &ab_font_hanken_14, kTeal, (s_chat_cur.valid && s_chat_cur.from[0]) ? s_chat_cur.from : "Beeper MCP", LV_ALIGN_TOP_LEFT, 12, 6);
                lv_obj_t *ml = in_t(m, &ab_font_hanken_14, kText, (s_chat_cur.valid && s_chat_cur.msg[0]) ? s_chat_cur.msg : L("Sin mensajes cargados", "No messages loaded"), LV_ALIGN_TOP_LEFT, 12, 27);
                lv_obj_set_width(ml, 220); lv_label_set_long_mode(ml, LV_LABEL_LONG_CLIP);
                lv_obj_t *d = xbox(24, 194, 244, 56, 0x0F2A22, 0x2EE6A6, 14);
                in_t(d, &ab_font_hanken_14, kTeal, (s_sent || (s_chat_cur.valid && s_chat_cur.sent)) ? L("Enviado (f\xC3\xADsico)", "Sent (physical)") : L("Respuesta lista", "Reply ready"), LV_ALIGN_TOP_LEFT, 12, 6);
                lv_obj_t *dl = in_t(d, &ab_font_hanken_14, kText, chat_reply_text(), LV_ALIGN_TOP_LEFT, 12, 27);
                lv_obj_set_width(dl, 220); lv_label_set_long_mode(dl, LV_LABEL_LONG_CLIP);
                lv_obj_t *btn = xbox(0, 264, 212, 40, kTeal, 0, 20);
                in_t(btn, &ab_font_hanken_14, 0x001018, L("Enviar (pide toque)", "Send (asks a tap)"), LV_ALIGN_CENTER, 0, 0);
                xt(&ab_font_hanken_14, kAmber, L("confirmaci\xC3\xB3n f\xC3\xADsica \xC2\xB7 nunca por voz", "physical tap \xC2\xB7 never by voice"), 0, 322);
            }
        } else {
            hdr2("CHAT", tr(T_R_SOON), kTeal);   /* visible name Chat; the module underneath stays Beeper */
            lv_obj_t *m = xbox(-36, 128, 220, 54, 0x1B2433, 0, 14);
            in_t(m, &ab_font_hanken_14, kTeal, "Ana (Ejemplo)", LV_ALIGN_TOP_LEFT, 12, 6);
            in_t(m, &ab_font_hanken_14, kText, L("\xC2\xBFRevisamos el prototipo?", "Shall we review the prototype?"), LV_ALIGN_TOP_LEFT, 12, 27);
            lv_obj_t *d = xbox(40, 192, 220, 54, 0x0F2A22, 0x2EE6A6, 14);
            in_t(d, &ab_font_hanken_14, kTeal, s_sent ? L("Enviado (Ejemplo)", "Sent (Example)") : L("Borrador por voz", "Voice draft"), LV_ALIGN_TOP_LEFT, 12, 6);
            in_t(d, &ab_font_hanken_14, kText, L("S\xC3\xAD, llego en 10 min", "Yes, there in 10 min"), LV_ALIGN_TOP_LEFT, 12, 27);
            lv_obj_t *btn = xbox(0, 262, 200, 40, kTeal, 0, 20);
            in_t(btn, &ab_font_hanken_14, 0x001018, L("Enviar (pide toque)", "Send (asks a tap)"), LV_ALIGN_CENTER, 0, 0);
            xt(&ab_font_hanken_14, kDim, L("BOOT corto: dictar borrador", "BOOT short: dictate a draft"), 0, 316);
            xt(&ab_font_hanken_14, kAmber, L("nunca env\xC3\xAD" "a directo por voz", "never sends straight from voice"), 0, 338);
        }
        break;
    }
    case S_CHATOK: {
        lv_obj_t *h = xt(&ab_font_hanken_14, kAmber, L("CHAT \xC2\xB7 CONFIRMAR", "CHAT \xC2\xB7 CONFIRM"), 0, 86); lv_obj_set_style_text_letter_space(h, 2, 0);
        lv_obj_t *c = xbox(0, 116, 272, 66, 0x1B2433, 0, 12);
        if (s_hub_ops && s_hub_ops->chat_act) {
            snprintf(b, sizeof b, L("Para: %s", "To: %s"), (s_chat_cur.valid && s_chat_cur.from[0]) ? s_chat_cur.from : "Beeper Hub");
            in_t(c, &ab_font_hanken_14, kDim, b, LV_ALIGN_TOP_MID, 0, 8);
            lv_obj_t *dl = in_t(c, &ab_font_hanken_16, kText, chat_reply_text(), LV_ALIGN_TOP_MID, 0, 32);
            lv_obj_set_width(dl, 250); lv_label_set_long_mode(dl, LV_LABEL_LONG_CLIP);
        } else {
            in_t(c, &ab_font_hanken_14, kDim, L("Para: Ana (Ejemplo)", "To: Ana (Example)"), LV_ALIGN_TOP_MID, 0, 8);
            in_t(c, &ab_font_hanken_16, kText, L("\"S\xC3\xAD, llego en 10 min\"", "\"Yes, there in 10 min\""), LV_ALIGN_TOP_MID, 0, 32);
        }
        xt(&ab_font_hanken_30, kTeal, L("\xC2\xBF" "Enviar?", "Send?"), 0, 204);
        xt(&ab_font_hanken_14, kText, L("toca = enviar \xC2\xB7 gira = cancelar", "tap = send \xC2\xB7 turn = cancel"), 0, 262);
        xt(&ab_font_hanken_14, kAmber, L("confirmaci\xC3\xB3n f\xC3\xAD" "sica \xC2\xB7 nunca por voz", "physical confirmation \xC2\xB7 never by voice"), 0, 288);
        break;
    }
    case S_HOME: {
        if (s_hub_ops && s_hub_ops->home_act) {
            const bool up = s_hub_ops->state() == AB_HUB_SESSION;
            hdr2("CASA \xC2\xB7 HUB", up ? L("Alexa / Atajos / HA \xC2\xB7 en vivo", "Alexa / Shortcuts / HA \xC2\xB7 live") : L("Esperando al Mac...", "Waiting for Mac..."), up ? kGreen : kAmber);
            const int cnt = s_home_cur.valid ? (s_home_cur.n > 3 ? 3 : s_home_cur.n) : 0;
            if (cnt == 0) {
                lv_obj_t *m = xbox(0, 148, 296, 124, 0x141A24, 0x2B3544, 16);
                lv_obj_t *t = in_t(m, &ab_font_hanken_16, kText, L("Sin dispositivos configurados", "No devices configured"), LV_ALIGN_TOP_MID, 0, 18);
                lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_t *sb = in_t(m, &ab_font_hanken_14, kDim, L("A\xC3\xB1" "ade una rutina Alexa,\nAtajo macOS o Home Assistant\nen AI Buddy.app > Apps y MCP.", "Add an Alexa routine,\nmacOS Shortcut or Home Assistant\nin AI Buddy.app > Apps & MCP."), LV_ALIGN_TOP_MID, 0, 50);
                lv_obj_set_style_text_align(sb, LV_TEXT_ALIGN_CENTER, 0);
                xt(&ab_font_hanken_14, kDim, L("0 dispositivos falsos", "0 fake devices"), 0, 314);
            } else {
                for (int i = 0; i < cnt; i++) {
                    const char *nm = s_home_cur.name[i][0] ? s_home_cur.name[i] : "Acci\xC3\xB3n";
                    const bool sens = s_home_cur.sens[i] != 0;
                    const bool is_on = s_home_cur.on[i] != 0;
                    lv_obj_t *r = xbox(0, 130 + i * 56, 300, 46, 0x141A24, sens ? 0xF59E0B : 0, 12);
                    in_t(r, &ab_font_hanken_14, kText, nm, LV_ALIGN_LEFT_MID, 14, 0);
                    if (!sens) { toggle(r, is_on); }
                    else {
                        lv_obj_t *t = lv_obj_create(r); lv_obj_remove_style_all(t); lv_obj_set_size(t, 96, 28); lv_obj_align(t, LV_ALIGN_RIGHT_MID, -10, 0);
                        lv_obj_set_style_radius(t, 14, 0); lv_obj_set_style_bg_color(t, lv_color_hex(0x3A2A10), 0); lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
                        lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
                        in_t(t, &ab_font_hanken_14, kAmber, is_on ? L("activa", "active") : L("Toque 1 s", "Hold 1 s"), LV_ALIGN_CENTER, 0, 0);
                    }
                }
                xt(&ab_font_hanken_14, kDim, L("sensibles exigen mantener 1 s", "sensitive items need 1 s hold"), 0, 314);
            }
        } else {
            hdr2("HOME AUTOMATION", tr(T_R_SOON), kTeal);
            const char *kN[3] = {L("Luz estudio", "Study light"), L("Clima \xC2\xB7 22 \xC2\xB0" "C", "Climate \xC2\xB7 22 \xC2\xB0" "C"), L("Cerradura", "Lock")};
            for (int i = 0; i < 3; i++) {
                lv_obj_t *r = xbox(0, 130 + i * 56, 300, 46, 0x141A24, i == 2 ? 0xF59E0B : 0, 12);
                in_t(r, &ab_font_hanken_14, kText, kN[i], LV_ALIGN_LEFT_MID, 14, 0);
                if (i < 2) { toggle(r, s_home_on[i]); }
                else {
                    lv_obj_t *t = lv_obj_create(r); lv_obj_remove_style_all(t); lv_obj_set_size(t, 92, 28); lv_obj_align(t, LV_ALIGN_RIGHT_MID, -10, 0);
                    lv_obj_set_style_radius(t, 14, 0); lv_obj_set_style_bg_color(t, lv_color_hex(0x3A2A10), 0); lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
                    lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
                    in_t(t, &ab_font_hanken_14, kAmber, s_opened ? L("abierta", "open") : L("Toque 1 s", "Hold 1 s"), LV_ALIGN_CENTER, 0, 0);
                }
            }
            xt(&ab_font_hanken_14, kDim, L("Ejemplo \xC2\xB7 sensibles piden toque", "Example \xC2\xB7 sensitive ones ask a tap"), 0, 314);
        }
        break;
    }
    case S_HOMEACT: {
        lv_obj_t *h = xt(&ab_font_hanken_14, kAmber, L("ACCI\xC3\x93N SENSIBLE \xC2\xB7 HA", "SENSITIVE ACTION \xC2\xB7 HA"), 0, 144); lv_obj_set_style_text_letter_space(h, 2, 0);
        lv_obj_t *c = xbox(0, 174, 250, 48, 0x1B2433, 0, 12);
        const char *act_nm = (s_hub_ops && s_home_cur.valid && s_home_act_idx >= 0 && s_home_act_idx < 3 && s_home_cur.name[s_home_act_idx][0])
            ? s_home_cur.name[s_home_act_idx] : L("Abrir cerradura puerta", "Open the door lock");
        in_t(c, &ab_font_hanken_16, kText, act_nm, LV_ALIGN_CENTER, 0, 0);
        lv_obj_t *btn = xbox(0, 238, 210, 36, kAmber, 0, 18);
        in_t(btn, &ab_font_hanken_14, 0x1A1000, L("Mant\xC3\xA9n 1 s para confirmar", "Hold 1 s to confirm"), LV_ALIGN_CENTER, 0, 0);
        xt(&ab_font_hanken_14, kDim, L("gira = cancelar \xC2\xB7 nunca por voz", "turn = cancel \xC2\xB7 never by voice"), 0, 290);
        break;
    }
    case S_ENV: {
        load_env_sel();
        const bool live = s_hub_ops && s_env_cur.valid;
        hdr2(L("ENTORNOS IA", "AI ENVIRONMENTS"),
             live ? L("Mac conectado \xC2\xB7 toca para elegir", "Mac connected \xC2\xB7 tap to pick") : tr(T_R_SOON),
             live ? kGreen : kTeal);
        const char *kN[4] = {"Mac local", "box-linux", "Maritime", "Cua (VM)"};
        const int st[4] = {
            live ? s_env_cur.mac_st : 2,
            live ? s_env_cur.box_st : 2,
            live ? s_env_cur.mar_st : 1,
            live ? s_env_cur.cua_st : 0
        };
        for (int i = 0; i < 4; i++) {
            const bool sel = (i == s_env_sel);
            const uint32_t dc = st[i] == 2 ? kGreen : st[i] == 1 ? 0x60A5FA : 0x4B5563;
            const char *sl = st[i] == 2 ? L("en l\xC3\xAD" "nea", "online")
                           : st[i] == 1 ? L("listo", "standby")
                                        : L("apagada", "off");
            lv_obj_t *r = xbox(0, 128 + i * 48, 290, 40, sel ? 0x0F2A22 : 0x141A24, sel ? kTeal : 0, 10);
            lv_obj_t *dt = lv_obj_create(r); lv_obj_remove_style_all(dt); lv_obj_set_size(dt, 10, 10); lv_obj_align(dt, LV_ALIGN_LEFT_MID, 14, 0);
            lv_obj_set_style_radius(dt, 5, 0); lv_obj_set_style_bg_color(dt, lv_color_hex(dc), 0); lv_obj_set_style_bg_opa(dt, LV_OPA_COVER, 0);
            in_t(r, &ab_font_hanken_14, i == 3 && !sel ? kDim : kText, kN[i], LV_ALIGN_LEFT_MID, 34, 0);
            in_t(r, &ab_font_hanken_14, sel ? kTeal : dc, sel ? L("activo", "active") : sl, LV_ALIGN_RIGHT_MID, -14, 0);
        }
        xt(&ab_font_hanken_14, kAmber, live ? L("Cua apagada por defecto \xC2\xB7 guardado", "Cua off by default \xC2\xB7 saved") : L("Cua apagada por defecto \xC2\xB7 Ejemplo", "Cua off by default \xC2\xB7 Example"), 0, 330);
        break;
    }
    case S_TSDOWN: {
        lv_obj_t *h = xt(&ab_font_hanken_14, kDim, L("SIN TAILNET", "NO TAILNET"), 0, 112); lv_obj_set_style_text_letter_space(h, 2, 0);
        xt(&ab_font_hanken_22, kText, s_net_cur.valid ? L("Tailscale desconectado", "Tailscale disconnected") : L("La caja no responde", "The box does not answer"), 0, 222);
        lv_obj_t *sb = xt(&ab_font_hanken_14, kDim, L("agentes en caja esperan\nxiaozhi y Mac siguen", "agents on the box wait\nxiaozhi and the Mac go on"), 0, 258);
        lv_obj_set_style_text_align(sb, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *btn = xbox(0, 306, 170, 34, 0x1B2433, 0, 17);
        in_t(btn, &ab_font_hanken_14, kTeal, L("Reintentar ping", "Retry ping"), LV_ALIGN_CENTER, 0, 0);
        xt(&ab_font_hanken_14, 0x6B7280, s_hub_ops ? L("toca: actualizar desde el Mac", "tap: refresh from Mac") : L("Ejemplo \xC2\xB7 toca: reintentar", "Example \xC2\xB7 tap: retry"), 0, 356);
        break;
    }
    default: break;
    }
}
static void dial_val(char *b, size_t n) { snprintf(b, n, "%d", s_dmode ? s_vol : s_bright); }

static void hub_tick(lv_timer_t *)   /* 0.6.1/0.6.3-a: repaint pairing or DialKit when link state, PIN or Mac ctlstate changes */
{
    if (!s_hub_ops || !s_root || lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN)) { return; }
    const int st = s_hub_ops->state();
    if (s_scr == S_PAIR) {
        if (st != s_hub_seen || (st == AB_HUB_PIN && s_hub_ops->pin() != s_pin_seen)) { paint(); }
    } else if (s_scr == S_DIAL) {
        bool dirty = (st != s_hub_seen);
        if (!s_drag && s_hub_ops->ctl_poll) {
            ab_hub_ctl_t c = {0, 0, 0, 0};
            if (s_hub_ops->ctl_poll(&c) && c.valid) {
                s_bright = c.bright; s_vol = c.vol; s_muted = (c.muted != 0);
                dirty = true;
            }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_HUB) {
        if (st != s_hub_seen) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_TS || s_scr == S_TSDOWN) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->net_poll) {
            ab_hub_net_t n = {};
            if (s_hub_ops->net_poll(&n)) {
                s_net_cur = n;
                if (n.valid) { s_scr = n.ts_on ? S_TS : S_TSDOWN; }
                dirty = true;
            }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_ENV) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->env_poll) {
            ab_hub_env_t ev = {};
            if (s_hub_ops->env_poll(&ev)) { s_env_cur = ev; dirty = true; }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_TERM) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->term_poll) {
            ab_hub_term_t tm = {};
            if (s_hub_ops->term_poll(&tm)) { s_term_cur = tm; s_term_off = 0; dirty = true; }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_READ) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->read_poll) {
            ab_hub_read_t rd = {};
            if (s_hub_ops->read_poll(&rd)) { s_read_cur = rd; s_page = rd.page > 0 ? rd.page - 1 : 0; dirty = true; }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_CHAT || s_scr == S_CHATOK) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->chat_poll) {
            ab_hub_chat_t ch = {};
            if (s_hub_ops->chat_poll(&ch)) { s_chat_cur = ch; s_sent = ch.sent; dirty = true; }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_HOME || s_scr == S_HOMEACT) {
        bool dirty = (st != s_hub_seen);
        if (s_hub_ops->home_poll) {
            ab_hub_home_t hm = {};
            if (s_hub_ops->home_poll(&hm)) { s_home_cur = hm; dirty = true; }
        }
        if (dirty) { s_hub_seen = st; paint(); }
    } else if (s_scr == S_TRACK || s_scr == S_POINT) {
        if (st != s_hub_seen) { s_hub_seen = st; paint(); }
        if (s_scr == S_POINT && !s_pres_laser && s_pres_run && s_pres_tmr_lbl) {
            const uint32_t now = lv_tick_get();
            if ((now - s_pres_tick_ms) >= 1000) {
                s_pres_sec += (now - s_pres_tick_ms) / 1000;
                s_pres_tick_ms = now;
                char tb[16];
                snprintf(tb, sizeof tb, "%02u:%02u \xC2\xB7", (unsigned)(s_pres_sec / 60), (unsigned)(s_pres_sec % 60));
                lv_label_set_text(s_pres_tmr_lbl, tb);
            }
        }
    }
}
static void paint()
{
    if (s_hub_ops && s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN)) { s_hub_ops->pair_mode(s_scr == S_PAIR || s_scr == S_QR); }
    if (!s_root) { return; }
    hide_all();
    lv_obj_set_style_text_color(s_foot, lv_color_hex(kDim), 0);
    char b[64];
    lv_obj_set_style_image_recolor_opa(s_glyph, s_scr == S_HUB ? LV_OPA_COVER : LV_OPA_TRANSP, 0);   /* the missing-host monitor is drawn dim, as on the sheet */
    lv_obj_set_style_image_recolor(s_glyph, lv_color_hex(0x6B7280), 0);
    switch (s_scr) {
    case S_HUB: {
        const bool up = s_hub_ops && s_hub_ops->state() == AB_HUB_SESSION;
        s_hub_seen = s_hub_ops ? s_hub_ops->state() : AB_HUB_OFF;
        ab_glyph_ensure(AB_GLYPH_HUB);
        lv_image_set_src(s_glyph, &ab_glyph[AB_GLYPH_HUB]); lv_image_set_scale(s_glyph, 200);
        lv_obj_set_style_image_recolor(s_glyph, lv_color_hex(up ? kGreen : 0x6B7280), 0);
        show(s_glyph, true); lv_obj_align(s_glyph, LV_ALIGN_TOP_MID, 0, 104 - 24);
        put(s_title, up ? L("Mac conectado", "Mac connected") : tr(T_R_SIN_HUB), 214);
        lv_obj_set_style_text_color(s_title, lv_color_hex(up ? kGreen : kText), 0); show(s_title, true);
        put(s_sub, up ? L("BLE cifrado \xC2\xB7 sesi\xC3\xB3n activa", "Encrypted BLE \xC2\xB7 session up") : tr(T_R_HUB_HINT), 262); show(s_sub, true);
        lv_label_set_text(s_btn_l, up ? L("Cambiar Mac", "Switch Mac") : tr(T_R_PAIR_MAC)); lv_obj_set_size(s_btn, 210, 46); lv_obj_align(s_btn, LV_ALIGN_TOP_MID, 0, 300);
        show(s_btn, true);
        put(s_foot, up ? L("desliza abajo para volver", "swipe down to go back") : tr(T_D_NOHUB_FOOT), 366); show(s_foot, true);
        break;
    }
    case S_PAIR: {
        const int hub_st = s_hub_ops ? s_hub_ops->state() : AB_HUB_OFF;
        const bool show_pin = hub_st == AB_HUB_PIN;   /* macOS asks for the 6-digit PIN: show it big, in the same three boxes */
        const unsigned pin = show_pin ? (unsigned)s_hub_ops->pin() : 0;
        put(s_hdr, tr(show_pin ? T_HUB_PIN_HDR : T_D_PAIR_HDR), 70); show(s_hdr, true);
        for (int i = 0; i < 3; i++) {
            if (show_pin) { snprintf(b, sizeof b, "%02u", i == 0 ? (pin / 10000) % 100 : i == 1 ? (pin / 100) % 100 : pin % 100); }
            else { snprintf(b, sizeof b, s_hub_ops ? "%02d" : "%d", s_code[i]); }
            lv_label_set_text(s_dig[i], b);
            lv_obj_set_style_text_color(s_dig[i], lv_color_hex(show_pin ? kAmber : i < s_cur ? kTeal : (i == s_cur ? kText : 0x4B5563)), 0);
            lv_obj_set_width(s_dig[i], s_hub_ops ? 96 : 70);
            lv_obj_align(s_dig[i], LV_ALIGN_TOP_MID, (i - 1) * (s_hub_ops ? 100 : 76), 150);
            show(s_dig[i], true);
        }
        if (show_pin) { put(s_sub, tr(T_HUB_PIN_SUB), 276); } else { snprintf(b, sizeof b, tr(T_D_PAIR_TURN), s_code[s_cur]); put(s_sub, b, 276); }
        show(s_sub, true);
        if (s_hub_ops) {   /* 0.6.1: real link status instead of the example line */
            const int st = hub_st;
            static const int kMsg[] = {T_HUB_OFF, T_HUB_WAIT, T_HUB_PIN, T_HUB_LINKED, T_HUB_SAS, T_HUB_PAIRED, T_HUB_FAILED, T_HUB_PAIRED, T_HUB_DROPPED};
            put(s_foot, tr(kMsg[st >= 0 && st <= AB_HUB_DROPPED ? st : 0]), 316);
            lv_obj_set_style_text_color(s_foot, lv_color_hex(st == AB_HUB_PAIRED || st == AB_HUB_SESSION ? kGreen : st == AB_HUB_FAILED || st == AB_HUB_DROPPED ? kRed : st == AB_HUB_PIN ? kAmber : st == AB_HUB_SAS ? kText : kDim), 0);
            s_hub_seen = st; s_pin_seen = st == AB_HUB_PIN ? s_hub_ops->pin() : 0;
        } else { put(s_foot, tr(T_D_PAIR_EX), 316); }
        show(s_foot, true);
        put(s_hint, tr(T_D_PAIR_HINT), 346); show(s_hint, true);
        break; }
    case S_QR:
        if (s_hub_ops && s_hub_ops->qr_payload && !s_dyn_qr.valid) {
            char qbuf[160];
            const int n = s_hub_ops->qr_payload(qbuf, sizeof qbuf);
            if (n > 0) { ab_qr_encode_v6l((const uint8_t *)qbuf, (size_t)n, &s_dyn_qr); }
        }
        put(s_title, tr(T_D_QR_TITLE), 292); lv_obj_set_style_text_color(s_title, lv_color_hex(kText), 0); show(s_title, true);
        put(s_sub, (s_hub_ops && s_dyn_qr.valid) ? L("QR AB1 din\xC3\xA1mico \xC2\xB7 un solo uso", "Dynamic AB1 QR \xC2\xB7 one-time") : tr(T_D_QR_SUB), 330); show(s_sub, true);
        put(s_hint, tr(T_D_QR_HINT), 360); show(s_hint, true);
        break;
    case S_DIAL:
        put(s_hdr, tr(s_dmode ? T_D_VOL_HDR : T_D_BRIGHT_HDR), 96); show(s_hdr, true);
        dial_val(b, sizeof b); lv_label_set_text(s_big, b); lv_obj_set_width(s_big, 200); lv_obj_align(s_big, LV_ALIGN_TOP_MID, 0, 150); show(s_big, true);
        put(s_sub, s_dmode ? (s_muted ? L("silenciado \xC2\xB7 toca = sonido", "muted \xC2\xB7 tap = sound") : L("toca = silenciar", "tap = mute")) : tr(T_D_DIAL_FOOT), 244); show(s_sub, true);
        if (!(s_hub_ops && s_hub_ops->ctl_send)) {
            lv_label_set_text(s_chip_l, tr(T_D_DIAL_CHIP)); lv_obj_set_size(s_chip, 170, 38); lv_obj_align(s_chip, LV_ALIGN_TOP_MID, 0, 292); show(s_chip, true);
        }
        if (s_hub_ops && s_hub_ops->ctl_send) {
            const int st = s_hub_ops->state();
            s_hub_seen = st;
            if (st == AB_HUB_SESSION) {
                put(s_foot, L("Mac conectado \xC2\xB7 en vivo", "Mac connected \xC2\xB7 live"), 346);
                lv_obj_set_style_text_color(s_foot, lv_color_hex(kGreen), 0);
            } else if (s_hub_ops->paired()) {
                put(s_foot, L("Esperando al Mac...", "Waiting for Mac..."), 346);
                lv_obj_set_style_text_color(s_foot, lv_color_hex(kAmber), 0);
            } else {
                put(s_foot, L("Empareja tu Mac primero", "Pair your Mac first"), 346);
                lv_obj_set_style_text_color(s_foot, lv_color_hex(kDim), 0);
            }
        } else {
            put(s_foot, tr(T_D_NOCTRL), 346);
            lv_obj_set_style_text_color(s_foot, lv_color_hex(kDim), 0);
        }
        show(s_foot, true);
        break;
    case S_TS: {
        put(s_hdr, tr(T_D_TS_HDR), 62); show(s_hdr, true);
        if (s_hub_ops && s_net_cur.valid) {
            put(s_warn, s_net_cur.ts_on ? L("Tailnet activa \xC2\xB7 en vivo", "Tailnet active \xC2\xB7 live") : L("Tailscale detenido", "Tailscale stopped"), 90);
            show(s_warn, true);
            lv_obj_set_style_text_color(s_warn, lv_color_hex(s_net_cur.ts_on ? kGreen : kAmber), 0);
            char c0n[32], c0s[32], c1n[32], c1s[32];
            snprintf(c0n, sizeof c0n, "%s", s_net_cur.host[0] ? s_net_cur.host : "Mac Hub");
            snprintf(c0s, sizeof c0s, "%s", s_net_cur.ip[0] ? s_net_cur.ip : L("en l\xC3\xAD" "nea", "online"));
            snprintf(c1n, sizeof c1n, L("Pares en l\xC3\xAD" "nea", "Peers online"));
            snprintf(c1s, sizeof c1s, "%d / %d", s_net_cur.peers, s_net_cur.tot);
            const char *kRn[3] = {c0n, c1n, L("Actualizar estado", "Refresh status")};
            const char *kRs[3] = {c0s, c1s, L("toca para consultar al Mac", "tap to query Mac")};
            const uint32_t kDc[3] = {s_net_cur.ts_on ? kGreen : kRed, s_net_cur.peers > 0 ? kGreen : kAmber, kTeal};
            for (int i = 0; i < 3; i++) {
                lv_obj_align(s_card[i], LV_ALIGN_TOP_MID, 0, 124 + i * 70); show(s_card[i], true);
                lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(kDc[i]), 0);
                lv_label_set_text(s_cn[i], kRn[i]); lv_label_set_text(s_cs[i], kRs[i]);
            }
            put(s_foot, L("0 llaves en el aparato", "0 keys on device"), 346); show(s_foot, true);
            put(s_hint, L("desliza abajo para salir", "swipe down to exit"), 376); show(s_hint, true);
        } else {
            put(s_warn, tr(T_D_EXAMPLE), 90); show(s_warn, true);
            static const char *kName[3] = {"mi-mac (Ejemplo)", "caja-bot (Ejemplo)", "router-box (Ejemplo)"};
            const int kSub[3] = {T_D_TS_DIRECT, T_D_TS_DOWN, T_D_TS_DERP};
            for (int i = 0; i < 3; i++) {
                lv_obj_align(s_card[i], LV_ALIGN_TOP_MID, 0, 124 + i * 70); show(s_card[i], true);
                lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(i == 1 ? kRed : kGreen), 0);
                lv_label_set_text(s_cn[i], kName[i]); lv_label_set_text(s_cs[i], tr(kSub[i]));
            }
            put(s_foot, tr(T_D_TS_FOOT), 346); show(s_foot, true);
            put(s_hint, tr(T_R_SOON_HINT), 376); show(s_hint, true);
        }
        break;
    }
    case S_TRACK: case S_POINT: case S_TERM: case S_READ: case S_CHAT: case S_CHATOK: case S_HOME: case S_HOMEACT: case S_ENV: case S_TSDOWN:
        paint_example();
        break;
    default: {   /* S_SOON: every other stop */
        static const int kName[12] = {T_R_SIN_HUB, T_R_PAIR_MAC, T_R_BRIGHT_MAC, T_R_VOL_MAC, T_R_TRACKPAD, T_R_PRESENT, T_R_TAILSCALE, T_R_TERMINAL, T_R_READER, T_R_BEEPER, T_R_HOME, T_R_ENVIRON};
        static const int kGly[12] = {AB_GLYPH_HUB, AB_GLYPH_PAIR, AB_GLYPH_GAUGE, AB_GLYPH_MUSIC, AB_GLYPH_TRACKPAD, AB_GLYPH_FOCUS, AB_GLYPH_NETWORK, AB_GLYPH_TERMINAL, AB_GLYPH_BOOK, AB_GLYPH_CHAT, AB_GLYPH_HOME, AB_GLYPH_CHIP};
        static const int kSubId[12] = {T_D_SUB0, T_D_SUB1, T_D_SUB2, T_D_SUB2, T_D_SUB3, T_D_SUB3, T_D_SUB4, T_D_SUB5, T_D_SUB6, T_D_SUB7, T_D_SUB8, T_D_SUB9};
        const int idx = (s_stop >= 0 && s_stop < 12) ? s_stop : 0;
        ab_glyph_ensure(kGly[idx]);
        lv_image_set_src(s_glyph, &ab_glyph[kGly[idx]]); lv_image_set_scale(s_glyph, 256);
        show(s_glyph, true); lv_obj_align(s_glyph, LV_ALIGN_TOP_MID, 0, 92);
        put(s_title, tr(kName[idx]), 214); lv_obj_set_style_text_color(s_title, lv_color_hex(kText), 0); show(s_title, true);
        put(s_sub, tr(T_R_SOON), 262); lv_obj_set_style_text_color(s_sub, lv_color_hex(kAmber), 0); lv_obj_set_style_text_font(s_sub, &ab_font_hanken_22, 0); show(s_sub, true);
        put(s_foot, tr(kSubId[idx]), 306); show(s_foot, true);
        put(s_warn, tr(T_D_NEEDS_HUB), 336); show(s_warn, true);
        put(s_hint, tr(T_R_SOON_HINT), 384); show(s_hint, true);
        break;
    }
    }
    if (s_scr != S_SOON) { lv_obj_set_style_text_color(s_sub, lv_color_hex(s_scr == S_PAIR ? kText : kDim), 0); lv_obj_set_style_text_font(s_sub, s_scr == S_PAIR ? &ab_font_hanken_22 : &ab_font_hanken_16, 0); }
    lv_obj_set_style_text_color(s_warn, lv_color_hex(s_scr == S_TS ? (s_hub_ops && s_net_cur.valid && s_net_cur.ts_on ? kGreen : kAmber) : kDim), 0);
    lv_obj_invalidate(s_cv);
}

static void rotate(int d)   /* one 24 degree step of the bezel */
{
    if (s_scr == S_PAIR) { const int m = code_mod(); s_code[s_cur] = (s_code[s_cur] + d + m) % m; ab_sfx_play(AB_SFX_TICK); paint(); }
    else if (s_scr == S_DIAL) {
        int &v = s_dmode ? s_vol : s_bright;
        const int step = (s_hub_ops && s_hub_ops->ctl_send) ? 5 : 2;
        const int n = v + step * d; v = n < 0 ? 0 : n > 100 ? 100 : n;
        if (s_hub_ops && s_hub_ops->ctl_send) { s_hub_ops->ctl_send(s_dmode ? "vol" : "bright", v); }
        ab_sfx_play(AB_SFX_TICK); paint();
    }
    else if (s_scr == S_TRACK) {
        if (s_hub_ops && s_hub_ops->ptr_send) { s_hub_ops->ptr_send(0, 0, 0, 0, -d * 2); }
        ab_sfx_play(AB_SFX_TICK);
    }
    else if (s_scr == S_POINT) {
        if (s_hub_ops && s_hub_ops->pres_send) { s_hub_ops->pres_send(d > 0 ? "next" : "prev"); }
        ab_sfx_play(AB_SFX_TICK);
    }
    else if (s_scr == S_TERM) {
        if (s_hub_ops && s_term_cur.valid) {
            const int max_off = s_term_cur.n > 7 ? s_term_cur.n - 7 : 0;
            const int n = s_term_off + d;
            s_term_off = n < 0 ? 0 : n > max_off ? max_off : n;
        } else {
            s_term_off = (s_term_off + (d > 0 ? 1 : 2)) % 3;
        }
        ab_sfx_play(AB_SFX_TICK); paint();
    }
    else if (s_scr == S_READ) {
        if (s_hub_ops && s_hub_ops->read_nav && s_read_cur.valid && s_read_cur.total > 1) {
            const int tot = s_read_cur.total;
            s_page = (s_page + d + tot) % tot;
            s_hub_ops->read_nav(s_page, 0);
            ab_sfx_play(AB_SFX_TICK);
        } else {
            s_page = (s_page + d + 4) % 4;
            ab_sfx_play(AB_SFX_TICK); paint();
        }
    }
    else if (s_scr == S_CHAT && s_hub_ops && s_hub_ops->chat_act) {
        if (!s_chat_cur.valid || s_chat_cur.read_only != 0) {
            s_hub_ops->chat_act(d > 0 ? 2 : -2, nullptr);
            ab_sfx_play(AB_SFX_TICK);
        } else {
            s_chat_qidx = (s_chat_qidx + d + 4) % 4;
            s_sent = 0;
            ab_sfx_play(AB_SFX_TICK); paint();
        }
    }
    else if (s_scr == S_CHATOK) { s_scr = S_CHAT; ab_sfx_play(AB_SFX_BACK); paint(); }      /* turn = cancel */
    else if (s_scr == S_HOMEACT) { s_scr = S_HOME; ab_sfx_play(AB_SFX_BACK); paint(); }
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

void hide()
{
    if (!visible()) { return; }
    hide_glow();
    if (s_laser_down && s_hub_ops && s_hub_ops->laser_send) {
        s_hub_ops->laser_send(0, 0, 0);
        s_laser_down = false;
    }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    if (s_x) { lv_obj_clean(s_x); }   /* example screens are freed on exit */
    s_pres_tmr_lbl = nullptr;
    if (s_hub_ops) { s_hub_ops->pair_mode(0); }
}
static void tap()
{
    if (s_scr == S_PAIR) {
        if (s_cur < 2) { s_cur++; ab_sfx_play(AB_SFX_CONFIRM); paint(); }
        else if (s_hub_ops && s_hub_ops->state() == AB_HUB_SAS && s_hub_ops->dial(s_code[0], s_code[1], s_code[2])) {
            s_cur = 0; ab_sfx_play(AB_SFX_CONFIRM); paint();   /* paired: the status line turns green */
        } else { s_cur = 0; s_code[0] = s_code[1] = s_code[2] = 0; ab_sfx_play(AB_SFX_ERROR); paint(); }   /* no match or no Mac: start over */
    } else if (s_scr == S_TS && s_hub_ops && s_net_cur.valid) {
        if (s_p0.y >= 260 && s_p0.y < 330 && s_hub_ops->net_req) { s_hub_ops->net_req(); ab_sfx_play(AB_SFX_CONFIRM); }
    } else if (s_scr == S_TS && s_p0.y >= 186 && s_p0.y < 256) { s_scr = S_TSDOWN; ab_sfx_play(AB_SFX_TICK); paint(); }   /* the box row */
    else if (s_scr == S_TSDOWN) {
        if (s_hub_ops && s_hub_ops->net_req) { s_hub_ops->net_req(); ab_sfx_play(AB_SFX_CONFIRM); }
        else { s_scr = S_TS; ab_sfx_play(AB_SFX_CONFIRM); paint(); }
    }
    else if (s_scr == S_TERM && s_hub_ops && s_hub_ops->term_cmd && s_p0.y >= 312 && s_p0.y <= 360) {
        static const char *kCmdIds[4] = {"git", "ls", "ts", "sys"};
        const int col = (s_p0.x - 93) / 72;
        if (col >= 0 && col < 4) {
            s_hub_ops->term_cmd(kCmdIds[col]);
            ab_sfx_play(AB_SFX_CONFIRM);
        }
    }
    else if (s_scr == S_READ && s_hub_ops && s_hub_ops->read_req) {
        if (s_read_cur.valid && s_read_cur.nlinks > 0 && s_p0.y >= 288 && s_p0.y <= 328 && s_hub_ops->read_nav) {
            const int nl = s_read_cur.nlinks > 3 ? 3 : s_read_cur.nlinks;
            int idx = (s_p0.x - 90) * nl / 286;
            if (idx < 0) idx = 0;
            if (idx >= nl) idx = nl - 1;
            s_hub_ops->read_nav(-1, idx + 1);
            ab_sfx_play(AB_SFX_CONFIRM);
        } else if (s_p0.y >= 332 && s_p0.y <= 376) {
            static const char *kSiteIds[3] = {"hn", "wiki", "docs"};
            int idx = (s_p0.x - 110) / 84;
            if (idx < 0) idx = 0;
            if (idx > 2) idx = 2;
            s_hub_ops->read_req(kSiteIds[idx]);
            ab_sfx_play(AB_SFX_CONFIRM);
        }
    }
    else if (s_scr == S_ENV && s_p0.y >= 124 && s_p0.y < 320) {
        const int row = (s_p0.y - 128) / 48;
        if (row >= 0 && row < 4) {
            static const char *kIds[4] = {"mac_local", "box_linux", "maritime", "cua"};
            s_env_sel = row;
            sys::ext_set_int("ai_env", row);
            if (s_hub_ops && s_hub_ops->env_sel_send) { s_hub_ops->env_sel_send(kIds[row]); }
            ab_sfx_play(AB_SFX_CONFIRM);
            paint();
        }
    }
    else if (s_scr == S_TS || s_scr == S_SOON) { ab_sfx_play(AB_SFX_BACK); hide(); }
    else if (s_scr == S_TRACK) {
        if (s_hub_ops && s_hub_ops->ptr_send) {
            s_hub_ops->ptr_send(0, 0, 0, 1, 0);
            ab_sfx_play(AB_SFX_TICK);
        }
    } else if (s_scr == S_POINT && !s_pres_laser) {
        if (s_p0.y >= 80 && s_p0.y <= 130) {
            s_pres_run = !s_pres_run;
            s_pres_tick_ms = lv_tick_get();
            ab_sfx_play(AB_SFX_TICK);
            paint();
        } else if (s_p0.y >= 134 && s_p0.y <= 304) {
            const bool is_next = s_p0.x >= 204;
            if (s_hub_ops && s_hub_ops->pres_send) { s_hub_ops->pres_send(is_next ? "next" : "prev"); }
            ab_sfx_play(is_next ? AB_SFX_CONFIRM : AB_SFX_TICK);
        } else if (s_p0.y >= 310 && s_p0.y <= 368) {
            if (s_p0.x < kC) {
                s_pres_laser = true;
                ab_sfx_play(AB_SFX_CONFIRM);
                paint();
            } else {
                if (s_hub_ops && s_hub_ops->pres_send) { s_hub_ops->pres_send("black"); }
                ab_sfx_play(AB_SFX_TICK);
            }
        }
    }
    else if (s_scr == S_CHAT) {
        if (s_hub_ops && s_hub_ops->chat_act && (!s_chat_cur.valid || s_chat_cur.read_only != 0)) {
            s_hub_ops->chat_act(2, nullptr);
            ab_sfx_play(AB_SFX_TICK);
        } else {
            s_scr = S_CHATOK; s_sent = 0; ab_sfx_play(AB_SFX_TICK); paint();
        }
    }
    else if (s_scr == S_CHATOK) {
        if (s_hub_ops && s_hub_ops->chat_act) { s_hub_ops->chat_act(1, chat_reply_text()); }
        s_scr = S_CHAT; s_sent = 1; ab_sfx_play(AB_SFX_CONFIRM); paint();
    }
    else if (s_scr == S_HOME) {
        const int row = (s_p0.y - 130) / 56;
        if (s_hub_ops && s_hub_ops->home_act) {
            const int cnt = (s_home_cur.valid && s_home_cur.n > 0) ? (s_home_cur.n > 3 ? 3 : s_home_cur.n) : 3;
            if (row >= 0 && row < cnt) {
                const bool sens = s_home_cur.valid ? (s_home_cur.sens[row] != 0) : (row == 2);
                if (!sens) {
                    if (s_home_cur.valid) { s_home_cur.on[row] = !s_home_cur.on[row]; }
                    else if (row < 2) { s_home_on[row] = !s_home_on[row]; }
                    s_hub_ops->home_act(0, row, 1);
                    ab_sfx_play(AB_SFX_TICK); paint();
                } else {
                    s_home_act_idx = row; s_scr = S_HOMEACT; s_opened = 0; ab_sfx_play(AB_SFX_TICK); paint();
                }
            }
        } else {
            if (row == 0 || row == 1) { s_home_on[row] = !s_home_on[row]; ab_sfx_play(AB_SFX_TICK); paint(); }
            else if (row == 2) { s_scr = S_HOMEACT; s_opened = 0; ab_sfx_play(AB_SFX_TICK); paint(); }
        }
    } else if (s_scr == S_DIAL && s_dmode == 1) {
        s_muted = !s_muted;
        if (s_hub_ops && s_hub_ops->ctl_send) { s_hub_ops->ctl_send("mute", s_muted ? 1 : 0); }
        ab_sfx_play(AB_SFX_TICK); paint();
    }
}
void on_gesture(int dx, int dy, int dt_ms)
{
    if (!visible()) { return; }
    const int ax = std::abs(dx), ay = std::abs(dy);
    const bool down = dy >= kSwipeMin && ay > ax, up = -dy >= kSwipeMin && ay > ax;
    if (s_scr == S_PAIR || s_scr == S_QR) {   /* sheet 09: swipe down = QR, swipe up = back to the code; up from the code leaves */
        if (down && s_scr == S_PAIR) { s_dyn_qr.valid = 0; s_scr = S_QR; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (up && s_scr == S_QR) { s_scr = S_PAIR; ab_sfx_play(AB_SFX_TICK); paint(); }
        else if (up || (down && s_scr == S_QR)) { ab_sfx_play(AB_SFX_BACK); hide(); }
    } else if (s_scr == S_TRACK && s_hub_ops && s_hub_ops->ptr_send) {
        /* Only swipe down starting from the top edge closes Trackpad so almost the entire screen moves the cursor. */
        if (down && s_p0.y < 76) { ab_sfx_play(AB_SFX_BACK); hide(); return; }
        if (ax < kTapMax && ay < kTapMax && dt_ms >= 420) {
            s_hub_ops->ptr_send(0, 0, 0, 2, 0); /* long press = right click */
            ab_sfx_play(AB_SFX_CONFIRM);
            return;
        }
        if (ax < kTapMax && ay < kTapMax && dt_ms < 320) { tap(); }
        return;
    } else if (s_scr == S_POINT) {
        if (s_pres_laser) {
            if (down && s_p0.y < 76) { ab_sfx_play(AB_SFX_BACK); hide(); return; }
            return;
        }
        if (down) { ab_sfx_play(AB_SFX_BACK); hide(); return; }
        if (ax < kTapMax && ay < kTapMax && dt_ms >= 550) {
            if (s_p0.y >= 80 && s_p0.y <= 130) {
                s_pres_run = false; s_pres_sec = 0; ab_sfx_play(AB_SFX_BACK); paint(); return;
            }
            if (s_p0.y >= 310 && s_p0.y <= 368 && s_p0.x >= kC) {
                if (s_hub_ops && s_hub_ops->pres_send) { s_hub_ops->pres_send("esc"); }
                ab_sfx_play(AB_SFX_BACK);
                return;
            }
        }
    } else if (down) { ab_sfx_play(AB_SFX_BACK); hide(); }
    if (s_scr == S_HOMEACT && ax < kTapMax && ay < kTapMax && dt_ms >= 1000) {   /* hold 1 s: physical confirmation */
        if (s_hub_ops && s_hub_ops->home_act) { s_hub_ops->home_act(0, s_home_act_idx, 1); }
        s_opened = 1; s_scr = S_HOME; ab_sfx_play(AB_SFX_CONFIRM); paint(); return;
    }
    if (ax < kTapMax && ay < kTapMax && dt_ms < 700) { tap(); }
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
        s_trk_last = p; s_trk_acc_x = 0; s_trk_acc_y = 0; s_trk_sent_ms = t0;
        const int rx = p.x - kC, ry = p.y - kC;
        const bool is_ptr_outer = (s_scr == S_TRACK || s_scr == S_POINT) && (rx * rx + ry * ry) >= 198 * 198;
        s_bezel = ((s_scr == S_PAIR || s_scr == S_DIAL || s_scr == S_TERM || s_scr == S_READ || s_scr == S_CHAT || s_scr == S_CHATOK || s_scr == S_HOMEACT) && (rx * rx + ry * ry) >= kBezelMin * kBezelMin) || is_ptr_outer;
        s_bezel_moved = false; s_ang_acc = 0; s_ang_total = 0; s_ang_last = angle_of(p);
        if (!s_bezel && s_scr == S_TRACK && s_p0.y >= 76) {
            move_glow(p.x, p.y, false);
        } else if (!s_bezel && s_scr == S_POINT && s_pres_laser && s_p0.y >= 76 && s_p0.y < 362) {
            move_glow(p.x, p.y, true);
            if (s_hub_ops && s_hub_ops->laser_send) {
                s_laser_down = true;
                s_hub_ops->laser_send(1, 0, 0);
            }
        }
    } else if (code == LV_EVENT_PRESSING && s_bezel) {
        bezel_track(p);
    } else if (code == LV_EVENT_PRESSING && s_drag && s_scr == S_TRACK && s_hub_ops && s_hub_ops->ptr_send) {
        if (s_p0.y >= 76) {
            const int dx = p.x - s_trk_last.x, dy = p.y - s_trk_last.y;
            s_trk_last = p;
            if (dx || dy) {
                s_trk_acc_x += dx; s_trk_acc_y += dy;
                move_glow(p.x, p.y, false);
            }
            const uint32_t now = lv_tick_get();
            if ((now - s_trk_sent_ms) >= 18 && (s_trk_acc_x || s_trk_acc_y)) {
                s_hub_ops->ptr_send(0, s_trk_acc_x * 2, s_trk_acc_y * 2, 0, 0);
                s_trk_acc_x = 0; s_trk_acc_y = 0; s_trk_sent_ms = now;
            }
        }
    } else if (code == LV_EVENT_PRESSING && s_drag && s_scr == S_POINT && s_pres_laser && s_laser_down && s_hub_ops && s_hub_ops->laser_send) {
        const int dx = p.x - s_trk_last.x, dy = p.y - s_trk_last.y;
        s_trk_last = p;
        if (dx || dy) {
            s_trk_acc_x += dx; s_trk_acc_y += dy;
            move_glow(p.x, p.y, true);
        }
        const uint32_t now = lv_tick_get();
        if ((now - s_trk_sent_ms) >= 25 && (s_trk_acc_x || s_trk_acc_y)) {
            s_hub_ops->laser_send(1, s_trk_acc_x * 2, s_trk_acc_y * 2);
            s_trk_acc_x = 0; s_trk_acc_y = 0; s_trk_sent_ms = now;
        }
    } else if (code == LV_EVENT_RELEASED && s_drag) {
        s_drag = false;
        hide_glow();
        if (s_scr == S_TRACK && s_hub_ops && s_hub_ops->ptr_send && (s_trk_acc_x || s_trk_acc_y)) {
            s_hub_ops->ptr_send(0, s_trk_acc_x * 2, s_trk_acc_y * 2, 0, 0);
            s_trk_acc_x = 0; s_trk_acc_y = 0;
        }
        if (s_laser_down && s_hub_ops && s_hub_ops->laser_send) {
            if (s_trk_acc_x || s_trk_acc_y) {
                s_hub_ops->laser_send(1, s_trk_acc_x * 2, s_trk_acc_y * 2);
                s_trk_acc_x = 0; s_trk_acc_y = 0;
            }
            s_hub_ops->laser_send(0, 0, 0);
            s_laser_down = false;
        }
        if (s_bezel) {
            bezel_track(p);
            const int dx = p.x - s_p0.x, dy = p.y - s_p0.y;
            if (s_bezel_moved || std::abs(s_ang_total) >= kStepDeg * 0.5f || (dx * dx + dy * dy) >= kTapMax * kTapMax) { return; }
        }
        on_gesture(p.x - s_p0.x, p.y - s_p0.y, (int)lv_tick_elaps(t0));
    }
}

static void build()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, 466, 466);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_cv = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_cv);
    lv_obj_set_size(s_cv, 466, 466);
    lv_obj_remove_flag(s_cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cv, draw_cv, LV_EVENT_DRAW_MAIN_END, nullptr);
    s_x = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_x);
    lv_obj_set_size(s_x, 466, 466);
    lv_obj_remove_flag(s_x, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    s_trk_glow = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_trk_glow);
    lv_obj_set_size(s_trk_glow, 52, 52);
    lv_obj_set_style_radius(s_trk_glow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_trk_glow, lv_color_hex(kTeal), 0);
    lv_obj_set_style_bg_opa(s_trk_glow, LV_OPA_30, 0);
    lv_obj_remove_flag(s_trk_glow, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(s_trk_glow, LV_OBJ_FLAG_HIDDEN);
    s_trk_core = lv_obj_create(s_trk_glow);
    lv_obj_remove_style_all(s_trk_core);
    lv_obj_set_size(s_trk_core, 14, 14);
    lv_obj_center(s_trk_core);
    lv_obj_set_style_radius(s_trk_core, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_trk_core, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(s_trk_core, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_trk_core, LV_OBJ_FLAG_CLICKABLE);

    s_glyph = lv_image_create(s_root);
    lv_obj_remove_flag(s_glyph, LV_OBJ_FLAG_CLICKABLE);
    s_hdr = lab(s_root, &ab_font_hanken_14, kDim);
    lv_obj_set_style_text_letter_space(s_hdr, 2, 0);
    s_title = lab(s_root, &ab_font_hanken_30, kText);
    s_sub = lab(s_root, &ab_font_hanken_16, kDim);
    s_foot = lab(s_root, &ab_font_hanken_14, kDim);
    s_hint = lab(s_root, &ab_font_hanken_14, kTeal);
    s_warn = lab(s_root, &ab_font_hanken_14, kDim);
    s_big = lab(s_root, &ab_font_digits_64, kText);
    for (int i = 0; i < 3; i++) { s_dig[i] = lab(s_root, &ab_font_digits_64, kText); }

    s_btn = pill(s_root, 210, 46, kTeal, LV_OPA_COVER, &s_btn_l, [](lv_event_t *) { s_scr = S_PAIR; s_cur = 0; ab_sfx_play(AB_SFX_CONFIRM); paint(); });
    lv_obj_set_style_text_font(s_btn_l, &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_btn_l, lv_color_hex(0x001018), 0);
    s_chip = pill(s_root, 170, 38, 0xFFFFFF, LV_OPA_20, &s_chip_l, [](lv_event_t *) {
        if (s_scr == S_POINT && s_pres_laser) {
            if (s_laser_down && s_hub_ops && s_hub_ops->laser_send) {
                s_hub_ops->laser_send(0, 0, 0);
                s_laser_down = false;
            }
            s_pres_laser = false;
        } else {
            s_dmode ^= 1;
        }
        ab_sfx_play(AB_SFX_TICK); paint();
    });
    lv_obj_set_style_text_font(s_chip_l, &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_chip_l, lv_color_hex(kText), 0);

    for (int i = 0; i < 3; i++) {   /* Tailscale rows */
        s_card[i] = lv_obj_create(s_root);
        lv_obj_remove_style_all(s_card[i]);
        lv_obj_set_size(s_card[i], 290, 60);
        lv_obj_set_style_radius(s_card[i], 14, 0);
        lv_obj_set_style_bg_color(s_card[i], lv_color_hex(0x141A24), 0);
        lv_obj_set_style_bg_opa(s_card[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_card[i], LV_OBJ_FLAG_CLICKABLE);
        s_dot[i] = lv_obj_create(s_card[i]);
        lv_obj_remove_style_all(s_dot[i]);
        lv_obj_set_size(s_dot[i], 14, 14);
        lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_align(s_dot[i], LV_ALIGN_LEFT_MID, 16, 0);
        s_cn[i] = lv_label_create(s_card[i]);
        lv_obj_set_style_text_font(s_cn[i], &ab_font_hanken_16, 0); lv_obj_set_style_text_color(s_cn[i], lv_color_hex(kText), 0);
        lv_obj_align(s_cn[i], LV_ALIGN_TOP_LEFT, 42, 9);
        s_cs[i] = lv_label_create(s_card[i]);
        lv_obj_set_style_text_font(s_cs[i], &ab_font_hanken_14, 0); lv_obj_set_style_text_color(s_cs[i], lv_color_hex(kDim), 0);
        lv_obj_align(s_cs[i], LV_ALIGN_TOP_LEFT, 42, 34);
    }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    if (s_hub_ops) {
        lv_timer_create(hub_tick, 400, nullptr);
    }
}

void open(int stop)
{
    if (stop < 0 || stop > 11) { return; }
    if (!s_root) { build(); }
    s_stop = stop;
    switch (stop) {
    case 0: s_scr = S_HUB; break;
    case 1: s_scr = S_PAIR; s_cur = 0; s_code[0] = s_code[1] = s_code[2] = 0; break;
    case 2: /* Brillo del Mac */
    case 3: /* Volumen del Mac */
        s_scr = S_DIAL;
        s_dmode = (stop == 3) ? 1 : 0;
        if (s_hub_ops && s_hub_ops->ctl_poll) {
            ab_hub_ctl_t c = {0, 0, 0, 0};
            s_hub_ops->ctl_poll(&c);
            if (c.valid) { s_bright = c.bright; s_vol = c.vol; s_muted = (c.muted != 0); }
        }
        break;
    case 4: s_scr = S_TRACK; break;
    case 5: s_scr = S_POINT; s_pres_laser = false; s_laser_down = false; break;
    case 6:
        s_scr = S_TS;
        if (s_hub_ops && s_hub_ops->net_poll) {
            ab_hub_net_t n = {};
            s_hub_ops->net_poll(&n);
            if (n.valid) { s_net_cur = n; s_scr = n.ts_on ? S_TS : S_TSDOWN; }
            else if (s_hub_ops->net_req) { s_hub_ops->net_req(); }
        }
        break;
    case 7:
        s_scr = S_TERM; s_term_off = 0;
        if (s_hub_ops && s_hub_ops->term_poll) {
            ab_hub_term_t tm = {};
            s_hub_ops->term_poll(&tm);
            if (tm.valid) { s_term_cur = tm; }
            else if (s_hub_ops->term_cmd && s_hub_ops->state() == AB_HUB_SESSION) { s_hub_ops->term_cmd("git"); }
        }
        break;
    case 8:
        s_scr = S_READ; s_page = 0;
        if (s_hub_ops && s_hub_ops->read_poll) {
            ab_hub_read_t rd = {};
            s_hub_ops->read_poll(&rd);
            if (rd.valid) { s_read_cur = rd; s_page = rd.page > 0 ? rd.page - 1 : 0; }
            else if (s_hub_ops->read_req && s_hub_ops->state() == AB_HUB_SESSION) { s_hub_ops->read_req("cur"); }
        }
        break;
    case 9:
        s_scr = S_CHAT; s_sent = 0; s_chat_qidx = 0;
        if (s_hub_ops && s_hub_ops->chat_poll) {
            ab_hub_chat_t ch = {};
            s_hub_ops->chat_poll(&ch);
            if (ch.valid) { s_chat_cur = ch; s_sent = ch.sent; }
            if (s_hub_ops->chat_act && s_hub_ops->state() == AB_HUB_SESSION) { s_hub_ops->chat_act(0, nullptr); }
        }
        break;
    case 10:
        s_scr = S_HOME; s_opened = 0;
        if (s_hub_ops && s_hub_ops->home_poll) {
            ab_hub_home_t hm = {};
            s_hub_ops->home_poll(&hm);
            if (hm.valid) { s_home_cur = hm; }
            if (s_hub_ops->home_act && s_hub_ops->state() == AB_HUB_SESSION) { s_hub_ops->home_act(1, 0, 0); }
        }
        break;
    case 11:
        s_scr = S_ENV;
        load_env_sel();
        if (s_hub_ops && s_hub_ops->env_poll) {
            ab_hub_env_t ev = {};
            s_hub_ops->env_poll(&ev);
            if (ev.valid) { s_env_cur = ev; }
        }
        break;
    default: s_scr = S_SOON; break;
    }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint();
    ESP_UTILS_LOGI("desk: open stop %d", stop);
}

void sim_pair(int d0, int d1, int d2, int cur) { if (!s_root) { return; } s_scr = S_PAIR; s_code[0] = d0; s_code[1] = d1; s_code[2] = d2; s_cur = cur < 0 ? 0 : cur > 2 ? 2 : cur; paint(); }
static int s_fake_st; static unsigned s_fake_pin;
static void fk_pm(int) {}
static int fk_dial(int, int, int) { return 0; }
static int fk_state(void) { return s_fake_st; }
static uint32_t fk_pin(void) { return s_fake_pin; }
static int fk_paired(void) { return 0; }
/* Host sim only: pretend the hub backend is in link state `st` (ab_hub_state_t) with Bluetooth PIN `pin`, to render those frames. */
void sim_hub(int st, unsigned pin)
{
    static const ab_hub_ops_t kFake = {
        fk_pm, fk_dial, fk_state, fk_pin, fk_paired,
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr
    };
    s_hub_ops = &kFake; s_fake_st = st; s_fake_pin = pin;
    if (!s_root) { return; }
    s_scr = S_PAIR; paint();
}
void sim_dial(int mode, int value) { if (!s_root) { return; } s_scr = S_DIAL; s_dmode = mode ? 1 : 0; (mode ? s_vol : s_bright) = value; paint(); }
void sim_screen(int scr) { if (!s_root) { return; } s_scr = scr; paint(); }
void sim_qr(bool on) { if (!s_root) { return; } s_scr = on ? S_QR : S_PAIR; paint(); }

} // namespace ai_buddy::desk
