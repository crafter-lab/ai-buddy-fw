#include "ab_remote.h"
#include <string.h>

/* Report map: keyboard (ID 1, boot-compatible layout), consumer control (ID 2, one 16-bit usage), mouse (ID 3, rel X/Y/wheel). */
const uint8_t ab_rc_report_map[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,             /* Usage Page Generic Desktop, Usage Keyboard, Collection Application */
    0x85, AB_RID_KEYBOARD,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,   /* modifiers */
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,             /* reserved */
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,   /* 6 keys */
    0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01,             /* Usage Page Consumer, Usage Consumer Control */
    0x85, AB_RID_CONSUMER,
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,   /* one usage 0..0x3FF */
    0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,             /* Mouse */
    0x85, AB_RID_MOUSE,
    0x09, 0x01, 0xA1, 0x00,                         /* Pointer, Physical */
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,   /* 3 buttons */
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,   /* X Y wheel rel */
    0xC0, 0xC0,
};
const size_t ab_rc_report_map_len = sizeof ab_rc_report_map;

/* action -> (report, usage). Android path (Linux hid-input -> Generic.kl): keyboard arrows -> DPAD_*, Enter -> ENTER,
 * consumer 0x224 AC Back -> BACK, 0x223 AC Home -> HOME, 0x40 Menu -> MENU, 0xE9/0xEA/0xE2 -> VOLUME_*, 0xCD -> PLAY_PAUSE,
 * 0x30 Power -> POWER. */
static const struct { uint8_t rid; uint16_t usage; } MAP[AB_RC__COUNT] = {
    [AB_RC_UP] = {AB_RID_KEYBOARD, 0x52}, [AB_RC_DOWN] = {AB_RID_KEYBOARD, 0x51},
    [AB_RC_LEFT] = {AB_RID_KEYBOARD, 0x50}, [AB_RC_RIGHT] = {AB_RID_KEYBOARD, 0x4F},
    [AB_RC_OK] = {AB_RID_KEYBOARD, 0x28},
    [AB_RC_BACK] = {AB_RID_CONSUMER, 0x0224}, [AB_RC_HOME] = {AB_RID_CONSUMER, 0x0223}, [AB_RC_MENU] = {AB_RID_CONSUMER, 0x0040},
    [AB_RC_VOL_UP] = {AB_RID_CONSUMER, 0x00E9}, [AB_RC_VOL_DOWN] = {AB_RID_CONSUMER, 0x00EA}, [AB_RC_MUTE] = {AB_RID_CONSUMER, 0x00E2},
    [AB_RC_PLAY_PAUSE] = {AB_RID_CONSUMER, 0x00CD}, [AB_RC_POWER] = {AB_RID_CONSUMER, 0x0030},
};

int ab_rc_hid_click(ab_rc_action_t a, ab_rc_report_t out[2])
{
    if (a <= AB_RC_NONE || a >= AB_RC__COUNT || !MAP[a].rid) return 0;
    memset(out, 0, 2 * sizeof *out);
    out[0].id = out[1].id = MAP[a].rid;
    if (MAP[a].rid == AB_RID_KEYBOARD) { out[0].len = out[1].len = 8; out[0].data[2] = (uint8_t)MAP[a].usage; }
    else { out[0].len = out[1].len = 2; out[0].data[0] = (uint8_t)(MAP[a].usage & 0xFF); out[0].data[1] = (uint8_t)(MAP[a].usage >> 8); }
    return 2;
}

static int clamp8(int v) { return v > 127 ? 127 : v < -127 ? -127 : v; }
int ab_rc_hid_mouse(int dx, int dy, int wheel, uint8_t buttons, ab_rc_report_t *out, int max)
{
    int n = 0;
    do {
        if (n >= max) break;
        int x = clamp8(dx), y = clamp8(dy), w = clamp8(wheel);
        out[n].id = AB_RID_MOUSE; out[n].len = 4; memset(out[n].data, 0, sizeof out[n].data);
        out[n].data[0] = buttons & 7; out[n].data[1] = (uint8_t)(int8_t)x; out[n].data[2] = (uint8_t)(int8_t)y; out[n].data[3] = (uint8_t)(int8_t)w;
        dx -= x; dy -= y; wheel -= w; n++;
    } while (dx || dy || wheel);
    return n;
}

