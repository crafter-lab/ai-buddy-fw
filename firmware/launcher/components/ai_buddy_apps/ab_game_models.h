/* ai-buddy Wave 1 procedural game models (Echo #3, Spinner #87). Pure C, host tested; no LVGL. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- Echo (issue #3): 4-quadrant memory sequence ---- */
#define AB_ECHO_MAX_SEQ   32
#define AB_ECHO_START_LEN 3

typedef enum {
    AB_ECHO_READY = 0,
    AB_ECHO_SHOW,
    AB_ECHO_INPUT,
    AB_ECHO_ROUND_OK,
    AB_ECHO_FAIL
} ab_echo_state_t;

typedef struct {
    ab_echo_state_t state;
    uint8_t seq[AB_ECHO_MAX_SEQ];
    uint16_t len;           /* current round sequence length */
    uint16_t pos;           /* playback or input index */
    uint16_t best_len;      /* persisted best completed sequence length */
    uint32_t rng;
    uint32_t phase_ms;      /* timestamp of current phase start */
    int8_t lit_quad;        /* 0..3 when a quadrant is lit, -1 otherwise */
    bool gap;               /* brief dark gap between repeated playback steps */
} ab_echo_t;

void ab_echo_init(ab_echo_t *g, uint32_t seed, uint16_t best_len);
void ab_echo_start(ab_echo_t *g, uint32_t now_ms);
uint32_t ab_echo_step_ms(uint16_t seq_len);
/* Advance Echo state machine. Returns true if UI should repaint; sets *play_tone when a new step lights up. */
bool ab_echo_tick(ab_echo_t *g, uint32_t now_ms, int *lit_quad, bool *play_tone);
/* Player tapped quadrant 0..3. Returns: +1 correct step, +2 round complete, -1 wrong/fail, 0 ignored. */
int ab_echo_tap(ab_echo_t *g, int quad, uint32_t now_ms);
/* Map 466x466 screen coordinates to quadrant 0..3 (TL=0, TR=1, BL=2, BR=3) or -1 if center/outside. */
int ab_echo_quad_from_xy(int x, int y);

/* ---- Spinner (issue #87): 3-arm inertial fidget spinner ---- */
#define AB_SPIN_FRICTION_COUNT 3

typedef struct {
    float angle_deg;        /* 0..360 */
    float vel_dps;          /* signed deg/s (+CW, -CCW) */
    uint16_t peak_rpm;      /* session peak RPM */
    uint16_t best_rpm;      /* persisted best RPM */
    uint8_t friction_mode;  /* 0=ceramic(low), 1=steel(mid), 2=heavy(high) */
    float detent_accum;     /* accumulated deg since last 120-deg tick */
} ab_spin_t;

void ab_spin_init(ab_spin_t *s, uint16_t best_rpm);
/* Apply tangential touch flick from (x0,y0) to (x1,y1) over dt_ms around center (233,233). */
void ab_spin_flick(ab_spin_t *s, int x0, int y0, int x1, int y1, uint32_t dt_ms);
/* Apply IMU Z-axis rotation impulse (deg/s over dt_s seconds). */
void ab_spin_imu(ab_spin_t *s, float gz_dps, float dt_s);
void ab_spin_brake(ab_spin_t *s);
void ab_spin_cycle_friction(ab_spin_t *s);
/* Step physics by dt_s seconds. Returns true if spinning/changed; *tick_sfx set when arm crosses 120-deg detent. */
bool ab_spin_step(ab_spin_t *s, float dt_s, bool *tick_sfx);
uint16_t ab_spin_rpm(const ab_spin_t *s);
bool ab_spin_in_center(int x, int y);

#ifdef __cplusplus
}
#endif
