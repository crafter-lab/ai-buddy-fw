/* ai-buddy Wave 1 procedural games UI (see ab_game_ui.hpp): Echo (#3) and Spinner (#87). */
#include "ab_game_ui.hpp"
#include "ab_game_models.h"
#include "ab_sfx.h"
#include "ab_imu.h"
#include "ab_system.hpp"
#include "ab_energy.hpp"
#include "ab_i18n.hpp"
#include "esp_lib_utils.h"
#include "lvgl.h"
#include <cmath>
#include <cstdio>

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace ai_buddy::game {

enum Mode : uint8_t { MODE_NONE = 0, MODE_ECHO, MODE_SPINNER };

static constexpr int kS = 466;
static constexpr int kC = 233;

static lv_obj_t *s_root = nullptr;
static lv_obj_t *s_canvas = nullptr;   /* procedural DRAW_MAIN surface (no framebuffer) */
static lv_obj_t *s_hd = nullptr;
static lv_obj_t *s_sub = nullptr;
static lv_obj_t *s_center_lbl = nullptr;
static lv_obj_t *s_foot = nullptr;
static lv_obj_t *s_pill = nullptr;
static lv_obj_t *s_pill_lbl = nullptr;
static lv_timer_t *s_tm = nullptr;

static Mode s_mode = MODE_NONE;
static ab_echo_t s_echo;
static ab_spin_t s_spin;
static uint16_t s_echo_saved_best = 0;
static uint16_t s_spin_saved_best = 0;
static uint32_t s_last_ms = 0;
static uint32_t s_last_tick_sfx = 0;

/* Touch tracking */
static lv_point_t s_p_down = {0, 0};
static lv_point_t s_p_prev = {0, 0};
static uint32_t s_t_prev = 0;
static bool s_dragged = false;

static const uint32_t kEchoOn[4]  = {0x2EE6A6, 0xFFD60A, 0x5AC8FA, 0xFF5E7E};
static const uint32_t kEchoDim[4] = {0x0D3829, 0x3D3208, 0x0E3040, 0x3D141E};
static const ab_sfx_t kEchoSfx[4] = {AB_SFX_TICK, AB_SFX_CATEGORY, AB_SFX_CONFIRM, AB_SFX_APPROVE};

static const char *L(const char *es, const char *en) { return (language() == LANG_EN) ? en : es; }

static lv_obj_t *mk_lbl(lv_obj_t *p, const lv_font_t *f, uint32_t col, int y)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, "");
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_obj_set_width(l, 320);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, (kS - 320) / 2, y);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

static bool in_obj(lv_obj_t *o, int x, int y, int pad)
{
    if (!o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return false; }
    lv_area_t a; lv_obj_get_coords(o, &a);
    return x >= a.x1 - pad && x <= a.x2 + pad && y >= a.y1 - pad && y <= a.y2 + pad;
}

static void save_best()
{
    if (s_mode == MODE_ECHO && s_echo.best_len > s_echo_saved_best) {
        if (sys::ext_set_int("gm_echo_best", (int32_t)s_echo.best_len)) {
            s_echo_saved_best = s_echo.best_len;
        }
    } else if (s_mode == MODE_SPINNER && s_spin.best_rpm > s_spin_saved_best) {
        if (sys::ext_set_int("gm_spin_best", (int32_t)s_spin.best_rpm)) {
            s_spin_saved_best = s_spin.best_rpm;
        }
    }
}

