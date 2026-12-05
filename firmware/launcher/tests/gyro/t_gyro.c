/* Host test for ab_gyro.c: flat hysteresis, 24 deg/step, deadzone, calibration mean/rms.
 *   gcc -O0 -Wall -Wextra -o /tmp/t_gyro t_gyro.c ../../components/ai_buddy_apps/ab_gyro.c -lm && /tmp/t_gyro
 */
#include <stdio.h>
#include <math.h>
#include "../../components/ai_buddy_apps/ab_gyro.h"

static int fail;

static void expect(const char *n, int got, int want)
{
    if (got != want) { printf("FAIL %s got %d want %d\n", n, got, want); fail = 1; }
}

int main(void)
{
    ab_gyro_nav_t s;
    ab_gyro_nav_init(&s, 0.0f, 1.5f);

    expect("tilt", ab_gyro_nav_feed(&s, 1.0f, 0.0f, 0.2f, 50.0f, 0.05f, 1), 0);
    expect("flat1", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    expect("flat2", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    expect("flat3", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    if (!ab_gyro_nav_flat(&s)) { printf("FAIL not marked flat after 3 samples\n"); fail = 1; }

    /* 50 dps * 0.05 s = 2.5 deg; 10 samples = 25 deg -> one clockwise step (float-safe vs exact 24) */
    int sum = 0;
    for (int i = 0; i < 10; i++) { sum += ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 50.0f, 0.05f, 1); }
    expect("cw-step", sum, 1);

    sum = 0;
    for (int i = 0; i < 10; i++) { sum += ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, -50.0f, 0.05f, 1); }
    expect("ccw-step", sum, -1);

    expect("deadzone", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 1.0f, 0.05f, 1), 0);

    /* leave flat: az too small, two samples */
    ab_gyro_nav_feed(&s, 0.8f, 0.0f, 0.5f, 80.0f, 0.05f, 1);
    ab_gyro_nav_feed(&s, 0.8f, 0.0f, 0.5f, 80.0f, 0.05f, 1);
    if (ab_gyro_nav_flat(&s)) { printf("FAIL still flat after leave\n"); fail = 1; }
    expect("not-flat-no-step", ab_gyro_nav_feed(&s, 0.8f, 0.0f, 0.5f, 80.0f, 0.05f, 1), 0);

    /* re-enter flat, then disable must drop the latch so in-hand motion cannot step immediately */
    expect("reflat1", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    expect("reflat2", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    expect("reflat3", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1), 0);
    if (!ab_gyro_nav_flat(&s)) { printf("FAIL not marked flat before disable\n"); fail = 1; }
    expect("disabled", ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 48.0f, 0.05f, 0), 0);
    if (ab_gyro_nav_flat(&s)) { printf("FAIL still flat after disable\n"); fail = 1; }
    sum = 0;
    for (int i = 0; i < 10; i++) { sum += ab_gyro_nav_feed(&s, 0.0f, 0.0f, 1.0f, 50.0f, 0.05f, 1); }
    expect("no-step-until-reenter", sum, 0);

    ab_gyro_cal_t c;
    ab_gyro_cal_begin(&c);
    ab_gyro_cal_add(&c, 1.0f);
    ab_gyro_cal_add(&c, 3.0f);
    float bias = -1, rms = -1;
    ab_gyro_cal_end(&c, &bias, &rms);
    if (fabsf(bias - 2.0f) > 0.01f) { printf("FAIL bias %f\n", (double)bias); fail = 1; }
    if (fabsf(rms - 1.0f) > 0.01f) { printf("FAIL rms %f\n", (double)rms); fail = 1; }

    printf("%s\n", fail ? "FAIL" : "PASS");
    return fail;
}
