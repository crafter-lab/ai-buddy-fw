/* ai-buddy 0.6.1: hub link v1, device role, over the Escuchar Nordic UART (hub/PROTOCOL.md).
 * Lines that start with '@' on NUS RX go to ab_link; everything else stays Escuchar's JSON. Pairing is accepted only
 * while Desktop > Emparejar Mac is open. The key K is kept in NVS (namespace "ab_hub") and never logged. */
#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_mac.h"
#include "nvs.h"
#include "ab_link.h"
#include "ab_hub_hook.h"
#include "ab_escuchar_ble.h"
#include "ab_remote_hook.h"

static const char *TAG = "AbHub";
static ab_link_t s_l;
static SemaphoreHandle_t s_mx;
static volatile int s_ev = AB_HUB_OFF;   /* sticky link outcome shown on the pairing screen */
static int s_mode, s_we_enabled;

typedef struct { uint8_t paired; char peer_id[17]; char peer_name[25]; uint8_t key[32]; } hub_store_t;

/* 0.6.1-b: one debug line per pairing step. Only the message type and the result, never keys, numbers, PINs or ids. */
static void log_type(const char *dir, const char *line, const char *extra)
{
    char ty[16]; size_t n = 0;
    for (const char *p = line; *p && *p != ' ' && n < sizeof ty - 1; p++) { ty[n++] = *p; }
    ty[n] = 0;
    ESP_LOGI(TAG, "link %s %s%s%s", dir, ty, extra ? " " : "", extra ? extra : "");
}
static void cb_send(void *u, const char *line)
{
    (void)u;
    const bool ok = ab_escuchar_ble_send_ctrl(line);
    log_type("tx", line, ok ? "(notified)" : "(NOT sent: link not encrypted or Mac not subscribed)");
}
static void cb_rand(void *u, uint8_t *b, size_t n) { (void)u; esp_fill_random(b, n); }
static void cb_save(void *u, const ab_link_t *l)
{
    (void)u;
    hub_store_t st = {0};
    st.paired = (uint8_t)l->paired;
    memcpy(st.peer_id, l->peer_id, sizeof st.peer_id); memcpy(st.peer_name, l->peer_name, sizeof st.peer_name);
    memcpy(st.key, l->key, sizeof st.key);
    nvs_handle_t h;
    if (nvs_open("ab_hub", NVS_READWRITE, &h) == ESP_OK) {
        esp_err_t e = nvs_set_blob(h, "pair", &st, sizeof st);
        if (e == ESP_OK) e = nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "pairing %s (%s)", st.paired ? "saved" : "cleared", e == ESP_OK ? "ok" : esp_err_to_name(e));
    }
    memset(&st, 0, sizeof st);
}
static void cb_event(void *u, ab_link_ev_t ev)
{
    (void)u;
    switch (ev) {
    case AB_EV_PAIR_SAS: s_ev = AB_HUB_SAS; ESP_LOGI(TAG, "pairing: step 3 numbers ready (pair3 received, pair4 sent), waiting for the dial"); break;
    case AB_EV_PAIRED: s_ev = AB_HUB_PAIRED; ESP_LOGI(TAG, "pairing: step 5 paired (numbers matched, key derived, pair5 sent)"); break;
    case AB_EV_PAIR_FAILED: s_ev = AB_HUB_FAILED; ESP_LOGW(TAG, "pairing: failed (wrong numbers or bad message)"); break;
    case AB_EV_SESSION_UP: s_ev = AB_HUB_SESSION; ESP_LOGI(TAG, "session up"); break;
    case AB_EV_AUTH_FAILED: s_ev = AB_HUB_LINKED; ESP_LOGW(TAG, "session: auth failed"); break;
    default: break;
    }
}
static void cb_msg(void *u, const char *type, const ab_kv_t *kv, int n)
{
    (void)u;
    if (!strcmp(type, "rc")) {   /* Mando from the Mac: k = up..play_pause, same order as ab_rc_action_t from AB_RC_UP */
        static const char *const kKeys[] = {"up", "down", "left", "right", "ok", "back", "home", "menu", "vol_up", "vol_down", "mute", "play_pause"};
        const char *k = ab_kv_get(kv, n, "k");
        for (int i = 0; k && i < (int)(sizeof kKeys / sizeof kKeys[0]); i++) {
            if (!strcmp(k, kKeys[i])) {
                const ab_remote_ops_t *ro = ab_remote_ops();
                int sent = (ro && ro->gesture && ro->state && ro->state() == AB_RMT_CONNECTED) ? (ro->gesture(-1, i + 1) == 0) : 0;
                ESP_LOGI(TAG, "rc %s -> %s", k, sent ? "projector" : "no projector link");
                break;
            }
        }
    }
}
static void on_rx(const char *line)
{
    log_type("rx", line, !strncmp(line, "@pair1", 6) ? (s_mode ? "(pairing screen open: accepted)" : "(REFUSED: pairing screen is not open)") : NULL);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_rx_line(&s_l, line);
    xSemaphoreGive(s_mx);
}
static void on_conn(bool up)
{
    if (up) { return; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_disconnected(&s_l);
    xSemaphoreGive(s_mx);
    const int was = s_ev;
    if (was == AB_HUB_SESSION) { s_ev = AB_HUB_OFF; }
    else if (was != AB_HUB_PAIRED) { s_ev = s_mode ? AB_HUB_DROPPED : AB_HUB_OFF; }   /* pairing screen open and no result yet: say the Mac left */
    ESP_LOGI(TAG, "hub link: Mac disconnected (state was %d, now %d)", was, (int)s_ev);
}

static void op_pair_mode(int on)
{
    on = on ? 1 : 0;
    if (on == s_mode) { return; }
    s_mode = on;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_dev_allow_pairing(&s_l, on);
    xSemaphoreGive(s_mx);
    if (on) {
        s_ev = AB_HUB_OFF;
        if (!ab_escuchar_ble_is_enabled()) { ab_escuchar_ble_set_enabled(true); s_we_enabled = 1; }
        const bool ok = ab_escuchar_ble_start();
        ESP_LOGI(TAG, "pairing screen open, BLE %s", ok ? "advertising" : "unavailable");
    } else {
        ab_esc_ble_status_t st; ab_escuchar_ble_status(&st);
        if (!ab_link_session_up(&s_l) && !st.audio_subscribed) { ab_escuchar_ble_stop(); }
        if (s_we_enabled) { ab_escuchar_ble_set_enabled(false); s_we_enabled = 0; }
        ESP_LOGI(TAG, "pairing screen closed");
    }
}
static int op_dial(int a, int b, int c)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int ok = ab_link_dev_dial(&s_l, a, b, c);
    xSemaphoreGive(s_mx);
    ESP_LOGI(TAG, "dial: %s", ok ? "numbers match, key saved" : "numbers do NOT match (or no pairing in progress)");
    if (!ok) { s_ev = AB_HUB_FAILED; }
    return ok;
}
static int op_state(void)
{
    const int ev = s_ev;
    if (ev == AB_HUB_SAS || ev == AB_HUB_PAIRED || ev == AB_HUB_FAILED || ev == AB_HUB_SESSION) { return ev; }
    ab_esc_ble_status_t st; ab_escuchar_ble_status(&st);
    if (ev == AB_HUB_DROPPED && !st.connected) { return ev; }   /* sticky until the Mac connects again */
    if (st.passkey_active) { return AB_HUB_PIN; }
    if (st.connected && st.encrypted) { return AB_HUB_LINKED; }
    if (st.advertising || st.connected) { return AB_HUB_WAIT; }
    return AB_HUB_OFF;
}
static uint32_t op_pin(void) { ab_esc_ble_status_t st; ab_escuchar_ble_status(&st); return st.passkey_active ? st.passkey : 0; }
static int op_paired(void) { return s_l.paired; }

