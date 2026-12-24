/* ai-buddy 0.8.9 host unit tests: Calculator + Dragon Radar 3-mode model. */
#include "ab_calc_model.h"
#include "ab_radar_model.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_pass = 0;
#define CHECK(cond) do {     if (!(cond)) {         fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         return 1;     }     g_pass++; } while (0)

static int test_calc_basic_and_chain(void)
{
    ab_calc_t c;
    ab_calc_init(&c);
    CHECK(strcmp(c.display, "0") == 0);

    /* 12 + 34 = 46 */
    ab_calc_digit(&c, '1');
    ab_calc_digit(&c, '2');
    CHECK(strcmp(c.display, "12") == 0);
    ab_calc_op(&c, AB_CALC_OP_ADD);
    ab_calc_digit(&c, '3');
    ab_calc_digit(&c, '4');
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "46") == 0);
    CHECK(!c.error);

    /* Repeated '=': 46 + 34 = 80 */
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "80") == 0);

    /* Chained operations: 2 + 3 x 4 = 20 */
    ab_calc_clear(&c);
    ab_calc_digit(&c, '2');
    ab_calc_op(&c, AB_CALC_OP_ADD);
    ab_calc_digit(&c, '3');
    ab_calc_op(&c, AB_CALC_OP_MUL);
    CHECK(strcmp(c.display, "5") == 0);
    ab_calc_digit(&c, '4');
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "20") == 0);

    /* Operator replacement: 9 + - 4 = 5 */
    ab_calc_clear(&c);
    ab_calc_digit(&c, '9');
    ab_calc_op(&c, AB_CALC_OP_ADD);
    ab_calc_op(&c, AB_CALC_OP_SUB);
    ab_calc_digit(&c, '4');
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "5") == 0);
    return 0;
}

static int test_calc_decimals_sign_pct_bksp(void)
{
    ab_calc_t c;
    ab_calc_init(&c);

    /* Decimals & duplicate dot guard */
    ab_calc_digit(&c, '1');
    ab_calc_dot(&c);
    ab_calc_dot(&c);
    ab_calc_digit(&c, '5');
    ab_calc_op(&c, AB_CALC_OP_ADD);
    ab_calc_digit(&c, '2');
    ab_calc_dot(&c);
    ab_calc_digit(&c, '5');
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "4") == 0); /* no trailing .000000 */

    /* Sign toggle & -0 guard */
    ab_calc_clear(&c);
    ab_calc_toggle_sign(&c);
    CHECK(strcmp(c.display, "0") == 0);
    ab_calc_digit(&c, '7');
    ab_calc_toggle_sign(&c);
    CHECK(strcmp(c.display, "-7") == 0);
    ab_calc_toggle_sign(&c);
    CHECK(strcmp(c.display, "7") == 0);

    /* Backspace */
    ab_calc_digit(&c, '8');
    ab_calc_digit(&c, '9');
    CHECK(strcmp(c.display, "789") == 0);
    ab_calc_backspace(&c);
    CHECK(strcmp(c.display, "78") == 0);
    ab_calc_backspace(&c);
    ab_calc_backspace(&c);
    CHECK(strcmp(c.display, "0") == 0);

    /* Percent: 200 + 10 % = 220 */
    ab_calc_clear(&c);
    ab_calc_digit(&c, '2');
    ab_calc_digit(&c, '0');
    ab_calc_digit(&c, '0');
    ab_calc_op(&c, AB_CALC_OP_ADD);
    ab_calc_digit(&c, '1');
    ab_calc_digit(&c, '0');
    ab_calc_percent(&c);
    CHECK(strcmp(c.display, "20") == 0);
    ab_calc_equals(&c);
    CHECK(strcmp(c.display, "220") == 0);
    return 0;
}

static int test_calc_div_zero_and_limits(void)
{
    ab_calc_t c;
    ab_calc_init(&c);

    /* Divide by zero */
    ab_calc_digit(&c, '8');
    ab_calc_op(&c, AB_CALC_OP_DIV);
    ab_calc_digit(&c, '0');
    ab_calc_equals(&c);
    CHECK(c.error);
    CHECK(strcmp(c.display, "Error") == 0);

    /* Recovery on digit press */
    ab_calc_digit(&c, '5');
    CHECK(!c.error);
    CHECK(strcmp(c.display, "5") == 0);

    /* 12-digit entry cap */
    ab_calc_clear(&c);
    for (int i = 0; i < 16; i++) { ab_calc_digit(&c, '9'); }
    CHECK(strlen(c.display) == 12);

    /* Overflow protection: 999999999999 * 999999999999 -> Error */
    ab_calc_op(&c, AB_CALC_OP_MUL);
    for (int i = 0; i < 12; i++) { ab_calc_digit(&c, '9'); }
    ab_calc_equals(&c);
    CHECK(c.error);
    CHECK(strcmp(c.display, "Error") == 0);
    return 0;
}

static int test_radar_modes_and_zoom(void)
{
    ab_radar_t r;
    ab_radar_init(&r, 99, 99); /* invalid mode/zoom clamped safely */
    CHECK(r.mode == AB_RADAR_MODE_AGENTS);
    CHECK(r.zoom == 0);
    CHECK(fabsf(ab_radar_zoom_scale(r.zoom) - 1.0f) < 0.001f);

    ab_radar_next_zoom(&r);
    CHECK(r.zoom == 1);
    CHECK(fabsf(ab_radar_zoom_scale(r.zoom) - 2.0f) < 0.001f);
    ab_radar_next_zoom(&r);
    CHECK(r.zoom == 2);
    CHECK(fabsf(ab_radar_zoom_scale(r.zoom) - 4.0f) < 0.001f);
    ab_radar_next_zoom(&r);
    CHECK(r.zoom == 0);

    ab_radar_next_mode(&r);
    CHECK(r.mode == AB_RADAR_MODE_WIFI);
    ab_radar_next_mode(&r);
    CHECK(r.mode == AB_RADAR_MODE_WAYPOINTS);
    ab_radar_next_mode(&r);
    CHECK(r.mode == AB_RADAR_MODE_AGENTS);
    return 0;
}

