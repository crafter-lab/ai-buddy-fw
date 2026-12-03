/* ai-buddy #8 "universal PWR exit", Design Y-lite (Orca review, COUNCIL-LOCK1-REPLY.md part 3). PROTOTYPE.
 *
 * Rule: ota_0 may only run when the launcher armed a one-shot token right before its own esp_restart().
 * Any other boot (power cut, WDT, panic, brownout, the app resetting itself) finds otadata selecting ota_0 without a
 * token and blanks it, so the stock bootloader picks factory. Works even when ota_0 firmware marks itself valid
 * (Arduino-ESP32 does that before setup()) or rewrites otadata. Zero flash writes on normal cold boots into factory
 * (otadata already blank). The token lives in RTC_CNTL_STORE0_REG ("Reserved" in rom/rtc.h, unused by IDF 5.5): it
 * survives a CPU software reset and is lost on power-on. It is cleared here, before the app starts (one shot).
 * Safety: otadata is only erased if the factory slot starts with the image magic 0xE9 (never leaves the device with
 * nothing bootable) and if it is not already blank. Power loss mid-erase leaves a CRC-invalid sector and the next
 * power-on finishes the job (same code path). */
#include <stdint.h>
#include <string.h>
#include "bootloader_flash_priv.h"
#include "esp_flash_partitions.h"
#include "esp_app_format.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/reset_reasons.h"

#define AB_EXIT_TOKEN 0xAB1E0A01u
static const char *TAG = "ab_exit";

/* weak hooks declared in bootloader/subproject/main/bootloader_hooks.h; defined here, linked in by -u below */
void bootloader_hooks_include(void) {}
void bootloader_after_init(void);

static bool is_blank(uint32_t off, uint32_t len)
{
    uint32_t buf[64];
    for (uint32_t o = 0; o < len; o += sizeof(buf)) {
        if (bootloader_flash_read(off + o, buf, sizeof(buf), false) != ESP_OK) { return false; }
        for (unsigned i = 0; i < 64; i++) { if (buf[i] != 0xFFFFFFFFu) { return false; } }
    }
    return true;
}

void bootloader_after_init(void)
{
    const uint32_t tok = REG_READ(RTC_CNTL_STORE0_REG);
    const soc_reset_reason_t rr = esp_rom_get_reset_reason(0);
    REG_WRITE(RTC_CNTL_STORE0_REG, 0);   /* one shot, zero flash writes */
    const bool sw = (rr == RESET_REASON_CORE_SW || rr == RESET_REASON_CPU0_SW);
    if (tok == AB_EXIT_TOKEN && sw) {
        ESP_LOGI(TAG, "launcher handoff token, boot ota_0 (reset reason 0x%x)", (unsigned)rr);
        return;
    }
    uint32_t od_off = 0, od_len = 0, f_off = 0;
    esp_partition_info_t pi[ESP_PARTITION_TABLE_MAX_ENTRIES];
    if (bootloader_flash_read(ESP_PARTITION_TABLE_OFFSET, pi, sizeof(pi), true) != ESP_OK) { return; }
    for (int i = 0; i < ESP_PARTITION_TABLE_MAX_ENTRIES; i++) {
        if (pi[i].magic != ESP_PARTITION_MAGIC) { break; }
        if (pi[i].type == PART_TYPE_DATA && pi[i].subtype == PART_SUBTYPE_DATA_OTA) { od_off = pi[i].pos.offset; od_len = pi[i].pos.size; }
        if (pi[i].type == PART_TYPE_APP && pi[i].subtype == PART_SUBTYPE_FACTORY) { f_off = pi[i].pos.offset; }
    }
    if (od_off == 0 || od_len == 0 || f_off == 0) { return; }
    uint32_t head = 0;   /* word-sized read: raw flash reads must be 4-byte multiples */
    if (bootloader_flash_read(f_off, &head, sizeof(head), false) != ESP_OK || (head & 0xFF) != 0xE9 /* ESP_IMAGE_HEADER_MAGIC */) {
        ESP_LOGW(TAG, "factory has no image, otadata left alone");
        return;
    }
    if (is_blank(od_off, od_len)) { return; }
    ESP_LOGW(TAG, "no handoff token (rr=0x%x): blanking otadata, boot factory", (unsigned)rr);
    bootloader_flash_erase_range(od_off, od_len);
}
