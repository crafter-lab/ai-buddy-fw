#include "ab_imu.h"

#if defined(AB_QEMU) || !defined(ESP_PLATFORM)

static bool s_sim_ok;
static float s_sim_gz;
void ab_imu_sim(bool ok, float gz_dps) { s_sim_ok = ok; s_sim_gz = gz_dps; }
bool ab_imu_init(void) { return false; }
bool ab_imu_ok(void) { return s_sim_ok; }
bool ab_imu_read(float *ax, float *ay, float *az, float *gx, float *gy, float *gz)
{
    if (!s_sim_ok) { return false; }
    *ax = 0.0f; *ay = 0.0f; *az = 1.0f; *gx = 0.0f; *gy = 0.0f; *gz = s_sim_gz;
    return true;
}
int ab_imu_whoami(void) { return 0; }

#else

#include <string.h>
#include "driver/i2c_master.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "AbImu";
#define REG_WHO  0x00
#define REG_CTRL1 0x02
#define REG_CTRL2 0x03
#define REG_CTRL3 0x04
#define REG_CTRL5 0x06
#define REG_CTRL7 0x08
#define REG_AX_L 0x35
#define WHO_OK   0x05
#define ACC_LSB  8192.0f    /* ±4 g */
#define GYR_LSB  64.0f      /* ±512 dps */

static i2c_master_dev_handle_t s_dev;
static int s_who;
static bool s_ok;

static bool wr(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = {reg, val};
    return s_dev && i2c_master_transmit(s_dev, b, 2, 40) == ESP_OK;
}
static bool rd(uint8_t reg, uint8_t *out, size_t n)
{
    return s_dev && i2c_master_transmit_receive(s_dev, &reg, 1, out, n, 40) == ESP_OK;
}

static bool probe_addr(i2c_master_bus_handle_t bus, uint8_t addr)
{
    if (i2c_master_probe(bus, addr, 50) != ESP_OK) { return false; }
    i2c_device_config_t dc = {0};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = addr;
    dc.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &dc, &s_dev) != ESP_OK) { s_dev = NULL; return false; }
    uint8_t who = 0;
    if (!rd(REG_WHO, &who, 1) || who != WHO_OK) {
        ESP_LOGW(TAG, "0x%02X who=0x%02X (want 0x%02X)", addr, who, WHO_OK);
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
        s_who = who;
        return false;
    }
    s_who = who;
    ESP_LOGI(TAG, "QMI8658 at 0x%02X who=0x%02X", addr, who);
    return true;
}

bool ab_imu_init(void)
{
    s_ok = false;
    s_who = 0;
    s_dev = NULL;
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) { ESP_LOGW(TAG, "no I2C bus"); return false; }
    if (!probe_addr(bus, 0x6B) && !probe_addr(bus, 0x6A)) {
        ESP_LOGW(TAG, "QMI8658 not found");
        return false;
    }
    /* CTRL1 auto-increment; accel 4 g / 125 Hz; gyro 512 dps / 125 Hz; LPF; enable both. */
    wr(REG_CTRL1, 0x40);
    wr(REG_CTRL2, 0x15);
    wr(REG_CTRL3, 0x55);
    wr(REG_CTRL5, 0x11);
    wr(REG_CTRL7, 0x03);
    vTaskDelay(pdMS_TO_TICKS(20));
    s_ok = true;
    return true;
}

bool ab_imu_ok(void) { return s_ok; }
int ab_imu_whoami(void) { return s_who; }

bool ab_imu_read(float *ax, float *ay, float *az, float *gx, float *gy, float *gz)
{
    if (!s_ok) { return false; }
    uint8_t b[12];
    int16_t v[6];
    if (!rd(REG_AX_L, b, 12)) { return false; }
    memcpy(v, b, sizeof v);
    if (ax) { *ax = (float)v[0] / ACC_LSB; }
    if (ay) { *ay = (float)v[1] / ACC_LSB; }
    if (az) { *az = (float)v[2] / ACC_LSB; }
    if (gx) { *gx = (float)v[3] / GYR_LSB; }
    if (gy) { *gy = (float)v[4] / GYR_LSB; }
    if (gz) { *gz = (float)v[5] / GYR_LSB; }
    return true;
}

#endif
