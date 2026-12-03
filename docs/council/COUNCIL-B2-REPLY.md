# COUNCIL-B2-REPLY — Adversarial Review of B1 Fixes & Final `0.3.0-base` / `xiaozhi 2.5.2-ab1` Builds

- **Reviewer:** Antigravity (Orca tab `orca_session_id:a854160b-cd2a-4e2a-ac84-89b78476a9f6`)
- **Model used:** Gemini 4 Neon (High)
- **Date:** 2026-12-02
- **Verdict:** **1 BLOCKER** (in `xiaozhi 2.5.2-ab1`), **5 MUST-FIX**, **1 NIT** (7 total). The launcher `0.3.0-base` has **no remaining flash-crash blockers**, but fix Blocker #1 in `xiaozhi 2.5.2-ab1` (and ideally Must-Fix #2–#4) before flashing `factory` + `ota_0` + erasing `otadata`.

---

## Direct Answers to B2 Focus Questions

1. **Flash worker (`ab_system.cpp:58-99`):**
   - **Deadlocks:** None found. Audited every `Lock l` (`s_mx`) and `LvLockGuard` in `ab_system.cpp`, `ab_settings.cpp`, `ai_buddy_apps.cpp`, and `main.cpp`: no caller holds `s_mx` across `flash_call()`, no lambda inside `flash_call()` or `handoff_job()` acquires `s_mx` or `LvLock`, and nested calls on `s_worker` short-circuit inline (`ab_system.cpp:87`).
   - **`std::function<void()>` lifetime:** Safe. `flash_call()` blocks on `xSemaphoreTake(s_call_done, portMAX_DELAY)` until `worker_task` finishes `call_tramp()` and signals `s_call_done`, so `&fn` and all `[&]`-captured caller locals remain alive for the full duration.
   - **6,144 B internal-DRAM stack:** Adequate (~3.5–4.5 KB peak on `xz_add` + NVS GC + `ESP_UTILS_LOGE`, and on `handoff_job` + `esp_ota_set_boot_partition` SHA-256 verification). Log `uxTaskGetStackHighWaterMark(s_worker)` once in F1.7 to verify empirically.
2. **Remaining NVS / `esp_partition` / `esp_ota` on PSRAM stack:** **None found.** Full grep of `main/`, `components/ai_buddy_apps/`, `components/brookesia_core/`, and `waveshare__esp32_s3_touch_amoled_1_75c/` confirms:
   - All NVS and `esp_ota_*`/`esp_partition_*` calls in `ab_system.cpp` and `ai_buddy_apps.cpp` now execute on `ab_flash` (static `.bss` internal DRAM stack).
   - `ab_settings.cpp:460` (`esp_app_get_description()`) returns a DROM XIP pointer (no cache disable); `ab_settings.cpp:463` (`esp_read_mac()`) reads eFuse registers.
   - `brookesia_core`'s `StorageNVS` is only referenced by `systems/speaker`, never by `systems/phone`.
   - `CONFIG_ESP_WIFI_NVS_ENABLED` and `CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE` are both unset, and `cfg.nvs_enable = 0` + `WIFI_STORAGE_RAM`.
3. **Xiaozhi release path (`XIAOZHI-2.5.2-ab1.diff`):**
   - **Does `iot_button` emit `BUTTON_SINGLE_CLICK` after long-press release?** **NO.** Verified in `work/xiaozhi-175c-es-ab1/managed_components/espressif__button/iot_button.c:154-171, 282-313`: holding ≥3 s moves state to `PRESS_LONG_PRESS_UP_CHECK`; release emits `BUTTON_LONG_PRESS_UP` → `BUTTON_PRESS_UP` → `BUTTON_PRESS_END` and resets to `PRESS_DOWN_CHECK`, bypassing `PRESS_REPEAT_DOWN_CHECK` (so `OnClick` / `ToggleChatState` will NOT fire).
   - **Is `OnLongPress` / `OnPressUp` safe from the button callback?** **NO — see Blocker #1 and Must-Fix #2 below** (`OnLongPress` calls `display->ShowNotification()` directly on the `esp_timer` task!). `OnPressUp` → `app.Schedule(...)` → `Application::Run()` IS safe (and works offline / in Wi-Fi config mode because `board.StartNetwork()` is async and `app.Run()` runs continuously), except for the 1 s `Reboot()` window noted in #2.
