# COUNCIL-B4-REPLY — Bootloop Diagnosis (`0.3.0-base` → `base2`) & QEMU Harness Crash

- **Reviewer:** Antigravity (Orca tab `orca_session_id:a854160b-cd2a-4e2a-ac84-89b78476a9f6`)
- **Model used:** Gemini 4 Neon (High)
- **Date:** 2026-12-02
- **Review mode:** Read-only (no device touched, no build/flash/edits outside this file).

---

## Question 1: Bootloop Diagnosis & `0.3.0-base2` Stack Sizing

### 1. Do I agree stack overflow in `main` is the root cause?
**Yes — 100% confirmed.**
- `app_main` allocates a `0x920` B (2,336 B) stack frame on entry (`const Stylesheet round_stylesheet` + `make_round_display_stylesheet()` return slot + `esp_lv_adapter_config_t` + `bsp_display_cfg_t` + `inited_apps`).
- Against `CONFIG_ESP_MAIN_TASK_STACK_SIZE=3584`, that left only **1,248 bytes** for the entire `bsp_display_start_with_config()` (`main.cpp:74`) call tree (`esp_lv_adapter_init`, `spi_bus_initialize`, `co5300` panel init, `ESP_LOGI`).
- Because `main`'s stack is heap-allocated from internal DRAM TLSF, overflowing below the stack base trashed the preceding TLSF block header → `block_trim_free: block must be free` on hardware, and `"A stack overflow in task main has been detected"` in QEMU with `CONFIG_HEAP_POISONING_COMPREHENSIVE` (`qemu-run/base2.log:88`).
- Direct corroboration: Waveshare's own Brookesia project with `make_round_display_stylesheet()` sets **`CONFIG_ESP_MAIN_TASK_STACK_SIZE=20480`** (`research/ws-amoled-175-brookesia/firmware/brookesia/sdkconfig.defaults:24`). `0.2.1-q` lacked the round `Stylesheet` on `app_main`'s stack, so it barely stayed under 3,584 B.
- Confirmed also that `phone->addStylesheet(round_stylesheet)` deep-copies via `std::make_shared<T>(stylesheet)` (`esp_brookesia_gui_stylesheet_manager.hpp:112`), so `round_stylesheet` going out of scope is safe.

### 2. Is `8192` B fragile, should `Stylesheet` move off the stack, and what about `12288` B vs post-boot internal RAM?
- **Key fact on internal RAM:** In `work/launcher-base2/main/main.cpp:23`, `EXAMPLE_SHOW_MEM_INFO = false`, so `app_main()` **returns** at line 177 and FreeRTOS deletes `main_task`, **returning 100% of `CONFIG_ESP_MAIN_TASK_STACK_SIZE` to the internal DRAM heap**! Raising the main stack therefore costs **zero bytes of permanent post-boot internal RAM**.
- **Fragility with `8192` alone:** With `0x920` B (2,336 B) still on `app_main`'s stack, `8192` leaves `5,856 B` for `phone->begin()` (which builds the entire Brookesia LVGL widget tree on `app_main`'s stack!), `installAppFromRegistry()`, and `init_services()` → `wifi_init()` (`esp_netif_init` + `esp_wifi_init` + `esp_wifi_start`, ~2–3 KB stack; NVS/partition ops already offload to `ab_flash`'s 6,144 B stack, so those don't hit `main`). Given how deep LVGL/Brookesia calls go (see Q2 below: `lv_refr_now` alone takes >6.5 KB!), `5,856 B` free on `main` is tighter than necessary.
- **Concrete recommendation for `base2`:**
  1. **Move `Stylesheet` to heap** (`std::unique_ptr<Stylesheet>` in `make_round_display_stylesheet()`, freed right after `activateStylesheet`). Drops `app_main`'s frame by ~2 KB immediately.
  2. **Raise `CONFIG_ESP_MAIN_TASK_STACK_SIZE=12288`** (or `16384`; zero permanent internal RAM cost after `app_main()` returns, and gives huge margin over `phone->begin()` + `wifi_init()`).
  3. Keep the `uxTaskGetStackHighWaterMark(nullptr)` log (`main.cpp:137`) — and optionally also log `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` right after `init_services()` / end of `app_main()` to track F1.7 headroom.

---

## Question 2: Root Cause of the QEMU Harness (`launcher-qemu`) Crash — **SOLVED**

**Verdict: 100% a harness stack-overflow bug in `work/launcher-qemu`, NOT a bug in the `0.3.0` UI and NOT a QEMU PSRAM/dual-core quirk.**

