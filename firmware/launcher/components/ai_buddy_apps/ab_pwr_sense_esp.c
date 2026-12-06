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

static void poll_cb(lv_timer_t *)
{
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    s_level = gpio_get_level(PWR_GPIO);
    ab_pwr_evt_t e = ab_pwr_det_feed(&s_det, s_level, now);
    if (s_det.learned && s_det.stable != s_logged) {   /* a handful of lines per press: lets the owner verify polarity on the device */
        s_logged = s_det.stable;
        ESP_LOGI("ab_pwr", "GPIO3 stable=%d idle=%d", s_det.stable, s_det.idle);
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
int ab_pwr_sense_idle(void) { return s_det.learned ? (int)s_det.idle : -1; }
#endif