static void paint_labels()
{
    if (s_mode == MODE_ECHO) {
        lv_label_set_text(s_hd, "ECHO");
        char b[64];
        if (s_echo.state == AB_ECHO_READY) {
            snprintf(b, sizeof(b), "%s %u", L("Récord", "Best"), (unsigned)s_echo.best_len);
            lv_label_set_text(s_center_lbl, L("INICIAR", "START"));
            lv_label_set_text(s_foot, L("Repite la secuencia", "Repeat the sequence"));
        } else if (s_echo.state == AB_ECHO_SHOW) {
            snprintf(b, sizeof(b), "%s %u · %s %u", L("Sec.", "Seq."), (unsigned)s_echo.len, L("Réc.", "Best"), (unsigned)s_echo.best_len);
            lv_label_set_text_fmt(s_center_lbl, "%u", (unsigned)s_echo.len);
            lv_label_set_text(s_foot, L("Observa...", "Watch..."));
        } else if (s_echo.state == AB_ECHO_INPUT) {
            snprintf(b, sizeof(b), "%u/%u · %s %u", (unsigned)s_echo.pos, (unsigned)s_echo.len, L("Réc.", "Best"), (unsigned)s_echo.best_len);
            lv_label_set_text_fmt(s_center_lbl, "%u", (unsigned)s_echo.len);
            lv_label_set_text(s_foot, L("Tu turno", "Your turn"));
        } else if (s_echo.state == AB_ECHO_ROUND_OK) {
            snprintf(b, sizeof(b), "%s %u!", L("Ronda", "Round"), (unsigned)s_echo.len);
            lv_label_set_text(s_center_lbl, "OK");
            lv_label_set_text(s_foot, L("¡Bien!", "Nice!"));
        } else {
            snprintf(b, sizeof(b), "%s %u · %s %u", L("Llegaste a", "Reached"), (unsigned)(s_echo.len > 0 ? s_echo.len - 1 : 0), L("Réc.", "Best"), (unsigned)s_echo.best_len);
            lv_label_set_text(s_center_lbl, L("OTRA", "AGAIN"));
            lv_label_set_text(s_foot, L("Toca el centro para reintentar", "Tap center to retry"));
        }
        lv_label_set_text(s_sub, b);
        lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    } else if (s_mode == MODE_SPINNER) {
        lv_label_set_text(s_hd, "SPINNER");
        const uint16_t rpm = ab_spin_rpm(&s_spin);
        lv_label_set_text_fmt(s_sub, "%u RPM", (unsigned)rpm);
        lv_label_set_text(s_center_lbl, rpm > 20 ? L("FRENO", "STOP") : L("GIRA", "SPIN"));
        char b[64];
        snprintf(b, sizeof(b), "%s %u · %s %u", L("Máx", "Peak"), (unsigned)s_spin.peak_rpm, L("Récord", "Best"), (unsigned)s_spin.best_rpm);
        lv_label_set_text(s_foot, b);
        const char *fm = s_spin.friction_mode == 0 ? L("Cerámica", "Ceramic")
                       : s_spin.friction_mode == 1 ? L("Acero", "Steel")
                                                   : L("Pesado", "Heavy");
        lv_label_set_text(s_pill_lbl, fm);
        lv_obj_center(s_pill_lbl);
        lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---- Procedural drawing (LV_EVENT_DRAW_MAIN, zero bitmap arrays, zero extra framebuffers) ---- */
static void draw_echo(lv_layer_t *layer, int ox, int oy)
{
    const int cx = ox + kC, cy = oy + kC;
    static const int16_t kA0[4] = {186, 276, 96, 6};   /* TL, TR, BL, BR */
    static const int16_t kA1[4] = {264, 354, 174, 84};

    lv_draw_arc_dsc_t arc; lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx; arc.center.y = cy; arc.rounded = 1;
    for (int q = 0; q < 4; q++) {
        const bool lit = (s_echo.lit_quad == q) || (s_echo.state == AB_ECHO_ROUND_OK);
        arc.radius = 158; arc.width = 74;
        arc.start_angle = kA0[q]; arc.end_angle = kA1[q];
        arc.color = lv_color_hex(lit ? kEchoOn[q] : kEchoDim[q]);
        arc.opa = LV_OPA_COVER;
        lv_draw_arc(layer, &arc);

        if (lit) {
            arc.radius = 198; arc.width = 4;
            arc.color = lv_color_hex(0xFFFFFF);
            arc.opa = LV_OPA_80;
            lv_draw_arc(layer, &arc);
        }

        /* Distinct shape indicator per quadrant (colorblind-friendly) */
        const float mid = (kA0[q] + kA1[q]) * 0.5f * 0.01745329f;
        const int sx = cx + (int)lroundf(121.0f * cosf(mid));
        const int sy = cy + (int)lroundf(121.0f * sinf(mid));
        lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r);
        r.bg_color = lv_color_hex(lit ? 0x091014 : kEchoOn[q]);
        r.bg_opa = lit ? LV_OPA_COVER : LV_OPA_70;
        if (q == 0) {
            r.radius = LV_RADIUS_CIRCLE;
            lv_area_t a = {sx - 9, sy - 9, sx + 9, sy + 9};
            lv_draw_rect(layer, &r, &a);
        } else if (q == 1) {
            r.radius = 3;
            lv_area_t a = {sx - 8, sy - 8, sx + 8, sy + 8};
            lv_draw_rect(layer, &r, &a);
        } else if (q == 2) {
            lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t);
            t.color = r.bg_color; t.opa = r.bg_opa;
            t.p[0].x = sx;     t.p[0].y = sy - 10;
            t.p[1].x = sx - 10; t.p[1].y = sy + 8;
            t.p[2].x = sx + 10; t.p[2].y = sy + 8;
            lv_draw_triangle(layer, &t);
        } else {
            r.radius = 2;
            lv_area_t h = {sx - 9, sy - 3, sx + 9, sy + 3};
            lv_area_t v = {sx - 3, sy - 9, sx + 3, sy + 9};
            lv_draw_rect(layer, &r, &h);
            lv_draw_rect(layer, &r, &v);
        }
    }

    /* Center hub */
    lv_draw_rect_dsc_t hub; lv_draw_rect_dsc_init(&hub);
    hub.radius = LV_RADIUS_CIRCLE;
    hub.bg_color = lv_color_hex(s_echo.state == AB_ECHO_FAIL ? 0x3A121A : 0x11161F);
    hub.bg_opa = LV_OPA_COVER;
    hub.border_width = 2;
    hub.border_color = lv_color_hex(s_echo.state == AB_ECHO_FAIL ? 0xFF5E7E : 0x2EE6A6);
    hub.border_opa = LV_OPA_COVER;
    lv_area_t ha = {cx - 48, cy - 48, cx + 48, cy + 48};
    lv_draw_rect(layer, &hub, &ha);
}

