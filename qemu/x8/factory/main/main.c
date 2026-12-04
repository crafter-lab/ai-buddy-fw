/* #8 QEMU test factory app. Stands in for the launcher: after 1 s it does what handoff_job does (ab_boot_select_app on
 * ota_0) and restarts, so the log shows factory -> ota_0 -> ? cycles. Prints the otadata state it booted with. */
#include <stdio.h>
#include <string.h>
#include "esp_rom_crc.h"
#include "ab_boot.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
void app_main(void)
{
    const esp_partition_t *p = esp_ota_get_running_partition();
    const esp_partition_t *ota0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    printf("X8_FACTORY running from 0x%x\n", (unsigned)p->address);
    vTaskDelay(pdMS_TO_TICKS(1000));
#ifdef X8_SEED_STALE   /* 1 = VALID, 2 = UNDEFINED: leave a stale bootable entry in otadata sector 0 (like a boot_app0.bin) */
    {
        const esp_partition_t *od = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, NULL);
        struct { uint32_t seq; uint8_t label[20]; uint32_t state; uint32_t crc; } ent;
        memset(&ent, 0xff, sizeof(ent));
        ent.seq = 1; ent.state = (X8_SEED_STALE == 1) ? ESP_OTA_IMG_VALID : ESP_OTA_IMG_UNDEFINED;
        ent.crc = esp_rom_crc32_le(UINT32_MAX, (uint8_t *)&ent.seq, 4);
        esp_partition_erase_range(od, 0, od->size);
        esp_partition_write(od, 0, &ent, sizeof(ent));
        printf("X8_FACTORY seeded stale otadata state=%d\n", (int)ent.state);
    }
#endif
    esp_err_t e = ab_boot_select_app(ota0);
    printf("X8_FACTORY select ota_0 -> %s\n", esp_err_to_name(e));
    vTaskDelay(pdMS_TO_TICKS(300));
    if (e == ESP_OK) { ab_boot_arm_handoff_token(); }
    esp_restart();
}
