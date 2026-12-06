#include "ab_pwr_sense.h"

void ab_pwr_det_init(ab_pwr_det_t *d, int level, uint32_t now_ms)
{
    *d = (ab_pwr_det_t){0};
    d->raw_last = d->stable = level ? 1 : 0;
    d->raw_since = d->learn_since = now_ms;
}

ab_pwr_evt_t ab_pwr_det_feed(ab_pwr_det_t *d, int level, uint32_t now_ms)
{
    const uint8_t lv = level ? 1 : 0;
    ab_pwr_evt_t ev = AB_PWR_NONE;
    if (lv != d->raw_last) { d->raw_last = lv; d->raw_since = now_ms; }
    const uint32_t held = now_ms - d->raw_since;   /* uint32 wrap-safe */
    if (held >= AB_PWR_DEBOUNCE_MS && lv != d->stable) {
        d->stable = lv;
        if (!d->learned) { d->learn_since = now_ms; }
        else if (lv != d->idle) { d->pressed = 1; d->long_sent = 0; d->press_at = now_ms; }
        else if (d->pressed) {
            d->pressed = 0;
            const uint32_t dur = now_ms - d->press_at;
            if (dur < AB_PWR_LONG_MS && (!d->have_evt || now_ms - d->last_evt >= AB_PWR_REARM_MS)) {
                d->last_evt = now_ms; d->have_evt = 1; ev = AB_PWR_SHORT;
            }
        }
    }
    if (!d->learned) {
        if (now_ms - d->learn_since >= AB_PWR_LEARN_MS && d->stable == lv) { d->learned = 1; d->idle = d->stable; }
        return ev;
    }
    if (d->pressed) {
        const uint32_t dur = now_ms - d->press_at;
        if (!d->long_sent && dur >= AB_PWR_LONG_MS) { d->long_sent = 1; ev = AB_PWR_LONG; }
        if (dur >= AB_PWR_RELEARN_MS) { d->idle = d->stable; d->pressed = 0; }   /* idle level was mis-learned (held at boot) */
    }
    return ev;
}

#if !defined(ESP_PLATFORM)
/* 0.5.7: host builds (simulator, unit tests) have no GPIO3: no long-press source, polarity unknown */
void ab_pwr_sense_set_long_cb(void (*cb)(void)) { (void)cb; }
int ab_pwr_sense_idle(void) { return -1; }
#endif
