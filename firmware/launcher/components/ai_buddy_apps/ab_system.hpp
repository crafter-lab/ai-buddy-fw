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
void go_home();   /* LVGL lock held: foreground app to the background (Home = ring) */

/* All NVS / partition access must go through the flash worker (internal-DRAM stack; the LVGL stack is in PSRAM). */
void flash_call(const std::function<void()> &fn);   /* synchronous; inline when already on the worker */
bool flash_post(void (*fn)(void *), void *arg);       /* asynchronous; false if the queue is full */
const char *xiaozhi_version();                       /* cached at init_services() */

/* ---- Wi-Fi ---- */
enum class WifiState : uint8_t { OFF, IDLE, SCANNING, CONNECTING, CONNECTED, FAILED };
struct ApInfo { char ssid[33]; int8_t rssi; uint8_t channel; bool secure; bool saved; uint8_t bssid[6]; };
struct SavedAp { char ssid[33]; uint8_t channel; };   /* passwords never leave ab_system.cpp */

bool nvs_ok();                    /* false: shared "nvs" unreadable -> networks cannot be saved */
bool wifi_enabled();
void wifi_set_enabled(bool en);
WifiState wifi_state();
void wifi_fail_reason(char *out, size_t len);   /* short text in the UI language, valid while FAILED */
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
bool usb_present();                           /* 0.5.9-b: VBUS good (AXP2101 reg 0x00 bit 5, read-only); false without a PMU */
void home_all();                              /* 0.5.9-b: Home from anywhere (the BOOT-hold action): close every overlay, unlock, ring Home */
bool pmu_peek(uint8_t reg, uint8_t &val);     /* 0.5.9-b: read one AXP2101 register (read-only) */
void mem_probe(const char *tag);              /* 0.5.9-b: one "AbMem" log line: free PSRAM / internal heap, to find where memory goes */
int  brightness();                            /* 10..100, stored in nvs_ext */
void set_brightness(int pct);
int  volume();                                /* xiaozhi's audio/output_volume (10..100) */
bool set_volume(int pct);                     /* 0.5.7: also applies it live to the speaker */
bool sfx_on();                                /* 0.5.7: system sounds on (nvs_ext sfx_on, default on) */
bool set_sfx_on(bool on);
bool time_synced();
int32_t ext_int(const char *key, int32_t def);   /* nvs_ext integer (launcher-only partition), RAM cached by callers */
bool ext_set_int(const char *key, int32_t v);
/* voice-wx: location from IP geolocation (ipwho.is), fallback Arequipa (America/Lima); weather from Open-Meteo every 30 min */
bool weather(int &kind, int &temp_c);          /* kind = ab_weather_t; false until the first reading */
const char *location_text();                   /* "Arequipa (por IP)", "Arequipa (predeterminada)" */
void set_weather_for_test(int kind, int temp_c);
void set_time_synced_for_test();                /* QEMU: no SNTP there */

/* ---- Ajustes > Pantalla de bloqueo (nvs_ext, launcher only; keys lk_def, clk_sec, lk_aod) ---- */
enum LockScreen : int { LOCK_FACE = 0, LOCK_ANALOG = 1, LOCK_DIGITAL = 2, LOCK_USAGE = 3, LOCK_PATIO = 4, LOCK_COUNT = 5 };   /* 0.6.0-c (t425u): Patio is the 5th page */
int  lock_default();                          /* LockScreen shown first (default LOCK_FACE) */
bool set_lock_default(int screen);            /* false: applied in RAM only, nvs_ext write failed */
bool clock_seconds();                         /* seconds hand / digits on the clock screens (default off) */
bool set_clock_seconds(bool on);
bool lock_aod();                              /* always-on look: dim, no colour, no seconds (default off) */
bool set_lock_aod(bool on);
int  face_style();                            /* 0 v4 (own, default), 1 Grok Bot style, 2 Mascota propia, 3 + n skin of agent n (key face_style) */
bool set_face_style(int style);
bool face_pet();                              /* style == 2 (kept for the Ajustes switch) */
bool set_face_pet(bool on);

/* ---- Ajustes > Giroscopio (nvs_ext key "gyro", default on). Stored only: no launcher feature reads the IMU yet. ---- */
bool gyro_enabled();
/* ---- Ajustes > Color (nvs_ext key "accent", index 0..8, default 0 = Lima) ---- */
struct Accent { int name_id; uint32_t rgb; };   /* name_id: StrId (ab_i18n.hpp) */
constexpr int kAccentCount = 9;
const Accent &accent_info(int idx);
int  accent_index();
uint32_t accent();
bool set_accent_index(int idx);
#if AB_V6_FLOW
bool gyro_nav();                  /* rotate-to-select while lying flat (key gyro_nav, default on) */
bool gyro_tick();                 /* play the ring tick on a gyro step (key gyro_tick, default on) */
float gyro_bias_dps();            /* rest gz, millidps in key gyro_bias */
float gyro_dead_dps();            /* |gz| gate from calibration noise (key gyro_nse) */
bool set_gyro_nav(bool on);
bool set_gyro_tick(bool on);
bool set_gyro_cal(float bias_dps, float rms_dps);
#endif
bool set_gyro_enabled(bool on);

} // namespace ai_buddy::sys

/* C-callable helpers for pure-C modules (e.g. Modo Escuchar) running on internal flash worker. */
extern "C" {
bool ab_sys_ext_get_str(const char *key, char *out, size_t out_sz);
bool ab_sys_ext_set_str(const char *key, const char *val);
bool ab_sys_ext_erase(const char *key);
bool ab_sys_battery(int *percent, bool *charging);
void ab_sys_pmu_snapshot(uint8_t out[8]);   /* 0.5.9-b: AXP2101 read-only: 0x00, 0x01, IRQ enable 0x40-0x42, IRQ status 0x48-0x4A (0xFF = read failed) */
bool ab_sys_wifi_connected(void);
bool ab_sys_time_synced(void);
void ab_sys_flash_call_c(void (*fn)(void *), void *arg);
}
