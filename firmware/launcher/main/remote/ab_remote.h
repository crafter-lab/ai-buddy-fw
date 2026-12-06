/* ai-buddy Remote: the device as a remote control for Android TV boxes and mini projectors (target: HY300 / HY300 Pro).
 * Two outputs, one action list:
 *   - BLE HID (HID over GATT): keyboard + consumer control + mouse in one report map. The ESP32-S3 has BLE only (no Classic BT),
 *     so the host must accept HOGP; Android does since 4.4. Whether a given HY300 firmware accepts it is only known on the device.
 *   - IR NEC (optional external 940 nm LED on a free GPIO through RMT): the HY300 stock remote is IR NEC, address 0x00.
 *     IR is the only path that can switch the projector ON from standby.
 * Pure logic here (reports, gesture mapping, NEC timing) so it runs in host tests; the NimBLE/RMT glue lives in ab_remote_esp.c.
 * Own design; the HID usages are the public USB HID Usage Tables, the IR codes are the published HY300 NEC codes. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AB_RC_NONE = 0,
    AB_RC_UP, AB_RC_DOWN, AB_RC_LEFT, AB_RC_RIGHT, AB_RC_OK,
    AB_RC_BACK, AB_RC_HOME, AB_RC_MENU,
    AB_RC_VOL_UP, AB_RC_VOL_DOWN, AB_RC_MUTE, AB_RC_PLAY_PAUSE,
    AB_RC_POWER,          /* HID: sleep/wake request (host decides); IR: real power toggle */
    AB_RC_MOUSE_TOGGLE,   /* IR only: the HY300 "mouse" key. Over HID the pointer is the mouse report itself. */
    AB_RC__COUNT
} ab_rc_action_t;

/* HID report IDs in the report map */
enum { AB_RID_KEYBOARD = 1, AB_RID_CONSUMER = 2, AB_RID_MOUSE = 3 };

extern const uint8_t ab_rc_report_map[];
extern const size_t ab_rc_report_map_len;

typedef struct { uint8_t id; uint8_t len; uint8_t data[8]; } ab_rc_report_t;

/* Press + release reports for one action (out must hold 2). Returns the count (2), or 0 when the action has no HID form. */
int ab_rc_hid_click(ab_rc_action_t a, ab_rc_report_t out[2]);
/* Mouse report(s) for a pointer move; large moves are split in int8 steps. Returns the count written (<= max). */
int ab_rc_hid_mouse(int dx, int dy, int wheel, uint8_t buttons, ab_rc_report_t *out, int max);

/* ---- gestures (what the user does on the device) -> actions ---- */
typedef enum { AB_RC_MODE_DPAD = 0, AB_RC_MODE_VOLUME, AB_RC_MODE_POINTER } ab_rc_mode_t;
typedef enum {
    AB_G_RING_CW = 1, AB_G_RING_CCW,  /* bezel / gyro ring step */
    AB_G_TAP, AB_G_DOUBLE_TAP, AB_G_LONG_PRESS,
    AB_G_SWIPE_UP, AB_G_SWIPE_DOWN, AB_G_SWIPE_LEFT, AB_G_SWIPE_RIGHT,
    AB_G_SIDE_BUTTON,
} ab_rc_gesture_t;
/* `axis_vertical`: in D-pad mode the ring moves up/down instead of left/right (toggled with a double tap). */
ab_rc_action_t ab_rc_map(ab_rc_mode_t mode, int axis_vertical, ab_rc_gesture_t g);

/* Pointer acceleration for trackpad mode: finger delta in px per frame -> mouse counts (sign kept, gentle curve). */
int ab_rc_accel(int d_px);

/* ---- target device registry (English identifiers; extensible beyond a single projector) ---- */
typedef enum {
    AB_RC_XPORT_BLE_HID = 1 << 0,
    AB_RC_XPORT_IR_NEC  = 1 << 1,
} ab_rc_transport_t;

typedef struct {
    const char *id;         /* stable English key, e.g. "hy300", "android_tv" */
    const char *name;       /* short display label that fits the round screen */
    const char *category;   /* "projector", "tv_box", ... */
    uint8_t transports;     /* bitmask of ab_rc_transport_t */
    uint8_t ir_addr;        /* NEC address when AB_RC_XPORT_IR_NEC is set */
} ab_rc_target_t;

size_t ab_rc_target_count(void);
const ab_rc_target_t *ab_rc_target_at(size_t index);
const ab_rc_target_t *ab_rc_target_find(const char *id);

/* ---- IR NEC ---- */
/* NEC address/command for the HY300 stock remote, or -1 when the action has no IR code. */
int ab_rc_ir_hy300(ab_rc_action_t a);
/* 32-bit NEC frame, LSB first on the wire: addr, ~addr, cmd, ~cmd (same form IR decoders print, e.g. 0xEB14FF00 for Power). */
uint32_t ab_rc_nec_frame(uint8_t addr, uint8_t cmd);
/* Mark/space durations in us for one NEC frame (9000/4500 header, 32 bits of 560/560 or 560/1690, final 560 mark).
 * Writes up to max entries; returns the count (67). Even indexes are marks (38 kHz carrier on), odd are spaces. */
int ab_rc_nec_timings(uint32_t frame, uint16_t *us, int max);
#ifdef __cplusplus
}
#endif