static int test_radar_agents_wifi_waypoints(void)
{
    ab_radar_t r;
    ab_radar_init(&r, AB_RADAR_MODE_AGENTS, 0);

    /* Agents mode: urgent DM closer than idle */
    ab_radar_agent_in_t ags[3] = {
        {"claude", "Claude", 3, 2, true},
        {"codex",  "Codex",  2, 0, true},
        {"hermes", "Hermes", 1, 0, false},
    };
    ab_radar_load_agents(&r, ags, 3);
    CHECK(r.blip_count == 3);
    CHECK(r.selected_idx == 0);
    float d0 = hypotf(r.blips[0].norm_x, r.blips[0].norm_y);
    float d2 = hypotf(r.blips[2].norm_x, r.blips[2].norm_y);
    CHECK(d0 < d2);
    CHECK(r.blips[0].priority == 2);

    /* Wi-Fi RSSI mode: stronger RSSI closer + deterministic BSSID angle */
    const uint8_t b1[6] = {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33};
    const uint8_t b2[6] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
    const uint8_t b0[6] = {0, 0, 0, 0, 0, 0};
    CHECK(fabsf(ab_radar_bssid_angle_deg(b2, "FarAP") - ab_radar_bssid_angle_deg(b1, "StrongAP")) > 0.1f);
    float a1 = ab_radar_bssid_angle_deg(b1, "HomeWiFi");
    float a1_again = ab_radar_bssid_angle_deg(b1, "OtherName");
    CHECK(fabsf(a1 - a1_again) < 0.001f); /* BSSID dominates */
    float a0 = ab_radar_bssid_angle_deg(b0, "FallbackSSID");
    CHECK(a0 >= 0.0f && a0 < 360.0f);
    CHECK(ab_radar_rssi_to_dist(-35) < ab_radar_rssi_to_dist(-85));

    ab_radar_wifi_in_t aps[2] = {
        {"StrongAP", {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33}, -42, 6, true},
        {"FarAP",    {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC}, -88, 11, true},
    };
    ab_radar_load_wifi(&r, aps, 2);
    CHECK(r.blip_count == 2);
    float dw0 = hypotf(r.blips[0].norm_x, r.blips[0].norm_y);
    float dw1 = hypotf(r.blips[1].norm_x, r.blips[1].norm_y);
    CHECK(dw0 < dw1);

    /* Waypoints mode: default 7 Dragon Balls */
    ab_radar_load_default_waypoints(&r);
    CHECK(r.blip_count == 7);
    CHECK(r.selected_idx == 3);
    CHECK(r.blips[3].stars == 4);

    /* Custom waypoint parsing & malformed guard */
    int bad = ab_radar_parse_waypoints(&r, "broken;no,commas");
    CHECK(bad == 0);
    CHECK(r.blip_count == 7); /* preserved on failure */

    int ok = ab_radar_parse_waypoints(&r, "Base,45,1.2;Tower,180,3.5;Cafe,310,0.4");
    CHECK(ok == 3);
    CHECK(r.blip_count == 3);
    CHECK(strcmp(r.blips[0].label, "Base") == 0);
    return 0;
}

static int test_radar_tick_and_projection(void)
{
    ab_radar_t r;
    ab_radar_init(&r, AB_RADAR_MODE_WAYPOINTS, 0);
    ab_radar_load_default_waypoints(&r);

    /* Small gyro drift ignored by deadband */
    ab_radar_tick(&r, 100, 1.5f);
    CHECK(fabsf(r.heading_deg) < 0.001f);

    /* Active gyro rotation updates heading */
    ab_radar_tick(&r, 100, 90.0f);
    CHECK(fabsf(r.heading_deg - 9.0f) < 0.2f);

    /* Sweep over full revolution must trigger sonar pings (with cooldown) */
    int pings = 0;
    for (int i = 0; i < 120; i++) {
        if (ab_radar_tick(&r, 33, 0.0f)) { pings++; }
    }
    CHECK(pings >= 2 && pings <= 7);

    /* Projection and zoom clamping */
    int x = 0, y = 0;
    bool clamped = false;
    r.zoom = 0;
    CHECK(ab_radar_project(&r, 6, 233, 233, 224, &x, &y, &clamped));
    CHECK(!clamped);
    r.zoom = 2; /* 4x zoom pushes 0.86-dist blip outside rim -> clamped */
    CHECK(ab_radar_project(&r, 6, 233, 233, 224, &x, &y, &clamped));
    CHECK(clamped);
    float dist_px = hypotf((float)(x - 233), (float)(y - 233));
    CHECK(dist_px <= 215.5f);
    return 0;
}

int main(void)
{
    if (test_calc_basic_and_chain()) return 1;
    if (test_calc_decimals_sign_pct_bksp()) return 1;
    if (test_calc_div_zero_and_limits()) return 1;
    if (test_radar_modes_and_zoom()) return 1;
    if (test_radar_agents_wifi_waypoints()) return 1;
    if (test_radar_tick_and_projection()) return 1;
    printf("t_089: %d checks passed\n", g_pass);
    return 0;
}
