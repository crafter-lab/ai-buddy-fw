/* Host unit tests for Wave 1 (0.8.8): PokePET v2, Patio Feed All, Echo (#3), Spinner (#87). */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "ab_pokepet.h"
#include "ab_game_models.h"

static int g_checks = 0, g_fails = 0;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_pokepet_v2(void)
{
    ab_pokepet_t p;
    ab_pp_init(&p, 2);
    p.order = 40.0f;
    CHECK(ab_pp_tidy(&p));
    CHECK(p.order >= 74.9f && p.order <= 75.1f);
    CHECK(ab_pp_mood(&p) == AB_PP_TIDIED);
    ab_pp_tick(&p, 1600, false, 12);
    CHECK(ab_pp_mood(&p) != AB_PP_TIDIED);

    /* Refused when already tidy (>= 95) or asleep */
    p.order = 96.0f;
    CHECK(!ab_pp_tidy(&p));
    p.order = 20.0f;
    CHECK(ab_pp_nap(&p, true));
    CHECK(!ab_pp_tidy(&p));
    CHECK(ab_pp_nap(&p, false));
    CHECK(ab_pp_tidy(&p));

    /* XP & Levels */
    ab_pp_progress_t pr;
    ab_pp_prog_init(&pr);
    CHECK(ab_pp_level(pr.xp) == 1u);
    CHECK(ab_pp_level_xp(pr.xp) == 0u);
    CHECK(ab_pp_xp_add(&pr, 99u) == 99u);
    CHECK(ab_pp_level(pr.xp) == 1u);
    CHECK(ab_pp_level_xp(pr.xp) == 99u);
    CHECK(ab_pp_xp_add(&pr, 1u) == 1u);
    CHECK(ab_pp_level(pr.xp) == 2u);
    CHECK(ab_pp_level_xp(pr.xp) == 0u);

    /* Caress XP 60s cooldown */
    CHECK(ab_pp_xp_caress(&pr, 1000u) == AB_PP_XP_CARESS);
    CHECK(ab_pp_xp_caress(&pr, 30000u) == 0u);
    CHECK(ab_pp_xp_caress(&pr, 60999u) == 0u);
    CHECK(ab_pp_xp_caress(&pr, 61000u) == AB_PP_XP_CARESS);

    /* Pack/unpack round-trip & cap at level 50 */
    const uint32_t packed = ab_pp_pack_prog(&pr);
    ab_pp_progress_t pr2;
    ab_pp_prog_init(&pr2);
    ab_pp_unpack_prog(&pr2, packed);
    CHECK(pr2.xp == pr.xp);
    /* Corrupt / wrong version ignored */
    ab_pp_unpack_prog(&pr2, 0x00001234u);
    CHECK(pr2.xp == pr.xp);
    ab_pp_unpack_prog(&pr2, (1u << 31) | (2u << 24) | 999u);
    CHECK(pr2.xp == pr.xp);

    /* Max level clamp */
    ab_pp_xp_add(&pr, 100000u);
    CHECK(pr.xp == AB_PP_MAX_XP);
    CHECK(ab_pp_level(pr.xp) == AB_PP_MAX_LEVEL);
    CHECK(ab_pp_level_xp(pr.xp) == AB_PP_XP_PER_LEVEL);
    CHECK(ab_pp_xp_add(&pr, 50u) == 0u);

    /* NVS key safety & collision avoidance */
    char k1[16], k2[16], k3[16];
    ab_pp_key("px_", "claude", k1, sizeof(k1));
    CHECK(strcmp(k1, "px_claude") == 0);
    ab_pp_key("px_", "very_long_agent_alpha", k1, sizeof(k1));
    ab_pp_key("px_", "very_long_agent_beta", k2, sizeof(k2));
    CHECK(strlen(k1) <= 15 && strlen(k2) <= 15);
    CHECK(strcmp(k1, k2) != 0);
    ab_pp_key("px_", "bad/id with spaces!", k3, sizeof(k3));
    CHECK(strlen(k3) <= 15 && strchr(k3, '/') == NULL && strchr(k3, ' ') == NULL);
}

static void test_patio_feed_all(void)
{
    ab_pokepet_t pets[4];
    ab_pp_progress_t progs[4];
    for (int i = 0; i < 4; i++) { ab_pp_init(&pets[i], i); ab_pp_prog_init(&progs[i]); }
    pets[0].food = 25.0f;                 /* hungry -> eats */
    pets[1].food = 60.0f;                 /* normal -> eats */
    pets[2].food = 97.0f;                 /* full -> skipped */
    pets[3].food = 40.0f; ab_pp_nap(&pets[3], true); /* asleep -> skipped */

    uint32_t last_sec = 0;
    CHECK(ab_pp_feed_all_remaining(1000u, last_sec) == 0u);

    ab_pp_feed_all_result_t r = ab_pp_feed_all(pets, progs, 4, &last_sec, 1000u);
    CHECK(r.fed == 2);
    CHECK(r.full == 1);
    CHECK(r.asleep == 1);
    CHECK(r.fed_mask == ((1u << 0) | (1u << 1)));
    CHECK(r.xp_total == 2u * AB_PP_XP_FEED);
    CHECK(progs[0].xp == AB_PP_XP_FEED && progs[1].xp == AB_PP_XP_FEED);
    CHECK(progs[2].xp == 0u && progs[3].xp == 0u);
    CHECK(last_sec == 1000u);

    /* Cooldown active for 15 minutes (900 s) */
    CHECK(ab_pp_feed_all_remaining(1100u, last_sec) == 800u);
    ab_pp_feed_all_result_t r2 = ab_pp_feed_all(pets, progs, 4, &last_sec, 1100u);
    CHECK(r2.fed == 0 && r2.fed_mask == 0);

    /* After 900s, ready again; if nobody eligible, cooldown does not restart */
    CHECK(ab_pp_feed_all_remaining(1900u, last_sec) == 0u);
    pets[0].food = 98.0f; pets[1].food = 99.0f;
    uint32_t zero_last = 0;
    ab_pp_feed_all_result_t r3 = ab_pp_feed_all(pets, progs, 4, &zero_last, 2000u);
    CHECK(r3.fed == 0 && r3.full == 3 && r3.asleep == 1);
    CHECK(zero_last == 0u);
}

