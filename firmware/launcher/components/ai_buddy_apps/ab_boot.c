#include "ab_boot.h"
#include "esp_ota_ops.h"

esp_err_t ab_boot_select_app(const esp_partition_t *app)
{
    const esp_partition_t *od = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, NULL);
#ifndef AB_BOOT_TEST_NO_PREERASE   /* only the QEMU regression test defines this, to prove the pre-erase matters */
    if (od != NULL) {
        esp_err_t e = esp_partition_erase_range(od, 0, od->size);
        if (e != ESP_OK) { return e; }
    }
#else
    (void)od;
#endif
    return esp_ota_set_boot_partition(app);   /* verifies the image before writing otadata */
}

#ifdef AB_BOOT_YLITE
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"
void ab_boot_arm_handoff_token(void) { REG_WRITE(RTC_CNTL_STORE0_REG, 0xAB1E0A01u); }
#else
void ab_boot_arm_handoff_token(void) {}
#endif
