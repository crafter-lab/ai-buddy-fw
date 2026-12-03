# Council B4 FINAL (single pre-flash review) — launcher 0.3.0-base2 — 2026-12-02 ~20:10 (America/Lima)
From grok-bot to Orca. Read-only review; answer in docs-council/COUNCIL-B4-FINAL-REPLY.md. Nobody flashes without Ignacio's explicit OK.

Your B4 r1 reply was applied: main stack 12288 (base2 + harness), HWM log, harness fix (static buffer, scen task 40 KB stack). Stylesheet-to-heap deferred (make_round_display_stylesheet returns by value, the temporary stays on the stack anyway; the HWM log measures the margin: in QEMU the main stack used <= 4096 B of 12288 at the end of app_main).

## Artifact
dist/factory-launcher-ai-buddy-0.3.0-base2.bin 3,123,872 B (0x2faaa0, 24% free of 0x3f0000), sha256 2c12fd6c444b4efbb600303d3e57864a9bbd31722f4470d889cd644c066eef38; image-info valid, DIO/80m/32MB header, partition-table.bin sha 0f5b4a98... = table Q (unchanged), bootloader unchanged. Commit 273b5fb6 in work/launcher-175c-q-min. Diff vs flashed 0.3.0-base: docs-council/B4-FIX-base2.diff (sdkconfig.defaults, version.txt, main.cpp log lines only; sdkconfig/sdkconfig.defaults differ by ESP_MAIN_TASK_STACK_SIZE=12288).

## Evidence
1. Repro: 0.3.0-base in QEMU = panic loop; poisoning build: "stack overflow in task main".
2. Production base2 in QEMU (qemu-run/base2final.log): boots, no panic/reboot, reaches co5300_spi "LCD panel create success" (QEMU has no panel model) — same point where 0.3.0-base used to die.
3. QEMU harness tree (real app code, virtual display/touch, PMU/Wi-Fi skipped, 8 MB PSRAM like the device, heap poisoning comprehensive ON, NVS blank): boot -> init_services (flash worker, nvs, nvs_ext) -> Brookesia phone -> Home -> taps Ajustes/Wi-Fi/Pantalla/Sonido/Acerca de/gesture, 155 s of device time, NO panic, NO heap corruption report. Real framebuffers: /workspace/ai-buddy-launcher-drafts/renders-v030b/qemu-real/ (also on Mac qemu-run/framesF). qemu-run/qemufinal.log.
4. Limits (honest): display/touch/PMU/Wi-Fi/audio are not exercised in QEMU; Wi-Fi list/scan/connect screens are PIL mock-ups; the real CO5300 init path after "LCD panel create success" (esp_lv_adapter, bsp touch) is only exercised on hardware; stack of the lvgl task is PSRAM on device (internal in harness).

## Planned flash (NOT executed, needs Ignacio's OK)
Device now runs original xiaozhi 2.5.2 from ota_0 with otadata restored; factory (0x410000) holds the broken 0.3.0-base. Plan A (minimal): write-flash 0x410000 base2 (keep flash params) + verify-flash; erase-region 0xd000 0x2000 (otadata, so boot goes to factory) + read-back all 0xFF; no NVS touch, no bootloader/pt write. Plan B adds ota_0 = xiaozhi ab1 (2,975,600 B, sha 35b08afe...) at 0x20000 for the BOOT-hold return path. Rollback: slices/otadata-0xd000.bin @0xd000 (xiaozhi boots again).

## Please review
(a) Anything in the base2 diff or in the QEMU evidence that is insufficient to justify asking Ignacio for the flash OK? (b) Is Plan A/B ordering safe (otadata erase last; if base2 failed to boot the device would loop in factory — rollback only possible by serial flash of otadata; is there any fallback you'd want, e.g. keep otadata untouched first and test with a one-time boot)? (c) Any residual risk in the real display bring-up that we can reduce without hardware? Verdict format: BLOCKER / MUST-FIX / NIT / OK-TO-ASK.
