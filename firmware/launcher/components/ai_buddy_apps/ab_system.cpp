/* ai-buddy launcher 0.3.0-base: system services. See ab_system.hpp.
 *
 * SHARED NVS CONTRACT (partition "nvs", owned by xiaozhi 2.5.2 in ota_0):
 *  - Wi-Fi list: namespace "wifi", keys ssid/password/channel, ssid1..ssid9 / password1..9 / channel1..9
 *    (str, str, u8), exactly as 78/esp-wifi-connect 3.3.x SsidManager (MAX 10, newest first). No other key of
 *    namespace "wifi" (max_tx_power, remember_bssid, ota_url, sleep_*) is read or written here.
 *  - Volume: namespace "audio", key "output_volume" (i32), as xiaozhi AudioCodec.
 *  - The launcher NEVER erases or formats "nvs". If it cannot be opened, saving is disabled.
 *  - esp_wifi runs with nvs_enable = 0 and WIFI_STORAGE_RAM, PHY calibration storage is disabled in sdkconfig,
 *    so the Wi-Fi/PHY stacks themselves write nothing to "nvs".
 * Launcher-only preferences (wifi_en, bright) live in partition "nvs_ext", namespace "ai_buddy". */
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>
#include <ctime>
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_sntp.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_ota_ops.h"
#include <functional>
#include "bsp/esp-bsp.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "AbSys"
#include "esp_lib_utils.h"
#include "ab_system.hpp"
#ifdef AB_PATIO_FEED
#include "ab_patio_feed.h"
#endif
#include "ab_i18n.hpp"
#include "ab_music_ui.hpp"
#include "ab_focus_ui.hpp"
#include "ab_power_menu.hpp"
#include "ab_escuchar_ui.hpp"
#include "ab_ring.hpp"
#include "ab_lockscreen.hpp"
#include "ab_voice.hpp"
#include "ab_xz.h"
#include "ab_sfx.h"
#include "ab_batt_ui.hpp"
#include "ab_desk_ui.hpp"
#include "ab_uso_ui.hpp"
#include "ab_dice_ui.hpp"
#include "ab_game_ui.hpp"
#include "ab_calc_ui.hpp"
#include "ab_radar_ui.hpp"
#include "ab_mando_ui.hpp"
#include "ab_alarm_ui.hpp"
#if AB_V6_FLOW
#include <cmath>
#include "ab_imu.h"
#endif

using namespace esp_brookesia;
using esp_brookesia::systems::phone::Phone;
using esp_brookesia::systems::phone::StatusBar;

namespace ai_buddy::sys {

static constexpr const char *kExtPart = "nvs_ext";
static constexpr const char *kExtNs = "ai_buddy";
static constexpr int kMaxSsid = 10;          /* esp-wifi-connect MAX_WIFI_SSID_COUNT */
static constexpr gpio_num_t kBootGpio = GPIO_NUM_0;

/* ------------------------------------------------------------------ flash worker (COUNCIL-B1 #1/#3/#4)
 * The LVGL task stack lives in PSRAM, and SPI flash ops (NVS, partition reads) disable the cache, which asserts on a
 * PSRAM stack. Every NVS / partition access therefore runs on this one task with a static internal-DRAM stack.
 * It also serialises all read-modify-write of the shared "wifi" list (LVGL task vs sys_evt). */
struct Job { void (*fn)(void *); void *arg; SemaphoreHandle_t done; };
static QueueHandle_t s_jobq = nullptr;
static TaskHandle_t s_worker = nullptr;
static SemaphoreHandle_t s_call_mx = nullptr, s_call_done = nullptr;
static StaticTask_t s_worker_tcb;
static StackType_t s_worker_stack[7168 / sizeof(StackType_t)];   /* .bss = internal DRAM (NVS + LittleFS) */

static void worker_task(void *)
{
    Job j;
    for (;;) {
        if (xQueueReceive(s_jobq, &j, portMAX_DELAY) == pdTRUE) {
            j.fn(j.arg);
            if (j.done) { xSemaphoreGive(j.done); }
        }
    }
}
static void call_tramp(void *p) { (*static_cast<const std::function<void()> *>(p))(); }
static void worker_start()
{
    if (s_worker) { return; }
    s_jobq = xQueueCreate(8, sizeof(Job));
    s_call_mx = xSemaphoreCreateMutex();
    s_call_done = xSemaphoreCreateBinary();
    if (!s_jobq || !s_call_mx || !s_call_done) { ESP_UTILS_LOGE("flash worker: no memory"); abort(); }
    s_worker = xTaskCreateStaticPinnedToCore(worker_task, "ab_flash", sizeof(s_worker_stack) / sizeof(StackType_t),
                                             nullptr, 5, s_worker_stack, &s_worker_tcb, tskNO_AFFINITY);
}
void flash_call(const std::function<void()> &fn)
{
    if (!s_worker || xTaskGetCurrentTaskHandle() == s_worker) { fn(); return; }   /* nested or pre-init: inline */
    xSemaphoreTake(s_call_mx, portMAX_DELAY);
    Job j = {call_tramp, const_cast<std::function<void()> *>(&fn), s_call_done};
    xQueueSend(s_jobq, &j, portMAX_DELAY);
    xSemaphoreTake(s_call_done, portMAX_DELAY);
    xSemaphoreGive(s_call_mx);
}
bool flash_post(void (*fn)(void *), void *arg)
{
    if (!s_worker) { return false; }
    Job j = {fn, arg, nullptr};
    return xQueueSend(s_jobq, &j, 0) == pdTRUE;
}

/* ------------------------------------------------------------------ nvs_ext (launcher only) */
static bool ext_init()
{
    static bool done = false, ok = false;
    if (done) { return ok; }
    esp_err_t err = nvs_flash_init_partition(kExtPart);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_UTILS_LOGW("nvs_ext needs format: erasing ONLY nvs_ext");
        nvs_flash_erase_partition(kExtPart);
        err = nvs_flash_init_partition(kExtPart);
    }
    done = true; ok = (err == ESP_OK);
    return ok;
}
static int32_t ext_get_i32(const char *key, int32_t def)
{
    int32_t v = def;
    flash_call([&] {
        if (!ext_init()) { return; }
        nvs_handle_t h;
        if (nvs_open_from_partition(kExtPart, kExtNs, NVS_READONLY, &h) == ESP_OK) { nvs_get_i32(h, key, &v); nvs_close(h); }
    });
    return v;
}
/* true only when the value was committed to nvs_ext; every failure is logged (SWE review item 5) */
static bool ext_set_i32(const char *key, int32_t v)
{
    bool ok = false;
    flash_call([&] {
        if (!ext_init()) { ESP_UTILS_LOGW("nvs_ext not available, '%s' not saved", key); return; }
        nvs_handle_t h;
        esp_err_t e = nvs_open_from_partition(kExtPart, kExtNs, NVS_READWRITE, &h);
        if (e != ESP_OK) { ESP_UTILS_LOGW("nvs_ext open failed (%s), '%s' not saved", esp_err_to_name(e), key); return; }
        e = nvs_set_i32(h, key, v);
        if (e == ESP_OK) { e = nvs_commit(h); }
        nvs_close(h);
        if (e != ESP_OK) { ESP_UTILS_LOGW("nvs_ext write failed (%s), '%s' not saved", esp_err_to_name(e), key); return; }
        ok = true;
    });
    return ok;
}

