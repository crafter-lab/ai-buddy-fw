# #8 Y-lite hardened hook: QEMU results (2026-12-03, Lima)

Scope: QEMU only (`espressif/idf:v5.5.5`, ESP32-S3 machine, table Q, rollback-enabled bootloader). **Nothing was written to the device and no bootloader was flashed.** Review that asked for these tests and fixes: Orca, Gemini 4 Neon High (private notes). Harness: `qemu/x9/run-x9.sh` + `qemu/x9/mutate.py` (patches a merged 16 MB flash image: stale otadata, mid-erase otadata, corrupt table, corrupt factory). Test apps are the x8 ones (`qemu/x8/`: the factory app compiles the launcher's own `ab_boot.c` with `AB_BOOT_YLITE` and arms the token right before `esp_restart()`; `ota0` modes 0 to 3).

Hook changes (`firmware/launcher/ylite/bootloader_components/ab_exit/ab_exit.c`): partition table verified (`esp_partition_table_verify`, MD5 + magic) before use; geometry guard (otadata 0x2000 B at a 4 KB aligned offset >= 0x9000, factory 64 KB aligned >= 0x10000); blank check first (0 extra work on a normal boot); erase only if the whole factory image verifies (`esp_image_verify`, checksum + SHA-256); erase return value logged. Bootloader size: **20,912 B plain, 21,920 B with the hook (+1,008 B)**. Launcher side: `handoff_job` arms the token after the 300 ms delay, right before `esp_restart()` (no-op unless `AB_BOOT_YLITE`).

| # | Test | Expected | Result |
|---|---|---|---|
| C0 | Control, plain bootloader, stale VALID otadata seeded by `mutate.py` | boots ota_0 | **PASS** (validates the seeding; ota_0 state=2) |
| T1 | Cooperative ota_0, 3 cycles | factory, token, ota_0, no token, factory ... | **PASS** (`launcher handoff token, boot ota_0 (reset reason 0xc)` then `no handoff token ... blanking otadata, boot factory`) |
| T2 | ota_0 marks itself valid, then resets (the case design X cannot handle) | back in factory | **PASS**, 3 cycles |
| T3 | ota_0 crashes (`abort()`) | back in factory | **PASS**, 3 cycles |
| T4 | Review item 2: otadata sector 0 CRC-bad (half erased), sector 1 VALID, cold boot (rr=0x1) | both sectors blanked, factory runs | **PASS** (`blanking otadata`, factory first, then a normal token handoff) |
| T5 | Review item 3: partition table MD5 broken, bootable otadata | hook touches nothing | **PASS** (`partition table invalid, nothing touched`; otadata unchanged, 12 non-FF bytes before and after; the stock bootloader then halts on the table error, as designed) |
| T6 | Review item 4: factory keeps the 0xE9 magic but its body is corrupt, bootable otadata | otadata untouched, ota_0 boots | **PASS** (`factory image does not verify, otadata left alone`; ota_0 ran) |
| T7 | ota_0 marks valid and never resets, then a power cycle (new QEMU process, same flash, rr=0x1) | factory | **PASS** with Y-lite. Control with the plain bootloader (C7): stuck in ota_0 |
| T8 | Review item 5: real third-party vendor image (local copy, never committed) in ota_0 under table Q + Y-lite | back in factory | **PASS for the exit** (token handoff, the vendor image resets in QEMU, then `no handoff token ... blanking`, factory). The reason the vendor image resets in QEMU is not analysed (earlier runs showed an assert before app code); it needs the real board |
| B1 | 16 MB vs 32 MB header builds of the hook bootloader (`qemu/x8/factoryY/sdkconfig.32mb`, `CONFIG_ESPTOOLPY_FLASHSIZE_32MB`) | only header/checksum/SHA differ | **PASS**: both 21,920 B; 35 differing bytes = header byte 3 (`4f` vs `5f`), one build-time byte, the 1-byte checksum and the 32-byte SHA-256 at the end |
| 1 | Real launcher (not the test app) built with `-DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1` | compiles, token call present | see `CHANGELOG.md` 0.4.0-lock2.1 |
| 6 | AXP2101 power cut clears `RTC_CNTL_STORE0_REG`, `esp_restart()` keeps it | on the real board | **NOT VERIFIED** (hardware only) |

Not covered: a power cut in the middle of the erase itself (QEMU cannot cut power mid-erase; T4 covers the state it leaves behind); the real launcher UI path Asistente -> xiaozhi under QEMU (the display needs the lock2 harness, which does not include the handoff).

Orca's review of this work (`COUNCIL-LOCK21-REPLY.md`, Gemini 4 Neon High): closure of the 2 blockers, 2 must-fix and 2 nits confirmed; lock2.1 flash GO (0 blockers); Y-lite 0x0 flash GO only with Asistente hidden and Ignacio's OK, NO-GO to re-enable Asistente until the real `-DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1` launcher is built and checked. Must-fix applied: the hook moved from `bootloader_components/` (auto-linked by IDF) to `firmware/launcher/ylite/` (opt-in, see `ylite/README.md`).

Re-run after the tri-state `is_blank` + move to `ylite/` (rebuilt hook bootloader 16 MB sha256 `f276b998...cc0e3`, 32 MB `88dcf8ea...2f2b5`, both 21,920 B): T1, T2, T3, T4, T5, T6, T7 all **PASS** again with identical log signatures. Real launcher lock2.1 under the lock2 QEMU harness (display + gestures + settings, 19 frames): no panic, 0 `E (` lines, `QEMU_DONE` after the scenario.
