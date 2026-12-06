/* host test for ab_perf_stats (AbPerf v2, #69). Build from firmware/launcher:
 *   cc -O2 -Wall -I components/ai_buddy_apps -o /tmp/t_perf tests/perf/t_perf.c components/ai_buddy_apps/ab_perf_stats.c && /tmp/t_perf */
#include <stdio.h>
#include "ab_perf_stats.h"
static int fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fail = 1; } } while (0)
int main(void)
{
    ab_perf_series_t s; ab_perf_series_reset(&s);
    CHECK(ab_perf_series_pct(&s, 95) == 0 && ab_perf_series_avg(&s) == 0);
    for (uint32_t i = 100; i >= 1; i--) { ab_perf_series_add(&s, i); }   /* 1..100 in reverse order */
    CHECK(s.n == 100);
    CHECK(ab_perf_series_pct(&s, 95) == 95);
    CHECK(ab_perf_series_pct(&s, 50) == 50);
    CHECK(ab_perf_series_pct(&s, 100) == 100);
    CHECK(ab_perf_series_pct(&s, 1) == 1);
    CHECK(ab_perf_series_avg(&s) == 50);   /* 5050 / 100 */
    for (int i = 0; i < 40; i++) { ab_perf_series_add(&s, 7); }
    CHECK(s.n == AB_PERF_WIN && s.dropped == 12);
    ab_perf_series_reset(&s);
    for (int i = 0; i < 90; i++) { ab_perf_series_add(&s, i < 85 ? 30000 : 60000); }   /* 5 slow frames of 90: p95 lands on a slow one */
    CHECK(ab_perf_series_pct(&s, 95) == 60000);
    CHECK(ab_perf_series_pct(&s, 90) == 30000);
    CHECK(ab_perf_ok30(30000, 36000, 82064));
    CHECK(!ab_perf_ok30(30000, 39000, 82064));
    CHECK(!ab_perf_ok30(34000, 36000, 82064));
    CHECK(!ab_perf_ok30(30000, 36000, 40000));
    printf("t_perf: %s\n", fail ? "FAIL" : "PASS");
    return fail;
}
