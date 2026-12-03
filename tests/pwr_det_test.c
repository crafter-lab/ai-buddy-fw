/* Host test for the PWR press detector: cc -I firmware/launcher/components/ai_buddy_apps tests/pwr_det_test.c firmware/launcher/components/ai_buddy_apps/ab_pwr_sense.c */
#include <stdio.h>
#include <stdlib.h>
#include "ab_pwr_sense.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
typedef struct { uint32_t t; int lv; } step_t;
/* run: returns counts via out */
static void run(const step_t *s, int n, uint32_t end, int *shorts, int *longs, int noise)
{
    ab_pwr_det_t d; ab_pwr_det_init(&d, s[0].lv, 0);
    *shorts = *longs = 0; int cur = s[0].lv, k = 1;
    for (uint32_t t = 0; t <= end; t += 10) {
        while (k < n && s[k].t <= t) { cur = s[k].lv; k++; }
        int lv = cur;
        if (noise && (rand() % 100) < 3 && t > 600) { lv = !lv; }   /* 10 ms glitches never reach 25 ms debounce */
        ab_pwr_evt_t e = ab_pwr_det_feed(&d, lv, t);
        if (e == AB_PWR_SHORT) { (*shorts)++; } else if (e == AB_PWR_LONG) { (*longs)++; }
    }
}
int main(void)
{
    int sh, lg;
    { step_t s[] = {{0,0},{2000,1},{2200,0}}; run(s,3,4000,&sh,&lg,0); CHECK(sh==1&&lg==0, "active-high short: %d %d", sh, lg); }
    { step_t s[] = {{0,1},{2000,0},{2200,1}}; run(s,3,4000,&sh,&lg,0); CHECK(sh==1&&lg==0, "active-low short: %d %d", sh, lg); }
    { step_t s[] = {{0,0},{2000,1},{4000,0}}; run(s,3,6000,&sh,&lg,0); CHECK(sh==0&&lg==1, "long hold: %d %d", sh, lg); }
    { step_t s[] = {{0,0},{2000,1},{2010,0}}; run(s,3,4000,&sh,&lg,0); CHECK(sh==0&&lg==0, "10 ms glitch ignored: %d %d", sh, lg); }
    { step_t s[] = {{0,0},{2000,1},{2060,0}}; run(s,3,4000,&sh,&lg,0); CHECK(sh==1, "60 ms tap counts: %d", sh); }
    { step_t s[] = {{0,0},{2000,1},{2200,0},{2250,1},{2400,0}}; run(s,5,4000,&sh,&lg,0); CHECK(sh==1, "re-arm gap, second press at +100 ms dropped: %d", sh); }
    { step_t s[] = {{0,0},{2000,1},{2200,0},{3000,1},{3200,0}}; run(s,5,5000,&sh,&lg,0); CHECK(sh==2, "two presses: %d", sh); }
    { step_t s[] = {{0,1},{300,0}}; run(s,2,4000,&sh,&lg,0); CHECK(sh==0&&lg==0, "held at boot then released: %d %d", sh, lg); }
    { step_t s[] = {{0,1},{900,0},{12000,1},{12200,0}}; run(s,4,14000,&sh,&lg,0); CHECK(sh==1, "held at boot 0.9 s (mis-learned idle self-heals after 8 s), later short: %d", sh); }
    { step_t s[] = {{0,0}}; run(s,1,20000,&sh,&lg,1); CHECK(sh==0, "noise only: %d", sh); }
    { step_t s[] = {{0,1}}; run(s,1,20000,&sh,&lg,1); CHECK(sh==0, "constant high + noise: %d", sh); }
    printf(fails ? "pwr_det_test: %d FAILED\n" : "pwr_det_test: all passed\n", fails);
    return fails != 0;
}
