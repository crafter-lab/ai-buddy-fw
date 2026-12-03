Model: Gemini 4 Neon (High)

# COUNCIL-LOCK1-REPLY: 0.4.0-lock1 pre-flash review + #42 table + #8 universal exit

Reviewed read-only against `~/build/ai-buddy-fw-repo` (`spike/brookesia-0.8`), `~/build/ai-buddy-fw/docs-council/LOCK1-0.4.0.diff`, `~/build/ai-buddy-fw/dist/`, `~/build/ai-buddy-fw/work/launcher-lock1/`, `~/build/ai-buddy-fw/work/brookesia08-spike/`, `~/build/ai-buddy-fw/qemu-run/lock1.log`, `~/build/ai-buddy-fw-backup/`, and `~/build/watt-test/watt.bin`. No device touched, no flash tools run, repo untouched.

---

## Part 1: Pre-flash review of launcher `0.4.0-lock1` to `factory` (`0x410000`)

### Independent verification (artifacts & runtime)
- **Binary:** `dist/factory-launcher-ai-buddy-0.4.0-lock1.bin` is `3,237,328` B (`0x3165d0`, 21.6% / 891 KB free of `0x3f0000`), SHA-256 `86311f4160a3f6234fd4ebe5c3070e72fd423b8136e05a5c0df87ee2d924ae9e` matches `dist/SHA256SUMS:19`. Header verified: `magic=0xe9`, 6 segments, `DIO`, `32 MB` (`size_code=5`), `80 MHz`, `chip_id=9` (ESP32-S3).
- **QEMU log (`qemu-run/lock1.log`):** Boots cleanly, `main stack high-water mark: 8084 B free` of 12 KB, `internal_free=116527 internal_min=78376 psram_free=6850080`, runs both `Reloj: run` (`style=analog seconds=0`) and `Reloj: resume` (`style=digital seconds=1` after `Ajustes > Reloj`), zero panics.

### Findings

#### BLOCKER
None in the `0.4.0-lock1` firmware binary or in Steps 0–4 of `docs/FLASH-0.4.0-lock1.md`.

#### MUST-FIX
1. **[MUST-FIX — doc before asking Ignacio, no firmware rebuild needed]** `docs/FLASH-0.4.0-lock1.md:54` — **Xiaozhi rollback points to a truncated backup file (`pre-watt/ota0-current.bin`).**
   - On disk, `~/build/ai-buddy-fw-backup/pre-watt/ota0-current.bin` is `2,973,696` B (`0x2d6000`), which is **1,904 bytes shorter** than `dist/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin` (`2,975,600` B = `0x2d6770`) — missing the tail segment, checksum, and SHA-256 footer. Flashing it would fail bootloader validation.
   - Verified on disk: `~/build/ai-buddy-fw-backup/pre-watt/ota0-current-full.bin` (`2,981,888` B = `0x2d8000`) is byte-for-byte identical to `dist/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin` across all 2,975,600 bytes.
   - **Fix:** Update `docs/FLASH-0.4.0-lock1.md:54` to reference `pre-watt/ota0-current-full.bin` (or `$D/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin` for ab1, or `slices/ota0-0x20000.bin` for stock xiaozhi).

2. **[MUST-FIX — code, for `0.4.1`/Phase 2; not a crash blocker for this preview flash]** `firmware/launcher/components/ai_buddy_apps/ab_clock_app.cpp:68-75` + `ab_lockface.c:357-374` — **No `ClockApp::pause()` override; both timers keep running while `Reloj` is paused in background.**
   - In Brookesia 0.6, `NavigateType::HOME` (BOOT short press or bottom swipe-up) calls `processAppPause()`, **not** `processAppClose()` (`esp_brookesia_phone_manager.cpp:593-602`). `Reloj` remains in `_id_running_app_map` (since `max_running_num = 3` and there are 3 apps).
   - If the user taps to show the robot eyes (`AB_LOCK_FACE`, unhiding `s_face`) and then goes Home, `s_timer` (40 ms, `tick_cb`) keeps firing in the background and calling `draw_eyes()` (208 KB PSRAM fill + LVGL SW draw dispatch) on every idle blink/wander keyframe while on Home or in Ajustes. `_timer` (1 s) also keeps calling `push_time()` every second on off-screen widgets.
   - Safe against crashing today because `_active_screen`, `s_canvas`, and `s_buf` remain alive while paused (and `Manager::saveAppSnapshot()` needs them valid right after `pause()` returns), so this does not block flashing `0.4.0-lock1`.
   - **Fix:** Override `ClockApp::pause()` to `lv_timer_pause(_timer)` and add `ab_lockface_set_paused(bool)` to pause `s_timer`; unpause both in `resume()`.

