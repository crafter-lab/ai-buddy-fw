/* ai-buddy #8 "universal PWR exit", Design Y-lite (Orca review COUNCIL-LOCK1-REPLY.md part 3, hardened per COUNCIL-YLITE-REPLY.md).
 * STATUS: reviewed, QEMU-tested (docs/QEMU-X9-RESULTS.md). NOT in any flashed image until Ignacio approves a 0x0 write.
 * Lives in firmware/launcher/ylite/ (NOT bootloader_components/) so a default `idf.py build` of the launcher never links it: see ylite/README.md.
 *
 * Rule: ota_0 may only run when the launcher armed a one-shot token right before its own esp_restart().
 * Any other boot (power cut, WDT, panic, brownout, the app resetting itself) finds otadata selecting ota_0 without a
 * token and blanks it, so the stock bootloader picks factory. Works even when ota_0 firmware marks itself valid
 * (Arduino-ESP32 does that before setup()) or rewrites otadata. Zero flash writes on normal cold boots into factory
 * (otadata already blank). The token lives in RTC_CNTL_STORE0_REG ("Reserved" in rom/rtc.h; no other user in the ROM,
 * our bootloader, the launcher, xiaozhi or Watt, scanned by Orca): it survives a CPU software reset and is lost on
 * power-on. It is cleared here on EVERY boot, before the app starts (one shot).
 * Safety (YLITE review blockers/must-fix):
 *  - the partition table is verified (MD5 + magic) before anything is derived from it;
 *  - otadata must be exactly 0x2000 B at a 4 KB aligned offset >= 0x9000, factory 64 KB aligned >= 0x10000, else do nothing;
 *  - the cheap blank check runs first, so a normal boot costs 0 extra work;
 *  - otadata is only erased if the whole factory image verifies (esp_image_verify: checksum + SHA-256), so the device is
 *    never left with nothing bootable. A power cut mid-erase leaves a CRC-invalid sector; the next power-on has no token
 *    either and finishes the job through this same path. */
#include <stdint.h>
#include <string.h>
#include "bootloader_flash_priv.h"
#include "esp_flash_partitions.h"
#include "esp_image_format.h"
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

/* 1 = blank, 0 = has data, -1 = flash read error (the caller then touches nothing). len is a multiple of 256. */
static int is_blank(uint32_t off, uint32_t len)
{
    uint32_t buf[64];
    for (uint32_t o = 0; o < len; o += sizeof(buf)) {
        if (bootloader_flash_read(off + o, buf, sizeof(buf), false) != ESP_OK) { return -1; }
        for (unsigned i = 0; i < 64; i++) { if (buf[i] != 0xFFFFFFFFu) { return 0; } }
    }
    return 1;
}

void bootloader_after_init(void)
{
    const uint32_t tok = REG_READ(RTC_CNTL_STORE0_REG);
    const soc_reset_reason_t rr = esp_rom_get_reset_reason(0);
    REG_WRITE(RTC_CNTL_STORE0_REG, 0);   /* one shot, zero flash writes. NOTE: STORE0 is zeroed on every boot */
    const bool sw = (rr == RESET_REASON_CORE_SW || rr == RESET_REASON_CPU0_SW);   /* esp_restart() gives CPU0_SW (0x0C) */
    if (tok == AB_EXIT_TOKEN && sw) {
        ESP_LOGI(TAG, "launcher handoff token, boot ota_0 (reset reason 0x%x)", (unsigned)rr);
        return;
    }

    uint32_t od_off = 0, od_len = 0, f_off = 0, f_len = 0;
    int num = 0;
    const esp_partition_info_t *pi = bootloader_mmap(ESP_PARTITION_TABLE_OFFSET, ESP_PARTITION_TABLE_MAX_LEN);
    if (pi == NULL) { ESP_LOGW(TAG, "cannot map partition table, nothing touched"); return; }
    if (esp_partition_table_verify(pi, true, &num) != ESP_OK) {
        bootloader_munmap(pi);
        ESP_LOGW(TAG, "partition table invalid, nothing touched");
        return;
    }
    for (int i = 0; i < num; i++) {
        if (pi[i].type == PART_TYPE_DATA && pi[i].subtype == PART_SUBTYPE_DATA_OTA) { od_off = pi[i].pos.offset; od_len = pi[i].pos.size; }
        if (pi[i].type == PART_TYPE_APP && pi[i].subtype == PART_SUBTYPE_FACTORY) { f_off = pi[i].pos.offset; f_len = pi[i].pos.size; }
    }
    bootloader_munmap(pi);
    if (od_off < 0x9000 || (od_off & 0xFFFu) != 0 || od_len != 0x2000 || f_off < 0x10000 || (f_off & 0xFFFFu) != 0 || f_len == 0) {
        ESP_LOGW(TAG, "unexpected otadata/factory geometry, nothing touched");
        return;
    }
    const int blank = is_blank(od_off, od_len);
    if (blank != 0) { return; }   /* 1: normal cold boot into factory, no flash writes; -1: read error, touch nothing */

    const esp_partition_pos_t fpos = { .offset = f_off, .size = f_len };
    esp_image_metadata_t meta;
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &fpos, &meta) != ESP_OK) {
        ESP_LOGW(TAG, "factory image does not verify, otadata left alone");
        return;
    }
    ESP_LOGW(TAG, "no handoff token (rr=0x%x): blanking otadata, boot factory", (unsigned)rr);
    if (bootloader_flash_erase_range(od_off, od_len) != ESP_OK) { ESP_LOGE(TAG, "otadata erase failed"); }
}