/* ------------------------------------------------------------------ shared "nvs" (xiaozhi) */
static bool s_nvs_ok = false;
bool nvs_ok() { return s_nvs_ok; }

static void nvs_shared_init()
{
    esp_err_t err = ESP_FAIL;
    flash_call([&] { err = nvs_flash_init(); });   /* default partition "nvs" */
    if (err != ESP_OK) {
        /* Never erase: that would wipe xiaozhi's activation and settings. */
        ESP_UTILS_LOGE("shared nvs unavailable (%s): Wi-Fi saving disabled, nothing erased", esp_err_to_name(err));
        s_nvs_ok = false;
        return;
    }
    s_nvs_ok = true;
}

struct XzEntry { std::string ssid, password; uint8_t channel; };
static std::string xz_key(const char *prefix, int i) { return i <= 0 ? std::string(prefix) : std::string(prefix) + std::to_string(i); }

/* Mirror of SsidManager::LoadFromNvs */
static std::vector<XzEntry> xz_load_raw()
{
    std::vector<XzEntry> list;
    if (!s_nvs_ok) { return list; }
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) { return list; }
    for (int i = 0; i < kMaxSsid; i++) {
        char ssid[33]; char pass[65]; size_t len = sizeof(ssid);
        if (nvs_get_str(h, xz_key("ssid", i).c_str(), ssid, &len) != ESP_OK) { continue; }
        len = sizeof(pass);
        if (nvs_get_str(h, xz_key("password", i).c_str(), pass, &len) != ESP_OK) { continue; }
        uint8_t ch = 0; nvs_get_u8(h, xz_key("channel", i).c_str(), &ch);
        list.push_back({ssid, pass, ch});
        memset(pass, 0, sizeof(pass));
    }
    nvs_close(h);
    return list;
}
/* Mirror of SsidManager::SaveToNvs: touches only ssid*, password*, channel* */
static bool xz_save_raw(const std::vector<XzEntry> &list)
{
    if (!s_nvs_ok) { return false; }
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) { return false; }
    esp_err_t err = ESP_OK;
    for (int i = 0; i < kMaxSsid && err == ESP_OK; i++) {
        auto ks = xz_key("ssid", i), kp = xz_key("password", i), kc = xz_key("channel", i);
        if (i < (int)list.size()) {      /* unchanged values are not rewritten by NVS */
            err = nvs_set_str(h, ks.c_str(), list[i].ssid.c_str());
            if (err == ESP_OK) { err = nvs_set_str(h, kp.c_str(), list[i].password.c_str()); }
            if (err == ESP_OK) { err = nvs_set_u8(h, kc.c_str(), list[i].channel); }
            if (err != ESP_OK) {         /* never leave a mismatched ssidN/passwordN pair (B2 #3) */
                nvs_erase_key(h, ks.c_str()); nvs_erase_key(h, kp.c_str()); nvs_erase_key(h, kc.c_str());
            }
        } else {
            for (const auto &k : {ks, kp, kc}) {
                esp_err_t e = nvs_erase_key(h, k.c_str());
                if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) { err = e; }
            }
        }
    }
    if (err == ESP_OK) { err = nvs_commit(h); }
    else { ESP_UTILS_LOGE("shared wifi list write failed (%s): stopped; earlier slots already written, failed slot erased", esp_err_to_name(err)); }
    nvs_close(h);
    return err == ESP_OK;
}
static std::vector<XzEntry> xz_load() { std::vector<XzEntry> r; flash_call([&] { r = xz_load_raw(); }); return r; }

/* Headroom for xiaozhi (COUNCIL-B1 #4): the 16 KB "nvs" is shared with its activation/settings. Refuse to add a NEW
 * network unless plenty of free entries remain; overwriting an existing one is always allowed. */
static constexpr size_t kMinFreeEntries = 64;   /* COUNCIL-B2 #3: covers a full 10-entry shift */
static bool shared_nvs_has_room()
{
    nvs_stats_t st = {};
    if (nvs_get_stats(nullptr, &st) != ESP_OK) { return false; }
    return st.free_entries >= kMinFreeEntries;
}
/* Mirror of SsidManager::AddSsid */
static bool xz_add(const char *ssid, const char *password, uint8_t channel)
{
    bool ok = false;
    flash_call([&] {                     /* whole read-modify-write on the flash worker */
        auto list = xz_load_raw();
        for (auto &it : list) {
            if (it.ssid == ssid) {
                it.password = password;
                if (channel != 0) { it.channel = channel; }
                ok = xz_save_raw(list);
                return;
            }
        }
        if (!shared_nvs_has_room()) {
            ESP_UTILS_LOGW("shared nvs nearly full: new network not saved (xiaozhi keeps its space)");
            return;
        }
        if ((int)list.size() >= kMaxSsid) { list.pop_back(); }
        list.insert(list.begin(), {ssid, password, channel});
        ok = xz_save_raw(list);
    });
    return ok;
}

/* ------------------------------------------------------------------ Wi-Fi */
static SemaphoreHandle_t s_mx;
static volatile WifiState s_state = WifiState::OFF;
static volatile bool s_scanning = false;
static volatile bool s_enabled = false;
static volatile bool s_autoconnect = false;
static volatile uint32_t s_scan_gen = 0;
static std::vector<ApInfo> s_aps;
static char s_cur_ssid[33];
static char s_pending_ssid[33];
static char s_pending_pass[65];
static volatile bool s_pending_save = false;
static int s_retries = 0;
static int s_fail_id = -1; static char s_fail_arg[40];   /* failure text is chosen at read time, in the UI language */
static bool s_last_user = false;           /* the last attempt came from Ajustes (do not auto-retry over it) */
static int s_hidden_try = 0;               /* round-robin over saved networks not seen in the scan (hidden SSIDs) */
static esp_timer_handle_t s_retry_tm = nullptr;
static int s_retry_s = 30;
static char s_ip[16];
static volatile bool s_synced = false;
static volatile bool s_manual_disc = false;   /* our own esp_wifi_disconnect() is pending */
static bool s_save_failed = false;
static bool s_sntp_started = false;
static esp_netif_t *s_netif = nullptr;

struct Lock { Lock() { xSemaphoreTake(s_mx, portMAX_DELAY); } ~Lock() { xSemaphoreGive(s_mx); } };

bool wifi_enabled() { return s_enabled; }
WifiState wifi_state()
{
    WifiState s = s_state;
    if (s_scanning && (s == WifiState::IDLE || s == WifiState::FAILED)) { return WifiState::SCANNING; }
    return s;
}
void wifi_fail_reason(char *out, size_t len)
{
    Lock l;
    if (s_fail_id < 0) { out[0] = 0; return; }
    if (s_fail_id == T_FAIL_START) { snprintf(out, len, tr(s_fail_id), s_fail_arg); }
    else if (s_fail_id == T_FAIL_CODE) { snprintf(out, len, tr(s_fail_id), atoi(s_fail_arg)); }
    else { snprintf(out, len, "%s", tr(s_fail_id)); }
}
static void set_fail(int id, const char *arg = "") { Lock l; s_fail_id = id; strlcpy(s_fail_arg, arg, sizeof s_fail_arg); }
bool wifi_save_failed() { return s_save_failed; }
uint32_t wifi_scan_generation() { return s_scan_gen; }
bool time_synced() { return s_synced; }
int32_t ext_int(const char *key, int32_t def) { return ext_get_i32(key, def); }
bool ext_set_int(const char *key, int32_t v) { return ext_set_i32(key, v); }
void set_time_synced_for_test() { s_synced = true; }