4. **Dispositions on B1 rejections (`#6a`, `#11`):**
   - **`#6a` (`FLASHMODE_QIO=y` + `ESPTOOLPY_FLASHMODE="dio"`):** **You are right — withdrawn.** Confirmed identically in `work/xiaozhi-175c-es-ab1/sdkconfig:903, 910`; IDF always writes a DIO header for QIO apps so bootloader boots DIO and switches to quad at runtime.
   - **`#11` (`volatile` vs `std::atomic`):** Acceptable risk for independent single-word flags (`s_state`, `s_enabled`) on Xtensa, **except** where a `volatile` flag publishes a non-volatile struct across CPU0/CPU1 (`s_req.msg` → `s_req.done` in `ai_buddy_apps.cpp:99-102`, see Must-Fix #6).

---

## Numbered Objections (7 total)

### 1. [BLOCKER] `OnLongPress` calls `display->ShowNotification()` directly on the `esp_timer` task (LVGL mutex block + 3.5 KB stack overflow risk)
- **Locations:**
  - `docs-council/XIAOZHI-2.5.2-ab1.diff:58-67` (`work/xiaozhi-175c-es-ab1/main/boards/waveshare/esp32-s3-touch-amoled-1.75/esp32-s3-touch-amoled-1.75.cc:220-229`)
  - `work/xiaozhi-175c-es-ab1/managed_components/espressif__button/iot_button.c:690-695` (`ESP_TIMER_TASK`)
  - `work/xiaozhi-175c-es-ab1/main/display/lvgl_display/lvgl_display.cc:171-192` (`DisplayLockGuard` 30 s lock + `lv_label_set_text`)
  - `work/xiaozhi-175c-es-ab1/sdkconfig:2392` (`CONFIG_ESP_TIMER_TASK_STACK_SIZE=3584`)
- **Problem:** `iot_button` executes `OnLongPress` inside the high-priority `esp_timer` daemon task (only 3,584 B stack). Calling `display->ShowNotification("Suelta BOOT para volver al launcher", 5000)` directly there:
  1. Acquires `DisplayLockGuard` (`display_->Lock(30000)`), blocking the entire `esp_timer` task if LVGL is busy — stalling `button_timer` itself, `clock_timer`, and Wi-Fi timers (and deadlocking if LVGL ever waits on an `esp_timer` operation).
  2. Runs LVGL `lv_label_set_text()` + layout/font rendering on `esp_timer`'s 3,584 B stack, risking a stack-overflow panic right at the 3 s hold mark.
- **Fix:** Dispatch `ShowNotification` onto `Application::Run()`'s main task via `app.Schedule`:
  ```cpp
  boot_button_.OnLongPress([this]() {
      auto& app = Application::GetInstance();
      if (app.GetDeviceState() == kDeviceStateUpgrading) {
          return;
      }
      return_to_launcher_armed_ = true;
      app.Schedule([this]() {
          if (auto* display = GetDisplay()) {
              display->ShowNotification("Suelta BOOT para volver al launcher", 5000);
          }
      });
  });
  ```

### 2. [MUST-FIX] Xiaozhi `OnPressUp` → `app.Reboot()` sleeps 1 s with stale prompt and no final `GPIO0` check before `esp_restart()`
- **Locations:**
  - `docs-council/XIAOZHI-2.5.2-ab1.diff:68-82` (`esp32-s3-touch-amoled-1.75.cc:230-244`)
  - `work/xiaozhi-175c-es-ab1/main/application.cc:1205-1219` (`Application::Reboot()` → `vTaskDelay(pdMS_TO_TICKS(1000)); esp_restart();`)
- **Problem:**
  1. `gpio_get_level(BOOT_BUTTON_GPIO) == 0` is checked immediately on release without debounce, **before** `Ota::RebootToFactory()` and **1,000 ms before** `esp_restart()`. During that 1 s delay the screen still says `"Suelta BOOT para volver al launcher"`. If the user thinks it didn't register and presses BOOT again during the 1 s shutdown, `esp_restart()` fires with `GPIO0 == 0` → ROM USB Download Mode.
  2. `OnPressUp`'s scheduled lambda does not re-check `app.GetDeviceState() == kDeviceStateUpgrading`.
- **Fix:** Inside the scheduled lambda in `OnPressUp`:
  1. Wait 50 ms (`vTaskDelay(pdMS_TO_TICKS(50))`) for release debounce, then verify `app.GetDeviceState() != kDeviceStateUpgrading && gpio_get_level(BOOT_BUTTON_GPIO) != 0`.
  2. Immediately show `display->ShowNotification("Volviendo al launcher…", 3000)` before/after `Ota::RebootToFactory()`.
  3. Right before `esp_restart()` (or in `Application::Reboot()` when returning to factory), wait while `gpio_get_level(BOOT_BUTTON_GPIO) == 0` (poll every 20 ms) so `esp_restart()` can never execute with `GPIO0` low.

### 3. [MUST-FIX] `xz_add()` skips the NVS headroom guard when `list.size() == kMaxSsid`, and `xz_save_raw()` assumes `nvs_commit()` rolls back partial writes
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:177-200` (`xz_save_raw`)
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:205-235` (`shared_nvs_has_room`, `xz_add`)
- **Problem:**
  1. In ESP-IDF `nvs_flash`, every `nvs_set_str`, `nvs_set_u8`, and `nvs_erase_key` writes directly to SPI flash **immediately**; `nvs_commit()` is a no-op on flash. Skipping `nvs_commit(h)` on error (`line 196-197`: `"stopped, not committed"`) does **not** undo earlier iterations already written to flash.
  2. `ab_system.cpp:226` checks `if ((int)list.size() < kMaxSsid && !shared_nvs_has_room())` — bypassing the headroom check precisely when `list.size() == 10` (`kMaxSsid`). Yet inserting a new network at index `0` shifts all 10 entries (`30` NVS writes before page compaction!), which requires *more* transient free entries (~60) than adding a 2nd network, risking `ESP_ERR_NVS_NOT_ENOUGH_SPACE` mid-loop and leaving mismatched `ssidN`/`passwordN` pairs in shared `"nvs"`.
- **Fix:** Remove the `(int)list.size() < kMaxSsid` exemption so `shared_nvs_has_room()` always gates new-SSID insertion (and raise `kMinFreeEntries` to `64` to cover worst-case 10-entry shift + xiaozhi headroom). Update the log at `line 197` to reflect partial write, and if `nvs_set_str(password)` fails after `nvs_set_str(ssid)` succeeded for slot `i`, erase `ks`/`kp`/`kc` for slot `i` so no mismatched pair remains.

### 4. [MUST-FIX] `wifi_save_failed()` is never shown in Settings UI and `s_save_failed` is never cleared
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:254, 268, 316, 427`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:221`
- **Problem:** `s_save_failed` is set at `ab_system.cpp:427` and exposed via `wifi_save_failed()`, but nothing in `ab_settings.cpp` calls it — so if `"nvs"` headroom blocks saving a new network, the user sees `"Conectado a ..."` with zero indication it won't survive reboot. Also `begin_connect()` never resets `s_save_failed = false`, so once set it stays stuck on subsequent saved-network connections.
- **Fix:** Reset `s_save_failed = false;` in `begin_connect()` (`ab_system.cpp:316`), and in `ab_settings.cpp:221` show `" · no guardada"` when `sys::wifi_save_failed()` is true (alongside `!sys::nvs_ok()`).

### 5. [MUST-FIX] `s_manual_disc` can remain armed and silently swallow a real future `ASSOC_LEAVE` disconnect
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:322-331, 389, 491-493, 506`
- **Problem:** If `prev == WifiState::CONNECTING` while STA is still scanning (not yet associated), `esp_wifi_disconnect()` may not emit `WIFI_EVENT_STA_DISCONNECTED(ASSOC_LEAVE)` — or `begin_connect()` may fail at `line 327` — leaving `s_manual_disc = true` indefinitely. Likewise `wifi_set_enabled(false)` (`line 506`) never clears `s_manual_disc`. The next genuine AP-initiated `ASSOC_LEAVE` kick is then silently ignored at `line 389`.
- **Fix:** Clear `s_manual_disc = false` on `begin_connect()` error (`line 327`), on `wifi_set_enabled(false)` (`line 506`), and whenever `WIFI_EVENT_STA_DISCONNECTED` fires while `s_state == WifiState::IDLE` (and only set `s_manual_disc = true` if `esp_wifi_disconnect() == ESP_OK` while `prev == WifiState::CONNECTED`).

### 6. [MUST-FIX] `s_req` / `s_busy` unsynchronized cross-core publication & redundant `s_busy = false` in `handoff_poll_cb`
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ai_buddy_apps.cpp:99-130`
- **Problem:** On failure, `handoff_job()` (on `ab_flash`) writes non-volatile `r->msg`, then sets `r->failed = true; r->done = true; s_busy = false;` (`lines 100-102`) with no lock or release barrier. Because `s_busy` is cleared before `handoff_poll_cb()` (on LVGL, potentially the other core) consumes `s_req.msg`, a fast retry can `memset(&s_req, 0, ...)` concurrently while `handoff_poll_cb()` reads `s_req.msg`. Also `handoff_poll_cb()` still writes `s_busy = false` at `line 129`, which is redundant now that `handoff_job()` owns `s_busy`.
- **Fix:** Protect `s_req` and `s_busy` with a tiny `portMUX_TYPE` critical section (copy `s_req.msg` into a local `char msg[112]` inside `handoff_poll_cb()` and clear `s_req.done = false` under the lock), and remove the redundant `s_busy = false` at `line 129`.

### 7. [NIT] Minor hygiene in `ab_settings.cpp` and `worker_start()`
- **Locations:**
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_settings.cpp:7-8, 119, 380`
  - `work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp:76-84`
- **Notes:**
  - Remove now-unused `#include "esp_ota_ops.h"` and `#include "esp_partition.h"` in `ab_settings.cpp:7-8` so flash APIs can't be accidentally re-added on the LVGL stack.
  - Reset `s_confirm = nullptr` in `SettingsApp::close()` and guard `if (s_confirm && lv_obj_is_valid(s_confirm))` at `ab_settings.cpp:380`.
  - Check `s_jobq && s_call_mx && s_call_done` in `worker_start()` (`ab_system.cpp:79-83`) and log `uxTaskGetStackHighWaterMark(s_worker)` once during F1.7 testing.
