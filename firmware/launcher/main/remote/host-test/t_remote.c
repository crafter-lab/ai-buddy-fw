/* Host tests for ab_remote: HID reports, gesture mapping, NEC frames against the published HY300 codes. */
#include "../ab_remote.h"
#include <stdio.h>
#include <stdlib.h>
static int fails;
#define CHECK(c, msg) do { if (c) printf("ok   %s\n", msg); else { printf("FAIL %s\n", msg); fails++; } } while (0)

/* walk the report map: items are well formed and collections balance */
static int map_ok(void)
{
    int depth = 0; size_t i = 0;
    while (i < ab_rc_report_map_len) {
        uint8_t b = ab_rc_report_map[i]; int sz = b & 3; if (sz == 3) sz = 4;
        if ((b & 0xFC) == 0xA0) depth++;
        if (b == 0xC0) depth--;
        if (depth < 0) return 0;
        i += 1 + sz;
    }
    return i == ab_rc_report_map_len && depth == 0;
}
int main(void)
{
    ab_rc_report_t r[2];
    CHECK(map_ok(), "report map items are well formed and collections balance");
    CHECK(ab_rc_report_map_len < 160, "report map is small (< 160 B)");
    CHECK(ab_rc_hid_click(AB_RC_UP, r) == 2 && r[0].id == AB_RID_KEYBOARD && r[0].data[2] == 0x52 && r[1].data[2] == 0, "Up = keyboard 0x52 press + release");
    CHECK(ab_rc_hid_click(AB_RC_OK, r) == 2 && r[0].data[2] == 0x28, "OK = Enter");
    CHECK(ab_rc_hid_click(AB_RC_BACK, r) == 2 && r[0].id == AB_RID_CONSUMER && r[0].data[0] == 0x24 && r[0].data[1] == 0x02 && r[1].data[0] == 0, "Back = consumer AC Back 0x0224");
    CHECK(ab_rc_hid_click(AB_RC_HOME, r) == 2 && r[0].data[0] == 0x23 && r[0].data[1] == 0x02, "Home = consumer AC Home 0x0223");
    CHECK(ab_rc_hid_click(AB_RC_VOL_UP, r) == 2 && r[0].data[0] == 0xE9, "Vol+ = consumer 0xE9");
    CHECK(ab_rc_hid_click(AB_RC_MOUSE_TOGGLE, r) == 0, "mouse toggle has no HID form (IR only)");
    ab_rc_report_t m[8];
    int n = ab_rc_hid_mouse(300, -10, 0, 1, m, 8);
    CHECK(n == 3 && (int8_t)m[0].data[1] == 127 && (int8_t)m[2].data[1] == 46 && (int8_t)m[0].data[2] == -10 && m[0].data[0] == 1, "big pointer move split in int8 steps");
    CHECK(ab_rc_hid_mouse(0, 0, 0, 0, m, 8) == 1, "button release is one report");
    CHECK(ab_rc_map(AB_RC_MODE_DPAD, 0, AB_G_RING_CW) == AB_RC_RIGHT && ab_rc_map(AB_RC_MODE_DPAD, 1, AB_G_RING_CW) == AB_RC_DOWN, "ring step = right (or down in vertical)");
    CHECK(ab_rc_map(AB_RC_MODE_DPAD, 0, AB_G_TAP) == AB_RC_OK, "tap = OK");
    CHECK(ab_rc_map(AB_RC_MODE_VOLUME, 0, AB_G_RING_CCW) == AB_RC_VOL_DOWN && ab_rc_map(AB_RC_MODE_VOLUME, 0, AB_G_TAP) == AB_RC_MUTE, "volume mode");
    CHECK(ab_rc_map(AB_RC_MODE_POINTER, 0, AB_G_SWIPE_RIGHT) == AB_RC_BACK && ab_rc_map(AB_RC_MODE_DPAD, 0, AB_G_LONG_PRESS) == AB_RC_HOME, "back and home everywhere");
    CHECK(ab_rc_accel(1) == 1 && ab_rc_accel(-2) == -2 && ab_rc_accel(10) == 14 && ab_rc_accel(30) == 53, "pointer acceleration curve");
    /* published decodes (LSB-first raw): Power EB14FF00, Up FC03FF00, OK F807FF00, Home B748FF00, Vol+ F40BFF00 */
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_POWER)) == 0xEB14FF00u, "IR Power = 0xEB14FF00");
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_UP)) == 0xFC03FF00u, "IR Up = 0xFC03FF00");
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_OK)) == 0xF807FF00u, "IR OK = 0xF807FF00");
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_HOME)) == 0xB748FF00u, "IR Home = 0xB748FF00");
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_VOL_UP)) == 0xF40BFF00u, "IR Vol+ = 0xF40BFF00");
    CHECK(ab_rc_nec_frame(0x00, (uint8_t)ab_rc_ir_hy300(AB_RC_MOUSE_TOGGLE)) == 0x7D82FF00u, "IR Mouse = 0x7D82FF00");
    uint16_t t[80]; int k = ab_rc_nec_timings(0xEB14FF00u, t, 80); long tot = 0; for (int i = 0; i < k; i++) tot += t[i];
    CHECK(k == 67 && t[0] == 9000 && t[2] == 560 && t[3] == 560 && t[2 + 2*8 + 1] == 1690, "NEC timings: header, 0 and 1 bits");
    CHECK(tot > 60000 && tot < 70000, "NEC frame ~67.5 ms");
    CHECK(ab_rc_target_count() >= 2, "target device registry has >= 2 targets");
    CHECK(ab_rc_target_find("hy300") != NULL && (ab_rc_target_find("hy300")->transports & AB_RC_XPORT_BLE_HID), "hy300 target registered");
    CHECK(ab_rc_target_find("android_tv") != NULL && ab_rc_target_find("missing") == NULL, "android_tv target registered and unknown returns NULL");
    printf(fails ? "%d remote tests FAILED\n" : "all remote tests passed\n", fails);
    return fails != 0;
}