bool wifi_connected_ssid(char *out, size_t len)
{
    if (s_state != WifiState::CONNECTED) { return false; }
    Lock l; strlcpy(out, s_cur_ssid, len); return true;
}
int wifi_rssi()
{
    wifi_ap_record_t ap = {};
    if (s_state == WifiState::CONNECTED && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) { return ap.rssi; }
    return -127;
}
bool wifi_ip(char *out, size_t len)
{
    if (s_state != WifiState::CONNECTED) { return false; }
    Lock l; strlcpy(out, s_ip, len); return true;
}


/* ------------------------------------------------------------------ location + weather (voice-wx) */
/* Before 0.4.2 the timezone was fixed to America/Lima (UTC-5) and nothing set the weather (the lock never showed it).
 * Now: IP geolocation (ipwho.is, HTTPS, no key) for coordinates and UTC offset; if it fails, Arequipa (America/Lima).
 * Weather: Open-Meteo current temperature + WMO code, every 30 min. No GPS. The city is shown in Acerca de, never logged. */
static constexpr double kFallbackLat = -16.3989, kFallbackLon = -71.5350;   /* Arequipa */
static constexpr int kFallbackOffset = -5 * 3600;                          /* America/Lima, no DST */
static volatile int s_wx_kind = 0, s_wx_temp = 0; static volatile bool s_wx_ok = false;
static char s_city[32]; static bool s_loc_ip = false;   /* city only from IP geolocation; shown in Acerca de, never logged */
static volatile int s_tz_offset = kFallbackOffset; static volatile bool s_tz_pending = false;
static bool s_net_task = false;

bool weather(int &kind, int &temp_c) { if (!s_wx_ok) { return false; } kind = s_wx_kind; temp_c = s_wx_temp; return true; }
const char *location_text()
{
    static char b[56];   /* no Lock: the mutex only exists once Wi-Fi is up; a torn city name is cosmetic and heals on the next paint */
    if (s_loc_ip) { snprintf(b, sizeof b, tr(T_LOC_IP), s_city); } else { snprintf(b, sizeof b, "%s", tr(T_LOC_DEFAULT)); }
    return b;
}
void set_weather_for_test(int kind, int temp_c) { s_wx_kind = kind; s_wx_temp = temp_c; s_wx_ok = true; }

static int http_get(const char *url, char *buf, int cap)
{
    esp_http_client_config_t c = {};
    c.url = url; c.timeout_ms = 8000; c.crt_bundle_attach = esp_crt_bundle_attach; c.buffer_size = 1536;
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) { return -1; }
    int got = -1;
    if (esp_http_client_open(h, 0) == ESP_OK && esp_http_client_fetch_headers(h) >= 0 && esp_http_client_get_status_code(h) == 200) {
        got = 0; int r;
        while (got < cap - 1 && (r = esp_http_client_read(h, buf + got, cap - 1 - got)) > 0) { got += r; }
        buf[got] = 0;
    }
    esp_http_client_cleanup(h);
    return got;
}
static void apply_tz(int off)   /* POSIX TZ: name, then the offset with the sign inverted (UTC-5 -> "<-05>5") */
{
    char tz[32]; const int a = off < 0 ? -off : off, h = a / 3600, m = (a % 3600) / 60;
    const char *ps = off > 0 ? "-" : "";
    if (m) { snprintf(tz, sizeof tz, "<%c%02d%02d>%s%d:%02d", off < 0 ? '-' : '+', h, m, ps, h, m); }
    else { snprintf(tz, sizeof tz, "<%c%02d>%s%d", off < 0 ? '-' : '+', h, ps, h); }
    setenv("TZ", tz, 1); tzset();
    ESP_UTILS_LOGI("timezone %s", tz);
}
static int wmo_kind(int code) { return code <= 1 ? 1 /* AB_WX_SUN */ : 2 /* AB_WX_PARTLY: cloud, fog, rain (one icon for now) */; }