### Forensic Evidence from `qemu-run/` Logs + `work/launcher-qemu/build/esp-brookesia.map`
Resolving the backtraces in `qemu-run/qemuhome8.log`, `qemudbg5.log`, and `qemuhome-xip.log` against `esp-brookesia.map` pinpoints the exact offender:

1. **`work/launcher-qemu/main/main.cpp:123-141`** spawns the scenario task `"scen"` with only an **`8192`-byte (`0x2000`)** stack:
   ```cpp
   xTaskCreate([](void *) {
       vTaskDelay(pdMS_TO_TICKS(8000));
       ab_qemu_dump("01-home");
       ...
   }, "scen", 8192, nullptr, 4, nullptr);
   ```
2. **`work/launcher-qemu/main/ab_qemu.cpp:44-52`** allocates **`unsigned char out[2048]`** on `"scen"`'s stack (burning `0x840` = **2,112 bytes** in the prologue alone) and then calls **`lv_refr_now(nullptr)`** (`ab_qemu.cpp:48`) **directly on `"scen"`'s 8 KB stack** instead of `qemu_lv`'s 40 KB stack!
3. Brookesia's first Home redraw recurses 8–9 levels deep through `lv_obj_redraw` / `lv_obj_refr` → `lv_obj_send_event` → `lv_event_send`, overflowing `"scen"`'s 8,192 B stack in **every single crash log**:
   - **`qemuhome8.log:109` (Core 0, `LoadProhibited` in `lv_event_send`):**
     - `0x4200be03` (`scen` lambda): `SP = 0x3fcc60d0`
     - `0x4200eef2` (`ab_qemu_dump`): `SP = 0x3fcc5890` (`-0x840` B for `out[2048]`)
     - `0x4203b61e` (`lv_refr_now`) → 8× `lv_obj_redraw`/`lv_obj_refr` → `0x42047b06` (`lv_event_send`): `SP = 0x3fcc3f20`
     - **Stack used = `0x3fcc60d0 - 0x3fcc3f20` = `0x21B0` = `8,624 B` > `8,192 B`!**
   - **`qemudbg5.log:109` (Core 0, `LoadProhibited` in `lv_event_send`):**
     - `SP`: `0x3fcc60d0` → `0x3fcc3b80` = **`0x2550` = `9,552 B` > `8,192 B`!**
   - **`qemuhome-xip.log:109` (`assert failed: block_size(block) >= *size`):**
     - `SP`: `0x3fcc0c40` → `0x3fcbe860` = **`0x23E0` = `9,184 B` > `8,192 B`!**
4. **Why Core 1 also crashed randomly (`qemuhome8.log:211-222`):**
   - `"scen"`'s overflow smashed the internal-DRAM heap immediately below its stack (`Ajustes` instance sits at `0x3fcc3458`, right underneath!).
   - Core 1's `swdraw` thread (`lv_draw_sw_label` → `lv_malloc` → `tlsf_malloc` at `0x40384441`) had only used `0x3C0` (960 B) of its 8,192 B stack (`SP 0x3fcec220 → 0x3fcebe60`) when it tripped on the corrupted TLSF free list (`EXCVADDR: 0x0001000b`)!
5. **Ruled out:**
   - `LV_USE_OS` is **not** `NONE`: `work/launcher-qemu/sdkconfig:2579` has `CONFIG_LV_OS_FREERTOS=y`, so `LV_DRAW_SW_DRAW_UNIT_CNT=2` is properly synchronized.
   - `qemudbg6.log` (without hitting `ab_qemu_dump`) ran cleanly past `app_main()` return until timeout.

### Concrete Fix for `work/launcher-qemu`
1. **Make `out[2048]` `static`** (or heap-allocated) in `ab_qemu.cpp:52` so it doesn't burn 2 KB of stack.
2. **Never call `lv_refr_now(nullptr)` on `"scen"`'s 8 KB stack:** either request a refresh from `lv_task` (which already has the 40 KB stack) via a binary semaphore/flag before dumping `s_fb`, **or** give `"scen"` a 32–40 KB stack (`main.cpp:141`).
3. **Fidelity bonus (`ab_qemu.cpp:91`):** Replace `xTaskCreate(lv_task, "qemu_lv", 40960, ...)` (which currently allocates 40 KB from internal DRAM) with `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` so QEMU mirrors real hardware's `stack_in_psram = true` (preserving internal DRAM and catching any accidental PSRAM-stack flash calls in QEMU too).
