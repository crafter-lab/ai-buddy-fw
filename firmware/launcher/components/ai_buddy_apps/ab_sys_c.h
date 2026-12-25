/* C-callable subset of ai_buddy::sys (internal-stack flash worker, nvs_ext strings, battery, Wi-Fi state). */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

bool ab_sys_ext_get_str(const char *key, char *out, size_t out_sz);
bool ab_sys_ext_set_str(const char *key, const char *val);
bool ab_sys_ext_erase(const char *key);
bool ab_sys_battery(int *percent, bool *charging);
bool ab_sys_wifi_connected(void);
bool ab_sys_time_synced(void);
void ab_sys_flash_call_c(void (*fn)(void *), void *arg);
bool ab_energy_is_sleeping(void); /* 0.7.0: true when screen is OFF or dark lock (pause background animations/IMU poll) */
void ab_sys_set_face_style(int style); /* 0.9.4: persist the watch face style (same key as the Caras ring) */

#ifdef __cplusplus
}
#endif
