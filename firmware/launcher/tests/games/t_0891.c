/* ai-buddy 0.8.9.1 host unit tests: quarter-wave const sine table, SFX synth, and gyro overlay guard. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_gyro.h"
#include "ab_sfx_synth.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static void test_const_sin_table(void)
{
    const double two_pi = 6.28318530717958647692;
    double max_grid_err = 0.0;
    for (uint32_t i = 0; i < 1024u; i++) {
        uint32_t ph = i << 22;
        float got = ab_synth_sin_lookup(ph);
        double ref = sin(two_pi * (double)i / 1024.0);
        double err = fabs((double)got - ref);
        if (err > max_grid_err) { max_grid_err = err; }
    }
    CHECK(max_grid_err < 1e-6, "all 1024 grid points match sin() within 1e-6");

    double max_interp_err = 0.0;
    for (uint32_t k = 0; k < 4096u; k++) {
        uint32_t ph = k << 20;
        float got = ab_synth_sin_lookup(ph);
        double ref = sin(two_pi * (double)k / 4096.0);
        double err = fabs((double)got - ref);
        if (err > max_interp_err) { max_interp_err = err; }
    }
    CHECK(max_interp_err < 1e-5, "4096 interpolated phases match sin() within 1e-5");

    /* Exact cardinal points and wrap-around */
    CHECK(fabsf(ab_synth_sin_lookup(0u) - 0.0f) < 1e-6f, "sin(0) == 0");
    CHECK(fabsf(ab_synth_sin_lookup(0x40000000u) - 1.0f) < 1e-6f, "sin(pi/2) == 1");
    CHECK(fabsf(ab_synth_sin_lookup(0x80000000u) - 0.0f) < 1e-6f, "sin(pi) == 0");
    CHECK(fabsf(ab_synth_sin_lookup(0xC0000000u) + 1.0f) < 1e-6f, "sin(3pi/2) == -1");
    CHECK(fabsf(ab_synth_sin_lookup(0xFFFFFFFFu)) < 1e-4f, "wrap-around near 2pi stays near 0");
}

static void test_sfx_synth_patches(void)
{
    int16_t buf[512];
    int16_t mix[512];
    int checked = 0;
    for (int id = AB_SFX_UNLOCK; id < AB_SFX_COUNT; id++) {
        const ab_patch_t *p = ab_sfx_patch((ab_sfx_t)id);
        CHECK(p != NULL, "patch exists for synth SFX id");
        if (!p) { continue; }
        uint32_t total = ab_synth_samples(p);
        CHECK(total > 0, "patch has non-zero sample length");

        memset(buf, 0, sizeof(buf));
        ab_synth_render(p, 0, buf, 512);
        int64_t energy = 0;
        for (int i = 0; i < 512; i++) { energy += (int64_t)buf[i] * (int64_t)buf[i]; }
        CHECK(energy > 0, "rendered patch produces non-zero audio energy");

        /* Tail past end must be silent */
        memset(buf, 0x5A, sizeof(buf));
        ab_synth_render(p, total + 16u, buf, 128);
        int nonzero_tail = 0;
        for (int i = 0; i < 128; i++) { if (buf[i] != 0) { nonzero_tail++; } }
        CHECK(nonzero_tail == 0, "samples past patch end are zero");

        /* Mix adds into existing buffer without crashing */
        for (int i = 0; i < 256; i++) { mix[i] = 100; }
        ab_synth_mix(p, 0, mix, 256);
        ab_synth_render(p, 0, buf, 256);
        int mix_ok = 1;
        for (int i = 0; i < 256; i++) {
            int expected = (int)buf[i] + 100;
            if (expected > 32767) expected = 32767;
            if (expected < -32768) expected = -32768;
            if (mix[i] != expected) { mix_ok = 0; break; }
        }
        CHECK(mix_ok, "ab_synth_mix matches saturating sum of render");
        checked++;
    }
    CHECK(checked == (AB_SFX_COUNT - AB_SFX_UNLOCK), "all synth patches verified");
}

static void test_gyro_overlay_guard(void)
{
    /* Normal ring selector with no overlay -> allowed */
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 0, 0, 0, 1, 1) == 1, "ring nav allowed when visible and no overlay");

    /* Any full-screen overlay open (game, dice, calc, radar, etc.) -> blocked */
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 1, 0, 0, 1, 1) == 0, "ring nav blocked when overlay is open");
    CHECK(ab_gyro_nav_should_run(1, 1, 1, 1, 1, 0, 0, 1, 1) == 0, "desk nav blocked when another overlay is open");

    /* Desk visible with gyro allowed vs disallowed */
    CHECK(ab_gyro_nav_should_run(1, 1, 1, 1, 0, 0, 0, 1, 1) == 1, "desk gyro nav allowed when desk permits");
    CHECK(ab_gyro_nav_should_run(0, 1, 1, 1, 0, 0, 0, 1, 1) == 0, "ring nav blocked behind desk when desk gyro disallowed");

    /* Approval modal, lock screen, and settings toggles */
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 0, 1, 0, 1, 1) == 0, "blocked when approval dialog visible");
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 0, 0, 1, 1, 1) == 0, "blocked when locked");
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 0, 0, 0, 0, 1) == 0, "blocked when gyro disabled");
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 1, 0, 0, 0, 1, 0) == 0, "blocked when gyro nav disabled");
    CHECK(ab_gyro_nav_should_run(0, 0, 0, 1, 0, 0, 0, 1, 1) == 0, "blocked when ring not visible");
    CHECK(ab_gyro_nav_should_run(0, 0, 1, 0, 0, 0, 0, 1, 1) == 0, "blocked when ring level does not use gyro");

    /* Verify ab_gyro_nav_feed resets leftover turn accumulation when overlay opens (enable=0) */
    ab_gyro_nav_t nav;
    ab_gyro_nav_init(&nav, 0.0f, 4.0f);
    for (int i = 0; i < 6; i++) {
        (void)ab_gyro_nav_feed(&nav, 0.0f, 0.0f, 1.0f, 0.0f, 0.05f, 1);
    }
    CHECK(ab_gyro_nav_flat(&nav) == 1, "device latches flat on table");
    /* Accumulate partial turn (< 24 deg) */
    int s1 = ab_gyro_nav_feed(&nav, 0.0f, 0.0f, 1.0f, 200.0f, 0.05f, 1);
    CHECK(s1 == 0, "partial turn below 24 deg emits 0 steps");
    /* Overlay opens -> enable=0 clears leftover angle and flat latch */
    int s2 = ab_gyro_nav_feed(&nav, 0.0f, 0.0f, 1.0f, 300.0f, 0.05f, 0);
    CHECK(s2 == 0, "disabled gyro emits 0 steps even on fast spin");
    CHECK(ab_gyro_nav_flat(&nav) == 0, "disabled gyro clears flat latch");
    CHECK(nav.acc == 0.0f, "disabled gyro clears accumulated degrees");
}

int main(void)
{
    test_const_sin_table();
    test_sfx_synth_patches();
    test_gyro_overlay_guard();
    printf("t_0891: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