static void net_task(void *)
{
    char *buf = static_cast<char *>(heap_caps_malloc(2048, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    double lat = kFallbackLat, lon = kFallbackLon;
    int64_t next_geo = 0, next_wx = 0;
    for (;;) {
        if (s_state != WifiState::CONNECTED || !buf) { vTaskDelay(pdMS_TO_TICKS(5000)); continue; }
        int64_t now = esp_timer_get_time() / 1000000;
        if (now >= next_geo) {
            bool ok = false;
            if (http_get("https://ipwho.is/?fields=success,city,latitude,longitude,timezone", buf, 2048) > 0) {
                cJSON *r = cJSON_Parse(buf);
                cJSON *suc = cJSON_GetObjectItem(r, "success"), *la = cJSON_GetObjectItem(r, "latitude"), *lo = cJSON_GetObjectItem(r, "longitude");
                cJSON *city = cJSON_GetObjectItem(r, "city"), *tz = cJSON_GetObjectItem(r, "timezone");
                cJSON *off = tz ? cJSON_GetObjectItem(tz, "offset") : nullptr;
                if (cJSON_IsTrue(suc) && cJSON_IsNumber(la) && cJSON_IsNumber(lo)) {
                    lat = la->valuedouble; lon = lo->valuedouble; ok = true;
                    { Lock l; snprintf(s_city, sizeof s_city, "%.30s", cJSON_IsString(city) ? city->valuestring : "?"); s_loc_ip = true; }
                    if (cJSON_IsNumber(off) && off->valueint > -14 * 3600 && off->valueint < 15 * 3600) { s_tz_offset = off->valueint; s_tz_pending = true; }
                }
                cJSON_Delete(r);
            }
            ESP_UTILS_LOGI("location: %s", ok ? "from IP geolocation" : "IP geolocation failed, Arequipa fallback");
            if (!ok) { lat = kFallbackLat; lon = kFallbackLon; { Lock l; s_loc_ip = false; } }
            next_geo = now + (ok ? 6 * 3600 : 600);
            next_wx = 0;
        }
        if (now >= next_wx) {
            snprintf(buf, 2048, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code&timezone=auto", lat, lon);
            char url[180]; strlcpy(url, buf, sizeof url);
            bool ok = false;
            if (http_get(url, buf, 2048) > 0) {
                cJSON *r = cJSON_Parse(buf), *cur = cJSON_GetObjectItem(r, "current");
                cJSON *t = cur ? cJSON_GetObjectItem(cur, "temperature_2m") : nullptr, *c = cur ? cJSON_GetObjectItem(cur, "weather_code") : nullptr;
                if (cJSON_IsNumber(t) && cJSON_IsNumber(c)) {
                    s_wx_temp = (int)(t->valuedouble + (t->valuedouble < 0 ? -0.5 : 0.5)); s_wx_kind = wmo_kind(c->valueint); s_wx_ok = true; ok = true;
                    ESP_UTILS_LOGI("weather: %d C, code %d", s_wx_temp, c->valueint);
                }
                cJSON_Delete(r);
            }
            next_wx = now + (ok ? 1800 : 300);
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
static void start_net_task()
{
    if (s_net_task) { return; }
    s_net_task = xTaskCreatePinnedToCoreWithCaps(net_task, "ab_net", 6144, nullptr, 3, nullptr, 0, MALLOC_CAP_SPIRAM) == pdPASS;
}

static void sntp_cb(struct timeval *) { s_synced = true; }
static void start_sntp()
{
    if (s_sntp_started) { return; }
    s_sntp_started = true;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.google.com");
    sntp_set_time_sync_notification_cb(sntp_cb);
    esp_sntp_init();
}

static const char *reason_name(int r)
{
    switch (r) {
    case WIFI_REASON_AUTH_EXPIRE: return "auth expire";
    case WIFI_REASON_AUTH_FAIL: return "auth fail";
    case WIFI_REASON_ASSOC_EXPIRE: return "assoc expire";
    case WIFI_REASON_ASSOC_LEAVE: return "assoc leave";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: return "4-way handshake timeout (password?)";
    case WIFI_REASON_HANDSHAKE_TIMEOUT: return "handshake timeout";
    case WIFI_REASON_BEACON_TIMEOUT: return "beacon timeout (signal)";
    case WIFI_REASON_NO_AP_FOUND: return "no AP found (5 GHz only? asleep?)";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY: return "no AP with compatible security";
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return "no AP above auth threshold";
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return "no AP above rssi threshold";
    case WIFI_REASON_CONNECTION_FAIL: return "connection fail";
    case WIFI_REASON_SA_QUERY_TIMEOUT: return "SA query timeout (PMF)";
    default: return "other";
    }
}
bool wifi_scan_start();
/* Slow background retry for saved networks (phone hotspots sleep until their screen is opened): 30 s, 60 s, 120 s, ... 5 min. */
static void schedule_retry()
{
    if (s_last_user || !s_enabled) { return; }
    if (!s_retry_tm) {
        esp_timer_create_args_t a = {};
        a.callback = [](void *) {
            if (s_enabled && (s_state == WifiState::IDLE || s_state == WifiState::FAILED) && !s_scanning) {
                ESP_UTILS_LOGI("Wi-Fi: background retry");
                s_autoconnect = true; wifi_scan_start();
            }
        };
        a.name = "wifi_retry";
        if (esp_timer_create(&a, &s_retry_tm) != ESP_OK) { return; }
    }
    esp_timer_stop(s_retry_tm);
    esp_timer_start_once(s_retry_tm, (uint64_t)s_retry_s * 1000000ULL);
    ESP_UTILS_LOGI("Wi-Fi: next retry in %d s", s_retry_s);
    s_retry_s = s_retry_s * 2 > 300 ? 300 : s_retry_s * 2;
}

static bool begin_connect(const char *ssid, const char *password, bool save)
{
    wifi_config_t cfg = {};
    strlcpy(reinterpret_cast<char *>(cfg.sta.ssid), ssid, sizeof(cfg.sta.ssid));
    if (password) { strlcpy(reinterpret_cast<char *>(cfg.sta.password), password, sizeof(cfg.sta.password)); }
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    cfg.sta.threshold.rssi = -127;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;   /* WPA3 hotspots (Android 13+) often need hash-to-element */
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    {
        Lock l;
        strlcpy(s_pending_ssid, ssid, sizeof(s_pending_ssid));
        memset(s_pending_pass, 0, sizeof(s_pending_pass));
        if (password) { strlcpy(s_pending_pass, password, sizeof(s_pending_pass)); }
        s_pending_save = save;
        s_fail_id = -1;
        s_last_user = save;
    }
    s_retries = 0;
    s_save_failed = false;
    if (s_scanning) { esp_wifi_scan_stop(); s_scanning = false; }   /* connect fails while a scan runs */
    WifiState prev = s_state;
    s_state = WifiState::CONNECTING;
    s_manual_disc = (prev == WifiState::CONNECTED);   /* only an associated STA emits our ASSOC_LEAVE */
    if (esp_wifi_disconnect() != ESP_OK) { s_manual_disc = false; }
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    memset(&cfg, 0, sizeof(cfg));
    if (err == ESP_OK) { err = esp_wifi_connect(); }
    if (err != ESP_OK) {
        set_fail(T_FAIL_START, esp_err_to_name(err));
        s_manual_disc = false;
        s_state = WifiState::FAILED;
        return false;
    }
    return true;
}

static void autoconnect_from_scan()
{
    s_autoconnect = false;
    auto saved = xz_load();
    for (const auto &e : saved) {
        bool seen = false;
        { Lock l; for (const auto &ap : s_aps) { if (e.ssid == ap.ssid) { seen = true; break; } } }
        if (seen) { ESP_UTILS_LOGI("Wi-Fi: autoconnect to a saved network seen in the scan"); begin_connect(e.ssid.c_str(), e.password.c_str(), false); return; }
    }
    if (!saved.empty()) {   /* none seen: it may be hidden (or asleep, like a phone hotspot); a directed probe finds hidden SSIDs */
        const auto &e = saved[s_hidden_try++ % saved.size()];
        ESP_UTILS_LOGI("Wi-Fi: no saved network in the scan, directed probe for saved #%d of %d", (s_hidden_try - 1) % (int)saved.size() + 1, (int)saved.size());
        begin_connect(e.ssid.c_str(), e.password.c_str(), false);
        return;
    }
    if (s_state == WifiState::OFF || s_state == WifiState::SCANNING) { s_state = WifiState::IDLE; }
}

static void on_scan_done()
{
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    if (n > 24) { n = 24; }
    std::vector<wifi_ap_record_t> rec(n);
    if (n) { esp_wifi_scan_get_ap_records(&n, rec.data()); } else { esp_wifi_clear_ap_list(); }
    auto saved = xz_load();
    std::vector<ApInfo> aps;
    for (int i = 0; i < n; i++) {
        const char *ss = reinterpret_cast<const char *>(rec[i].ssid);
        if (!ss[0]) { continue; }
        auto it = std::find_if(aps.begin(), aps.end(), [&](const ApInfo &a) { return strcmp(a.ssid, ss) == 0; });
        if (it != aps.end()) { if (rec[i].rssi > it->rssi) { it->rssi = rec[i].rssi; } continue; }
        ApInfo a = {};
        strlcpy(a.ssid, ss, sizeof(a.ssid));
        memcpy(a.bssid, rec[i].bssid, 6);
        a.rssi = rec[i].rssi; a.channel = rec[i].primary; a.secure = rec[i].authmode != WIFI_AUTH_OPEN;
        a.saved = std::any_of(saved.begin(), saved.end(), [&](const XzEntry &e) { return e.ssid == ss; });
        aps.push_back(a);
    }
    std::sort(aps.begin(), aps.end(), [](const ApInfo &a, const ApInfo &b) { return a.rssi > b.rssi; });
    {   /* diagnostics without names: how many APs, and the best saved one (rssi, channel, security) */
        int best = -1;
        for (int i = 0; i < n; i++) {
            const char *ss = reinterpret_cast<const char *>(rec[i].ssid);
            bool sv = std::any_of(saved.begin(), saved.end(), [&](const XzEntry &e) { return e.ssid == ss; });
            if (sv && (best < 0 || rec[i].rssi > rec[best].rssi)) { best = i; }
        }
        int hidden = 0; for (int i = 0; i < n; i++) { if (!rec[i].ssid[0]) { hidden++; } }
        if (best >= 0) { ESP_UTILS_LOGI("Wi-Fi scan: %d APs (%d hidden), saved network seen: rssi %d ch %d auth %d", n, hidden, rec[best].rssi, rec[best].primary, (int)rec[best].authmode); }
        else { ESP_UTILS_LOGI("Wi-Fi scan: %d APs (%d hidden), no saved network seen (%d saved)", n, hidden, (int)saved.size()); }
    }
    { Lock l; s_aps.swap(aps); }
    s_scanning = false;
    s_scan_gen = s_scan_gen + 1u;
    if (s_autoconnect && s_state != WifiState::CONNECTING && s_state != WifiState::CONNECTED) { autoconnect_from_scan(); }
}

static void on_event(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START: {
            esp_wifi_set_max_tx_power(80);   /* 20 dBm (units of 0.25 dBm), the PHY maximum on the S3 */
            int8_t p = 0; esp_wifi_get_max_tx_power(&p);
            ESP_UTILS_LOGI("Wi-Fi: max TX power %d.%02d dBm", p / 4, (p % 4) * 25);
        }
            s_state = WifiState::IDLE;
            s_autoconnect = true;
            wifi_scan_start();
            break;
        case WIFI_EVENT_SCAN_DONE:
            on_scan_done();
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
#ifdef AB_PATIO_FEED
            ab_patio_feed_on_net(false);
#endif
            auto *d = static_cast<wifi_event_sta_disconnected_t *>(data);
            ESP_UTILS_LOGW("Wi-Fi: disconnected, reason %d (%s), rssi %d, state %d, try %d", d->reason, reason_name(d->reason), d->rssi, (int)s_state, s_retries);
            if (!s_enabled) { break; }
            if (d->reason == WIFI_REASON_ASSOC_LEAVE && s_manual_disc) { s_manual_disc = false; break; }   /* ours */
            if (s_state == WifiState::IDLE || s_state == WifiState::OFF) { s_manual_disc = false; break; }
            if (s_state == WifiState::CONNECTING) {
                if (++s_retries < 3) { esp_wifi_connect(); break; }
                switch (d->reason) {
                case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
                case WIFI_REASON_HANDSHAKE_TIMEOUT:
                case WIFI_REASON_AUTH_FAIL:
                    set_fail(T_FAIL_PASSWORD); break;
                case WIFI_REASON_NO_AP_FOUND:
                    set_fail(T_FAIL_NOT_FOUND); break;
                case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
                    set_fail(T_FAIL_SECURITY); break;
                case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
                case WIFI_REASON_BEACON_TIMEOUT:
                case WIFI_REASON_ASSOC_EXPIRE:
                    set_fail(T_FAIL_WEAK); break;
                default:
                    { char n[12]; snprintf(n, sizeof n, "%d", (int)d->reason); set_fail(T_FAIL_CODE, n); } break;
                }
                { Lock l; memset(s_pending_pass, 0, sizeof(s_pending_pass)); s_pending_save = false; }
                s_state = WifiState::FAILED;
                schedule_retry();
            } else if (s_state == WifiState::CONNECTED) {
                s_state = WifiState::CONNECTING;          /* lost link: reconnect to the same AP */
                s_retries = 0;
                esp_wifi_connect();
            }
            break;
        }
        default: break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto *e = static_cast<ip_event_got_ip_t *>(data);
        wifi_ap_record_t ap = {};
        esp_wifi_sta_get_ap_info(&ap);
        bool save; char ss[33]; char pw[65];
        {
            Lock l;
            snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
            strlcpy(s_cur_ssid, reinterpret_cast<const char *>(ap.ssid), sizeof(s_cur_ssid));
            save = s_pending_save && strcmp(s_pending_ssid, s_cur_ssid) == 0;
            strlcpy(ss, s_pending_ssid, sizeof(ss)); strlcpy(pw, s_pending_pass, sizeof(pw));
            memset(s_pending_pass, 0, sizeof(s_pending_pass)); s_pending_save = false;
        }
        s_manual_disc = false;
        if (save) { s_save_failed = !xz_add(ss, pw, ap.primary); }   /* same list xiaozhi reads at its next boot */
        memset(pw, 0, sizeof(pw));
        s_last_user = false;
        s_state = WifiState::CONNECTED;
#ifdef AB_PATIO_FEED
        ab_patio_feed_on_net(true);
#endif
        s_retry_s = 30; s_hidden_try = 0;
        ESP_UTILS_LOGI("Wi-Fi connected, IP obtained (rssi %d, ch %d, auth %d)", ap.rssi, ap.primary, (int)ap.authmode);
        start_sntp();
        start_net_task();
    }
}

bool wifi_scan_start()
{
    if (!s_enabled || s_scanning || s_state == WifiState::CONNECTING) { return false; }
    wifi_scan_config_t sc = {};
    sc.show_hidden = false;
    if (esp_wifi_scan_start(&sc, false) != ESP_OK) { return false; }
    s_scanning = true;
    return true;
}

int wifi_scan_results(ApInfo *out, int max)
{
    Lock l;
    int n = std::min<int>(max, s_aps.size());
    for (int i = 0; i < n; i++) { out[i] = s_aps[i]; }
    return n;
}

bool wifi_connect(const char *ssid, const char *password)
{
    if (!s_enabled || !ssid || !ssid[0]) { return false; }
    return begin_connect(ssid, password ? password : "", true);
}

bool wifi_connect_saved(const char *ssid)
{
    if (!s_enabled) { return false; }
    for (const auto &e : xz_load()) {
        if (e.ssid == ssid) { return begin_connect(e.ssid.c_str(), e.password.c_str(), false); }
    }
    return false;
}

int wifi_saved(SavedAp *out, int max)
{
    auto list = xz_load();
    int n = std::min<int>(max, list.size());
    for (int i = 0; i < n; i++) { strlcpy(out[i].ssid, list[i].ssid.c_str(), sizeof(out[i].ssid)); out[i].channel = list[i].channel; }
    return n;
}

bool wifi_forget(const char *ssid)
{
    bool found = false, ok = false;
    flash_call([&] {
        auto list = xz_load_raw();
        auto it = std::find_if(list.begin(), list.end(), [&](const XzEntry &e) { return e.ssid == ssid; });
        if (it == list.end()) { return; }
        found = true;
        list.erase(it);   /* SsidManager::RemoveSsid semantics: remaining entries shift up */
        ok = xz_save_raw(list);
    });
    if (!found) { return false; }
    char cur[33];
    if (wifi_connected_ssid(cur, sizeof(cur)) && strcmp(cur, ssid) == 0) {
        s_state = WifiState::IDLE;
        s_manual_disc = true;
        esp_wifi_disconnect();
    }
    { Lock l; for (auto &a : s_aps) { if (strcmp(a.ssid, ssid) == 0) { a.saved = false; } } }
    return ok;
}

void wifi_set_enabled(bool en)
{
    if (en == s_enabled) { return; }
    s_enabled = en;
    ext_set_i32("wifi_en", en ? 1 : 0);
    if (en) {
        esp_wifi_start();                 /* STA_START -> scan -> autoconnect */
    } else {
        s_state = WifiState::OFF;
        s_scanning = false;
        s_manual_disc = false;
        esp_wifi_stop();
        Lock l; s_aps.clear();
    }
}

static void wifi_init()
{
    s_mx = xSemaphoreCreateMutex();
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) { ESP_UTILS_LOGE("netif init: %s", esp_err_to_name(err)); return; }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) { ESP_UTILS_LOGE("event loop: %s", esp_err_to_name(err)); return; }
    s_netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_netif, "ai-buddy-launcher");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;                   /* esp_wifi never touches the shared "nvs" */
    if ((err = esp_wifi_init(&cfg)) != ESP_OK) { ESP_UTILS_LOGE("wifi init: %s", esp_err_to_name(err)); return; }
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
    s_enabled = ext_get_i32("wifi_en", 1) != 0;
    if (s_enabled) { esp_wifi_start(); }
}

/* ------------------------------------------------------------------ battery (AXP2101, read-only) */
static i2c_master_dev_handle_t s_pmu = nullptr;
static bool pmu_read(uint8_t reg, uint8_t &val)
{
    if (!s_pmu) { return false; }
    return i2c_master_transmit_receive(s_pmu, &reg, 1, &val, 1, 50) == ESP_OK;
}
bool battery(int &percent, bool &charging)
{
    uint8_t st1 = 0, st2 = 0, pct = 0;
    if (!pmu_read(0x00, st1) || !(st1 & 0x08)) { return false; }    /* bit3: battery present */
    if (!pmu_read(0xA4, pct) || pct > 100) { return false; }        /* fuel gauge percentage */
    pmu_read(0x01, st2);
    charging = ((st2 >> 5) & 0x03) == 0x01;
    percent = pct;
    return true;
}
#ifdef AB_QEMU
static bool s_sim_usb;
bool usb_present() { return s_sim_usb; }
#else
bool usb_present()
{
    uint8_t st1 = 0;
    return pmu_read(0x00, st1) && (st1 & 0x20) != 0;   /* AXP2101 COMM_STAT0 bit 5: VBUS good */
}
#endif
bool pmu_peek(uint8_t reg, uint8_t &val) { return pmu_read(reg, val); }   /* read-only, used by ab_sys_pmu_snapshot */
static void pmu_init()
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) { return; }
    if (i2c_master_probe(bus, 0x34, 50) != ESP_OK) { ESP_UTILS_LOGW("AXP2101 not found: battery hidden"); return; }
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = 0x34;
    dc.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &dc, &s_pmu) != ESP_OK) { s_pmu = nullptr; }
}

