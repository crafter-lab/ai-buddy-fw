#include "ab_energy_pol.h"

ab_en_state_t ab_en_decide(uint32_t idle_ms, int usb, int keep)
{
    if (usb || keep || idle_ms < AB_EN_DIM_MS) { return AB_EN_ACTIVE; }
    return idle_ms >= AB_EN_OFF_MS ? AB_EN_OFF : AB_EN_DIM;
}

int ab_en_backlight(ab_en_state_t st, int user_pct)
{
    if (user_pct < 10) { user_pct = 10; }
    if (user_pct > 100) { user_pct = 100; }
    if (st == AB_EN_OFF) { return 0; }
    if (st == AB_EN_DIM) { const int v = user_pct * AB_EN_DIM_PCT / 100; return v < 2 ? 2 : v; }
    return user_pct;
}