3. **[MUST-FIX — code, for `0.4.1`/Phase 2]** `firmware/launcher/components/ai_buddy_apps/ab_lockface.c:393-426, 488-496` — **Double-`create()` leak and missing `LV_EVENT_DELETE` guard on `s_root`.**
   - Calling `ab_lockface_create()` twice without `ab_lockface_destroy()` leaks `s_buf` (208 KB PSRAM), orphans the previous 40 ms `s_timer` (which survives `ab_lockface_destroy()` and causes double-speed ticking on subsequent creates), and orphans `s_root`. Not reachable in normal Brookesia 0.6 flow (only reachable on an `endRecordResource()` failure at `esp_brookesia_base_app.cpp:429` or future reuse as system LOCK screen).
   - `s_root` has no `LV_EVENT_DELETE` callback: if a parent screen is ever deleted without calling `ab_lockface_destroy()` (e.g., `App::processUninstall()` at `esp_brookesia_base_app.cpp:388`, or future screen teardown), `s_timer` keeps firing every 40 ms and dereferences dangling `s_face` at `ab_lockface.c:360` (use-after-free) and leaks `s_buf`.
   - **Fix:** Call `if (s_root || s_buf || s_timer) { ab_lockface_destroy(); }` at the start of `ab_lockface_create()`, and register an `LV_EVENT_DELETE` callback on `s_root` that deletes `s_timer`, frees `s_buf`, and nulls all static pointers (without recursing into `lv_obj_delete`).

#### NIT
- `firmware/launcher/components/ai_buddy_apps/ab_lockface.c:111, 480-496`: `ab_lockface_destroy()` does not reset `s_hold_ms` (to 1500), `s_ulx`, `s_uly`, `s_idle_n`, `s_frame`, or `s_frame_left_ms`. Also calling `ab_lockface_play()` before `ab_lockface_create()` leaves `s_cur` non-NULL while `create()` initializes `s_pose = rest_pose()`.
- `firmware/launcher/components/ai_buddy_apps/ab_lockface.c:423`: `s_timer` is created even when `s_buf == NULL` (harmless because `draw_eyes()` checks `if (!s_canvas) return;`, but avoids unnecessary 25 Hz wakeups on OOM).
- `firmware/launcher/components/ai_buddy_apps/ab_clock_app.cpp:24-32` & `ab_lockface.c:237-258, 453-466`: `push_time()` triggers `apply_digital()` twice per second (once via `set_time`, once via `set_date`), even when `s_digital` is hidden or `s_show_sec == false`.
- `firmware/launcher/components/ai_buddy_apps/ab_clock_app.cpp:54`: Function-static `next` in `LV_EVENT_LONG_PRESSED` is safe (singleton app, single LVGL task), but a member `_next_anim` reset in `run()` is cleaner.
- `firmware/launcher/components/ai_buddy_apps/ab_system.cpp:581, 583`: `set_clock_style()` / `set_clock_seconds()` can early-return if the normalized value already matches `s_clk_style` / `s_clk_sec` to skip a no-op `flash_call` round-trip when tapping the active option.
- `docs/FLASH-0.4.0-lock1.md:44, 52-53`: Spell out `--flash-mode keep --flash-freq keep --flash-size keep` instead of `...` in the rollback lines (note `$D/factory-launcher-ai-buddy-0.3.0-base2.bin` is also faster to flash than the 4 MB padded slot dump), and remove `/tmp/otadata-check.bin` after verification.
- `firmware/launcher/main/main.cpp:136`: Pre-existing stale comment (`stack is 8192 B`; actual is `12288`).

