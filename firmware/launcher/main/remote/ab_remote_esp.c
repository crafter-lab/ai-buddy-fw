/* ai-buddy Remote: ESP-IDF glue (NimBLE HID over GATT + RMT IR). STATUS: written on phase2/hub, NOT yet compiled for the
 * ESP32-S3 and NOT in any build (opt-in with -DAB_REMOTE=1, see main/CMakeLists.txt). Integration steps in REMOTE.md.
 *
 * GATT: one more service in the existing NimBLE server (ab_escuchar_ble.c owns the host task, GAP and advertising):
 *   HID Service 0x1812: HID Information 0x2A4A, Report Map 0x2A4B, HID Control Point 0x2A4C, Protocol Mode 0x2A4E,
 *   three Input Reports 0x2A4D (IDs 1/2/3, each with a Report Reference descriptor 0x2908), all reads encrypted.
 *   Plus Battery Service 0x180F (Android shows the remote's battery) and Device Information 0x180A (PnP ID).
 * Advertising while Remote is open: appearance 0x0180 (Generic Remote Control), service 0x1812, bonding + Just Works.
 * CONFIG_BT_NIMBLE_MAX_CONNECTIONS must go from 1 to 2 if the Hub link (NUS) and the projector stay connected together. */
#if defined(ESP_PLATFORM) && defined(AB_REMOTE)
#include "ab_remote.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "services/gatt/ble_svc_gatt.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "ab_remote";
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_val[4];                 /* value handles: [1] keyboard, [2] consumer, [3] mouse */
static uint8_t s_last[4][8];              /* last report per ID (read requests answer with it) */
static const uint8_t kHidInfo[4] = {0x11, 0x01, 0x00, 0x02};   /* bcdHID 1.11, country 0, flags: normally connectable */
static uint8_t s_proto_mode = 1;          /* report protocol */

static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    uintptr_t what = (uintptr_t)arg;
    switch (what) {
    case 0x2A4A: return os_mbuf_append(ctxt->om, kHidInfo, sizeof kHidInfo) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    case 0x2A4B: return os_mbuf_append(ctxt->om, ab_rc_report_map, ab_rc_report_map_len) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    case 0x2A4C: return 0;   /* suspend / exit suspend: nothing to do */
    case 0x2A4E:
        if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) return os_mbuf_append(ctxt->om, &s_proto_mode, 1);
        return ble_hs_mbuf_to_flat(ctxt->om, &s_proto_mode, 1, NULL);
    default: {   /* input reports: arg = 0x100 + report id */
        int id = (int)(what - 0x100); int len = id == AB_RID_KEYBOARD ? 8 : id == AB_RID_CONSUMER ? 2 : 4;
        return os_mbuf_append(ctxt->om, s_last[id], len) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    } }
}
static int ref_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    uint8_t ref[2] = {(uint8_t)(uintptr_t)arg, 0x01};   /* report id, type Input */
    return os_mbuf_append(ctxt->om, ref, 2) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
}
#define REPORT_CHR(id) { .uuid = BLE_UUID16_DECLARE(0x2A4D), .access_cb = chr_access, .arg = (void *)(0x100 + id), \
    .val_handle = &s_val[id], .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_NOTIFY, \
    .descriptors = (struct ble_gatt_dsc_def[]){ { .uuid = BLE_UUID16_DECLARE(0x2908), .att_flags = BLE_ATT_F_READ | BLE_ATT_F_READ_ENC, \
        .access_cb = ref_access, .arg = (void *)id }, {0} } }

const struct ble_gatt_svc_def ab_remote_gatt_svcs[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = BLE_UUID16_DECLARE(0x1812), .characteristics = (struct ble_gatt_chr_def[]){
        { .uuid = BLE_UUID16_DECLARE(0x2A4A), .access_cb = chr_access, .arg = (void *)0x2A4A, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC },
        { .uuid = BLE_UUID16_DECLARE(0x2A4B), .access_cb = chr_access, .arg = (void *)0x2A4B, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC },
        { .uuid = BLE_UUID16_DECLARE(0x2A4C), .access_cb = chr_access, .arg = (void *)0x2A4C, .flags = BLE_GATT_CHR_F_WRITE_NO_RSP },
        { .uuid = BLE_UUID16_DECLARE(0x2A4E), .access_cb = chr_access, .arg = (void *)0x2A4E, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP },
        REPORT_CHR(AB_RID_KEYBOARD), REPORT_CHR(AB_RID_CONSUMER), REPORT_CHR(AB_RID_MOUSE),
        {0} } },
    {0},
};

void ab_remote_set_conn(uint16_t conn) { s_conn = conn; }   /* called by the GAP handler on connect / disconnect (NONE) */

static int notify(const ab_rc_report_t *r)
{
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || r->id < 1 || r->id > 3) return -1;
    memcpy(s_last[r->id], r->data, r->len);
    struct os_mbuf *om = ble_hs_mbuf_from_flat(r->data, r->len);
    return om ? ble_gatts_notify_custom(s_conn, s_val[r->id], om) : -1;
}
int ab_remote_hid_action(ab_rc_action_t a)
{
    ab_rc_report_t r[2]; int n = ab_rc_hid_click(a, r);
    for (int i = 0; i < n; i++) if (notify(&r[i])) return -1;
    return n ? 0 : -1;
}
int ab_remote_hid_mouse(int dx, int dy, int wheel, uint8_t buttons)
{
    ab_rc_report_t r[8]; int n = ab_rc_hid_mouse(dx, dy, wheel, buttons, r, 8);
    for (int i = 0; i < n; i++) if (notify(&r[i])) return -1;
    return 0;
}

/* ---- IR (optional external LED module) ---- */
static rmt_channel_handle_t s_ir; static rmt_encoder_handle_t s_copy;
int ab_remote_ir_init(int gpio)
{
    rmt_tx_channel_config_t cc = { .gpio_num = gpio, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 1000000, .mem_block_symbols = 48, .trans_queue_depth = 2 };
    if (rmt_new_tx_channel(&cc, &s_ir)) return -1;
    rmt_carrier_config_t car = { .frequency_hz = 38000, .duty_cycle = 0.33f };
    rmt_apply_carrier(s_ir, &car);
    rmt_copy_encoder_config_t ec = {0};
    if (rmt_new_copy_encoder(&ec, &s_copy)) return -1;
    return rmt_enable(s_ir) ? -1 : 0;
}
int ab_remote_ir_action(ab_rc_action_t a)
{
    int cmd = ab_rc_ir_hy300(a); if (cmd < 0 || !s_ir) return -1;
    uint16_t us[68]; int n = ab_rc_nec_timings(ab_rc_nec_frame(0x00, (uint8_t)cmd), us, 68);
    rmt_symbol_word_t sym[34] = {0};
    for (int i = 0; i < n; i += 2) {
        sym[i/2].level0 = 1; sym[i/2].duration0 = us[i];
        sym[i/2].level1 = 0; sym[i/2].duration1 = i + 1 < n ? us[i+1] : 0;
    }
    rmt_transmit_config_t tc = { .loop_count = 0 };
    ESP_LOGI(TAG, "IR NEC cmd 0x%02x", cmd);
    return rmt_transmit(s_ir, s_copy, sym, sizeof(rmt_symbol_word_t) * ((n + 1) / 2), &tc) ? -1 : 0;
}
#endif