ab_rc_action_t ab_rc_map(ab_rc_mode_t mode, int vertical, ab_rc_gesture_t g)
{
    switch (g) {   /* common to every mode */
    case AB_G_SWIPE_RIGHT: return AB_RC_BACK;       /* same "back" gesture as the launcher */
    case AB_G_LONG_PRESS: return AB_RC_HOME;
    case AB_G_SIDE_BUTTON: return AB_RC_PLAY_PAUSE;
    default: break;
    }
    if (mode == AB_RC_MODE_VOLUME) {
        switch (g) {
        case AB_G_RING_CW: case AB_G_SWIPE_UP: return AB_RC_VOL_UP;
        case AB_G_RING_CCW: case AB_G_SWIPE_DOWN: return AB_RC_VOL_DOWN;
        case AB_G_TAP: return AB_RC_MUTE;
        default: return AB_RC_NONE;
        }
    }
    if (mode == AB_RC_MODE_POINTER) return g == AB_G_SWIPE_LEFT ? AB_RC_MENU : AB_RC_NONE;   /* tap = click, sent as a mouse report */
    switch (g) {   /* D-pad */
    case AB_G_RING_CW: return vertical ? AB_RC_DOWN : AB_RC_RIGHT;
    case AB_G_RING_CCW: return vertical ? AB_RC_UP : AB_RC_LEFT;
    case AB_G_SWIPE_UP: return AB_RC_UP;
    case AB_G_SWIPE_DOWN: return AB_RC_DOWN;
    case AB_G_SWIPE_LEFT: return AB_RC_MENU;
    case AB_G_TAP: return AB_RC_OK;
    default: return AB_RC_NONE;
    }
}

int ab_rc_accel(int d)
{
    int a = d < 0 ? -d : d;
    int v = a <= 2 ? a : a <= 12 ? a + (a - 2) / 2 : a * 2 - 7;   /* 1:1 for fine moves, up to ~2x for flicks */
    return d < 0 ? -v : v;
}

/* Target device registry: device-agnostic list so new targets can be added without hardcoding one model. */
static const ab_rc_target_t kTargets[] = {
    { "hy300",      "HY300",      "projector", AB_RC_XPORT_BLE_HID | AB_RC_XPORT_IR_NEC, 0x00 },
    { "android_tv", "Android TV", "tv_box",    AB_RC_XPORT_BLE_HID,                      0x00 },
};

size_t ab_rc_target_count(void) { return sizeof kTargets / sizeof kTargets[0]; }
const ab_rc_target_t *ab_rc_target_at(size_t index) { return index < ab_rc_target_count() ? &kTargets[index] : NULL; }
const ab_rc_target_t *ab_rc_target_find(const char *id)
{
    if (!id || !id[0]) return NULL;
    for (size_t i = 0; i < ab_rc_target_count(); i++) {
        if (strcmp(kTargets[i].id, id) == 0) return &kTargets[i];
    }
    return NULL;
}

/* HY300 stock IR remote, NEC address 0x00 (decoded as 0x..FF00). Source: irplus-codes issue #666 (decoded with an Arduino). */
int ab_rc_ir_hy300(ab_rc_action_t a)
{
    switch (a) {
    case AB_RC_POWER: return 0x14;      case AB_RC_MUTE: return 0x01;     case AB_RC_MOUSE_TOGGLE: return 0x82;
    case AB_RC_UP: return 0x03;         case AB_RC_DOWN: return 0x02;     case AB_RC_LEFT: return 0x0E;
    case AB_RC_RIGHT: return 0x1A;      case AB_RC_OK: return 0x07;       case AB_RC_BACK: return 0x5C;
    case AB_RC_MENU: return 0x13;       case AB_RC_HOME: return 0x48;     case AB_RC_VOL_DOWN: return 0x58;
    case AB_RC_VOL_UP: return 0x0B;
    default: return -1;
    }
}
uint32_t ab_rc_nec_frame(uint8_t addr, uint8_t cmd)
{
    return (uint32_t)addr | (uint32_t)(uint8_t)~addr << 8 | (uint32_t)cmd << 16 | (uint32_t)(uint8_t)~cmd << 24;
}
int ab_rc_nec_timings(uint32_t f, uint16_t *us, int max)
{
    int n = 0;
#define PUT(v) do { if (n < max) us[n] = (v); n++; } while (0)
    PUT(9000); PUT(4500);
    for (int i = 0; i < 32; i++) { PUT(560); PUT((f >> i) & 1 ? 1690 : 560); }
    PUT(560);
#undef PUT
    return n;
}