/* 0.5.9-b instrumentation: where does the free memory go (0.5.8 lost 286,892 B of PSRAM against 0.5.7)? One WARN line per probe so it is
 * visible at the default log level; the boot sequence calls it at fixed points and at 3, 10, 27 and 60 s. */
void mem_probe(const char *tag)
{
    ESP_UTILS_LOGW("AbMem %-14s t=%lld ms psram_free=%u psram_largest=%u internal_free=%u internal_min=%u internal_largest=%u", tag,
                   (long long)(esp_timer_get_time() / 1000), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                   (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                   (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

/* ------------------------------------------------------------------ brightness / volume */
int brightness() { int v = ext_get_i32("bright", 80); return std::clamp(v, 10, 100); }
void set_brightness(int pct)
{
    pct = std::clamp(pct, 10, 100);
#ifndef AB_QEMU
    bsp_display_brightness_set(pct);
#endif
    ext_set_i32("bright", pct);
}
/* RAM cache: the choice applies at once even if nvs_ext cannot be written */
static int s_lk_def = -1, s_clk_sec = -1, s_lk_aod = -1;
int lock_default() { if (s_lk_def < 0) { int v = ext_get_i32("lk_def", LOCK_FACE); s_lk_def = (v >= 0 && v < LOCK_COUNT) ? v : LOCK_FACE; } return s_lk_def; }
bool set_lock_default(int screen) { int v = (screen >= 0 && screen < LOCK_COUNT) ? screen : LOCK_FACE; s_lk_def = v; return ext_set_i32("lk_def", v); }
bool clock_seconds() { if (s_clk_sec < 0) { s_clk_sec = ext_get_i32("clk_sec", 0) != 0 ? 1 : 0; } return s_clk_sec != 0; }
bool set_clock_seconds(bool on) { int v = on ? 1 : 0; s_clk_sec = v; return ext_set_i32("clk_sec", v); }
bool lock_aod() { if (s_lk_aod < 0) { s_lk_aod = ext_get_i32("lk_aod", 0) != 0 ? 1 : 0; } return s_lk_aod != 0; }
/* Face style (Caras ring stop), key face_style: 0 v4 (own, default), 1 Grok Bot style, 2 Mascota propia, 3 + n = skin of roster pet n.
 * An older face_pet=1 (Ajustes switch of 0.4.6) reads as 2 until a style is chosen. */
static int s_face_style = -1;
int face_style()
{
    if (s_face_style < 0) {
        int v = ext_get_i32("face_style", -1);
        if (v < 0) { v = ext_get_i32("face_pet", 0) != 0 ? 2 : 0; }
        s_face_style = v;
    }
    return s_face_style;
}
bool set_face_style(int style) { if (style < 0) { style = 0; } s_face_style = style; return ext_set_i32("face_style", style); }
bool face_pet() { return face_style() == 2; }
bool set_face_pet(bool on) { return set_face_style(on ? 2 : 0); }
static const Accent kAccents[kAccentCount] = {   /* flow sheet v4 */
    {T_AC_LIME, 0x2EE6A6}, {T_AC_YELLOW, 0xFFD60A}, {T_AC_WHITE, 0xF5F5F7}, {T_AC_ARCTIC, 0x38BDF8}, {T_AC_LAVENDER, 0xA78BFA},
    {T_AC_FUCHSIA, 0xFF4D8D}, {T_AC_CORAL, 0xFF6B6B}, {T_AC_TANGERINE, 0xFF9F43}, {T_AC_NEON, 0xC6F432},
};
static int s_accent = -1;
const Accent &accent_info(int idx) { return kAccents[(idx >= 0 && idx < kAccentCount) ? idx : 0]; }
int accent_index() { if (s_accent < 0) { int v = ext_get_i32("accent", 0); s_accent = (v >= 0 && v < kAccentCount) ? v : 0; } return s_accent; }
uint32_t accent() { return kAccents[accent_index()].rgb; }
bool set_accent_index(int idx) { int v = (idx >= 0 && idx < kAccentCount) ? idx : 0; s_accent = v; return ext_set_i32("accent", v); }
static int s_gyro = -1;
bool gyro_enabled() { if (s_gyro < 0) { s_gyro = ext_get_i32("gyro", 1) != 0 ? 1 : 0; } return s_gyro != 0; }
bool set_gyro_enabled(bool on) { int v = on ? 1 : 0; s_gyro = v; return ext_set_i32("gyro", v); }
#if AB_V6_FLOW
static int s_gyro_nav = -1, s_gyro_tick = -1;
static int s_gyro_bias = 0, s_gyro_nse = -1;
bool gyro_nav() { if (s_gyro_nav < 0) { s_gyro_nav = ext_get_i32("gyro_nav", 1) != 0 ? 1 : 0; } return s_gyro_nav != 0; }
bool set_gyro_nav(bool on) { int v = on ? 1 : 0; s_gyro_nav = v; return ext_set_i32("gyro_nav", v); }
bool gyro_tick() { if (s_gyro_tick < 0) { s_gyro_tick = ext_get_i32("gyro_tick", 1) != 0 ? 1 : 0; } return s_gyro_tick != 0; }
bool set_gyro_tick(bool on) { int v = on ? 1 : 0; s_gyro_tick = v; return ext_set_i32("gyro_tick", v); }
float gyro_bias_dps() { if (s_gyro_nse < 0) { s_gyro_bias = (int)ext_get_i32("gyro_bias", 0); s_gyro_nse = (int)ext_get_i32("gyro_nse", 1500); } return s_gyro_bias / 1000.0f; }
float gyro_dead_dps()
{
    if (s_gyro_nse < 0) { (void)gyro_bias_dps(); }
    float n = s_gyro_nse / 1000.0f;
    if (n < 0.5f) { n = 0.5f; }
    float d = n * 3.0f;
    return d < 1.5f ? 1.5f : (d > 8.0f ? 8.0f : d);
}
bool set_gyro_cal(float bias_dps, float rms_dps)
{
    int b = (int)lroundf(bias_dps * 1000.0f), n = (int)lroundf(rms_dps * 1000.0f);
    if (n < 200) { n = 200; }
    s_gyro_bias = b; s_gyro_nse = n;
    bool ok = ext_set_i32("gyro_bias", b);
    ok = ext_set_i32("gyro_nse", n) && ok;
    return ok;
}
#endif
bool set_lock_aod(bool on) { int v = on ? 1 : 0; s_lk_aod = v; return ext_set_i32("lk_aod", v); }
int volume()
{
    int32_t v = 70;
    if (!s_nvs_ok) { return v; }
    flash_call([&] {
        nvs_handle_t h;
        if (nvs_open("audio", NVS_READONLY, &h) == ESP_OK) { nvs_get_i32(h, "output_volume", &v); nvs_close(h); }
    });
    return std::clamp<int>(v, 10, 100);   /* xiaozhi turns <= 0 into 10 */
}
bool sfx_on() { return ext_get_i32("sfx_on", 1) != 0; }
bool set_sfx_on(bool on) { ab_sfx_set_enabled(on); return ext_set_i32("sfx_on", on ? 1 : 0); }
bool set_volume(int pct)
{
    ab_xz_set_volume(pct);   /* 0.5.7: live, also for Música and the system sounds */
    if (!s_nvs_ok) { return false; }
    esp_err_t err = ESP_FAIL;
    flash_call([&] {
        nvs_handle_t h;
        if ((err = nvs_open("audio", NVS_READWRITE, &h)) != ESP_OK) { return; }
        err = nvs_set_i32(h, "output_volume", std::clamp(pct, 10, 100));   /* same key and type (i32) as xiaozhi */
        if (err == ESP_OK) { err = nvs_commit(h); }
        nvs_close(h);
    });
    return err == ESP_OK;
}

/* ------------------------------------------------------------------ status bar + BOOT button (LVGL task) */
static Phone *s_phone = nullptr;
static void status_timer_cb(lv_timer_t *)
{
    if (s_tz_pending) { s_tz_pending = false; apply_tz(s_tz_offset); }
    StatusBar *sb = s_phone->getDisplay().getStatusBar();
    if (!sb) { return; }
    StatusBar::WifiState ws = StatusBar::WifiState::DISCONNECTED;
    if (s_state == WifiState::CONNECTED) {
        int r = wifi_rssi();
        ws = r > -60 ? StatusBar::WifiState::SIGNAL_3 : (r > -72 ? StatusBar::WifiState::SIGNAL_2 : StatusBar::WifiState::SIGNAL_1);
    }
    sb->setWifiIconState(ws);
    static int tick = 0;
    if ((tick++ % 5) == 0) {
        int pct; bool chg;
        if (battery(pct, chg)) {
            sb->setBatteryPercent(chg, pct); batt::set(pct, chg);
            /* 0.5.8: low-battery sound, critical (plays over Música too): once under 15 %, once more under 5 %, re-armed above 20 % or on charge */
            static int armed = 2;   /* 2 = nothing played, 1 = 15 % played, 0 = 5 % played */
            if (chg || pct >= 20) { armed = 2; }
            else if (pct < 5 && armed > 0) { armed = 0; ab_sfx_play(AB_SFX_LOW_BATT); }
            else if (pct < 15 && armed > 1) { armed = 1; ab_sfx_play(AB_SFX_LOW_BATT); }
        }
#ifndef AB_QEMU
        else { batt::set(-1, false); }   /* no gauge: hide the indicator (the simulator keeps its fixed value) */
#endif
    }
}

void home_all()
{
    if (voice::active()) { voice::stop(); }
    power::close();
    music::hide();
    focus::hide();
    desk::hide();
    uso::hide();
    dice::hide();
    game::hide();
    calc::hide();
    radar::hide();
    mando::hide();   /* 0.6.1-c: swipe up / BOOT hold now also leaves Mando */
    alarm::hide();
    escuchar::hide();
    ring::hide_approve();
    if (lock::locked()) { lock::unlock(); }
    if (s_phone) { s_phone->sendNavigateEvent(systems::base::Manager::NavigateType::HOME); }
}

static void boot_btn_cb(lv_timer_t *)
{
    static int64_t down_at = 0;
    static bool down = false, long_sent = false, armed = false;
    bool pressed = gpio_get_level(kBootGpio) == 0;
    int64_t now = esp_timer_get_time();
    if (!armed) { armed = !pressed; return; }   /* held (or read low) since boot: ignore until a first release */
    if (pressed && !down) { down = true; long_sent = false; down_at = now; }
    else if (pressed && down && !long_sent && (now - down_at) / 1000 >= 800) {
        long_sent = true;   /* flow sheet v3: BOOT hold = Home from anywhere (also leaves the lock screen) */
        ESP_UTILS_LOGI("BOOT hold -> Home");
        home_all();
    }
    else if (!pressed && down) {
        down = false;
        int64_t ms = (now - down_at) / 1000;
        if (ms >= 30 && ms < 800) {   /* DECISIONS v4: on Home (Cara or the ring) BOOT short = talk to the Home agent */
            if (power::visible()) { ESP_UTILS_LOGI("BOOT short -> close power menu"); power::close(); }
            else if (voice::active()) { ESP_UTILS_LOGI("BOOT short -> voice tap"); voice::on_gesture(0, 0, 0); }
            else if (focus::visible()) { ESP_UTILS_LOGI("BOOT short -> focus pause/resume"); focus::on_boot(); }
            else if (music::visible()) { ESP_UTILS_LOGI("BOOT short -> music play/pause"); music::toggle(); }
            else if (escuchar::visible()) { ESP_UTILS_LOGI("BOOT short -> close escuchar UI"); escuchar::hide(); }
            else if (lock::locked()) { if (lock::screen() == LOCK_FACE) { ESP_UTILS_LOGI("BOOT short on Cara -> talk"); voice::start(voice::FROM_LOCK); } }
            else if (ring::approve_visible()) { ring::hide_approve(); }
#if AB_AGENT_OFFICE
            else if (ring::visible() && ring::office_xiaozhi()) { ESP_UTILS_LOGI("BOOT short on xiaozhi office -> talk"); voice::start(voice::FROM_RING); }
#endif
            else if (ring::visible() && ring::level() == 0) { ESP_UTILS_LOGI("BOOT short on Home -> talk"); voice::start(voice::FROM_RING); }
            else if (ring::visible()) { ring::home(); }
            else { ESP_UTILS_LOGI("BOOT short press -> Home"); s_phone->sendNavigateEvent(systems::base::Manager::NavigateType::HOME); }
        }
    }
}

static char s_xz_ver[80] = "no instalado";
const char *xiaozhi_version() { return s_xz_ver; }

void init_services()
{
    setenv("TZ", "<-05>5", 1);            /* America/Lima, no DST */
    tzset();
    worker_start();
    nvs_shared_init();
    if (s_nvs_ok) { flash_call([] { ab_xz_boot_load(); }); }   /* xiaozhi activation (uuid, websocket) from the shared nvs, read-only */
    flash_call([] {
        ext_init();
        const esp_partition_t *ota0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
        esp_app_desc_t d = {};
        if (ota0 && esp_ota_get_partition_description(ota0, &d) == ESP_OK) {
            snprintf(s_xz_ver, sizeof(s_xz_ver), "%.31s %.31s", d.project_name, d.version);
        }
    });
    /* 0.5.7: the saved volume and the system-sound switch apply from boot (before, Música and the system sounds used 70 %
     * until the first conversation copied Ajustes > Sonido into the voice module) */
    ab_xz_set_volume(volume());
    ab_sfx_set_enabled(sfx_on());
#ifdef AB_QEMU
    (void)&pmu_init; (void)&wifi_init;   /* QEMU has no display/PMU/Wi-Fi model */
#else
    bsp_display_brightness_set(brightness());
    pmu_init();
#if AB_V6_FLOW
    ab_imu_init();
#endif
    wifi_init();
#endif
    mem_probe("init_services");
}

void go_home()
{
    if (s_phone) { s_phone->sendNavigateEvent(systems::base::Manager::NavigateType::HOME); }
}

void attach_ui(Phone *phone)
{
    s_phone = phone;

    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << kBootGpio;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&io);
    lv_timer_create(boot_btn_cb, 25, nullptr);
    lv_timer_create(status_timer_cb, 2000, nullptr);
    mem_probe("attach_ui");
    static const uint32_t kProbeMs[] = {3000, 10000, 27000, 60000};   /* 27 s is where the 0.5.7 / 0.5.8 PSRAM numbers were read */
    for (uint32_t ms : kProbeMs) {
        lv_timer_t *pt = lv_timer_create([](lv_timer_t *t) { char b[16]; snprintf(b, sizeof b, "t+%us", (unsigned)(t->period / 1000)); mem_probe(b); }, ms, nullptr);
        lv_timer_set_repeat_count(pt, 1);
    }
    lv_timer_t *bt = lv_timer_create([](lv_timer_t *t) { (void)t; ab_sfx_play(AB_SFX_BOOT); }, 1200, nullptr);   /* 0.5.8: boot chime once the UI is up */
    lv_timer_set_repeat_count(bt, 1);
}

} // namespace ai_buddy::sys

extern "C" {

bool ab_sys_ext_get_str(const char *key, char *out, size_t out_sz)
{
    if (!key || !out || out_sz < 2) { return false; }
    out[0] = 0;
    bool ok = false;
    ai_buddy::sys::flash_call([&] {
        if (!ai_buddy::sys::ext_init()) { return; }
        nvs_handle_t h;
        if (nvs_open_from_partition(ai_buddy::sys::kExtPart, ai_buddy::sys::kExtNs, NVS_READONLY, &h) == ESP_OK) {
            size_t len = out_sz;
            if (nvs_get_str(h, key, out, &len) == ESP_OK) { ok = true; }
            nvs_close(h);
        }
    });
    return ok;
}

bool ab_sys_ext_set_str(const char *key, const char *val)
{
    if (!key || !val) { return false; }
    bool ok = false;
    ai_buddy::sys::flash_call([&] {
        if (!ai_buddy::sys::ext_init()) { return; }
        nvs_handle_t h;
        if (nvs_open_from_partition(ai_buddy::sys::kExtPart, ai_buddy::sys::kExtNs, NVS_READWRITE, &h) == ESP_OK) {
            esp_err_t e = nvs_set_str(h, key, val);
            if (e == ESP_OK) { e = nvs_commit(h); }
            nvs_close(h);
            ok = (e == ESP_OK);
        }
    });
    return ok;
}

bool ab_sys_ext_erase(const char *key)
{
    if (!key) { return false; }
    bool ok = false;
    ai_buddy::sys::flash_call([&] {
        if (!ai_buddy::sys::ext_init()) { return; }
        nvs_handle_t h;
        if (nvs_open_from_partition(ai_buddy::sys::kExtPart, ai_buddy::sys::kExtNs, NVS_READWRITE, &h) == ESP_OK) {
            esp_err_t e = nvs_erase_key(h, key);
            if (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) { nvs_commit(h); ok = true; }
            nvs_close(h);
        }
    });
    return ok;
}

void ab_sys_pmu_snapshot(uint8_t out[8])
{
    static const uint8_t regs[8] = {0x00, 0x01, 0x40, 0x41, 0x42, 0x48, 0x49, 0x4A};
    for (int i = 0; i < 8; i++) { uint8_t v = 0xFF; out[i] = ai_buddy::sys::pmu_peek(regs[i], v) ? v : 0xFF; }
}

bool ab_sys_battery(int *percent, bool *charging)
{
    int p = 0; bool c = false;
    if (!ai_buddy::sys::battery(p, c)) { return false; }
    if (percent) { *percent = p; }
    if (charging) { *charging = c; }
    return true;
}

bool ab_sys_wifi_connected(void)
{
    return ai_buddy::sys::wifi_state() == ai_buddy::sys::WifiState::CONNECTED;
}

bool ab_sys_time_synced(void)
{
    return ai_buddy::sys::time_synced();
}

void ab_sys_flash_call_c(void (*fn)(void *), void *arg)
{
    if (!fn) { return; }
    ai_buddy::sys::flash_call([&] { fn(arg); });
}

void ab_sys_set_face_style(int style) { ai_buddy::sys::set_face_style(style); }

} // extern "C"
