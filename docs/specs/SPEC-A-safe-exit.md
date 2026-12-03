# Spec A — Safe exit from ota_0

Tab 1 · ESP32-S3-Touch-AMOLED-1.75C · ESP-IDF 5.5.5 · table Q

Status: proposed decision and acceptance tests. The starting build is 0.4.0-lock2.1. The device already has Y-lite at 0x0. This tab builds and emulates only.

## #44 · Universal exit for full firmware

**DECISION: use Y-lite recovery on reset, with the catalog return contract.** PWR held through the AXP2101 cutoff, followed by power-on, is the recovery path if a third-party firmware ignores PWR. A cooperative firmware can use a short PWR press to request a restart to factory. Require the documented return path for catalog admission. GPIO0 is unnecessary for either path.

1. On successful Asistente handoff, the flash worker selects `ota_0`, waits 300 ms, arms the one-shot value in `RTC_CNTL_STORE0_REG`, then calls `esp_restart()`. Failed selection reports the error in the launcher and leaves the token unarmed.
2. Y-lite samples and clears STORE0 on every boot. The matching value plus a software reset authorizes this one handoff. With any other token/reset combination and nonblank otadata, it verifies the table, partition geometry and whole factory image before clearing both otadata sectors. Blank otadata needs zero erase. Read or verification errors leave otadata intact. Stock selection then boots factory after successful recovery, even if ota_0 had marked itself valid.
3. Keep Asistente hidden in the default configuration. Use the explicit pair `-DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1` for the real launcher acceptance build and opt the bootloader in with `YLITE_BL=1`.

**Close with:** A1–A10 on the candidate SHA, cross-review, and Ignacio recording the decision and physical recovery result H2. QEMU can prove restart, crash and cold boot recovery. A short press cannot interrupt arbitrary firmware that owns the CPU and GPIO configuration. A valid factory image and compatible table Q are prerequisites.

## #45 · AXP2101 IRQ routing and PWR sense

**DECISION: no direct AXP2101 IRQ on the published 1.75C schematic. Use the conditioned PWR signal on GPIO3.** The schematic netlist places AXP2101 pin 38 (`AXP_IRQ`) on the RP5 pull-up. Key2 reaches `PWRON` and, through T1, the separate `SYS_OUT` signal on ESP32-S3 GPIO3. Use active-high GPIO3 as the initial board assumption pending H1. GPIO0 is BOOT and GPIO21 is the IMU interrupt. [Waveshare 1.75C schematic, page 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=1)

- Implement an opt-in GPIO3 input and a portable press detector for compile and synthetic testing. Use the board's existing bias, GPIO input only, 25 ms debounce on both edges and monotonic time. Notify a task from the ISR, then sample and dispatch in task context. Emit one short event on qualified release below 1,500 ms, or one long event once the hold reaches 1,500 ms. Held-at-boot and wake presses must not produce duplicate events. Re-arm after a stable release. Production initialization stays off pending H1.
- For a future light-sleep path use high-level `gpio_wakeup_enable()` plus `esp_sleep_enable_gpio_wakeup()`, with GPIO3 low and released when entering sleep. In a launcher-owned app the system owns PWR dispatch. A cooperating full-image app can use the same detector while it runs and restart on short PWR without arming a handoff. With an uncooperative app, an external probe can still observe Key2 at the PMU input and the PMU owns the long-hold cutoff. Leave PMU configuration and AXP IRQ state untouched.

**Close with:** A11 and H1, with the board revision, continuity result, measured logic levels and light-sleep result recorded by Ignacio. Update the GPIO decision if the assembled board differs.

## Files for the builder

