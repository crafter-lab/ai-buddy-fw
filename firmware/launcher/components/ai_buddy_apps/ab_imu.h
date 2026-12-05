/* QMI8658 on the Waveshare 1.75C I2C bus (shared with AXP2101). Polling only; GPIO21 INT unused.
 * Stubbed under AB_QEMU / host tests: ab_imu_ok() is false. */
#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

bool ab_imu_init(void);
bool ab_imu_ok(void);
/* ax,ay,az in g; gx,gy,gz in deg/s. False if the chip is missing or the read failed. */
bool ab_imu_read(float *ax, float *ay, float *az, float *gx, float *gy, float *gz);
int  ab_imu_whoami(void);   /* 0 if missing */
#if defined(AB_QEMU) || !defined(ESP_PLATFORM)
/* Simulator only: pretend a flat QMI8658 is present and turning at gz deg/s (ok=false removes it again). */
void ab_imu_sim(bool ok, float gz_dps);
#endif

#ifdef __cplusplus
}
#endif
