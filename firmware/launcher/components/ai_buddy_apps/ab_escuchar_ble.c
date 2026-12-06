#include "ab_escuchar_ble.h"
#include "ab_escuchar_abec.h"
#include "ab_sys_c.h"
#include <stdio.h>
#include <string.h>

#ifdef AB_QEMU
static ab_esc_ble_status_t s_qst = { .enabled = true, .mtu = 247 };
void ab_escuchar_ble_set_callbacks(ab_esc_ble_rx_line_cb_t rx_cb, ab_esc_ble_link_cb_t link_cb) { (void)rx_cb; (void)link_cb; }
void ab_escuchar_ble_set_hub(ab_esc_ble_hub_rx_cb_t rx, ab_esc_ble_hub_conn_cb_t conn) { (void)rx; (void)conn; }
void ab_escuchar_ble_set_enabled(bool en) { s_qst.enabled = en; }
bool ab_escuchar_ble_is_enabled(void) { return s_qst.enabled; }
bool ab_escuchar_ble_start(void) { if (!s_qst.enabled) return false; s_qst.running = true; s_qst.advertising = true; return true; }
void ab_escuchar_ble_stop(void) { s_qst.advertising = false; s_qst.connected = false; s_qst.encrypted = false; s_qst.passkey_active = false; }
void ab_escuchar_ble_teardown(void) { ab_escuchar_ble_stop(); s_qst.running = false; s_qst.enabled = false; }
bool ab_escuchar_ble_send_opus(uint16_t packet_number, const uint8_t *opus, size_t opus_len) { (void)packet_number; (void)opus; (void)opus_len; return false; }
bool ab_escuchar_ble_send_ctrl(const char *json_line) { (void)json_line; return false; }
void ab_escuchar_ble_status(ab_esc_ble_status_t *out) { if (out) *out = s_qst; }
#else

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "ab_remote_hook.h"

extern void ble_store_config_init(void);

static const char *TAG = "AbEscBle";

/* Omi Audio Service UUIDs (LE byte order): 19B10000/0001/0002-E8F2-537E-4F6C-D104768A1214 */
static const ble_uuid128_t kUuidOmiSvc =
    BLE_UUID128_INIT(0x14, 0x12, 0x8a, 0x76, 0x04, 0xd1, 0x6c, 0x4f, 0x7e, 0x53, 0xf2, 0xe8, 0x00, 0x00, 0xb1, 0x19);
static const ble_uuid128_t kUuidOmiData =
    BLE_UUID128_INIT(0x14, 0x12, 0x8a, 0x76, 0x04, 0xd1, 0x6c, 0x4f, 0x7e, 0x53, 0xf2, 0xe8, 0x01, 0x00, 0xb1, 0x19);
static const ble_uuid128_t kUuidOmiCodec =
    BLE_UUID128_INIT(0x14, 0x12, 0x8a, 0x76, 0x04, 0xd1, 0x6c, 0x4f, 0x7e, 0x53, 0xf2, 0xe8, 0x02, 0x00, 0xb1, 0x19);

/* Nordic UART Service (NUS) UUIDs (LE byte order): 6E400001/0002/0003-B5A3-F393-E0A9-E50E24DCCA9E */
static const ble_uuid128_t kUuidNusSvc =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t kUuidNusRx =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t kUuidNusTx =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static SemaphoreHandle_t s_mx;
static SemaphoreHandle_t s_tx_mx;
static portMUX_TYPE s_init_mux = portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t s_auth_tm;
static volatile bool s_enabled = true;
static volatile bool s_running;
static volatile bool s_synced;
static volatile bool s_want_adv;
static volatile bool s_advertising;
static volatile bool s_connected;
static volatile bool s_authenticated;
static volatile bool s_audio_sub;
static volatile bool s_nus_sub;
static volatile bool s_start_sent;
static volatile bool s_passkey_active;
static volatile uint32_t s_passkey;
static volatile uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile uint16_t s_mtu = 23;
static volatile uint32_t s_tx_ok, s_tx_drop;
static uint8_t s_own_addr_type;
static uint16_t s_val_omi_data, s_val_nus_tx;
static ab_esc_ble_rx_line_cb_t s_rx_cb;
static ab_esc_ble_link_cb_t s_link_cb;
static ab_esc_ble_hub_rx_cb_t s_hub_rx;
static ab_esc_ble_hub_conn_cb_t s_hub_conn;
static char s_rx_line[256];
static int s_rx_len;