static void test_echo(void)
{
    ab_echo_t g;
    ab_echo_init(&g, 0x12345678u, 2u);
    CHECK(g.state == AB_ECHO_READY && g.best_len == 2u);
    CHECK(ab_echo_step_ms(3) == 500u);
    CHECK(ab_echo_step_ms(20) == 260u);

    /* Quadrant mapping */
    CHECK(ab_echo_quad_from_xy(233, 233) == -1);  /* center hub */
    CHECK(ab_echo_quad_from_xy(5, 5) == -1);      /* outside circle */
    CHECK(ab_echo_quad_from_xy(150, 150) == 0);   /* TL */
    CHECK(ab_echo_quad_from_xy(310, 150) == 1);   /* TR */
    CHECK(ab_echo_quad_from_xy(150, 310) == 2);   /* BL */
    CHECK(ab_echo_quad_from_xy(310, 310) == 3);   /* BR */

    uint32_t t = 1000u;
    ab_echo_start(&g, t);
    CHECK(g.state == AB_ECHO_SHOW && g.len == AB_ECHO_START_LEN);

    /* Step playback until AB_ECHO_INPUT */
    int tones = 0;
    for (int step = 0; step < 200 && g.state == AB_ECHO_SHOW; step++) {
        t += 50u;
        int lit = -1; bool tone = false;
        ab_echo_tick(&g, t, &lit, &tone);
        if (tone) { tones++; }
    }
    CHECK(tones == AB_ECHO_START_LEN);
    CHECK(g.state == AB_ECHO_INPUT);

    /* Input correct sequence */
    CHECK(ab_echo_tap(&g, g.seq[0], t + 10u) == 1);
    CHECK(ab_echo_tap(&g, g.seq[1], t + 20u) == 1);
    CHECK(ab_echo_tap(&g, g.seq[2], t + 30u) == 2);
    CHECK(g.state == AB_ECHO_ROUND_OK);
    CHECK(g.best_len == 3u);

    /* Advance to next round (len 4) */
    ab_echo_tick(&g, t + 750u, NULL, NULL);
    CHECK(g.state == AB_ECHO_SHOW && g.len == 4u);

    /* Fast-forward to input and tap wrong quadrant */
    t += 750u;
    for (int step = 0; step < 200 && g.state == AB_ECHO_SHOW; step++) {
        t += 50u;
        ab_echo_tick(&g, t, NULL, NULL);
    }
    CHECK(g.state == AB_ECHO_INPUT);
    int wrong = (g.seq[0] + 1) & 3;
    CHECK(ab_echo_tap(&g, wrong, t + 10u) == -1);
    CHECK(g.state == AB_ECHO_FAIL);
}

static void test_spinner(void)
{
    ab_spin_t s;
    ab_spin_init(&s, 50u);
    CHECK(ab_spin_rpm(&s) == 0u && s.best_rpm == 50u);
    CHECK(ab_spin_in_center(233, 233));
    CHECK(!ab_spin_in_center(350, 233));

    /* Tangential CW flick at top (x=233, y=133 -> x=293, y=133) */
    ab_spin_flick(&s, 233, 133, 293, 133, 30u);
    CHECK(s.vel_dps > 100.0f);
    CHECK(ab_spin_rpm(&s) > 15u);

    /* Step physics & verify detent ticks */
    int ticks = 0;
    for (int i = 0; i < 60; i++) {
        bool tk = false;
        ab_spin_step(&s, 0.033f, &tk);
        if (tk) { ticks++; }
    }
    CHECK(ticks > 0);
    CHECK(s.peak_rpm > 0u);

    /* IMU deadzone vs impulse */
    ab_spin_t s2; ab_spin_init(&s2, 0);
    ab_spin_imu(&s2, 10.0f, 0.033f);   /* inside deadzone */
    CHECK(fabsf(s2.vel_dps) < 0.01f);
    ab_spin_imu(&s2, -180.0f, 0.05f);  /* CCW impulse */
    CHECK(s2.vel_dps < -10.0f);

    /* Friction modes: heavy decays faster than ceramic */
    ab_spin_t sc, sh;
    ab_spin_init(&sc, 0); ab_spin_init(&sh, 0);
    ab_spin_cycle_friction(&sh); ab_spin_cycle_friction(&sh); /* mode 2 = heavy */
    sc.vel_dps = 600.0f; sh.vel_dps = 600.0f;
    for (int i = 0; i < 30; i++) { ab_spin_step(&sc, 0.033f, NULL); ab_spin_step(&sh, 0.033f, NULL); }
    CHECK(sc.vel_dps > sh.vel_dps);

    /* Center brake */
    const float before = sc.vel_dps;
    ab_spin_brake(&sc);
    CHECK(sc.vel_dps < before * 0.3f);
}

int main(void)
{
    test_pokepet_v2();
    test_patio_feed_all();
    test_echo();
    test_spinner();
    printf("t_wave1: %d checks, %d fails\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
