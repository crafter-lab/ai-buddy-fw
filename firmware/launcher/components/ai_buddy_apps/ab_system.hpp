/* ai-buddy launcher 0.3.0-base: system services (Wi-Fi shared with xiaozhi, SNTP, battery, BOOT = Home).
 * Behaviour modelled on Waveshare ESP32-S3-Touch-AMOLED-1.75 firmware/brookesia (system_status, Settings/WlanPage),
 * Apache-2.0, rewritten for the 1.75C (no SD, no TCA9554). See THIRD_PARTY.md. */
#pragma once
#include <cstdint>
#include <cstddef>
#include <functional>

namespace esp_brookesia::systems::phone { class Phone; }

namespace ai_buddy::sys {

/* init_services(): from app_main (internal stack) BEFORE taking the LVGL lock: flash worker, NVS, Wi-Fi, PMU.
 * attach_ui(): after phone->begin(), with the LVGL lock held: status bar + BOOT timers only. */
void init_services();
void attach_ui(esp_brookesia::systems::phone::Phone *phone);

/* All NVS / partition access must go through the flash worker (internal-DRAM stack; the LVGL stack is in PSRAM). */
void flash_call(const std::function<void()> &fn);   /* synchronous; inline when already on the worker */
bool flash_post(void (*fn)(void *), void *arg);       /* asynchronous; false if the queue is full */
const char *xiaozhi_version();                       /* cached at init_services() */

/* ---- Wi-Fi ---- */
enum class WifiState : uint8_t { OFF, IDLE, SCANNING, CONNECTING, CONNECTED, FAILED };
struct ApInfo { char ssid[33]; int8_t rssi; uint8_t channel; bool secure; bool saved; };
struct SavedAp { char ssid[33]; uint8_t channel; };   /* passwords never leave ab_system.cpp */

bool nvs_ok();                    /* false: shared "nvs" unreadable -> networks cannot be saved */
bool wifi_enabled();
void wifi_set_enabled(bool en);
WifiState wifi_state();
void wifi_fail_reason(char *out, size_t len);   /* short Spanish text, valid while FAILED */
bool wifi_save_failed();          /* last successful connection could not be saved (nvs full or error) */
bool wifi_connected_ssid(char *out, size_t len);
int  wifi_rssi();
bool wifi_ip(char *out, size_t len);
bool wifi_scan_start();
uint32_t wifi_scan_generation();  /* increments on every finished scan */
int  wifi_scan_results(ApInfo *out, int max);
/* Connect; password may be nullptr for open/saved networks. Saved to xiaozhi's list only after it gets an IP. */
bool wifi_connect(const char *ssid, const char *password);
bool wifi_connect_saved(const char *ssid);
int  wifi_saved(SavedAp *out, int max);
bool wifi_forget(const char *ssid);

/* ---- device ---- */
bool battery(int &percent, bool &charging);   /* false if no battery / gauge not available */
int  brightness();                            /* 10..100, stored in nvs_ext */
void set_brightness(int pct);
int  volume();                                /* xiaozhi's audio/output_volume (10..100) */
bool set_volume(int pct);
bool time_synced();

/* ---- Ajustes > Reloj (nvs_ext, launcher only) ---- */
int  clock_style();                           /* 0 analógico, 1 digital */
bool set_clock_style(int style);          /* false: applied in RAM only, nvs_ext write failed */
bool clock_seconds();
bool set_clock_seconds(bool on);

} // namespace ai_buddy::sys
