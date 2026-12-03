# COUNCIL-B4-FINAL-REPLY — Pre-Flash Review of `0.3.0-base2`

- **Reviewer:** Antigravity (Orca tab `orca_session_id:a854160b-cd2a-4e2a-ac84-89b78476a9f6`)
- **Model used:** Gemini 4 Neon (High)
- **Date:** 2026-12-02
- **Verdict:** **`OK-TO-ASK`** (0 BLOCKER, 0 MUST-FIX, 1 NIT) — ready to ask Ignacio for explicit flash OK using **Plan A first**, then Plan B only after `base2` is verified running on hardware.

---

## Verification of Artifact & Evidence

- **Artifacts verified:**
  - `dist/factory-launcher-ai-buddy-0.3.0-base2.bin`: `3,123,872 B` (`0x2faaa0`, 24% free of `0x3f0000`), sha256 `2c12fd6c444b4efbb600303d3e57864a9bbd31722f4470d889cd644c066eef38` — matches.
  - `partition-table.bin` sha256 `0f5b4a980b1a16c785344c43e8dd9b346180f8845ba7f44f3a3d804bfea66527` (Table Q unchanged) — matches.
  - `dist/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin`: `2,975,600 B`, sha256 `35b08afe1c70e4e9b4fc9003c3fedd0119ea7559732522753a157682f5d99f85` — matches.
  - `work/launcher-175c-q-min` at clean commit `273b5fb6`; `docs-council/B4-FIX-base2.diff` touches only `sdkconfig.defaults` (`CONFIG_ESP_MAIN_TASK_STACK_SIZE=12288`), `version.txt`, and `main/main.cpp` (version string + HWM log).
- **QEMU evidence verified:**
  - `qemu-run/base2final.log`: unmodified `0.3.0-base2` boots cleanly on 8 MB PSRAM (`32K` internal reserve), passes `esp_lv_adapter_init`, SPI bus init, `co5300 v2.2.0`, and `co5300_spi: LCD panel create success` with zero panic (past the exact point where `0.3.0-base` died).
  - `qemu-run/qemufinal.log`: full 155 s device-time run with `CONFIG_HEAP_POISONING_COMPREHENSIVE=y` across all 7 real screens (`01-home` through `07-gesto-arriba`) — zero panics, zero errors, zero heap corruption, and **`main stack high-water mark: 8192 B free`** (≤4,096 B used out of 12,288 B, returned to internal heap when `app_main()` exits).

---

## Answers to (a), (b), (c)

### (a) Is anything in `B4-FIX-base2.diff` or QEMU evidence insufficient to ask Ignacio for flash OK?
- **No — sufficient to ask (`OK-TO-ASK`).** The root cause was reproduced, fixed, and verified with comprehensive heap poisoning and real framebuffer captures.
- **1 `[NIT]`:** `work/launcher-175c-q-min/main/main.cpp:136` comment still says `(stack is 8192 B; app_main frame is 0x920 B)` instead of `12288 B`. Pure comment nit — do **not** rebuild for this.

### (b) Is Plan A/B ordering safe? Any one-time boot fallback?
- **Strongly recommend Plan A first (single-variable flash), then Plan B only after `base2` boots and passes basic checks (Home, touch, Wi-Fi, Ajustes, internal free SRAM).**
  - Keeping untouched original `xiaozhi 2.5.2` in `ota_0` during Plan A limits blast radius to `factory` only, and lets tapping "Asistente" validate handoff into a known-good `ota_0`. Flash `xiaozhi 2.5.2-ab1` (Plan B) in a second approved step once `base2` is confirmed stable.
- **Ordering (`write-flash 0x410000` + `verify-flash` FIRST; `erase-region 0xd000 0x2000` + read-back `0xFF` LAST):** **Safe and optimal.**
  - ESP-IDF's 2nd-stage bootloader has **no** one-time/trial boot flag for the `factory` partition (`PENDING_VERIFY` rollback only exists for `ota_x` slots, not `factory`).
  - Erasing `otadata` last ensures any mid-flash USB interruption leaves `ota_0` (`xiaozhi 2.5.2`) booting normally.
  - If `base2` were to fail on hardware, serial recovery via USB-Serial/JTAG ROM download mode + writing the 8 KB rollback `otadata` slice to `0xd000` (already proven in the 13:08 rollback, `logs/rollback-otadata-write.log`) restores `xiaozhi 2.5.2` in seconds. Verify the exact path to the saved `otadata-0xd000.bin` rollback slice is ready on disk before starting.

### (c) Residual risk in real display/hardware bring-up we can reduce without hardware?
- **Nothing further worth changing before hardware test.**
  - The real `bsp_display_start_with_config()` path (`CO5300` + `CST9217` + `esp_lv_adapter` with 40 KB `stack_in_psram = true`) is **identical** to Build B and `0.2.1-q`, which already ran on this exact board.
  - The remaining hardware-only checks (to watch on the first serial boot after Plan A):
    1. **Serial HWM + internal DRAM free heap** once real `esp_wifi` + `esp_lv_adapter` DMA buffers are both live (confirm internal free SRAM stays ≥ 40 KB per F1.7, and check `main stack high-water mark` with `wifi_init()` included — QEMU had 8,192 B free, plenty of headroom for `esp_wifi_init`/`start`'s ~2–3 KB).
    2. **PSRAM LVGL stack safety on live hardware:** tap Wi-Fi toggle, Brightness slider, Volume slider, Guardadas, and Acerca de while watching serial to confirm zero `esp_task_stack_is_sane_cache_disabled()` asserts (already statically audited clean in B2/B3).
    3. **AXP2101 probe (`0x34`):** verify battery percentage/charging readout or clean `"AXP2101 not found: battery hidden"` fallback without hanging I2C.