static void start_adv(void);

static void auth_timeout_cb(void *arg)
{
    (void)arg;
    uint16_t conn = s_conn_handle;
    if (s_connected && !s_authenticated && conn != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGW(TAG, "BLE auth timeout (120 s, the PIN was not typed on the Mac); terminating unauthenticated peer");
        ble_gap_terminate(conn, BLE_ERR_AUTH_FAIL);
    }
}

static int gatt_omi_codec_access(uint16_t conn_handle, uint16_t attr_handle,
                                 struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (!s_authenticated) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        static const uint8_t kCodecId = 21;
        return os_mbuf_append(ctxt->om, &kCodecId, 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static int gatt_notify_only_access(uint16_t conn_handle, uint16_t attr_handle,
                                   struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)ctxt; (void)arg;
    return BLE_ATT_ERR_READ_NOT_PERMITTED;
}

static int gatt_nus_rx_access(uint16_t conn_handle, uint16_t attr_handle,
                              struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle; (void)attr_handle; (void)arg;
    if (!s_authenticated) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    uint8_t tmp[128];
    uint16_t total = OS_MBUF_PKTLEN(ctxt->om);
    uint16_t off = 0;
    while (off < total) {
        uint16_t chunk = (uint16_t)((total - off) > sizeof(tmp) ? sizeof(tmp) : (total - off));
        if (os_mbuf_copydata(ctxt->om, off, chunk, tmp) != 0) break;
        off += chunk;
        for (uint16_t i = 0; i < chunk; i++) {
            char c = (char)tmp[i];
            if (c == '\n' || c == '\r') {
                if (s_rx_len > 0) {
                    s_rx_line[s_rx_len] = 0;
                    ab_esc_ble_rx_line_cb_t cb = s_rx_cb;
                    ab_esc_ble_hub_rx_cb_t hub = s_hub_rx;
                    if (s_rx_line[0] == '@' && hub) hub(s_rx_line);   /* 0.6.1: hub link line */
                    else if (cb) cb(s_rx_line);
                    s_rx_len = 0;
                }
            } else if (s_rx_len < (int)sizeof(s_rx_line) - 1) {
                s_rx_line[s_rx_len++] = c;
            }
        }
    }
    return 0;
}

static const struct ble_gatt_svc_def kGattSvcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kUuidOmiSvc.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &kUuidOmiData.u,
                .access_cb = gatt_notify_only_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_val_omi_data,
            },
            {
                .uuid = &kUuidOmiCodec.u,
                .access_cb = gatt_omi_codec_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_AUTHEN,
            },
            { 0 }
        },
    },
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kUuidNusSvc.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &kUuidNusRx.u,
                .access_cb = gatt_nus_rx_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_AUTHEN,
            },
            {
                .uuid = &kUuidNusTx.u,
                .access_cb = gatt_notify_only_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_val_nus_tx,
            },
            { 0 }
        },
    },
    { 0 }
};

