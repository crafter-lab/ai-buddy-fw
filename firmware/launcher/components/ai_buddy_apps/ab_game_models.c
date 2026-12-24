/* ai-buddy Wave 1 procedural game models (see ab_game_models.h). Pure C, no LVGL. */
#include "ab_game_models.h"
#include <math.h>
#include <string.h>

#define AB_SCREEN_C 233

/* ---- Echo ---- */
static uint32_t xorshift32(uint32_t *state)
{
    uint32_t x = *state ? *state : 0x6D2B79F5u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

uint32_t ab_echo_step_ms(uint16_t seq_len)
{
    if (seq_len <= AB_ECHO_START_LEN) { return 500u; }
    const uint32_t drop = (uint32_t)(seq_len - AB_ECHO_START_LEN) * 24u;
    return drop >= 240u ? 260u : (500u - drop);
}

void ab_echo_init(ab_echo_t *g, uint32_t seed, uint16_t best_len)
{
    if (!g) { return; }
    memset(g, 0, sizeof(*g));
    g->state = AB_ECHO_READY;
    g->best_len = best_len > AB_ECHO_MAX_SEQ ? AB_ECHO_MAX_SEQ : best_len;
    g->rng = seed ? seed : 0xA51B3E2Du;
    g->lit_quad = -1;
}

void ab_echo_start(ab_echo_t *g, uint32_t now_ms)
{
    if (!g) { return; }
    g->len = AB_ECHO_START_LEN;
    for (int i = 0; i < AB_ECHO_START_LEN; i++) {
        g->seq[i] = (uint8_t)(xorshift32(&g->rng) & 3u);
    }
    g->state = AB_ECHO_SHOW;
    g->pos = 0;
    g->phase_ms = now_ms;
    g->lit_quad = -1;
    g->gap = true;   /* short 220 ms lead-in before first flash */
}

bool ab_echo_tick(ab_echo_t *g, uint32_t now_ms, int *lit_quad, bool *play_tone)
{
    if (play_tone) { *play_tone = false; }
    if (!g) { if (lit_quad) { *lit_quad = -1; } return false; }
    bool changed = false;
    const uint32_t elapsed = (uint32_t)(now_ms - g->phase_ms);
    if (g->state == AB_ECHO_SHOW) {
        const uint32_t on_ms = ab_echo_step_ms(g->len);
        const uint32_t gap_ms = (g->pos == 0 && g->gap) ? 240u : 130u;
        if (g->gap) {
            if (elapsed >= gap_ms) {
                if (g->pos >= g->len) {
                    g->state = AB_ECHO_INPUT;
                    g->pos = 0;
                    g->lit_quad = -1;
                    g->phase_ms = now_ms;
                    changed = true;
                } else {
                    g->gap = false;
                    g->lit_quad = (int8_t)g->seq[g->pos];
                    g->phase_ms = now_ms;
                    if (play_tone) { *play_tone = true; }
                    changed = true;
                }
            }
        } else if (elapsed >= on_ms) {
            g->gap = true;
            g->lit_quad = -1;
            g->pos++;
            g->phase_ms = now_ms;
            changed = true;
        }
    } else if (g->state == AB_ECHO_INPUT) {
        if (g->lit_quad >= 0 && elapsed >= 180u) {
            g->lit_quad = -1;
            changed = true;
        }
    } else if (g->state == AB_ECHO_ROUND_OK) {
        if (elapsed >= 650u) {
            if (g->len < AB_ECHO_MAX_SEQ) {
                g->seq[g->len++] = (uint8_t)(xorshift32(&g->rng) & 3u);
            }
            g->state = AB_ECHO_SHOW;
            g->pos = 0;
            g->gap = true;
            g->lit_quad = -1;
            g->phase_ms = now_ms;
            changed = true;
        }
    }
    if (lit_quad) { *lit_quad = g->lit_quad; }
    return changed;
}

int ab_echo_tap(ab_echo_t *g, int quad, uint32_t now_ms)
{
    if (!g || quad < 0 || quad > 3 || g->state != AB_ECHO_INPUT) { return 0; }
    g->lit_quad = (int8_t)quad;
    g->phase_ms = now_ms;
    if (g->seq[g->pos] != (uint8_t)quad) {
        g->state = AB_ECHO_FAIL;
        return -1;
    }
    g->pos++;
    if (g->pos >= g->len) {
        if (g->len > g->best_len) { g->best_len = g->len; }
        g->state = AB_ECHO_ROUND_OK;
        return 2;
    }
    return 1;
}

int ab_echo_quad_from_xy(int x, int y)
{
    const int dx = x - AB_SCREEN_C;
    const int dy = y - AB_SCREEN_C;
    const int d2 = dx * dx + dy * dy;
    /* Ignore center hub (r < 54) and extreme rim outside circular safe zone (r > 218). */
    if (d2 < 54 * 54 || d2 > 218 * 218) { return -1; }
    if (dx < 0 && dy < 0) { return 0; }   /* Top-Left */
    if (dx >= 0 && dy < 0) { return 1; }  /* Top-Right */
    if (dx < 0 && dy >= 0) { return 2; }  /* Bottom-Left */
    return 3;                             /* Bottom-Right */
}

/* ---- Spinner ---- */
static const float k_spin_drag[AB_SPIN_FRICTION_COUNT] = {0.22f, 0.55f, 1.25f};
static const float k_spin_coulomb[AB_SPIN_FRICTION_COUNT] = {12.0f, 28.0f, 55.0f};
#define AB_SPIN_MAX_DPS 7200.0f   /* 1200 RPM cap */

void ab_spin_init(ab_spin_t *s, uint16_t best_rpm)
{
    if (!s) { return; }
    memset(s, 0, sizeof(*s));
    s->best_rpm = best_rpm;
    s->friction_mode = 0;
}

static void spin_update_peaks(ab_spin_t *s)
{
    const uint16_t r = ab_spin_rpm(s);
    if (r > s->peak_rpm) { s->peak_rpm = r; }
    if (r > s->best_rpm) { s->best_rpm = r; }
}

void ab_spin_flick(ab_spin_t *s, int x0, int y0, int x1, int y1, uint32_t dt_ms)
{
    if (!s) { return; }
    const float rx = (float)((x0 + x1) * 0.5f - AB_SCREEN_C);
    const float ry = (float)((y0 + y1) * 0.5f - AB_SCREEN_C);
    const float r = sqrtf(rx * rx + ry * ry);
    if (r < 28.0f) { return; }
    const float dx = (float)(x1 - x0);
    const float dy = (float)(y1 - y0);
    const float cross = rx * dy - ry * dx;   /* +CW on screen coords (x right, y down) */
    const float dt = (dt_ms < 12u ? 12.0f : (dt_ms > 250u ? 250.0f : (float)dt_ms)) * 0.001f;
    float impulse_dps = (cross / (r * r)) * (57.29578f / dt) * 1.45f;
    if (impulse_dps > 3600.0f) { impulse_dps = 3600.0f; }
    if (impulse_dps < -3600.0f) { impulse_dps = -3600.0f; }
    s->vel_dps += impulse_dps;
    if (s->vel_dps > AB_SPIN_MAX_DPS) { s->vel_dps = AB_SPIN_MAX_DPS; }
    if (s->vel_dps < -AB_SPIN_MAX_DPS) { s->vel_dps = -AB_SPIN_MAX_DPS; }
    spin_update_peaks(s);
}

void ab_spin_imu(ab_spin_t *s, float gz_dps, float dt_s)
{
    if (!s || dt_s <= 0.0f || dt_s > 0.25f) { return; }
    if (fabsf(gz_dps) < 18.0f) { return; }   /* deadzone against gyro drift */
    s->vel_dps += gz_dps * 2.2f * dt_s;
    if (s->vel_dps > AB_SPIN_MAX_DPS) { s->vel_dps = AB_SPIN_MAX_DPS; }
    if (s->vel_dps < -AB_SPIN_MAX_DPS) { s->vel_dps = -AB_SPIN_MAX_DPS; }
    spin_update_peaks(s);
}

void ab_spin_brake(ab_spin_t *s)
{
    if (!s) { return; }
    s->vel_dps *= 0.22f;
    if (fabsf(s->vel_dps) < 25.0f) { s->vel_dps = 0.0f; }
}

void ab_spin_cycle_friction(ab_spin_t *s)
{
    if (!s) { return; }
    s->friction_mode = (uint8_t)((s->friction_mode + 1u) % AB_SPIN_FRICTION_COUNT);
}

bool ab_spin_step(ab_spin_t *s, float dt_s, bool *tick_sfx)
{
    if (tick_sfx) { *tick_sfx = false; }
    if (!s || dt_s <= 0.0f) { return false; }
    if (dt_s > 0.1f) { dt_s = 0.1f; }
    if (fabsf(s->vel_dps) < 1.0f) {
        s->vel_dps = 0.0f;
        return false;
    }
    const float da = s->vel_dps * dt_s;
    s->angle_deg = fmodf(s->angle_deg + da, 360.0f);
    if (s->angle_deg < 0.0f) { s->angle_deg += 360.0f; }

    s->detent_accum += fabsf(da);
    if (s->detent_accum >= 120.0f) {
        s->detent_accum = fmodf(s->detent_accum, 120.0f);
        if (tick_sfx && fabsf(s->vel_dps) >= 90.0f) { *tick_sfx = true; }
    }

    const uint8_t fm = s->friction_mode < AB_SPIN_FRICTION_COUNT ? s->friction_mode : 0u;
    const float sign = s->vel_dps >= 0.0f ? 1.0f : -1.0f;
    float mag = fabsf(s->vel_dps);
    mag -= (mag * k_spin_drag[fm] + k_spin_coulomb[fm]) * dt_s;
    if (mag < 2.0f) { mag = 0.0f; }
    s->vel_dps = sign * mag;
    spin_update_peaks(s);
    return true;
}

uint16_t ab_spin_rpm(const ab_spin_t *s)
{
    if (!s) { return 0; }
    const float r = fabsf(s->vel_dps) / 6.0f;
    return r >= 65535.0f ? 65535u : (uint16_t)(r + 0.5f);
}

bool ab_spin_in_center(int x, int y)
{
    const int dx = x - AB_SCREEN_C;
    const int dy = y - AB_SCREEN_C;
    return dx * dx + dy * dy <= 44 * 44;
}