static void draw_spinner(lv_layer_t *layer, int ox, int oy)
{
    const int cx = ox + kC, cy = oy + kC;
    const uint16_t rpm = ab_spin_rpm(&s_spin);
    const uint32_t acc = rpm >= 500 ? 0xFFD60A : (rpm >= 200 ? 0x5AC8FA : 0x2EE6A6);

    /* Outer track + speed gauge arc */
    lv_draw_arc_dsc_t arc; lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx; arc.center.y = cy; arc.radius = 156; arc.width = 4; arc.rounded = 1;
    arc.color = lv_color_hex(0x182230); arc.start_angle = 0; arc.end_angle = 360;
    lv_draw_arc(layer, &arc);
    if (rpm > 0) {
        int span = (int)(rpm * 360u / 800u);
        if (span > 360) { span = 360; }
        arc.color = lv_color_hex(acc);
        arc.start_angle = 270; arc.end_angle = (uint16_t)(270 + span);
        lv_draw_arc(layer, &arc);
    }

    /* 3 procedural arms + weighted bearings */
    lv_draw_line_dsc_t arm; lv_draw_line_dsc_init(&arm);
    arm.color = lv_color_hex(0x232D3B); arm.width = 30; arm.round_start = 1; arm.round_end = 1; arm.opa = LV_OPA_COVER;

    lv_draw_rect_dsc_t disc; lv_draw_rect_dsc_init(&disc);
    disc.radius = LV_RADIUS_CIRCLE; disc.bg_opa = LV_OPA_COVER;

    for (int i = 0; i < 3; i++) {
        const float rad = (s_spin.angle_deg + (float)i * 120.0f) * 0.01745329f;
        const int bx = cx + (int)lroundf(98.0f * cosf(rad));
        const int by = cy + (int)lroundf(98.0f * sinf(rad));
        arm.p1.x = cx; arm.p1.y = cy; arm.p2.x = bx; arm.p2.y = by;
        lv_draw_line(layer, &arm);

        /* Outer metal weight */
        disc.bg_color = lv_color_hex(0x364357);
        disc.border_width = 2; disc.border_color = lv_color_hex(0x52637C); disc.border_opa = LV_OPA_COVER;
        lv_area_t outer = {bx - 28, by - 28, bx + 28, by + 28};
        lv_draw_rect(layer, &disc, &outer);

        /* Glowing bearing ring */
        disc.bg_color = lv_color_hex(acc);
        disc.border_width = 0;
        lv_area_t mid = {bx - 14, by - 14, bx + 14, by + 14};
        lv_draw_rect(layer, &disc, &mid);

        /* Dark inner bore */
        disc.bg_color = lv_color_hex(0x0B1018);
        lv_area_t inner = {bx - 6, by - 6, bx + 6, by + 6};
        lv_draw_rect(layer, &disc, &inner);
    }

    /* Center cap (brake button) */
    disc.bg_color = lv_color_hex(0x131A24);
    disc.border_width = 3; disc.border_color = lv_color_hex(acc); disc.border_opa = LV_OPA_COVER;
    lv_area_t cap = {cx - 36, cy - 36, cx + 36, cy + 36};
    lv_draw_rect(layer, &disc, &cap);
}

static void on_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    if (s_mode == MODE_ECHO) { draw_echo(layer, a.x1, a.y1); }
    else if (s_mode == MODE_SPINNER) { draw_spinner(layer, a.x1, a.y1); }
}