static void maybe_notify_ready(void)
{
    if (s_connected && s_authenticated && s_nus_sub && !s_start_sent) {
        s_start_sent = true;
        ab_esc_ble_link_cb_t cb = s_link_cb;
        if (cb) cb(true, true, true);
    }
}

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        s_advertising = false;
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            s_authenticated = false;
            s_audio_sub = false;
            s_nus_sub = false;
            s_start_sent = false;
            s_mtu = 23;
            s_rx_len = 0;
            ESP_LOGI(TAG, "BLE connected (handle %u); requiring authenticated LE SC", (unsigned)s_conn_handle);
            if (s_auth_tm) {
                esp_timer_stop(s_auth_tm);
                esp_timer_start_once(s_auth_tm, 120000000LL);   /* 0.6.1-b: 120 s (was 30 s) so there is time to read the PIN and type it on the Mac */
            }
            ble_gap_security_initiate(s_conn_handle);
            ab_esc_ble_link_cb_t cb = s_link_cb;
            if (cb) cb(true, false, false);
        } else {
            ESP_LOGW(TAG, "BLE connect failed (%d)", event->connect.status);
            if (s_want_adv) start_adv();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        if (s_auth_tm) esp_timer_stop(s_auth_tm);
        ESP_LOGI(TAG, "BLE disconnected (reason %d)", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_connected = false;
        s_authenticated = false;
        s_audio_sub = false;
        s_nus_sub = false;
        s_start_sent = false;
        s_passkey_active = false;
        s_passkey = 0;
        s_rx_len = 0;
        {
            ab_esc_ble_link_cb_t cb = s_link_cb;
            if (cb) cb(false, false, false);
            ab_esc_ble_hub_conn_cb_t hc = s_hub_conn;
            if (hc) hc(false);
        }
        if (s_want_adv) start_adv();
        return 0;

    case BLE_GAP_EVENT_MTU:
        s_mtu = event->mtu.value;
        ESP_LOGI(TAG, "BLE MTU updated: %u", (unsigned)s_mtu);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (s_auth_tm) esp_timer_stop(s_auth_tm);
        struct ble_gap_conn_desc desc;
        bool enc = false, auth = false;
        if (event->enc_change.status == 0 && ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0) {
            enc = desc.sec_state.encrypted != 0;
            auth = desc.sec_state.authenticated != 0 && desc.sec_state.key_size == 16;
        }
        s_passkey_active = false;
        s_passkey = 0;
        if (enc && auth) {
            s_authenticated = true;
            ESP_LOGI(TAG, "BLE authenticated LE SC (128-bit) OK");
            ab_esc_ble_link_cb_t cb = s_link_cb;
            if (cb) cb(true, true, false);
            maybe_notify_ready();
        } else {
            s_authenticated = false;
            ESP_LOGW(TAG, "BLE rejected unauthenticated/Just-Works link (status=%d enc=%d auth=%d); disconnecting",
                     event->enc_change.status, enc, auth);
            ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_AUTH_FAIL);
        }
        return 0;
    }

    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            struct ble_sm_io pkey = {0};
            pkey.action = BLE_SM_IOACT_DISP;
            pkey.passkey = esp_random() % 1000000u;
            s_passkey = pkey.passkey;
            s_passkey_active = true;
            ESP_LOGI(TAG, "BLE passkey generated (shown on screen)");
            ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_val_omi_data) {
            s_audio_sub = (event->subscribe.cur_notify != 0);
            ESP_LOGI(TAG, "Omi audio notify %s (auth=%d)", s_audio_sub ? "ON" : "OFF", s_authenticated);
        } else if (event->subscribe.attr_handle == s_val_nus_tx) {
            s_nus_sub = (event->subscribe.cur_notify != 0);
            ESP_LOGI(TAG, "NUS ctrl notify %s (auth=%d)", s_nus_sub ? "ON" : "OFF", s_authenticated);
            maybe_notify_ready();
        }
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        s_advertising = false;
        if (s_want_adv && !s_connected) start_adv();
        return 0;

    default:
        return 0;
    }
}