| File | Work |
|---|---|
| `firmware/launcher/components/ai_buddy_apps/ai_buddy_apps.cpp`, `ab_boot.c`, `ab_boot.h` in the same directory | Verify registration, the successful worker path and both token variants. Patch only a failed acceptance condition. |
| `firmware/launcher/components/ai_buddy_apps/CMakeLists.txt`, `ab_system.cpp` in the same directory | Add default-off `AB_PWR_SENSE` and an opt-in launcher diagnostic consumer. Exclude the new source when the flag is off. Reuse existing GPIO/FreeRTOS dependencies. |
| New `firmware/launcher/components/ai_buddy_apps/ab_pwr_sense.c` and `ab_pwr_sense.h` | GPIO3 adapter and press detection. Expose the same detector to the cooperative fixture. |
| `firmware/launcher/ylite/bootloader_components/ab_exit/ab_exit.c` | Inspect the existing hook and preserve its guards. Patch only a failed recovery test. |
| `qemu/x8/factory/main/{main.c,CMakeLists.txt}`, `qemu/x8/ota0/main/{main.c,CMakeLists.txt}`, `qemu/x9/mutate.py` | Add a passive factory fixture switch for inspection, check mark-valid return/state, run press-vector mode through the shared detector and correct the T4 fixture if its CRC is still valid. |

## Build and test in order

1. Freeze the base SHA and take a fresh no-flag release build. Build the candidate default and real opt-in release launcher with separate fresh labels. Record ELF/BIN SHA-256, the flags, partition budget/headroom and bootloader byte counts. Compare baseline/candidate default under identical compile settings.
2. Trace the register write in the real enabled **application** ELF. In the default application ELF, an eliminated token function or a no-op is acceptable. Follow the call, store instruction and resolved literal data. A string search by itself is insufficient.
3. Rebuild x8/x9 from the candidate SHA. Use the existing x8 factory fixture, which compiles the launcher's own `ab_boot.c`, unless the real launcher is runnable with a QEMU display/handoff driver. The x8 fixture proves boot behavior and the real ELF proves the launcher call path. Use 16 MiB DIO under QEMU with rollback enabled and the same hook source as the 32 MiB build. Record header byte/size and hook object comparison for equivalent DIO 16/32 MiB builds. Expect `0x4f`/`0x5f` for those DIO 80 MHz builds. The real launcher config is QIO. Record its header separately.
4. Run the AXP/PWR synthetic cases only after securing recovery and default behavior. Submit the numerical results and cross-review bundle. Keep raw logs and images local.

### Command setup

`WT` is the absolute worktree path, `BASE` the absolute path to a checkout of the starting SHA, and `B="$HOME/build/ai-buddy-fw"`. Use a fresh suffix for repeats. `wtbuild.sh` takes explicit flags and runs the factory gate. Also run it with no overlay and no `YLITE_BL` for the baseline/default.

```sh
env -u OVERLAY -u YLITE_BL "$B/work/wtbuild.sh" "$BASE" speca-base
env -u OVERLAY -u YLITE_BL "$B/work/wtbuild.sh" "$WT" speca-default
env -u OVERLAY YLITE_BL=1 "$B/work/wtbuild.sh" "$WT" speca-ylite -DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1
env -u OVERLAY -u YLITE_BL "$B/work/wtbuild.sh" "$WT" speca-pwr -DAB_PWR_SENSE=1
env -u OVERLAY -u YLITE_BL "$B/work/wtqemu.sh" "$WT" speca-default 480
bash "$WT/scripts/check-size.sh" "$B/work/wtq-speca-default/build/esp-brookesia.bin" factory
```

In the IDF container, run `xtensa-esp32s3-elf-nm -C`, `xtensa-esp32s3-elf-objdump -Cd` and `xtensa-esp32s3-elf-objdump -s` on each `/w/work/wt-speca-*/build/esp-brookesia.elf`. Check the bootloader ELF/map too for the opt-in hook. Xtensa may load the address and value with `l32r`. Resolve the pool entries and show their use by the store. Little-endian values are `50 80 00 60` and `01 0A 1E AB`.

