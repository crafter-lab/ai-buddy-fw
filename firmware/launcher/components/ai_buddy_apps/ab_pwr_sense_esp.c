/* ESP-IDF side of the PWR sensing: plain GPIO3 input polled from an LVGL timer (no ISR, no pull, no PMU access). */
#include "ab_pwr_sense.h"
#if defined(ESP_PLATFORM)
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"

#define PWR_GPIO GPIO_NUM_3
static ab_pwr_det_t s_det;
static void (*s_cb)(void);
static void (*s_long_cb)(void);
static int s_level = -1;
static int s_logged = -1;
/* 0.5.9-b instrumentation (#45 and the 26 s ghost press of 0.5.8): every raw GPIO3 edge with its uptime, and a read-only AXP2101 snapshot
 * (status 0x00/0x01, IRQ enable 0x40-0x42, IRQ status 0x48-0x4A) with each stable change. Nothing is written to the PMU. */
extern void ab_sys_pmu_snapshot(uint8_t out[8]);
#define EDGES 12
static struct { uint32_t t; uint8_t lv; } s_edge[EDGES];
static int s_edge_n, s_raw_prev = -1;
static uint32_t s_edge_since_log;
static void log_edges(const char *why)
{
    uint8_t pm[8]; ab_sys_pmu_snapshot(pm);
    ESP_LOGW("ab_pwr", "trace %s up=%u ms stable=%d idle=%d raw_edges_since_last=%u pmu[00 01 en40 41 42 st48 49 4A]=%02X %02X %02X %02X %02X %02X %02X %02X",
             why, (unsigned)(esp_timer_get_time() / 1000), s_det.stable, s_det.learned ? (int)s_det.idle : -1, (unsigned)s_edge_since_log,
             pm[0], pm[1], pm[2], pm[3], pm[4], pm[5], pm[6], pm[7]);
    const int n = s_edge_n < EDGES ? s_edge_n : EDGES;
    for (int i = 0; i < n; i++) {
        const int k = (s_edge_n - n + i) % EDGES;
        ESP_LOGW("ab_pwr", "  edge t=%u ms level=%d", (unsigned)s_edge[k].t, s_edge[k].lv);
    }
    s_edge_since_log = 0;
}

static void poll_cb(lv_timer_t *)
{
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    s_level = gpio_get_level(PWR_GPIO);
    if (s_level != s_raw_prev) {
        s_raw_prev = s_level;
        s_edge[s_edge_n % EDGES].t = now; s_edge[s_edge_n % EDGES].lv = (uint8_t)s_level; s_edge_n++; s_edge_since_log++;
    }
    ab_pwr_evt_t e = ab_pwr_det_feed(&s_det, s_level, now);
    if (s_det.learned && s_det.stable != s_logged) {   /* a handful of lines per press: lets the owner verify polarity on the device */
        s_logged = s_det.stable;
        ESP_LOGI("ab_pwr", "GPIO3 stable=%d idle=%d", s_det.stable, s_det.idle);
        log_edges(s_det.stable == s_det.idle ? "release" : "press");
    }
    if (e == AB_PWR_SHORT) { ESP_LOGI("ab_pwr", "PWR short press"); if (s_cb) { s_cb(); } }
    else if (e == AB_PWR_LONG) { ESP_LOGI("ab_pwr", "PWR long hold -> power menu (the PMU still owns the hard cut-off)"); if (s_long_cb) { s_long_cb(); } }
}

void ab_pwr_sense_start(void (*cb)(void))
{
    s_cb = cb;
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << PWR_GPIO;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io);
    ab_pwr_det_init(&s_det, gpio_get_level(PWR_GPIO), (uint32_t)(esp_timer_get_time() / 1000));
    lv_timer_create(poll_cb, 15, NULL);
}
int ab_pwr_sense_level(void) { return s_level; }
void ab_pwr_sense_set_long_cb(void (*cb)(void)) { s_long_cb = cb; }
/* 0.6.0-d bench: "fx pwr" on the USB console runs the same short-press path (LVGL lock held by the caller) */
void ab_pwr_sense_bench_short(void) { ESP_LOGI("ab_pwr", "PWR short press (serial bench)"); if (s_cb) { s_cb(); } }
int ab_pwr_sense_idle(void) { return s_det.learned ? (int)s_det.idle : -1; }
#endif
