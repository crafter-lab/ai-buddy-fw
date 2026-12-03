# COUNCIL-B1-REPLY — Adversarial Review of `0.3.0-base` (Steps 1–4) & `xiaozhi 2.5.2-ab1`

- **Reviewer:** Antigravity (Orca tab `orca_session_id:a854160b-cd2a-4e2a-ac84-89b78476a9f6`)
- **Model used:** Gemini 4 Neon (High)
- **Date:** 2026-12-02
- **Verdict:** **DO NOT BUILD FINAL / DO NOT FLASH** — **5 BLOCKERS**, **5 MUST-FIX**, **2 NIT** (12 total).

---

## Blockers (must fix before Step 5 / flashing)

### 1. [BLOCKER] PSRAM LVGL task stack executes NVS & SPI flash ops directly → guaranteed `assert(esp_task_stack_is_sane_cache_disabled())` abort
- **Locations:**
  - `work/launcher-175c-q-min/main/main.cpp:65` (`lv_adapter_config.stack_in_psram = true`)
  - `work/launcher-175c-q-min/sdkconfig` (`CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y`, `# CONFIG_SPI_FLASH_AUTO_SUSPEND is not set`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:235, 303, 362, 381, 410, 415, 426, 435, 456`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:71-78, 100-137, 369-406, 467-491`
- **Problem:** In ESP-IDF v5.5.5 (`components/spi_flash/cache_utils.c:60-65, 125-127`), every SPI flash write/erase/read that disables cache calls `spi_flash_disable_interrupts_caches_and_other_cpu()`, which executes `assert(esp_task_stack_is_sane_cache_disabled())` → requires `esp_ptr_in_dram(sp)` (internal DRAM stack). `ai_buddy_apps.cpp:53` already uses a static internal-DRAM stack for `handoff_task` specifically to avoid this crash. Yet `SettingsApp` callbacks run on the **PSRAM LVGL stack** and directly invoke NVS/SPI flash writes & reads:
  - Toggle Wi-Fi (`ab_settings.cpp:235`) → `ext_set_i32("wifi_en", ...)` (`ab_system.cpp:406`).
  - Forget network (`ab_settings.cpp:381`) → `xz_save()` on shared `"nvs"` (`ab_system.cpp:392`).
  - Brightness release (`ab_settings.cpp:415`) → `ext_set_i32("bright", ...)` (`ab_system.cpp:472`).
  - Volume release (`ab_settings.cpp:435`) → `nvs_set_i32` + `nvs_commit` on shared `"nvs"` (`ab_system.cpp:487-488`).
  - About page (`ab_settings.cpp:456`) → `esp_ota_get_partition_description(ota0, &d)` (flash read via `esp_partition_read`).
  - Saved list / connect saved (`ab_settings.cpp:303, 362`) → `xz_load()` (`nvs_open`/`nvs_get_str`).
- **Fix:** Create a single internal-DRAM worker task (`xTaskCreateStatic` with ~4096 B static DRAM stack + FreeRTOS queue) for **all** NVS/flash operations (`ext_set_i32`, `xz_load`/`xz_save`/`xz_add`/`wifi_forget`, `set_volume`), and cache read-only snapshots in RAM (`s_cached_bright`, `s_cached_vol`, `s_cached_saved`, `s_cached_ota0_desc` populated from `app_main`'s internal DRAM stack during boot and refreshed by the worker on writes). Zero NVS or `esp_partition_*` calls may run on the LVGL task while `stack_in_psram = true`.

### 2. [BLOCKER] `LV_EVENT_ALL` on Brightness & Volume sliders → use-after-free crash on page exit + per-frame I2C/redraw storm
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:148` (`lv_obj_clean(_page)`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:392-395` (`slider_page`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:411-417` (`buildDisplay`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:431-438` (`buildSound`)
- **Problem:** `slider_page()` creates `*value_lbl` (`v`) at line 392 **before** creating slider `s` at line 395, and both sliders register callbacks with `LV_EVENT_ALL` passing `v` as `user_data`. When leaving Pantalla or Sonido (Back or app close), `lv_obj_clean(_page)` deletes children in creation order: `v` is freed **first**, then `LV_EVENT_DELETE` fires on `s`, and `s`'s `LV_EVENT_ALL` lambda calls `lv_label_set_text_fmt(v, "%d %%", val)` on the already-freed `v` → immediate heap corruption / LoadProhibited panic. Additionally, `LV_EVENT_ALL` fires on every `DRAW_MAIN`, `DRAW_POST`, `HIT_TEST`, and `GET_SELF_SIZE`, spamming `lv_label_set_text_fmt()` and `bsp_display_brightness_set()` on every frame.
- **Fix:** Guard the top of both lambdas with:
  ```cpp
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) { return; }
  ```
  (or register two separate callbacks explicitly for `LV_EVENT_VALUE_CHANGED` and `LV_EVENT_RELEASED`).

### 3. [BLOCKER] `sys_evt` task stack is 2,304 bytes while `on_event` executes C++ containers + `xz_load`/`xz_save` + NVS flash writes → stack overflow panic
- **Locations:**
  - `work/launcher-175c-q-min/sdkconfig` (`CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=2304`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:259-284` (`on_scan_done`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:324-342` (`IP_EVENT_STA_GOT_IP`)
- **Problem:** `on_event()` executes on the default ESP-IDF `sys_evt` task (only 2,304 bytes stack). On `IP_EVENT_STA_GOT_IP`, the stack simultaneously holds `wifi_ap_record_t` (~120 B), `ss[33]`, `pw[65]`, then enters `xz_add()` → `xz_load()` (another `ssid[33]` + `pass[65]` + `std::vector` + `std::string` + NVS read call chain) → `xz_save()` (3 `std::string` keys + `nvs_set_str`/`nvs_commit` + SPI flash write/erase call chain) + `ESP_UTILS_LOGI` (`vprintf`). `on_scan_done()` similarly stacks `std::vector<wifi_ap_record_t>`, `xz_load()`, `std::vector<ApInfo>`, and `std::sort`. This will blow the 2,304 B `sys_evt` stack on the first Wi-Fi scan or connect.
- **Fix:** Set `CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=4096` (or `5120`) in `sdkconfig.defaults`, **and** offload `xz_add`/`xz_load` out of `on_event()` to the internal-DRAM NVS worker from Blocker #1 so `sys_evt` never runs SPI flash writes.

### 4. [BLOCKER] Shared `"nvs"` (`0x9000`, 16 KB = 3 usable pages) partial-write corruption, space exhaustion (`ESP_ERROR_CHECK` / `nvs_flash_erase()` in xiaozhi), and RMW data race
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:119-137` (`xz_save`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:139-153` (`xz_add`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:337, 388-392` (unsynchronized RMW across `sys_evt` and LVGL)
  - Xiaozhi counterparts: `work/xiaozhi-175c-es-q/main/settings.cc:15, 42, 57`, `managed_components/78__esp-wifi-connect/ssid_manager.cc:68`
- **Problem:**
  1. `xz_save()` (`ab_system.cpp:127-134`) **never checks** the return values of `nvs_set_str`, `nvs_set_u8`, or `nvs_erase_key`, and unconditionally calls `nvs_commit(h)`. If `"nvs"` returns `ESP_ERR_NVS_NOT_ENOUGH_SPACE` mid-loop, `xz_save()` commits a corrupted/partial table (e.g., new `ssidN` paired with stale `passwordN`, or truncated entries).
  2. Partition `"nvs"` is only 16 KB (4 pages → 3 usable pages = ~11.9 KB usable) and is shared with xiaozhi's `wifi`, `audio`, `system`, `ota`, and activation namespaces. Allowing the launcher to fill up to `kMaxSsid = 10` full entries can leave insufficient free entries for xiaozhi; on next boot xiaozhi's `Settings::SetInt`/`SetString`/`~Settings` or `SsidManager::SaveToNvs` hits `ESP_ERROR_CHECK`, or `nvs_flash_init()` triggers `nvs_flash_erase()` wiping activation and all saved networks.
  3. `xz_load()` → mutate → `xz_save()` has **no mutex** between `sys_evt` (`ab_system.cpp:337`) and `wifi_forget()` (`ab_system.cpp:388-392`), allowing concurrent RMW to resurrect a forgotten network or lose a freshly connected one.
- **Fix:**
  - Serialize all `"nvs"` `"wifi"` read-modify-write operations inside the single internal-DRAM NVS worker (from Blocker #1).
  - Check every `nvs_set_*` return code in `xz_save()`; on any failure **abort without calling `nvs_commit(h)`** and return `false` so the UI surfaces the failure.
  - Before writing in `xz_save()` (for additions) or `set_volume()`, query `nvs_get_stats(NULL, &st)` and require headroom (e.g., `st.free_entries >= 40`) before adding new Wi-Fi entries; consider capping launcher-initiated additions (e.g., max 6 networks if `free_entries` is tight) so xiaozhi always has free pages/entries.

### 5. [BLOCKER] BOOT 3 s long press in `XIAOZHI-2.5.2-ab1.diff` calls `esp_restart()` while `GPIO0` is still held LOW → ESP32-S3 enters ROM USB Download Mode
- **Locations:**
  - `docs-council/XIAOZHI-2.5.2-ab1.diff:49-59, 69` (`main/boards/waveshare/esp32-s3-touch-amoled-1.75/esp32-s3-touch-amoled-1.75.cc`)
- **Problem:** `boot_button_.OnLongPress(...)` registers for `BUTTON_LONG_PRESS_START`, which fires at the exact 3,000 ms mark while the user's finger is **still holding `GPIO0` to GND**. The callback immediately queues `Ota::RebootToFactory(); app.Reboot();` (`esp_restart()`). On ESP32-S3, `GPIO0` is the boot-mode strapping pin: if `GPIO0 == 0` when `esp_restart()` completes reset, ROM boots into **USB Download Mode** (black screen, appears bricked until hard power cycle / reset with GPIO0 high).
- **Fix:** Either:
  - Trigger on `BUTTON_LONG_PRESS_UP` (executes on release after a ≥3 s hold, guaranteeing `GPIO0 == 1`), **or**
  - In `OnLongPress`, show a display prompt `"Suelta BOOT para volver"`, call `Ota::RebootToFactory()` only after `gpio_get_level(BOOT_BUTTON_GPIO) == 1` continuously for ≥50 ms (polling with `vTaskDelay(pdMS_TO_TICKS(20))`), and only then call `app.Reboot()`.

---

## Must-Fix (high risk / breaks F1 acceptance)

### 6. [MUST-FIX] `sdkconfig.defaults` vs `sdkconfig` flash-mode contradiction (`QIO` vs `DIO`) + `SPIRAM_MALLOC_RESERVE_INTERNAL=4096` starvation
- **Locations:**
  - `work/launcher-175c-q-min/sdkconfig.defaults:2, 12`
  - `docs-council/BASE-0.3.0-sdkconfig.diff` / `work/launcher-175c-q-min/sdkconfig`
- **Problem:** `sdkconfig.defaults:2` sets `CONFIG_ESPTOOLPY_FLASHMODE_QIO=y`, leaving `sdkconfig` in an inconsistent state with both `CONFIG_ESPTOOLPY_FLASHMODE_QIO=y` and `CONFIG_ESPTOOLPY_FLASHMODE="dio"`. A clean `idf.py reconfigure` or build can emit a `QIO` app header, violating the `DIO` 80 MHz Table Q bootloader contract. In addition, `sdkconfig.defaults:12` still leaves `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=4096` (already flagged in `COUNCIL-L1 O2`), which risks internal SRAM starvation for Wi-Fi DMA/lwIP buffers.
- **Fix:** Set `CONFIG_ESPTOOLPY_FLASHMODE_DIO=y` in `sdkconfig.defaults:2`, re-run `reconfigure` and verify `CONFIG_ESPTOOLPY_FLASHMODE="dio"` cleanly, and raise `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768` (or `65536` if internal free heap stays comfortably ≥40 KB per F1.7).

### 7. [MUST-FIX] `s_busy` permanent lockout in `AsistenteApp` handoff if user exits before failure poll
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ai_buddy_apps.cpp:99-117, 120-130`
- **Problem:** `handoff_to_xiaozhi()` sets `s_busy = true` (`line 108`), and `s_busy` is **only** reset inside `handoff_poll_cb()` (`line 129`), an app-scoped LVGL timer. If `handoff_task` fails (e.g. corrupt `ota_0`) after the user already pressed BOOT/Home and closed `AsistenteApp`, `handoff_poll_cb` is recycled and never runs again — `s_busy` remains `true` forever, locking out every future "Asistente" launch until reboot.
- **Fix:** Reset `s_busy = false` inside `handoff_task()` right before `vTaskDelete(nullptr)` (and in the `xTaskCreateStatic == nullptr` failure branch), instead of relying on `handoff_poll_cb()`.

### 8. [MUST-FIX] `ai_buddy::sys::init(phone)` runs inside `LvLockGuard`, blocking LVGL across NVS erase, I2C probe, and Wi-Fi init
- **Locations:**
  - `work/launcher-175c-q-min/main/main.cpp:96-129`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:529-547`
- **Problem:** `main.cpp:111` calls `ai_buddy::sys::init(phone)` while holding `LvLockGuard gui_guard`. On first boot this holds the LVGL lock across `nvs_flash_init()`, `nvs_flash_erase_partition("nvs_ext")` (64 KB flash erase), `i2c_master_probe(0x34)` (up to 50 ms timeout), `esp_wifi_init()`, and `esp_wifi_start()`.
- **Fix:** Split into `ai_buddy::sys::init_services()` called **before** `LvLockGuard` (on `app_main`'s internal DRAM stack, also pre-loading cached NVS/OTA descriptors for Blocker #1) and `ai_buddy::sys::attach_ui(phone)` inside `LvLockGuard` (only registering `boot_btn_cb` and `status_timer_cb`).

### 9. [MUST-FIX] `WIFI_REASON_ASSOC_LEAVE` blind ignore, active-scan connect failure, and unsynchronized `s_fail` read
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:183, 235-243, 300-314`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:210`
- **Problem:**
  1. `ab_system.cpp:300` ignores **all** `WIFI_REASON_ASSOC_LEAVE` disconnects assuming they came from our own `esp_wifi_disconnect()`. If an AP sends `ASSOC_LEAVE` (kick/roam/reboot), `s_state` stays stuck at `CONNECTED` permanently.
  2. `begin_connect()` (`ab_system.cpp:235-238`) calls `esp_wifi_connect()` without calling `esp_wifi_scan_stop()` first. If the user taps a network while a background scan is active (`s_scanning == true`), `esp_wifi_connect()` fails with `ESP_ERR_WIFI_STATE`.
  3. `s_fail` is written in `sys_evt` (`ab_system.cpp:307-311`) without `s_mx` and read via raw `const char*` pointer in LVGL (`ab_settings.cpp:210`) — data race / torn string read.
- **Fix:** Track an explicit `s_manual_disconnect` flag (cleared on the matching disconnect event) instead of ignoring all `WIFI_REASON_ASSOC_LEAVE`; call `if (s_scanning) { esp_wifi_scan_stop(); s_scanning = false; }` inside `begin_connect()`; protect `s_fail` with `Lock` and change the getter to `wifi_fail_reason(char *out, size_t len)`.

### 10. [MUST-FIX] Volume `0 %` mismatch with xiaozhi `AudioCodec` + password textarea not cleared on `close()` / `CANCEL`
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:117-122, 344-346, 426`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:487`
  - Xiaozhi counterpart: `work/xiaozhi-175c-es-q/main/audio/audio_codec.cc:31-35`
- **Problem:**
  1. Xiaozhi's `AudioCodec::Start()` reads `"audio"/"output_volume"` (`i32`) and executes `if (output_volume_ <= 0) { output_volume_ = 10; }`. Allowing `0 %` on the launcher slider misleads the user into thinking xiaozhi is muted when it actually boots at `10 %`.
  2. `SettingsApp::close()` (`ab_settings.cpp:117-122`) and `LV_EVENT_CANCEL` (`ab_settings.cpp:344-346`) do not call `lv_textarea_set_text(_ta, "")`, leaving a partially typed Wi-Fi password sitting in PSRAM heap.
- **Fix:** Set the Volume slider minimum to `10` (`slider_page(_page, "Volumen", 10, 100, ...)` and clamp `[10, 100]` in `set_volume()`), and wipe `_ta` with `lv_textarea_set_text(_ta, "")` in both `LV_EVENT_CANCEL` and `SettingsApp::close()` (when `_ta != nullptr`).

---

## Nits (low risk / polish)

### 11. [NIT] Wi-Fi defaults ON at every boot (`wifi_en = 1`) + `volatile` used instead of `std::atomic` / mutex
- **Locations:** `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:157-160, 433-434`
- **Note:** Defaulting `wifi_en = 1` keeps the Wi-Fi radio active in the launcher on battery (acceptable for F1.4 SNTP clock + instant Settings if intended, just ensure F1.7 30 min heap/battery check measures with Wi-Fi ON). Also replace `volatile` on cross-task flags (`s_state`, `s_scanning`, `s_enabled`, `s_autoconnect`, `s_scan_gen`, `s_synced`) with `std::atomic<T>` for proper memory ordering on dual-core ESP32-S3.

### 12. [NIT] `Guardadas` two-tap `"¿Seguro?"` label not reset on switch + `SingleOtaSlot()` null check
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:376-380`
  - `docs-council/XIAOZHI-2.5.2-ab1.diff:93, 106-109` (`main/ota.cc`)
- **Note:** In `buildSaved()`, tapping "Olvidar" on row A then row B leaves row A displaying `"¿Seguro?"` after `s_confirm` moves to row B — reset the previous `s_confirm`'s label back to `"Olvidar"` before updating `s_confirm`. In `Ota::SingleOtaSlot()` and `Ota::Upgrade()`, defensively null-check `const esp_partition_t* running = esp_ota_get_running_partition();` before dereferencing `running->address`.

---

## Verified OK (audited, no objection)

- **Shared `"nvs"` Wi-Fi key schema:** `ab_system.cpp:97-137` matches `78__esp-wifi-connect/ssid_manager.cc` (`ssid`/`password`/`channel`, `ssid1..9`/`password1..9`/`channel1..9`, `str`/`str`/`u8`) and leaves all other keys in `"wifi"` untouched.
- **Shared `"nvs"` volume type:** `ab_system.cpp:479, 487` uses `nvs_get_i32`/`nvs_set_i32` on `"audio"/"output_volume"`, matching `xiaozhi` `Settings::GetInt` (`settings.cc:50-60`) — no `ESP_ERR_NVS_TYPE_MISMATCH` crash.
- **No stack-level `"nvs"` pollution or erase:** `cfg.nvs_enable = 0`, `WIFI_STORAGE_RAM`, and `CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE` disabled keep `nvs.net80211`/`phy` out of shared `"nvs"`; launcher never calls `nvs_flash_erase()` on `"nvs"` (only on `nvs_ext`).
- **Xiaozhi early `MarkValid` placement:** `application.cc:170` executes `esp_ota_mark_app_valid_cancel_rollback()` after `display->SetupUI()` (`line 68`) and `audio_service_.Initialize`/`Start` (`lines 74-75`), and before `board.StartNetwork()` — matches COUNCIL-L1 O5b.
- **AXP2101 registers:** `ab_system.cpp:447-450` (`0x00` bit 3 battery present, `0xA4` fuel gauge %, `0x01` bits 6:5 == `0x01` charging) match `xiaozhi` `axp2101.cc:13, 17, 30`.
- **Brookesia timer lifecycle:** `base::App::Config::SIMPLE_CONSTRUCTOR` sets `enable_recycle_resource = 1`, so `lv_timer`s created in `SettingsApp::run()` and `AsistenteApp::run()` are cleaned up by `cleanRecordResource()` on app close.
