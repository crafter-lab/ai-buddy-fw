/* Host test of the screen idle policy (0.5.9-b, sheet 04). Build from firmware/launcher:
 *   cc -O2 -Wall -I components/ai_buddy_apps -o /tmp/t_energy tests/energy/t_energy.c components/ai_buddy_apps/ab_energy_pol.c && /tmp/t_energy */
#include <stdio.h>
#include "ab_energy_pol.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void)
{
    CHECK(ab_en_decide(0, 0, 0) == AB_EN_ACTIVE);
    CHECK(ab_en_decide(AB_EN_DIM_MS - 1, 0, 0) == AB_EN_ACTIVE);
    CHECK(ab_en_decide(AB_EN_DIM_MS, 0, 0) == AB_EN_DIM);
    CHECK(ab_en_decide(AB_EN_OFF_MS - 1, 0, 0) == AB_EN_DIM);
    CHECK(ab_en_decide(AB_EN_OFF_MS, 0, 0) == AB_EN_OFF);
    CHECK(ab_en_decide(10 * AB_EN_OFF_MS, 1, 0) == AB_EN_ACTIVE);   /* USB-C present: pause */
    CHECK(ab_en_decide(10 * AB_EN_OFF_MS, 0, 1) == AB_EN_ACTIVE);   /* voice / Escuchar / power menu */
    CHECK(ab_en_backlight(AB_EN_ACTIVE, 80) == 80);
    CHECK(ab_en_backlight(AB_EN_DIM, 80) == 12);                      /* ~15 % */
    CHECK(ab_en_backlight(AB_EN_DIM, 10) == 2);                       /* never fully dark while dim */
    CHECK(ab_en_backlight(AB_EN_OFF, 100) == 0);
    CHECK(ab_en_backlight(AB_EN_ACTIVE, 500) == 100 && ab_en_backlight(AB_EN_ACTIVE, 1) == 10);
    for (int u = 10; u <= 100; u++) { CHECK(ab_en_backlight(AB_EN_DIM, u) <= u && ab_en_backlight(AB_EN_DIM, u) >= 2); }
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