For x9, mount `$B:/w` and `$WT:/r` in `espressif/idf:v5.5.5` with the IDF environment active. Build from `/r/qemu/x8/factoryY` with `idf.py -B /w/work/speca/fY16 build` and set `BL` and `F` to its `bootloader/bootloader.bin` and `x8factoryY.bin`. Build the plain control from `/r/qemu/x8/factory`, the DIO 32 MiB comparison with `sdkconfig.defaults;sdkconfig.32mb` as quoted `SDKCONFIG_DEFAULTS`, and `/r/qemu/x8/ota0` separately with `-DTEST_MODE=0` through `3`. Use a distinct build dir and `-DSDKCONFIG=<that-dir>/sdkconfig` for each fixture. Set `PLAIN` to the plain bootloader, `O0`–`O3` to the resulting `ota0test.bin` paths, and `FP` to a passive factory built with the proposed `-DX8_NO_HANDOFF=1` fixture switch. Gate every factory image with `check-size.sh … factory` and every test OTA app with `check-size.sh … ota_0`.

```sh
x9() { bash /r/qemu/x9/run-x9.sh "$@" < /dev/null; }
```

Run x9 invocations in the container. For A7 use the **same label and flash file** in both runs. Inspect the complete local log for boot ordering whenever console output is truncated. For A8–A9 compare the raw 0x2000-byte otadata slice of the **mutated preboot fixture** to its post-run contents. Verify T4 has a genuinely CRC-bad sector 0 (flip a CRC byte, not just the state) and a bootable VALID sector 1.

## Acceptance tests

| ID | Command or procedure | Expected output | Pass / fail |
|---|---|---|---|
| A1 · Default release | `speca-base` and `speca-default` build commands above, plus `scripts/check-size.sh --sources` | Reference lock2.1 is 1,345,728 B with 489,280 B headroom. Fresh base and candidate report image bytes vs 1,835,008 B and the same image size. Plain bootloader has no linked `ab_exit`. | Pass on same size and both gates OK. Compare app descriptors and image sections for expected build metadata differences if hashes differ. Unexpected code, size or config delta fails. |
| A2 · Real enabled release | `speca-ylite` build and ELF inspection above | `handoff_job` success path delays, calls `ab_boot_arm_handoff_token`, then resets. The linked store writes `0xAB1E0A01` to `0x60008050`. Default ELF has no such store and no reachable Asistente handoff. Real opt-in image is within factory budget, bootloader within 28 KiB and hook linked. | Pass on both ELF findings and both sizes. Missing link/call/store, a write on a failed handoff, or store present in the default path fails. |
| A3 · Default UI | `speca-default` display run and explicit size gate above | Home shows Ajustes and Reloj, Asistente hidden, same 19 frames/gesture and settings flow as lock2.1, scenario complete, 0 `E (` and no panic. | Pass when frames and logs agree. An extra icon, missing frame, error or panic fails. |
| A4 · Cooperative | `x9 a4 "$BL" "$F" "$O0" 45` | Three sequences of factory at 0x410000, token handoff, ota_0 at 0x20000, then factory after restart. | Pass with one authorized OTA boot per handoff and recovery each time. |
| A5 · Mark-valid and restart | `x9 a5 "$BL" "$F" "$O1" 45` | Verified VALID state, restart, no handoff token, factory. Repeat three cycles. | Failure to reach VALID or any otherwise unrequested return to ota_0 fails. |
| A6 · Crash | `x9 a6 "$BL" "$F" "$O2" 45` | Three recoveries to factory after the intentional ota_0 abort. | Intentional fixture abort is expected. A factory panic, boot loop or missing return fails. |
| A7 · Power cycle | `x9 a7 "$BL" "$F" "$O3" 25` then `RESUME=1 SUFFIX=-after x9 a7 "$BL" "$F" "$O3" 25` | First run gets verified VALID and stays in ota_0. Fresh process with the same flash reaches factory first on the power-on reset. | Pass only with the same flash file and factory first in the resumed run. |
| A8 · Interrupted erase | `MUT=midcut x9 a8 "$BL" "$FP" "$O0" 25` | Partially erased fixture boots factory and both otadata sectors end with zero non-FF bytes. | Wrong seed, unexpected preboot OTA, or any surviving non-FF byte fails. |
| A9 · Safety guards | `MUT=corrupt-pt x9 a9pt "$BL" "$FP" "$O0" 25` and `MUT=corrupt-factory x9 a9f "$BL" "$FP" "$O0" 25` | Invalid table warning then stock halt. Corrupt factory warning then ota_0. Otadata is byte-identical to each preboot fixture. | Any otadata change or wrong outcome fails. |
| A10 · Positive seed control | `MUT=seed-valid x9 a10 "$PLAIN" "$FP" "$O3" 25` | Plain bootloader selects seeded VALID ota_0 first and remains there. | Pass if the same kind of seed really selects OTA without Y-lite. |
| A11 · PWR | `speca-pwr` build above. Build x8 ota0 with proposed `-DTEST_MODE=4` and run `x9 a11 "$BL" "$F" "$O4" 25`. | Fixture asserts no events for sub-25 ms glitches, one short for a debounced release below 1,500 ms, one long across 1,500 ms and a 4 s hold, no second event at release, and a fresh short after re-arm. Emit `PWR_VECTORS_PASS`. Enabled GPIO adapter compiles and candidate remains under budget. | Wrong event count/order, no pass marker or GPIO adapter build failure fails. GPIO electrical behavior remains H1. |