### Specific questions checked and verified safe
1. **`ab_lockface.c` canvas & LVGL task:** `LV_DRAW_BUF_STRIDE_ALIGN=1`, `LV_DRAW_BUF_ALIGN=4`, `heap_caps_malloc(SPIRAM)` satisfies alignment. `draw_eyes()` only runs on keyframe transitions (60–600 ms apart, idle hold 2.2–4.8 s), not every 40 ms; `lv_canvas_fill_bg` (~208 KB PSRAM write) + `lv_canvas_finish_layer` (blocks until the 2 SW draw threads finish 2–4 draw ops) touches no SPI flash/NVS, so running on the 40 KB PSRAM-stack LVGL task is safe. `ab_lockface_destroy()` deletes `s_timer` then `lv_obj_delete(s_root)` before `AB_FREE(s_buf)` — no UAF or SW-draw-thread race. Null `s_buf` and pre-`create()` `ab_lockface_set_*` calls are all guarded.
2. **`ab_clock_app.cpp` lifecycle vs Brookesia 0.6:** `resume()` is the exact right hook because `HOME` pauses rather than closes (`esp_brookesia_base_manager.cpp:217-225`, `esp_brookesia_phone_manager.cpp:598`). On close, `App::processClose()` (`esp_brookesia_base_app.cpp:506`) calls `ClockApp::close()` first (deleting `_timer` and `s_timer`), and `cleanRecordResource()` (`esp_brookesia_base_app.cpp:268-291`) walks LVGL's live timer list matching `(timer_cb, user_data)`, so already-deleted timers are safely skipped (no double-free). If `close()` were ever bypassed on a screen cleanup, both `_timer` and `s_timer` were recorded during `run()` and get deleted by `cleanRecordResource()` (only `s_buf` would leak without the `LV_EVENT_DELETE` guard above). `LV_EVENT_LONG_PRESSED` does not trigger `LV_EVENT_SHORT_CLICKED` (`on_tap`).
3. **`ab_system.cpp` (`clk_style`, `clk_sec` in `nvs_ext`) & `ab_settings.cpp`:** `init_services()` starts `ab_flash` (6 KB static internal-DRAM stack `s_worker_stack`) and runs `ext_init()` before LVGL apps can run (`ab_system.cpp:651-660`). All `ext_get_i32`/`ext_set_i32` calls execute on `ab_flash` via `flash_call()`, never on the LVGL PSRAM stack. `ab_flash` never takes `LvLock` or `s_mx`; `s_call_mx` serializes synchronous callers and `s_jobq` (depth 8) holds at most 2 jobs (`flash_call` + `handoff_job`) — zero deadlock risk. `s_clk_btn[2]` is cleared in both `SettingsApp::close()` (`ab_settings.cpp:124`) and `SettingsApp::show()` (`ab_settings.cpp:155`). Shared `"nvs"` (`0x9000`) is untouched.
4. **`docs/FLASH-0.4.0-lock1.md` Steps 0–4:** All backup/write/erase offsets match `firmware/launcher/partitions.csv:6-13`; `head -c 3123872` matches `factory-launcher-ai-buddy-0.3.0-base2.bin` (`3,123,872` B); `--flash-*-keep` is preserved; nothing writes `0x0`, `0x8000`, `0x9000`, `0x10000`, or `0x20000`; Asistente -> Watt stuck-state warning is accurate.

---

## Part 2: `#42` recommendation — Table R1 vs R2 vs Stay on Brookesia 0.6

### Opinionated recommendation: **Stay on Brookesia 0.6 on Table Q for Phases 1–3. Say NO to both R1 and R2 right now.**

#### Why R1 and R2 are premature (and structurally flawed as proposed)
1. **PSRAM — not flash — is the real cliff on Brookesia 0.8.**
   - In `docs/OS-BASE-SPEC.md:512-519`, the 4.76 MB trimmed 0.8 QEMU image (with `SPIRAM_FETCH_INSTRUCTIONS` + `SPIRAM_RODATA` copying code/rodata into 8 MB PSRAM) already leaves only **2.19 MB PSRAM free** (min ~2.0 MB) **without Wi-Fi, without TLS, without audio/Opus/AFE/AEC, without `brookesia_agent_xiaozhi` running, and without the 208 KB lockface canvas**.
   - Adding real Wi-Fi + audio + xiaozhi will grow the binary by ~0.8–1.2 MB (taking another ~0.8–1.2 MB of PSRAM under XIP-from-PSRAM) **plus** dynamic PSRAM for lwIP/TLS/Opus/AFE/ring buffers (~0.8–1.5 MB). That puts 0.8 dangerously close to **0 MB PSRAM free / OOM**! Repartitioning flash will not buy a single byte of PSRAM.
   - Disabling `SPIRAM_FETCH_INSTRUCTIONS`/`SPIRAM_RODATA` to recover PSRAM risks QSPI display/audio stalls during flash cache misses and has not been tested on real hardware.