static void on_input(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) { return; }
    lv_point_t p; lv_indev_get_point(in, &p);
    const lv_event_code_t code = lv_event_get_code(e);
    const uint32_t now = lv_tick_get();

    if (code == LV_EVENT_PRESSED) {
        s_p_down = p; s_p_prev = p; s_t_prev = now; s_dragged = false;
        return;
    }

    if (s_mode == MODE_SPINNER && code == LV_EVENT_PRESSING) {
        const int dx = p.x - s_p_prev.x, dy = p.y - s_p_prev.y;
        if (dx * dx + dy * dy >= 36) {
            s_dragged = true;
            const uint32_t dt = lv_tick_diff(now, s_t_prev);
            ab_spin_flick(&s_spin, s_p_prev.x, s_p_prev.y, p.x, p.y, dt ? dt : 16u);
            s_p_prev = p; s_t_prev = now;
            paint_labels();
            lv_obj_invalidate(s_canvas);
        }
        return;
    }

    if (code != LV_EVENT_RELEASED) { return; }

    /* Ignore left-edge back swipes (handled by ab_sysgest) */
    if (s_p_down.x < 34 && p.x - s_p_down.x > 40) { return; }

    if (s_mode == MODE_ECHO) {
        const int dx = p.x - kC, dy = p.y - kC;
        if (dx * dx + dy * dy <= 52 * 52) {
            if (s_echo.state == AB_ECHO_READY || s_echo.state == AB_ECHO_FAIL) {
                ab_sfx_play(AB_SFX_CONFIRM);
                ab_echo_start(&s_echo, now);
                paint_labels();
                lv_obj_invalidate(s_canvas);
            }
            return;
        }
        const int q = ab_echo_quad_from_xy(p.x, p.y);
        if (q >= 0 && s_echo.state == AB_ECHO_INPUT) {
            const int r = ab_echo_tap(&s_echo, q, now);
            if (r == 1) { ab_sfx_play(kEchoSfx[q]); }
            else if (r == 2) { ab_sfx_play(AB_SFX_UNLOCK); save_best(); }
            else if (r < 0) { ab_sfx_play(AB_SFX_ERROR); save_best(); }
            paint_labels();
            lv_obj_invalidate(s_canvas);
        }
    } else if (s_mode == MODE_SPINNER) {
        if (!s_dragged) {
            if (in_obj(s_pill, p.x, p.y, 10)) {
                ab_spin_cycle_friction(&s_spin);
                ab_sfx_play(AB_SFX_TICK);
                paint_labels();
                return;
            }
            if (ab_spin_in_center(p.x, p.y)) {
                ab_spin_brake(&s_spin);
                ab_sfx_play(AB_SFX_BACK);
                paint_labels();
                lv_obj_invalidate(s_canvas);
                return;
            }
            /* Quick tap on an outer arm gives a gentle nudge */
            ab_spin_flick(&s_spin, p.x, p.y, p.x + (p.y < kC ? 36 : -36), p.y + (p.x >= kC ? 36 : -36), 30u);
            paint_labels();
            lv_obj_invalidate(s_canvas);
        } else {
            const uint32_t dt = lv_tick_diff(now, s_t_prev);
            if (dt > 0 && (p.x != s_p_prev.x || p.y != s_p_prev.y)) {
                ab_spin_flick(&s_spin, s_p_prev.x, s_p_prev.y, p.x, p.y, dt);
            }
            save_best();
        }
    }
}

static void on_tick(lv_timer_t *)
{
    if (!visible() || energy::state() >= 2) { s_last_ms = lv_tick_get(); return; }
    const uint32_t now = lv_tick_get();
    uint32_t dt_ms = s_last_ms ? lv_tick_diff(now, s_last_ms) : 33u;
    if (dt_ms > 100u) { dt_ms = 100u; }
    s_last_ms = now;

    if (s_mode == MODE_ECHO) {
        int lit = -1; bool tone = false;
        if (ab_echo_tick(&s_echo, now, &lit, &tone)) {
            if (tone && lit >= 0 && lit < 4) { ab_sfx_play(kEchoSfx[lit]); }
            paint_labels();
            lv_obj_invalidate(s_canvas);
        }
    } else if (s_mode == MODE_SPINNER) {
        const float dt_s = (float)dt_ms * 0.001f;
        if (ab_imu_ok()) {
            float ax, ay, az, gx, gy, gz;
            if (ab_imu_read(&ax, &ay, &az, &gx, &gy, &gz)) {
                ab_spin_imu(&s_spin, gz, dt_s);
            }
        }
        bool tick_sfx = false;
        if (ab_spin_step(&s_spin, dt_s, &tick_sfx)) {
            if (tick_sfx && lv_tick_diff(now, s_last_tick_sfx) >= 75u) {
                s_last_tick_sfx = now;
                ab_sfx_play(AB_SFX_TICK);
            }
            paint_labels();
            lv_obj_invalidate(s_canvas);
        }
    }
}

