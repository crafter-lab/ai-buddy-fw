/* ab_boot: launcher -> ota_0 boot selection (#8). No UI or LVGL dependencies, so the QEMU test factory app
 * (qemu/x8/) compiles exactly this file. */
#pragma once
#include "esp_err.h"
#include "esp_partition.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Design X (Orca review): blank both otadata sectors first, so stale sector state (a boot_app0.bin written by a tool,
 * or an app that marked itself valid) cannot decide the boot, then select `app`. With
 * CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE the new entry is PENDING_VERIFY: an app that never calls
 * esp_ota_mark_app_valid_cancel_rollback() falls back to factory on its next reset or power cut. If power fails
 * between the two steps otadata is blank and the bootloader boots factory. */
esp_err_t ab_boot_select_app(const esp_partition_t *app);
/* Design Y-lite: arm the one-shot token the (prototype) bootloader hook looks for. Call right before esp_restart().
 * No-op unless built with AB_BOOT_YLITE. See ylite/bootloader_components/ab_exit. */
void ab_boot_arm_handoff_token(void);
#ifdef __cplusplus
}
#endif
