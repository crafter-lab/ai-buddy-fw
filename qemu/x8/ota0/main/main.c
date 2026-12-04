/* #8 QEMU test app that stands in for a third-party ota_0 firmware (xiaozhi or another vendor image).
 * TEST_MODE 0: cooperative, never marks itself valid, resets after 3 s
 * TEST_MODE 1: marks itself valid (like xiaozhi ab1 / unknown firmware), resets after 3 s
 * TEST_MODE 2: crashes (abort) after 3 s
 * TEST_MODE 3: marks itself valid and never resets (power-cycle test) */
#include <stdio.h>
#include <stdlib.h>
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
void app_main(void)
{
    const esp_partition_t *p = esp_ota_get_running_partition();
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED; esp_ota_get_state_partition(p, &st);
    printf("X8_OTA0 running from 0x%x mode=%d state=%d\n", (unsigned)p->address, TEST_MODE, (int)st);
#if TEST_MODE == 1 || TEST_MODE == 3
    esp_ota_mark_app_valid_cancel_rollback();
    printf("X8_OTA0 marked valid\n");
#endif
#if TEST_MODE == 3   /* marks itself valid and never resets: only a power cycle gets out */
    for (;;) { vTaskDelay(pdMS_TO_TICKS(1000)); printf("X8_OTA0 alive\n"); }
#endif
    vTaskDelay(pdMS_TO_TICKS(3000));
#if TEST_MODE == 2
    printf("X8_OTA0 crashing\n"); abort();
#endif
    printf("X8_OTA0 restarting\n"); esp_restart();
}