2. **R1 (`factory 0x5f0000` = 6.06 MB, `ota_0 0x1f0000` = 2 MB) is the worst of both worlds today:**
   - Against an estimated **5.5–5.8 MB** real-board trimmed 0.8 binary (before lockface, Entorno IA, thin-client renderer, or Store runtime), a 6.06 MB `factory` has **< 5–9% headroom** on day one — one IDF/Brookesia bump or adding Lua/QuickJS forces a *second* table wipe.
   - Shrinking `ota_0` to 2 MB kills xiaozhi (`2.97 MB`) AND excludes any full-featured ESP-IDF+LVGL+Wi-Fi third-party Store firmware (typically 2.5–3.5 MB), leaving `ota_0` only able to fit tiny Arduino images like Watt (`1.06 MB`) while `brookesia_agent_xiaozhi` is still unverified on real hardware!
3. **R2 (`factory 0x7e0000` ~ 8 MB, no `ota_0`)** permanently kills the full-firmware Store tier (#34/#37) and destroys any fallback `ota_0` slot (no xiaozhi recovery) before 0.8 has ever booted once on the real CO5300/CST9217/AXP2101 board.
4. **Brookesia 0.8 maturity & UI fit:** `0.8` tracks `master` on IDF 6.x, and System Super is only validated on rectangular displays (1024×600 P4, 800×480 S31); the spike already showed clipped Settings/launcher grids on the round 466×466 screen (`docs/OS-BASE-SPEC.md:498`), and `pt-qemu16.csv` needed extra LittleFS partitions (`model`, `littlefs_data`) not yet reconciled with Table Q's SPIFFS `assets`/`storage`.
5. **Brookesia 0.6 on Table Q has massive runway right now:**
   - `0.4.0-lock1` is **3.24 MB (22% free)** *with* real Wi-Fi/SNTP/AXP2101/LVGL/Reloj — and it isn't even trimmed yet (`firmware/launcher/sdkconfig.defaults:5,36-53` still uses `-O2` and links **18 Montserrat font sizes** `8..44`, leaving hundreds of KB easily reclaimable).
   - QEMU headroom is **116 KB internal free / 6.85 MB PSRAM free**.
   - Phases 2–4 (Lock/AOD/PWR/BOOT states, direct WSS bridge, Agents tap-talk-tap + approvals, Entorno IA, Granola/Beeper/reader thin clients) are all lightweight LVGL + JSON/WSS work that fits 0.6 cleanly with zero partition risk.

#### Risks of any table change (`0x8000` rewrite)
- **Non-atomic rollback:** Rewriting `0x8000` + moving `factory` to `0x20000` overwrites `ota_0` (xiaozhi/Watt). Rolling back to Table Q requires a full multi-region USB restore (`0x8000` + `0x20000` + `0x410000` + `0xd000`).
- **Bootloader & `otadata` coupling:** Current device bootloader (`bootloader-ALT-idf5.5.5-32MBhdr.bin`, IDF 5.5.5) already boots IDF 6.1.1 xiaozhi, so it *likely* boots a 6.1.1 0.8 image, but switching to IDF 6.x as primary OS will eventually want an IDF 6.x 32 MB bootloader verified with rollback (`0x0` flash). In any table change, `otadata` (`0xd000`) MUST be erased in the same session as `0x8000` so a stale `ota_0` pointer doesn't try to boot shifted offsets. Note: in R1 both `0x20000` and `0x610000` are 64 KB-aligned and below `0x1000000` (ESP32-S3 MMU requirement); in R2 keeping `otadata` with 0 OTA slots is harmless (bootloader defaults to `factory`) but dead weight.

#### What MUST be measured before deciding to switch to 0.8 (and what table to use IF it passes)
Do not touch `0x8000` until **all 4** of these are measured on a real-board build (or real hardware / full-linked ELF):
1. **Real linked binary size** of Brookesia 0.8 with **Wi-Fi (`net80211`/`wpa_supplicant`), TLS, CO5300/CST9217/AXP2101 HAL, ES8311/audio codec, Opus/AFE/AEC, `brookesia_agent_xiaozhi`, and lockface** — both with and without `SPIRAM_FETCH_INSTRUCTIONS`/`SPIRAM_RODATA`.
2. **Real-hardware (or full-stack) PSRAM + internal SRAM minimum free & largest block** during an active xiaozhi voice turn: require **internal min >= 40 KB** AND **PSRAM min >= 1.5 MB** (not just at idle).
3. **`brookesia_agent_xiaozhi` feature & UX parity:** verify AEC, 24 kHz Opus, push-to-talk/wake, MCP tools, and responsive touch + swipe-home during active audio (no `withinaz`-style touch lockup).
4. **Round 466×466 UI sign-off** on System Super (Settings, launcher, notifications unclipped).
- **Better table than R1/R2 if 0.8 ever passes all 4:** Don't starve `ota_0` to 2 MB (R1) or delete it (R2). Below the `0x1000000` (16 MB) executable boundary there is `0xfe0000` (15.875 MB) available, and `assets` (`0x800000`, 8 MB) currently only uses `2.98 MB` (and `storage` at `0x1000000` has 16 MB free). If D2 moves xiaozhi into `factory`, shrinking `assets` to 4 MB (or folding it into LittleFS) allows **`factory` = 7 MB (`0x700000`) + `ota_0` = 4 MB (`0x400000`) + `assets/data` = 4.875 MB** — all below `0x1000000`, giving 0.8 real growth margin *and* keeping full-firmware Store slots (including xiaozhi/IDF apps) alive.

---

## Part 3: Design review of `#8` universal exit (Design X vs Design Y)

### 1. Bootloader & Watt facts verified on disk
- **Device bootloader confirmed rollback-enabled:** Byte-diffing `dist/bootloader-ALT-idf5.5.5-32MBhdr.bin` (flashed and verified at `0x0` per `logs/flash-2026-12-02/paso1-verify.log:18`) against `work/launcher-lock1/build/bootloader/bootloader.bin` (`config/sdkconfig.h:404` has `#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1`) shows **identical size (`22,368` B) and identical code** — only 5 compile-timestamp bytes (`77..91`), 1 checksum byte (`22335`), and the 32-byte SHA-256 footer differ.
- **Watt (`~/build/watt-test/watt.bin`) almost certainly defeats Design X:** `strings watt.bin` shows Arduino-ESP32 `3.3.11` (IDF 5.5.5) linking `esp_ota_ops.c` rollback logic (`"Rollback is not possible, do not have any suitable apps in slots"`). In Arduino-ESP32 (`cores/esp32/main.cpp`), `app_main()` calls `if (!verifyRollbackLater()) esp_ota_mark_app_valid_cancel_rollback();` **automatically before `setup()`**, where `verifyRollbackLater()` defaults to `false`. That means the moment Watt boots, it marks `otadata` as `ESP_OTA_IMG_VALID`, permanently defeating Design X!

### 2. Technical audit of Design X (IDF 5.5.5 rollback semantics & failure modes)
- **When X works (strictly for cooperative apps that never call `mark_valid`):**
  1. Launcher (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`) calls `esp_ota_set_boot_partition(ota0)` -> writes `ESP_OTA_IMG_NEW` (`0x0`).
  2. Boot #1: IDF 5.5.5 bootloader transitions `NEW` -> `ESP_OTA_IMG_PENDING_VERIFY` (`0x1`) in flash and boots `ota_0`.
  3. On next boot — whether from **AXP2101 PWR power cut** OR from **`ota_0` crashing (panic/WDT)** — bootloader sees `PENDING_VERIFY`, marks that `otadata` sector `ESP_OTA_IMG_ABORTED` (`0x4`), and looks for another valid slot.
  4. **When both `otadata` sectors are `ABORTED`/`INVALID` (or one `ABORTED` + one blank `0xFF`):** `bootloader_common_select_otadata()` returns `-1`; bootloader logs `ota data partition invalid, falling back to factory` and boots `factory` (`0x410000`). Manual USB erase (`es erase-region 0xd000 0x2000`) always remains available via ROM USB-JTAG.

- **Critical failure modes of Design X:**
  1. **[BLOCKER for stated goal] Fails on Watt and virtually every unpatched Arduino-ESP32 / auto-confirming third-party binary:** The brief's goal explicitly includes *"third-party full-firmware in ota_0, e.g. Watt, which we cannot patch"*. Calling `mark_valid` "out of contract" does not change the fact that Arduino-ESP32 calls it by default in `app_main()` (and our own `xiaozhi ab1` calls it early). Design X traps the device in Watt on PWR power-cycle.
  2. **[BLOCKER in X's implementation as written] Stale `VALID`/`UNDEFINED` entry in the OTHER 4 KB `otadata` sector (`0xd000` vs `0xe000`)!**
     - `otadata` has **two** 4 KB sectors (`otadata[0]` at `0xd000`, `otadata[1]` at `0xe000`). `esp_ota_set_boot_partition(ota0)` writes `{seq=N+1, state=NEW}` into the *alternate* sector **without erasing the prior sector**.
     - If the prior sector still holds `VALID` or `UNDEFINED` (e.g., after `boot_app0.bin` or any app that called `mark_valid`), then on Boot #2 when the bootloader marks the `PENDING_VERIFY` sector `ABORTED`, `bootloader_common_select_otadata()` **falls back to the OTHER `otadata` sector** — which STILL selects `ota_0` (`app_count == 1`, `(seq - 1) % 1 == 0`)! The device stays trapped in `ota_0` even for a cooperative app!
     - **Missing rule for X:** Before calling `esp_ota_set_boot_partition(ota0)` (or on launcher boot), the launcher **MUST** erase both `otadata` sectors (e.g., `esp_ota_set_boot_partition(factory)` first, which erases all `0x2000` bytes of `otadata`).
  3. **Self-trapping apps:** Any `ota_0` app that calls `esp_ota_set_boot_partition(ota0)` itself (e.g., built without rollback, writing `UNDEFINED`) traps the device in `ota_0`.
  4. **Flash wear note (minor):** Because `ESP_OTA_IMG_NEW (0)` -> `PENDING_VERIFY (1)` -> `ABORTED (4)` sets bits `0 -> 1`, SPI flash requires a 4 KB sector erase on each transition (3 erases per launch+exit cycle, vs 2 with erase-then-write). Still ~33k cycles before 100k endurance, so negligible in practice.

### 3. Does Design Y add real value? **YES — use "Design Y-lite" (NO spare flash sector)**
Design Y is the **only** way to enforce universal exit for unpatched third-party firmware (like Watt) that calls `esp_ota_mark_app_valid_cancel_rollback()`.

However, the brief's Design Y ("a spare flash sector") introduces unnecessary dual-state / split-brain risk. A much cleaner, safer, ~25-line version (**Design Y-lite**) needs **no spare flash sector and no partition-table change**:
- **Mechanism (`bootloader_after_init` hook + RTC one-shot magic token):**
  1. In `handoff_job()` (`firmware/launcher/components/ai_buddy_apps/ai_buddy_apps.cpp:93`):
     - Call `esp_ota_set_boot_partition(factory)` (clears both `otadata` sectors), then `esp_ota_set_boot_partition(ota0)`.
     - Write a 64-bit magic token (e.g. two 32-bit words in an unused RTC slow RAM / `RTC_NOINIT` fixed slot or unused `RTC_CNTL_STORE` scratch register, verified safe across IDF 5.5.5 boot) that **survives `esp_restart()` (`SW_RESET`)** and is **wiped on AXP2101 power cut (`POWERON_RESET`)**.
     - Call `esp_restart()`.
  2. In `bootloader_after_init()` (`CONFIG_BOOTLOADER_HOOKS`):
     - Check `(rom_get_reset_reason(0) == RESET_REASON_CORE_SW /* or CPU0_SW — verify exact ESP32-S3 code in QEMU */ && rtc_magic == MAGIC)`.
     - **If TRUE (direct handoff from launcher):** clear `rtc_magic = 0` in RAM (**0 flash writes!**) and return -> normal IDF bootloader boots `ota_0`.
     - **If FALSE (PWR power-cut / cold boot, WDT, panic, brownout, app self-reboot):** look up `otadata` (`type=0x01, subtype=0x00`) and `factory` (`type=0x00, subtype=0x00`) from the partition table at `0x8000`; **only if `otadata` is not already all-`0xFF`** AND `factory` starts with magic `0xE9`, erase `otadata` (`0xd000`, `0x2000`) -> normal IDF bootloader sees blank `otadata` and boots `factory`!
- **Why Y-lite beats both X and spare-sector Y:**
  - **Enforces #8 on Watt, stock xiaozhi, and ANY unpatched third-party binary**, even if the binary calls `mark_valid` or rewrites `otadata`.
  - **Zero flash writes on normal cold boots** into `factory` (when `otadata` is already `0xFF`).
  - **Power-loss safe:** If power fails mid-erase of `otadata`, a partially erased sector fails CRC (and on next power-on, `bootloader_after_init()` runs again with `POWERON_RESET` and finishes erasing both sectors), landing cleanly in `factory`.
  - **Optional safety net:** You can also enable stock IDF `CONFIG_BOOTLOADER_FACTORY_RESET=y` (e.g., hold BOOT 5 s at power-on) in the same bootloader build if desired, without replacing the PWR power-cycle primary UX.
  - **One documented trade-off:** Manually flashing `boot_app0.bin` via USB + hard-reset to bypass the launcher will be cleared on boot (intended behavior once #8 is live; dev bypass is simply launching via the launcher).

### 4. Greenlight plan for Part 3
- **Greenlight (QEMU only, step 1):** Implement **Design X WITH the mandatory `esp_ota_set_boot_partition(factory)` pre-erase fix** in QEMU first, and run **4 QEMU tests**:
  1. Cooperative app (no `mark_valid`): `factory -> ota_0 -> reset -> factory` (repeat 3 cycles to verify multi-cycle `otadata` handling).
  2. Crash recovery: `factory -> ota_0 -> panic/WDT -> factory`.
  3. Stale `otadata` regression: pre-seed `otadata[0]` with `VALID`/`UNDEFINED` (like `boot_app0.bin`), run handoff -> reset -> verify it returns to `factory` (proves pre-erase works).
  4. **Real `watt.bin` in `ota_0`:** `factory -> Watt -> reset` — empirically confirm whether Watt calls `mark_valid` and stays trapped under X.
- **Greenlight (QEMU only, step 2):** Prototype **Design Y-lite (`bootloader_after_init` + RTC magic token)** in QEMU against the same 4 tests (especially test 4: `factory -> Watt -> power-cycle -> factory`, plus mid-erase corruption test). Bring the Y-lite diff + QEMU logs back for a dedicated bootloader review before ever flashing `0x0` on hardware.

---

## Verdict

- **Part 1 (`0.4.0-lock1` pre-flash):** **OK-TO-ASK** (0 BLOCKERs in the binary; **fix `docs/FLASH-0.4.0-lock1.md:54` first** so xiaozhi rollback points to `pre-watt/ota0-current-full.bin` instead of the truncated `pre-watt/ota0-current.bin` — no rebuild required; track the 3 code MUST-FIXes — `ClockApp::pause()`, double-`create()` guard, and `LV_EVENT_DELETE` cleanup on `s_root` — for `0.4.1`/Phase 2).
- **Part 2 (`#42` table R1 vs R2 vs 0.6):** **Stay on Brookesia 0.6 on Table Q** for Phases 1–3; **do NOT adopt R1 or R2 now**. Revisit a table change only after measuring a fully linked 0.8 real-board build (with Wi-Fi + audio + `brookesia_agent_xiaozhi`) for exact flash size, PSRAM minimum free during active voice, feature parity, and round 466×466 UX — and if it passes, reclaim space from `assets` (8 MB) rather than starving/killing `ota_0`.
- **Part 3 (`#8` universal exit):** **CONDITIONAL GREENLIGHT (QEMU ONLY):** Greenlight **Design X (with mandatory `otadata` pre-erase before `esp_ota_set_boot_partition(ota0)`) in QEMU only** as a test harness including real `watt.bin`, NOT as the final universal-exit solution for unpatched third-party firmware; follow immediately with a **Design Y-lite (`bootloader_after_init` + RTC one-shot magic token, no spare flash sector)** prototype in QEMU and a dedicated pre-flash bootloader review before touching `0x0`.