void ab_hub_register(void)
{
    static const ab_hub_ops_t kOps = { op_pair_mode, op_dial, op_state, op_pin, op_paired };
    s_mx = xSemaphoreCreateMutex();
    uint8_t mac[6] = {0}; esp_read_mac(mac, ESP_MAC_BT);
    char id[17]; snprintf(id, sizeof id, "ab%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    const ab_link_cb_t cb = { cb_send, cb_rand, cb_save, cb_event, cb_msg, NULL };
    ab_link_init(&s_l, AB_ROLE_DEV, id, "AI Buddy", "0.6.1-b", &cb);
    hub_store_t st; size_t n = sizeof st; nvs_handle_t h;
    if (nvs_open("ab_hub", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, "pair", &st, &n) == ESP_OK && n == sizeof st && st.paired) {
            s_l.paired = 1;
            memcpy(s_l.peer_id, st.peer_id, sizeof s_l.peer_id); s_l.peer_id[16] = 0;
            memcpy(s_l.peer_name, st.peer_name, sizeof s_l.peer_name); s_l.peer_name[24] = 0;
            memcpy(s_l.key, st.key, sizeof s_l.key);
        }
        nvs_close(h);
    }
    memset(&st, 0, sizeof st);
    ab_escuchar_ble_set_hub(on_rx, on_conn);
    ab_hub_set_ops(&kOps);
    ESP_LOGI(TAG, "hub link v%d ready (%s)", AB_LINK_VERSION, s_l.paired ? "paired" : "not paired");
}
