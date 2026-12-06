/* ai-buddy Remote: ESP-IDF glue (NimBLE HID over GATT + RMT IR). 0.6.0-d: compiled and in the build (AB_REMOTE, ON by
 * default since the size and heap gates pass). Runs only while the Mando app is open.
 *
 * Own NimBLE host bring-up (0.6.0-d): the Escuchar/Hub BLE server (ab_escuchar_ble.c) and the remote never share the stack.
 * Opening Mando tears down an idle Escuchar stack (refused while Escuchar records or is connected); Escuchar tears the remote
 * stack down before its own init (ab_remote_hook.h). Pairing: Just Works + bonding (a projector has no keyboard for a passkey).
 * GATT:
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
#include "esp_heap_caps.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ab_remote_hook.h"
#include "ab_escuchar_ble.h"
#include "ab_sys_c.h"
#include <string.h>
extern void ble_store_config_init(void);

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
static int info_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    switch ((uintptr_t)arg) {
    case 0x2A19: { int pct = 100; bool chg = false; ab_sys_battery(&pct, &chg); uint8_t v = pct < 0 ? 100 : (uint8_t)pct;
                   return os_mbuf_append(ctxt->om, &v, 1) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0; }
    case 0x2A50: { static const uint8_t pnp[7] = {0x02, 0xE5, 0x02, 0x01, 0xAB, 0x00, 0x01};   /* USB-IF source, Espressif VID 0x02E5, PID 0xAB01 */
                   return os_mbuf_append(ctxt->om, pnp, sizeof pnp) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0; }
    default:     return os_mbuf_append(ctxt->om, "Crafter Lab", 11) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    }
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
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = BLE_UUID16_DECLARE(0x180F), .characteristics = (struct ble_gatt_chr_def[]){
        { .uuid = BLE_UUID16_DECLARE(0x2A19), .access_cb = info_access, .arg = (void *)0x2A19, .flags = BLE_GATT_CHR_F_READ },
        {0} } },
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = BLE_UUID16_DECLARE(0x180A), .characteristics = (struct ble_gatt_chr_def[]){
        { .uuid = BLE_UUID16_DECLARE(0x2A50), .access_cb = info_access, .arg = (void *)0x2A50, .flags = BLE_GATT_CHR_F_READ },
        { .uuid = BLE_UUID16_DECLARE(0x2A29), .access_cb = info_access, .arg = (void *)0x2A29, .flags = BLE_GATT_CHR_F_READ },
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


/* ---- 0.6.0-d: own NimBLE host for the remote ---- */
static volatile bool s_up, s_synced, s_adv, s_want;
static uint8_t s_addr_type;
static ab_rmt_state_t s_err;
static void adv_start(void);
static int gap_cb(struct ble_gap_event *ev, void *arg)
{
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        s_adv = false;
        if (ev->connect.status == 0) {
            s_conn = ev->connect.conn_handle;
            ESP_LOGI(TAG, "projector connected (handle %u), int free %u", (unsigned)s_conn,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
            ble_gap_security_initiate(s_conn);
        } else if (s_want) { adv_start(); }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "projector disconnected (reason %d)", ev->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        if (s_want) { adv_start(); }
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "link encrypted: %d", ev->enc_change.status);
        return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {   /* the projector forgot us: drop the old bond and pair again */
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) == 0) { ble_store_util_delete_peer(&d.peer_id_addr); }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        s_adv = false;
        if (s_want && s_conn == BLE_HS_CONN_HANDLE_NONE) { adv_start(); }
        return 0;
    default:
        return 0;
    }
}
static void adv_start(void)
{
    if (!s_synced || !s_want || s_conn != BLE_HS_CONN_HANDLE_NONE || s_adv) return;
    struct ble_hs_adv_fields f = {0};
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.appearance = 0x03C0; f.appearance_is_present = 1;   /* Generic HID (0x0180 "remote control" is not mapped by every Android) */
    static const ble_uuid16_t hid = BLE_UUID16_INIT(0x1812);
    f.uuids16 = &hid; f.num_uuids16 = 1; f.uuids16_is_complete = 1;
    if (ble_gap_adv_set_fields(&f) != 0) { ESP_LOGW(TAG, "adv fields failed"); return; }
    struct ble_hs_adv_fields r = {0};
    static const char name[] = "AI Buddy Control";
    r.name = (const uint8_t *)name; r.name_len = sizeof name - 1; r.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&r);
    struct ble_gap_adv_params p = {0};
    p.conn_mode = BLE_GAP_CONN_MODE_UND; p.disc_mode = BLE_GAP_DISC_MODE_GEN; p.itvl_min = 48; p.itvl_max = 96;   /* 30-60 ms */
    int rc = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &p, gap_cb, NULL);
    s_adv = rc == 0;
    ESP_LOGI(TAG, "advertising as HID: %s (%d)", s_adv ? "on" : "failed", rc);
}
static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    if (ble_hs_id_infer_auto(0, &s_addr_type) != 0) { ESP_LOGW(TAG, "addr infer failed"); return; }
    s_synced = true;
    adv_start();
}
static void on_reset(int reason) { ESP_LOGW(TAG, "NimBLE reset (%d)", reason); s_synced = false; s_adv = false; }
static void host_task(void *param) { (void)param; nimble_port_run(); nimble_port_freertos_deinit(); }
static void init_internal(void *arg)   /* on ab_flash (internal stack), same as Escuchar: NVS bond restore never on PSRAM */
{
    int *res = (int *)arg;
    if (nimble_port_init() != ESP_OK) { *res = -1; return; }
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;   /* Just Works */
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set("AI Buddy Control");
    ble_svc_gap_device_appearance_set(0x03C0);
    int rc = ble_gatts_count_cfg(ab_remote_gatt_svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(ab_remote_gatt_svcs);
    if (rc != 0) { ESP_LOGE(TAG, "HID GATT registration failed (%d)", rc); nimble_port_deinit(); *res = -2; return; }
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    *res = 0;
}
static bool rmt_start(void)
{
    ab_esc_ble_status_t es; ab_escuchar_ble_status(&es);
    if (es.running) {
        /* 0.6.2-a: only an Escuchar audio stream keeps Bluetooth. The hub link (advertising for the paired Mac, or its
         * control session) yields to Mando; the hub advertises again by itself when Mando is closed. */
        if (es.audio_subscribed) { ESP_LOGW(TAG, "Bluetooth busy (Escuchar audio stream)"); s_err = AB_RMT_BUSY; return false; }
        if (es.connected || es.advertising) { ESP_LOGI(TAG, "Control takes Bluetooth from the hub link (it comes back when Control closes)"); }
        const bool en = ab_escuchar_ble_is_enabled();
        ab_escuchar_ble_teardown();   /* idle Escuchar stack: free it, Escuchar brings it back up when a session starts */
        ab_escuchar_ble_set_enabled(en);   /* teardown clears the flag (its RAM fallback); keep the user's choice */
    }
    s_err = AB_RMT_OFF;
    s_want = true;
    if (s_up) { adv_start(); return true; }
    const size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (before < 40960 + 16384) { ESP_LOGW(TAG, "not enough internal RAM for BLE (%u)", (unsigned)before); s_err = AB_RMT_ERROR; s_want = false; return false; }
    int res = -1;
    ab_sys_flash_call_c(init_internal, &res);
    if (res != 0) { s_err = AB_RMT_ERROR; s_want = false; return false; }
    s_up = true;
    for (int i = 0; i < 40 && !s_synced; i++) vTaskDelay(pdMS_TO_TICKS(25));
    ESP_LOGI(TAG, "BLE HID up: int free %u -> %u, min %u", (unsigned)before,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return true;
}
static void rmt_stop(void)
{
    s_want = false;
    if (!s_up) return;
    if (s_adv) { ble_gap_adv_stop(); s_adv = false; }
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 20 && s_conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(25));
    }
    ESP_LOGI(TAG, "remote idle (stack kept)");
}
static void rmt_teardown(void)
{
    rmt_stop();
    if (!s_up) return;
    if (nimble_port_stop() == 0) nimble_port_deinit();
    s_up = false; s_synced = false; s_conn = BLE_HS_CONN_HANDLE_NONE;
    ESP_LOGI(TAG, "BLE HID torn down: int free %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}
static ab_rmt_state_t rmt_state(void)
{
    if (s_err) return s_err;
    if (!s_up || !s_want) return AB_RMT_OFF;
    return s_conn != BLE_HS_CONN_HANDLE_NONE ? AB_RMT_CONNECTED : AB_RMT_ADV;
}
_Static_assert(AB_RC_UP == 1 && AB_RC_OK == 5 && AB_RC_BACK == 6 && AB_RC_HOME == 7 && AB_RC_MENU == 8 && AB_RC_VOL_UP == 9 &&
               AB_RC_MUTE == 11 && AB_RC_PLAY_PAUSE == 12, "ab_mando_ui.cpp RC_* ids must match ab_rc_action_t");
static int rmt_gesture(int mode, int g)
{
    if (mode < 0) {   /* the Mando pads send actions directly */
        if (g <= AB_RC_NONE || g >= AB_RC__COUNT) return -1;
        ESP_LOGI(TAG, "HID action %d", g);
        return ab_remote_hid_action((ab_rc_action_t)g);
    }
    ab_rc_action_t a = ab_rc_map((ab_rc_mode_t)mode, 0, (ab_rc_gesture_t)g);
    if (a == AB_RC_NONE) return -1;
    ESP_LOGI(TAG, "HID action %d (mode %d gesture %d)", (int)a, mode, g);
    return ab_remote_hid_action(a);
}
static size_t s_target_idx = 0;
static size_t rmt_target_count(void) { return ab_rc_target_count(); }
static const char *rmt_target_name(size_t idx)
{
    const ab_rc_target_t *t = ab_rc_target_at(idx);
    return t ? t->name : "Control remoto";
}
static size_t rmt_active_target(void) { return s_target_idx; }
static bool rmt_select_target(const char *id)
{
    if (!id || !id[0]) return false;
    for (size_t i = 0; i < ab_rc_target_count(); i++) {
        const ab_rc_target_t *t = ab_rc_target_at(i);
        if (t && strcmp(t->id, id) == 0) { s_target_idx = i; return true; }
    }
    return false;
}
static void rmt_next_target(void)
{
    const size_t n = ab_rc_target_count();
    if (n > 1) { s_target_idx = (s_target_idx + 1) % n; }
}
static const ab_remote_ops_t kOps = {
    rmt_start, rmt_stop, rmt_teardown, rmt_state, rmt_gesture, ab_remote_hid_mouse, ab_rc_accel,
    rmt_target_count, rmt_target_name, rmt_active_target, rmt_select_target, rmt_next_target
};
void ab_remote_register(void) { ab_remote_set_ops(&kOps); }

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
