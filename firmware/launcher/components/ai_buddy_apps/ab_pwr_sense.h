/* PWR button sensing on GPIO3 (conditioned PWR/SYS_OUT net of the Waveshare 1.75C, docs/specs/SPEC-A-safe-exit.md, #45).
 * Polarity is NOT assumed: the idle level is learned at start-up (the first level that stays stable for 500 ms) and a
 * press is any stable excursion from it. Pure logic (ab_pwr_det_*) has no ESP dependency and is unit-tested on the host
 * (tests/pwr_det_test.c). The GPIO is only ever configured as a plain input, with no pull and no interrupt. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { AB_PWR_NONE = 0, AB_PWR_SHORT, AB_PWR_LONG } ab_pwr_evt_t;

typedef struct {
    uint8_t learned;       /* idle level known */
    uint8_t idle;          /* learned idle level */
    uint8_t stable;        /* debounced level */
    uint8_t raw_last;
    uint8_t pressed;
    uint8_t long_sent;
    uint32_t raw_since;    /* time the raw level last changed */
    uint32_t press_at;     /* time of the debounced press */
    uint32_t last_evt;     /* time of the last SHORT (rate limit) */
    uint32_t learn_since;
    uint8_t have_evt;
} ab_pwr_det_t;

#define AB_PWR_DEBOUNCE_MS 25u
#define AB_PWR_LEARN_MS    500u
#define AB_PWR_LONG_MS     1500u
#define AB_PWR_REARM_MS    300u    /* min gap between two SHORT events */
#define AB_PWR_RELEARN_MS  8000u   /* an excursion this long was the real idle level: learn it again */

void ab_pwr_det_init(ab_pwr_det_t *d, int level, uint32_t now_ms);
/* Feed one sample (call every ~10-25 ms). Returns SHORT on a qualified release below 1.5 s, LONG once when the hold reaches 1.5 s. */
ab_pwr_evt_t ab_pwr_det_feed(ab_pwr_det_t *d, int level, uint32_t now_ms);

/* ESP side: start sampling GPIO3 from the LVGL task. `cb` runs in the LVGL task on every SHORT press. */
void ab_pwr_sense_start(void (*cb)(void));
int  ab_pwr_sense_level(void);   /* raw GPIO3 level, -1 when not started */
void ab_pwr_sense_bench_short(void);   /* 0.6.0-d: serial bench, same path as a real short press (device only) */
void ab_pwr_sense_set_long_cb(void (*cb)(void));   /* 0.5.7: runs in the LVGL task once a hold reaches 1.5 s (PWR menu) */
int  ab_pwr_sense_idle(void);    /* 0.5.7: learned idle level (0/1), -1 while unknown */

#ifdef __cplusplus
}
#endif