static void start_adv(void)
{
    if (!s_synced || !s_want_adv || s_connected) return;
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = (ble_uuid128_t *)&kUuidOmiSvc;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) {
        ESP_LOGW(TAG, "ble_gap_adv_set_fields failed");
        return;
    }

    struct ble_hs_adv_fields rsp = {0};
    const char *name = "AI Buddy";
    rsp.name = (const uint8_t *)name;
    rsp.name_len = (uint8_t)strlen(name);
    rsp.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params advp = {0};
    advp.conn_mode = BLE_GAP_CONN_MODE_UND;
    advp.disc_mode = BLE_GAP_DISC_MODE_GEN;
    advp.itvl_min = 160;
    advp.itvl_max = 240;

    int rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &advp, gap_event_cb, NULL);
    if (rc == 0) {
        s_advertising = true;
        ESP_LOGI(TAG, "BLE advertising started (Omi audio + NUS)");
    } else {
        ESP_LOGW(TAG, "ble_gap_adv_start failed (%d)", rc);
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    if (ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {
        ESP_LOGW(TAG, "ble_hs_id_infer_auto failed");
        return;
    }
    s_synced = true;
    if (s_want_adv) start_adv();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE reset (%d)", reason);
    s_synced = false;
    s_advertising = false;
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool ensure_mx(void)
{
    if (!s_mx) {
        SemaphoreHandle_t m = xSemaphoreCreateMutex();
        SemaphoreHandle_t tm = xSemaphoreCreateMutex();
        taskENTER_CRITICAL(&s_init_mux);
        if (!s_mx) { s_mx = m; s_tx_mx = tm; m = NULL; tm = NULL; }
        taskEXIT_CRITICAL(&s_init_mux);
        if (m) vSemaphoreDelete(m);
        if (tm) vSemaphoreDelete(tm);
    }
    return s_mx != NULL && s_tx_mx != NULL;
}

/* Run NimBLE + ble_store_config_init on ab_flash (internal DRAM stack) so NVS restore NEVER runs on PSRAM stack. */
static void do_nimble_init_internal(void *arg)
{
    esp_err_t *res = (esp_err_t *)arg;
    esp_err_t ret = nimble_port_init();
    if (ret != ESP_OK) { *res = ret; return; }

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set("AI Buddy");
    int rc = ble_gatts_count_cfg(kGattSvcs);
    if (rc == 0) rc = ble_gatts_add_svcs(kGattSvcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT svc registration failed (%d)", rc);
        nimble_port_deinit();
        *res = ESP_FAIL;
        return;
    }
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    *res = ESP_OK;
}

void ab_escuchar_ble_set_callbacks(ab_esc_ble_rx_line_cb_t rx_cb, ab_esc_ble_link_cb_t link_cb)
{
    s_rx_cb = rx_cb;
    s_link_cb = link_cb;
}

void ab_escuchar_ble_set_hub(ab_esc_ble_hub_rx_cb_t rx, ab_esc_ble_hub_conn_cb_t conn) { s_hub_rx = rx; s_hub_conn = conn; }
void ab_escuchar_ble_set_enabled(bool en) { s_enabled = en; }
bool ab_escuchar_ble_is_enabled(void) { return s_enabled; }

bool ab_escuchar_ble_start(void)
{
    if (!s_enabled || !ensure_mx()) return false;
    if (!s_running) {   /* 0.6.0-d: the projector remote (Mando) owns the stack when it ran last: free it first */
        const ab_remote_ops_t *ro = ab_remote_ops();
        if (ro && ro->teardown) ro->teardown();
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);

    if (!s_auth_tm) {
        esp_timer_create_args_t ta = { .callback = auth_timeout_cb, .name = "ble_auth" };
        esp_timer_create(&ta, &s_auth_tm);
    }

    if (s_running) {
        s_want_adv = true;
        if (s_synced && !s_connected && !s_advertising) start_adv();
        xSemaphoreGive(s_mx);
        return true;
    }

    s_synced = false;
    s_want_adv = true;
    s_advertising = false;
    s_connected = false;
    s_authenticated = false;
    s_audio_sub = false;
    s_nus_sub = false;
    s_start_sent = false;
    s_passkey_active = false;
    s_passkey = 0;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_tx_ok = 0;
    s_tx_drop = 0;

    esp_err_t ret = ESP_FAIL;
    ab_sys_flash_call_c(do_nimble_init_internal, &ret);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NimBLE init failed (%s)", esp_err_to_name(ret));
        s_want_adv = false;
        xSemaphoreGive(s_mx);
        return false;
    }
    s_running = true;

    for (int i = 0; i < 40 && !s_synced; i++) vTaskDelay(pdMS_TO_TICKS(25));

    size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t int_min  = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t dma_max  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_LOGI(TAG, "BLE active: int %u min %u dma %u", (unsigned)int_free, (unsigned)int_min, (unsigned)dma_max);

    xSemaphoreGive(s_mx);
    return true;
}

void ab_escuchar_ble_stop(void)
{
    if (!ensure_mx()) return;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_running) { xSemaphoreGive(s_mx); return; }

    /* Stop advertising & disconnect active peer; keep NimBLE stack initialized to avoid IDF GATT reinit hazards */
    s_want_adv = false;
    if (s_auth_tm) esp_timer_stop(s_auth_tm);
    if (s_advertising) {
        ble_gap_adv_stop();
        s_advertising = false;
    }
    if (s_connected && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 20 && s_connected; i++) vTaskDelay(pdMS_TO_TICKS(25));
    }
    s_passkey_active = false;
    s_passkey = 0;
    ESP_LOGI(TAG, "BLE advertising stopped (idle)");
    xSemaphoreGive(s_mx);
}