static void build()
{
    s_root = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, kS, kS);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0x06090F), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(s_root, on_input, LV_EVENT_RELEASED, nullptr);

    s_canvas = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_canvas);
    lv_obj_set_size(s_canvas, kS, kS);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_remove_flag(s_canvas, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_event_cb(s_canvas, on_draw, LV_EVENT_DRAW_MAIN, nullptr);

    s_hd = mk_lbl(s_root, &ab_font_hanken_14, 0x9CA3AF, 30);
    lv_obj_set_style_text_letter_space(s_hd, 2, 0);
    s_sub = mk_lbl(s_root, &ab_font_hanken_16, 0xFFFFFF, 50);

    s_center_lbl = lv_label_create(s_root);
    lv_label_set_text(s_center_lbl, "");
    lv_obj_set_style_text_font(s_center_lbl, &ab_font_hanken_16, 0);
    lv_obj_set_style_text_color(s_center_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_width(s_center_lbl, 84);
    lv_obj_set_style_text_align(s_center_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_center_lbl);
    lv_obj_remove_flag(s_center_lbl, LV_OBJ_FLAG_CLICKABLE);

    s_foot = mk_lbl(s_root, &ab_font_hanken_14, 0x9CA3AF, 384);

    s_pill = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_pill);
    lv_obj_set_size(s_pill, 128, 30);
    lv_obj_set_pos(s_pill, kC - 64, 408);
    lv_obj_set_style_radius(s_pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_pill, lv_color_hex(0x131A24), 0);
    lv_obj_set_style_bg_opa(s_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_pill, 1, 0);
    lv_obj_set_style_border_color(s_pill, lv_color_hex(0x2EE6A6), 0);
    lv_obj_remove_flag(s_pill, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    s_pill_lbl = lv_label_create(s_pill);
    lv_obj_set_style_text_font(s_pill_lbl, &ab_font_hanken_14, 0);
    lv_obj_set_style_text_color(s_pill_lbl, lv_color_hex(0x2EE6A6), 0);
    lv_obj_remove_flag(s_pill_lbl, LV_OBJ_FLAG_CLICKABLE);

    s_tm = lv_timer_create(on_tick, 33, nullptr);
    lv_timer_pause(s_tm);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

bool visible() { return s_root && !lv_obj_has_flag(s_root, LV_OBJ_FLAG_HIDDEN); }

void open_echo()
{
    if (!s_root) { build(); }
    s_mode = MODE_ECHO;
    const int32_t saved = sys::ext_int("gm_echo_best", 0);
    s_echo_saved_best = (saved > 0 && saved <= AB_ECHO_MAX_SEQ) ? (uint16_t)saved : 0u;
    ab_echo_init(&s_echo, lv_tick_get() ^ 0x9E3779B9u, s_echo_saved_best);
    s_last_ms = lv_tick_get();
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint_labels();
    lv_obj_invalidate(s_canvas);
    lv_timer_resume(s_tm);
    ab_sfx_play(AB_SFX_APP_GAMES);
    ESP_UTILS_LOGI("game: open echo (best=%u)", (unsigned)s_echo_saved_best);
}

void open_spinner()
{
    if (!s_root) { build(); }
    s_mode = MODE_SPINNER;
    const int32_t saved = sys::ext_int("gm_spin_best", 0);
    s_spin_saved_best = (saved > 0 && saved < 65535) ? (uint16_t)saved : 0u;
    ab_spin_init(&s_spin, s_spin_saved_best);
    s_last_ms = lv_tick_get();
    s_last_tick_sfx = 0;
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
    paint_labels();
    lv_obj_invalidate(s_canvas);
    lv_timer_resume(s_tm);
    ab_sfx_play(AB_SFX_APP_GAMES);
    ESP_UTILS_LOGI("game: open spinner (best=%u)", (unsigned)s_spin_saved_best);
}

void hide()
{
    if (!visible()) { return; }
    save_best();
    lv_timer_pause(s_tm);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    s_mode = MODE_NONE;
}

} // namespace ai_buddy::game
