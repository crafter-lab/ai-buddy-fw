/* ai-buddy 0.5.0: NimBLE peripheral for Modo Escuchar (escuchar-if-v1).
 * - Active ONLY while Modo Escuchar is recording (1 connection max, LE Secure Connections + 6-digit passkey).
 * - Omi Audio Service: 19B10000-E8F2-537E-4F6C-D104768A1214 (Data notify ...0001, Codec read ...0002 = 21).
 * - Control Service: Nordic UART Service (NUS 6E400001-...) for newline-delimited JSON messages. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ab_esc_ble_rx_line_cb_t)(const char *json_line);
typedef void (*ab_esc_ble_link_cb_t)(bool connected, bool authenticated, bool nus_ready);

typedef struct {
    bool enabled;
    bool running;
    bool advertising;
    bool connected;
    bool encrypted;
    bool audio_subscribed;
    bool nus_subscribed;
    bool passkey_active;
    uint32_t passkey;
    uint16_t mtu;
    uint32_t tx_notifies;
    uint32_t tx_drops;
} ab_esc_ble_status_t;

void ab_escuchar_ble_set_callbacks(ab_esc_ble_rx_line_cb_t rx_cb, ab_esc_ble_link_cb_t link_cb);
/* 0.6.1 (AB_HUB_LINK): NUS RX lines that start with '@' go to the hub link instead of rx_cb; conn(false) on disconnect. */
typedef void (*ab_esc_ble_hub_rx_cb_t)(const char *line);
typedef void (*ab_esc_ble_hub_conn_cb_t)(bool up);
void ab_escuchar_ble_set_hub(ab_esc_ble_hub_rx_cb_t rx, ab_esc_ble_hub_conn_cb_t conn);
void ab_escuchar_ble_set_enabled(bool en);
bool ab_escuchar_ble_is_enabled(void);

/* Initializes NimBLE once (via ab_flash internal stack) and starts advertising. */
bool ab_escuchar_ble_start(void);
/* Stops advertising & disconnects active peer (keeps NimBLE initialized to avoid GATT reinit hazards). */
void ab_escuchar_ble_stop(void);
/* Full teardown used ONLY when internal RAM drops below 40 KB floor (drains TX first). */
void ab_escuchar_ble_teardown(void);

/* Sends one Opus frame as 1+ Omi BLE notifications ([pkt u16 LE][idx u8][payload]) if encrypted & subscribed. */
bool ab_escuchar_ble_send_opus(uint16_t packet_number, const uint8_t *opus, size_t opus_len);

/* Sends one JSON control line (appends '\n') over NUS TX if encrypted & subscribed. */
bool ab_escuchar_ble_send_ctrl(const char *json_line);

void ab_escuchar_ble_status(ab_esc_ble_status_t *out);

#ifdef __cplusplus
}
#endif
