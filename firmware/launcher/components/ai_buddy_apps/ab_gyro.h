/* Gyro navigation helper: integrate gz while the device is lying flat, 24 deg/step, hysteresis, no wrap.
 * Pure math (host-testable). IMU I/O lives in ab_imu.c; NVS flags live in ab_system. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#define AB_GYRO_STEP_DEG 24.0f

typedef struct {
    float acc;          /* leftover degrees toward the next step */
    float bias;         /* gz offset in deg/s (rest) */
    float dead;         /* |gz-bias| below this is 0 */
    int flat;           /* 1 while the device is considered on the table */
    int flat_n, unflat_n;
} ab_gyro_nav_t;

void ab_gyro_nav_init(ab_gyro_nav_t *s, float bias_dps, float dead_dps);
void ab_gyro_nav_reset(ab_gyro_nav_t *s);
/* Returns how many steps to take this sample (usually -1, 0, +1). enable=0 clears leftover and the flat latch. */
int ab_gyro_nav_feed(ab_gyro_nav_t *s, float ax, float ay, float az, float gz_dps, float dt_s, int enable);
int ab_gyro_nav_flat(const ab_gyro_nav_t *s);
/* 0.8.9.1: pure gate predicate so gyro nav pauses whenever any full-screen overlay/app is visible. */
int ab_gyro_nav_should_run(int desk_gyro, int desk_vis, int ring_vis, int level_allows,
                           int overlay_open, int approve_open, int locked, int gyro_enabled, int gyro_nav);

typedef struct {
    int n;
    float sum, sum2;
    float min, max;
} ab_gyro_cal_t;

void ab_gyro_cal_begin(ab_gyro_cal_t *c);
void ab_gyro_cal_add(ab_gyro_cal_t *c, float gz_dps);
/* bias = mean, rms = stddev of gz. n==0 leaves outputs unchanged. */
void ab_gyro_cal_end(const ab_gyro_cal_t *c, float *bias_dps, float *rms_dps);

#ifdef __cplusplus
}
#endif
