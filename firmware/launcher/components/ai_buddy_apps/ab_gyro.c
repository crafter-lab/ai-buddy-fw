#include "ab_gyro.h"
#include <math.h>

#define ENTER_AZ 0.85f
#define LEAVE_AZ 0.70f
#define ENTER_XY 0.30f
#define LEAVE_XY 0.45f
#define FLAT_ON  3
#define FLAT_OFF 2

void ab_gyro_nav_init(ab_gyro_nav_t *s, float bias_dps, float dead_dps)
{
    if (!s) { return; }
    s->acc = 0;
    s->bias = bias_dps;
    s->dead = dead_dps > 0.2f ? dead_dps : 1.5f;
    s->flat = 0;
    s->flat_n = 0;
    s->unflat_n = 0;
}

void ab_gyro_nav_reset(ab_gyro_nav_t *s)
{
    if (!s) { return; }
    s->acc = 0;
    s->flat = 0;
    s->flat_n = 0;
    s->unflat_n = 0;
}

int ab_gyro_nav_flat(const ab_gyro_nav_t *s) { return s && s->flat; }

int ab_gyro_nav_feed(ab_gyro_nav_t *s, float ax, float ay, float az, float gz_dps, float dt_s, int enable)
{
    if (!s) { return 0; }
    if (!enable || dt_s <= 0.0f || dt_s > 0.25f) {
        s->acc = 0;
        s->flat = 0;
        s->flat_n = 0;
        s->unflat_n = 0;
        return 0;
    }
    const float xy = sqrtf(ax * ax + ay * ay);
    const float az_need = s->flat ? LEAVE_AZ : ENTER_AZ;
    const float xy_need = s->flat ? LEAVE_XY : ENTER_XY;
    const int want = (fabsf(az) >= az_need) && (xy <= xy_need);
    if (want) {
        s->flat_n++;
        s->unflat_n = 0;
        if (!s->flat && s->flat_n >= FLAT_ON) { s->flat = 1; }
    } else {
        s->unflat_n++;
        s->flat_n = 0;
        if (s->flat && s->unflat_n >= FLAT_OFF) {
            s->flat = 0;
            s->acc = 0;
        }
    }
    if (!s->flat) { return 0; }
    float g = gz_dps - s->bias;
    if (g > -s->dead && g < s->dead) { g = 0; }
    s->acc += g * dt_s;
    int steps = 0;
    while (s->acc >= AB_GYRO_STEP_DEG) { s->acc -= AB_GYRO_STEP_DEG; steps++; }
    while (s->acc <= -AB_GYRO_STEP_DEG) { s->acc += AB_GYRO_STEP_DEG; steps--; }
    return steps;
}

void ab_gyro_cal_begin(ab_gyro_cal_t *c)
{
    if (!c) { return; }
    c->n = 0;
    c->sum = 0;
    c->sum2 = 0;
    c->min = 0;
    c->max = 0;
}

void ab_gyro_cal_add(ab_gyro_cal_t *c, float gz_dps)
{
    if (!c) { return; }
    if (c->n == 0) { c->min = c->max = gz_dps; }
    if (gz_dps < c->min) { c->min = gz_dps; }
    if (gz_dps > c->max) { c->max = gz_dps; }
    c->sum += gz_dps;
    c->sum2 += gz_dps * gz_dps;
    c->n++;
}

void ab_gyro_cal_end(const ab_gyro_cal_t *c, float *bias_dps, float *rms_dps)
{
    if (!c || c->n <= 0) { return; }
    const float mean = c->sum / (float)c->n;
    float var = c->sum2 / (float)c->n - mean * mean;
    if (var < 0) { var = 0; }
    if (bias_dps) { *bias_dps = mean; }
    if (rms_dps) { *rms_dps = sqrtf(var); }
}

int ab_gyro_nav_should_run(int desk_gyro, int desk_vis, int ring_vis, int level_allows,
                           int overlay_open, int approve_open, int locked, int gyro_enabled, int gyro_nav)
{
    if (overlay_open || approve_open || locked || !gyro_enabled || !gyro_nav) {
        return 0;
    }
    if (desk_gyro) {
        return 1;
    }
    return (ring_vis && level_allows && !desk_vis) ? 1 : 0;
}
