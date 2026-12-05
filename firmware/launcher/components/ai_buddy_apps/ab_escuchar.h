/* ai-buddy 0.5.0: Modo Escuchar core controller (escuchar-if-v1).
 * - Manual start/stop only (never auto-starts).
 * - Opus Codec 21 (16 kHz mono, 20 ms, 32 kb/s VBR, complexity 3, DTX=off, FEC=off, LOWDELAY, max 160 B/frame).
 * - Autonomous limits: max 4 hours ("max_duration"), auto-stop at <= 10% battery ("battery", 3 consecutive readings).
 * - Dual-mode safe with xiaozhi via ab_audio_cap; marks buddy_tts frames & emits escuchar.mark over NUS. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_ESC_MAX_DURATION_MS (4u * 3600u * 1000u)
#define AB_ESC_MIN_BATT_PCT    10
#define AB_ESC_RAM_FLOOR_BYTES 40960u

typedef enum {
    AB_ESC_IDLE = 0,
    AB_ESC_RECORDING = 1,
} ab_esc_state_t;

typedef struct {
    ab_esc_state_t state;
    char session_id[40];
    char last_stop_reason[24];
    uint32_t elapsed_ms;
    uint32_t frames_total;
    uint32_t chunks_written;
    uint32_t enc_us_avg;
    uint32_t enc_us_max;
    uint32_t start_seq;          /* increments on every start so UI triggers "Estoy grabando" banner */
    bool ble_active;
    bool ble_connected;
    bool ble_encrypted;
    bool ble_ram_fallback;
    bool passkey_active;
    uint32_t passkey;
    uint32_t pending_chunks;
    uint32_t synced_chunks;
    uint32_t storage_used;
    uint32_t storage_cap;
    bool bridge_set;
    int8_t bridge_health;   /* -1=unset, 0=unreachable/down, 1=bridge OK */
} ab_esc_info_t;

void ab_escuchar_init(void);
bool ab_escuchar_start(void);
void ab_escuchar_stop(const char *reason);
bool ab_escuchar_recording(void);
void ab_escuchar_info(ab_esc_info_t *out);
void ab_escuchar_serial_cmd(const char *arg);

#ifdef __cplusplus
}
#endif