## Hardware-only checks for Ignacio / coordinator

| ID | Status | Exact measurement |
|---|---|---|
| H1 · Routing and wake | **UNVERIFIED** | Identify the PCB revision. With USB and battery disconnected, measure continuity from UP1 pin 38/RP5 IRQ side against candidate ESP32 nets and from the T1/R9 SYS_OUT junction to U1 GPIO3. Record continuity/isolation in ohms. On the existing image, passively scope SYS_OUT and 3V3 with GND reference through 10 short presses, recording idle/pressed volts, polarity and bounce. If later approved, use the GPIO3 opt-in diagnostic to confirm one wake/event per press from light sleep and no wake on idle/release. |
| H2 · STORE0 and independent recovery | **UNVERIFIED** | Start with passive observation on the existing image. Compare 3V3 across a PWR hold to actual cutoff and on the next power-on, on battery and with USB if applicable. After QEMU/cross-review and a separately approved diagnostic, capture reset reason and whether a test marker is present in STORE0 **before** Y-lite clears it. Run `esp_restart()` with the marker set (expect rr 0x0C and marker retained), then arm the same marker again and do an AXP cut/re-power (expect rr 0x01 and STORE0 cleared). Record rail-low time and observed reset, marker and partition for each trial. Verify the subsequent full-image test returns to factory after the physical cycle from VALID ota_0 without GPIO0. Report observations, since a retained marker with a true power-on reason must still be rejected. |

## Risks and out of scope

- QEMU models a process power cycle, not AXP rail behavior. Its QIO reads also differ from the device in the flash record. Use the DIO harness for recovery evidence and record the separate real build.
- GPIO3 is a strapping pin. Use input-only after boot, with existing bias and no new pull. Confirm no boot regression with PWR held. Revisions and USB power can change the observed cutoff.
- Y-lite assumes ordinary third-party applications and recoverable flash. Full-image admission and active protection against firmware that modifies the bootloader or factory are separate work.
- Out of scope: board access by the builder, flashing, changes to table Q or default app registration, PMU register writes, changing the power-state UI, Watt firmware tests, Store implementation, TLS/PSRAM tuning (#43), power measurement targets (#46), and gyro calibration (#47).

See [the bootloader review](../REVIEW-Y-lite-bootloader.md), [the x9 results](../QEMU-X9-RESULTS.md), [the flash record](../FLASH-0.4.0-lock2.1.md) and [the roadmap](../ROADMAP.md).
