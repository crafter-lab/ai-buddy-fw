/* ESP-IDF A/B Wi-Fi OTA engine (Hub + GitHub Releases dual channel, rollback safety). */
#pragma once
#include "ab_ota_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    ab_ota_state_t state;
    ab_ota_channel_t channel;
    bool has_hub_cfg;
    char running_slot[17];
    char current_ver[AB_OTA_VER_MAX];
    char avail_ver[AB_OTA_VER_MAX];
    char avail_variant[AB_OTA_VARIANT_MAX];
    char avail_notes[AB_OTA_NOTES_MAX];
    uint32_t avail_size;
    uint32_t bytes_done;
    uint32_t bytes_total;
    uint8_t progress_pct;
    char err_msg[96];
    uint32_t gen;
} ab_ota_status_t;

#ifdef ESP_PLATFORM
/* Confirm running OTA app valid (cancels bootloader rollback). Call from app_main after ui_ready. */
void ab_ota_confirm_running_app(void);

/* Initialize OTA subsystem (idempotent). */
void ab_ota_init(void);

/* Copy current OTA status snapshot without blocking LVGL. */
void ab_ota_snapshot(ab_ota_status_t *out);

/* Select channel (ignored while busy). */
void ab_ota_set_channel(ab_ota_channel_t ch);

/* Start async manifest check on dedicated internal-DRAM worker task. */
bool ab_ota_check(ab_ota_channel_t ch);

/* Start async streaming download + SHA-256 verify + flash to inactive OTA slot. */
bool ab_ota_install(void);

/* Reboot into newly flashed OTA slot (only when state == AB_OTA_READY_REBOOT). */
void ab_ota_reboot(void);

/* Return running partition label ("ota_0", "ota_1", "factory", etc.). */
const char *ab_ota_running_slot(void);
#endif

#ifdef __cplusplus
}
#endif