void ab_escuchar_ble_teardown(void)
{
    if (!ensure_mx()) return;
    ab_escuchar_ble_stop();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_running) { xSemaphoreGive(s_mx); return; }

    /* Clear s_running and take s_tx_mx to drain all in-flight TX before freeing NimBLE pools */
    xSemaphoreTake(s_tx_mx, portMAX_DELAY);
    s_running = false;
    xSemaphoreGive(s_tx_mx);

    int rc = nimble_port_stop();
    if (rc == 0) nimble_port_deinit();
    s_synced = false;
    s_enabled = false;
    size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_LOGW(TAG, "BLE torn down (RAM fallback): int %u", (unsigned)int_free);
    xSemaphoreGive(s_mx);
}

bool ab_escuchar_ble_send_opus(uint16_t packet_number, const uint8_t *opus, size_t opus_len)
{
    if (!s_tx_mx || !s_running || !s_connected || !s_authenticated || !s_audio_sub) return false;
    xSemaphoreTake(s_tx_mx, portMAX_DELAY);
    if (!s_running || !s_connected || !s_authenticated || !s_audio_sub || s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        xSemaphoreGive(s_tx_mx);
        return false;
    }
    uint16_t conn = s_conn_handle;
    size_t max_n = s_mtu > 23 ? (size_t)(s_mtu - 3) : 20;
    if (max_n > 244) max_n = 244;

    uint8_t pkt[244];
    size_t off = 0;
    uint8_t idx = 0;
    bool ok = true;
    while (off < opus_len) {
        size_t n = ab_escuchar_omi_pack_frag(packet_number, idx, opus, opus_len, &off, max_n, pkt, sizeof pkt);
        if (n == 0) break;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(pkt, n);
        if (!om) { s_tx_drop++; ok = false; break; }
        int rc = ble_gatts_notify_custom(conn, s_val_omi_data, om);
        if (rc != 0) { s_tx_drop++; ok = false; break; }
        s_tx_ok++;
        idx++;
    }
    xSemaphoreGive(s_tx_mx);
    return ok;
}

bool ab_escuchar_ble_send_ctrl(const char *json_line)
{
    if (!s_tx_mx || !s_running || !s_connected || !s_authenticated || !s_nus_sub || !json_line) return false;
    size_t slen = strlen(json_line);
    if (slen == 0 || slen > 240) return false;

    xSemaphoreTake(s_tx_mx, portMAX_DELAY);
    if (!s_running || !s_connected || !s_authenticated || !s_nus_sub || s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        xSemaphoreGive(s_tx_mx);
        return false;
    }
    uint16_t conn = s_conn_handle;
    char buf[244];
    memcpy(buf, json_line, slen);
    buf[slen++] = '\n';

    size_t max_n = s_mtu > 23 ? (size_t)(s_mtu - 3) : 20;
    size_t off = 0;
    bool ok = true;
    while (off < slen) {
        size_t take = (slen - off) > max_n ? max_n : (slen - off);
        struct os_mbuf *om = ble_hs_mbuf_from_flat(buf + off, take);
        if (!om) { ok = false; break; }
        if (ble_gatts_notify_custom(conn, s_val_nus_tx, om) != 0) { ok = false; break; }
        off += take;
    }
    xSemaphoreGive(s_tx_mx);
    return ok;
}

void ab_escuchar_ble_status(ab_esc_ble_status_t *out)
{
    if (!out) return;
    out->enabled = s_enabled;
    out->running = s_running;
    out->advertising = s_advertising;
    out->connected = s_connected;
    out->encrypted = s_authenticated;
    out->audio_subscribed = s_audio_sub;
    out->nus_subscribed = s_nus_sub;
    out->passkey_active = s_passkey_active;
    out->passkey = s_passkey;
    out->mtu = s_mtu;
    out->tx_notifies = s_tx_ok;
    out->tx_drops = s_tx_drop;
}
#endif
