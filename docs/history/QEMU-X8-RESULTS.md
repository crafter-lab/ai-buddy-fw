# #8 universal PWR exit: QEMU results (2026-12-03, Lima)

Scope: QEMU only (`espressif/idf:v5.5.5`, ESP32-S3 machine, table Q, rollback-enabled bootloader). **Nothing was written to the device.** Design review by Orca (kept in the private notes).
Sources: `qemu/x8/` (`factory/` stands in for the launcher and compiles the launcher's own `firmware/launcher/components/ai_buddy_apps/ab_boot.c`; `ota0/` stands in for the third-party firmware; `run-x8.sh` builds the flash image and runs QEMU).

## Design X (what the launcher does in 0.4.0-lock2): blank otadata, then select ota_0 (PENDING_VERIFY)

| # | Test | Expected | Result |
|---|---|---|---|
| 1 | Cooperative ota_0 (never marks valid), 3+ cycles | factory, ota_0, factory ... | **PASS**: alternates factory/ota_0 every cycle, state=1 (PENDING_VERIFY) in ota_0 |
| 2 | ota_0 crashes (`abort()`) | back in factory | **PASS** |
| 3a | Stale bootable entry left in otadata (VALID and UNDEFINED variants), launcher WITH pre-erase | back in factory | **PASS** (both variants) |
| 3b | Same, launcher WITHOUT pre-erase (`-DAB_NO_PREERASE=1`) | trapped in ota_0 (Orca's claim) | **Confirmed**: device stays in ota_0 forever (state=2 VALID / -1 UNDEFINED). The pre-erase is mandatory |
| 4 | ota_0 marks itself valid (like xiaozhi ab1 and Arduino-ESP32 `app_main`) | X cannot exit | **Confirmed trap** (state=2, loops in ota_0). Design X alone does not give a universal exit |
| 5 | Real third-party vendor image in ota_0 | show whether it marks itself valid | **Inconclusive**: the image asserts during start-up in QEMU (`assert failed ... cached disabled`, before any app code of interest), so the bootloader rolls back to factory. Needs the real board, or trust Orca's source reading of Arduino-ESP32 |

## Design Y-lite (prototype): `bootloader_after_init` hook + one-shot RTC token, no spare flash sector

`firmware/launcher/ylite/bootloader_components/ab_exit/ab_exit.c` (about 85 lines, linked by the documented bootloader hook mechanism, +624 B on a 20,912 B test bootloader). The launcher calls `ab_boot_arm_handoff_token()` (RTC_CNTL_STORE0_REG) right before `esp_restart()`. Any boot without the token (power cut, WDT, panic, the app resetting itself) and with a bootable factory image blanks otadata, so the stock bootloader picks factory. Zero flash writes on cold boots into factory.

| # | Test | Result |
|---|---|---|
| 1 | Cooperative ota_0, 3 cycles | **PASS** (`launcher handoff token, boot ota_0` then `no handoff token: blanking otadata, boot factory`) |
| 2 | Crash | **PASS** |
| 4 | ota_0 marks itself valid and restarts | **PASS**: returns to factory (this is the case X cannot handle) |
| 6 | ota_0 marks itself valid and never resets, then a power cycle (new QEMU process on the same flash file; reset reason 0x1 POWERON) | **PASS** with Y-lite (hook blanks otadata, factory runs). Control with the stock bootloader: **stuck in ota_0 after the power cycle** |

Not tested, to cover in the dedicated bootloader review before touching 0x0: power loss in the middle of the otadata erase (QEMU cannot cut power mid-erase); whether `RTC_CNTL_STORE0_REG` and the reset reason behave the same on the real AXP2101 power cut and on Arduino-ESP32 vendor images (QEMU preserves the register across a CPU reset and clears it on a new process); interaction with the current device bootloader (IDF 5.5.5, 22,368 B, 32 MB header) which would have to be rebuilt with the hook and re-flashed at 0x0 and verified; effect on a USB-written `boot_app0.bin` (it would be blanked on the next boot, intended).

Reproduce: `qemu/x8/run-x8.sh` header explains the arguments; `BOOT=<bootloader>` selects the Y-lite bootloader, `RESUME=1` re-runs on the same flash (power cycle).
