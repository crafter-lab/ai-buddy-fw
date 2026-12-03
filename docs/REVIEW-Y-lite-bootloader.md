# Review: #8 Design Y-lite in the 2nd-stage bootloader

Status: **review only** (the plain-bootloader recovery path was executed on 2026-12-03 09:25 to 09:30 Lima with Ignacio's OK; see `docs/FLASH-0.4.0-lock2.md`. Y-lite is still NO-GO), approved by Ignacio on 2026-12-03 ("3. dale"). Nothing in this review writes to the device, and 0x0/0x8000 were not touched.
Reviewer: Orca (Antigravity tab, **Gemini 4 Neon (High)**), read-only, 2026-12-03 08:53 Lima. Brief and full reply live in Ignacio's local `docs-council/COUNCIL-YLITE-{BRIEF,REPLY}.md`. Code under review: `firmware/launcher/ylite/bootloader_components/ab_exit/` plus `firmware/launcher/components/ai_buddy_apps/ab_boot.{c,h}`. QEMU evidence: `docs/QEMU-X8-RESULTS.md`.

## Verdict
- **(a) Ship Y-lite now in the bootloader: NO-GO.** 2 blockers, 2 must-fix, 2 nits (below).
- **(b) Re-flash the plain, proven 32 MB IDF 5.5.5 bootloader (`dist/bootloader-ALT-idf5.5.5-32MBhdr.bin`) and table Q first, then ship a hardened Y-lite together with a Y-lite launcher (`0.4.0-lock3`) once the QEMU gaps below are closed: GO.** This still needs Ignacio's explicit OK for each write.

## Design recap (+624 B in the bootloader)
`bootloader_after_init()` runs after flash/cache init and before slot selection. The launcher arms a one-shot token (`RTC_CNTL_STORE0_REG = 0xAB1E0A01`) right before its own `esp_restart()`. On boot, the hook reads the token and clears it. If the token is present and the reset reason is SW (`0x0C` from `esp_restart()`, or `0x03`), it lets the stock logic boot `ota_0`. Any other boot (power cut, WDT, brownout, panic, or the app resetting itself) with a non-blank otadata and a bootable factory image blanks otadata, so factory (the launcher) runs. That gives a universal exit even when `ota_0` marks itself valid (Arduino-ESP32/Watt, xiaozhi ab1).

Verified by Orca: hook timing; `STORE0` is unused by the ROM, our bootloader, lock2, xiaozhi and watt.bin (binary scan); `STORE0` survives a SW reset and clears on power-on or brownout; it fits with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`.

## Findings
1. **BLOCKER:** lock2 never calls `ab_boot_arm_handoff_token()` and is not built with `AB_BOOT_YLITE=1` (`ai_buddy_apps.cpp` `handoff_job`). With a Y-lite bootloader, `ota_0` would be unlaunchable. Fix: build lock3 with the define and arm the token after the 300 ms delay, immediately before `esp_restart()`.
2. **BLOCKER:** The partition table is not verified and the erase range is not validated before `bootloader_flash_erase_range()`. A corrupt 0x8000 could make the hook erase arbitrary flash. Fix: `esp_partition_table_verify()`, and bail out unless `od_off >= 0x9000`, it is 4 KB aligned, `od_len == 0x2000`, and `f_off` is 64 KB aligned and `>= 0x10000`. Optionally mmap the table instead of putting 3 KB on the bootloader stack.
3. **MUST-FIX:** The factory check reads only the magic byte `0xE9`. Use `esp_image_verify(ESP_IMAGE_VERIFY_SILENT)`.
4. **MUST-FIX:** Run `is_blank(otadata)` first, so a normal cold boot costs 0 extra reads or verifies. Use `allow_decrypt` consistently (true for the factory and table reads, false for the blank check).
5. NIT: log the result of the erase call.
6. NIT: document that `STORE0` is zeroed on every boot.

## Brick scenarios and USB recovery
The ROM download mode (hold BOOT, tap RESET) is masked silicon. It recovers every case below **unless security eFuses are burned**.

| Scenario | Likelihood | Effect | Recovery |
|---|---|---|---|
| Bad bootloader at 0x0 (wrong header, e.g. 16 MB on table Q) | low with image-info + verify | ROM or partition-table boot failure | USB rewrite of 0x0 |
| Power loss during the 0x0 write (~22 KB, <0.5 s) | low | unbootable | USB rewrite of 0x0 |
| Power loss mid otadata erase | very low | CRC-invalid otadata | self-heals on the next power-on (same path); USB also works |
| Factory has the magic byte but a corrupt body | low with verify-flash | falls through to ota_0 or bootloops | USB rewrite of factory |
| Corrupt table at 0x8000 | low | **current code may erase the wrong sectors**; after fix 2, it bails out | USB rewrite of 0x8000 |
| Token false negative (lock2 + Y-lite) | high if mismatched | ota_0 unlaunchable | reflash the launcher |
| Secure boot / flash-encryption / download-disable eFuses burned | negligible (dev board) | **only irreversible vector** | none |

Before any 0x0 write, run a read-only `espefuse summary` and confirm that `DIS_DOWNLOAD_MODE`, `DIS_USB_SERIAL_JTAG_DOWNLOAD_MODE` and `SECURE_BOOT_EN` are False and `SPI_BOOT_CRYPT_CNT` is 0. **This has not been run yet.**

## Real device state found on 2026-12-03 (corrects FLASH-0.4.0-lock2.md)
Read-only checks at 08:44 Lima show that the board is **not on table Q**. Watt's desktop app flashed its full image after the reviewed plan, including Watt's bootloader at 0x0 (IDF v5.5.5, 16 MB header `0x4f`) and the Arduino 16 MB table at 0x8000:

| Partition | Offset / size | Contents |
|---|---|---|
| nvs | 0x9000 / 0x5000 | Watt NVS |
| otadata | 0xe000 / 0x2000 | Watt otadata |
| app0 | 0x10000 / 0x300000 | Watt (starts with watt.bin) |
| app1 | 0x310000 / 0x300000 | empty (no image magic) |
| ffat | 0x610000 / 0x9e0000 | Watt ffat |
| coredump | 0xff0000 / 0x10000 | coredump |

The table has no factory partition. So the lock2 flash, which followed the table Q plan, did this:
- It **wrote and verified lock2 at 0x410000**. That area is inside Watt's empty app1, so it is harmless.
- It **erased 0xd000 to 0xf000**. That range is the last page of Watt's NVS (it held only an 8-byte page header) plus sector 0 of Watt's otadata. The exact 8 KB from before the erase are saved locally.
- **Watt still boots** (app0, BLE paired) and **the launcher does not**. Getting the launcher back requires rewriting 0x0 and 0x8000, which is exactly the decision this review covers.

Also note:
- Watt's app0 overwrote table Q's nvs_ext and ota_0 (0x10000 to 0x30ffff).
- Watt's ffat overlaps table Q's assets at 0x800000. Check that region against `dist/assets-xiaozhi-v2.5.2-es-ES.bin` before relying on xiaozhi assets.

## Recovery path to table Q + plain bootloader + lock2 (Orca, needs an OK for each write)
Port on this Mac: `/dev/cu.usbmodem101`. Orca's draft says `usbmodem1101`, which is wrong.
1. Read-only steps: `espefuse summary`, and `read-flash 0x0 0x10000` to `~/build/ai-buddy-fw-backup/pre-tableQ-watt-0x0-0x10000.bin`. This captures Watt's bootloader, table, 20 KB NVS (with its BLE bond) and otadata in one file.
2. `verify-flash 0x410000` against lock2. This is expected to pass, since it was verified today.
3. Stage ota_0 at 0x20000 (`--flash-mode/freq/size keep`, verify):
   - Recommended: xiaozhi `dist/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin`, plus a check or re-flash of assets at 0x800000.
   - Alternative: `watt-test/watt.bin`. In that case, do not tap Asistente until Y-lite ships, because Watt marks itself valid.
4. Restore table Q NVS from `pre-watt/nvs.bin` (0x9000) and `pre-watt/nvs_ext.bin` (0x10000). This drops Watt's BLE bond.
5. `erase-region 0xd000 0x2000`, then read back and confirm it is all 0xFF.
6. **Last**, in one command: `write-flash --flash-mode dio --flash-freq 80m --flash-size 32MB --verify 0x0 dist/bootloader-ALT-idf5.5.5-32MBhdr.bin 0x8000 dist/partition-table-Q.bin`. Then confirm the header bytes `e9 03 02 5f`. The non-bootable window is about 0.5 s.
7. Serial smoke check (summarised, never pasted): 32 MB, an 8-entry table Q, "Defaulting to factory", and lock2 reaching Home.

Rollback at any point before step 6: restore 0xd000 from `pre-lock1/otadata-current-0xd000.bin`. After step 6: restore `pre-tableQ-watt-0x0-0x10000.bin` at 0x0 to get Watt's native state back. Watt's app0 is only intact if steps 3 and 4 were not run, otherwise re-flash watt.bin at 0x10000.

## QEMU test plan before any Y-lite flash (lock3)
1. Build the real launcher with `AB_BOOT_YLITE=1` and the token armed, plus the 32 MB Y-lite bootloader (rollback on, header byte 0x5f). Run factory, then Asistente, then ota_0, then a power cycle, and confirm it lands in factory. QEMU caps flash at 16 MB, so test the same `ab_exit.o` with a 16 MB header and diff it against the 32 MB build: only the header byte and the checksum/SHA should differ.
2. Simulate a power cut mid-erase: put a CRC-bad sector 0 and a VALID sector 1 in otadata. Confirm both sectors get blanked and factory boots.
3. Corrupt the table at 0x8000: confirm the hardened hook returns without erasing anything.
4. Corrupt the factory tail (keeping the magic byte): confirm otadata stays untouched and ota_0 boots.
5. Run the real watt.bin in ota_0 under table Q + Y-lite with `RESUME=1`, and explain the `cached disabled` assert seen in t5 (16 vs 32 MB header or PSRAM flags).
6. Hardware only, after approval: on serial, confirm that an AXP2101 power cut gives rr=0x01 with STORE0 cleared, and that `esp_restart()` gives 0x0C with STORE0 kept.

## Not verified
- eFuse state.
- Whether assets at 0x800000 survived Watt's ffat.
- STORE0 and reset-reason behaviour on the real AXP2101 power cut.
- Watt's behaviour under table Q on the real board.
