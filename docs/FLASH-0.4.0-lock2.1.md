# 0.4.0-lock2.1: flash record (Asistente hidden)

Standing authorization (Ignacio, 2026-12-03 09:49 Lima, t1031u): flash each new launcher build to `factory` (0x410000) as long as the backups exist and verify. **Bootloader (0x0), partition table (0x8000), ota_0, assets and storage are never touched by this flow.**

Pre-flash gate, run before EVERY flash (all must pass or the flash does not happen):
```sh
cd ~/build/ai-buddy-fw-backup
(cd pre-lock1   && shasum -a 256 -c SHA256SUMS)     # factory-base2, otadata, nvs, nvs_ext dumps
(cd pre-recovery && shasum -a 256 -c SHA256SUMS)    # Watt layout dumps (0x0-0x10000, app0, ffat)
shasum -a 256 pre-watt/ota0-current-full.bin        # must start with ea43d8af (xiaozhi ota_0 backup; NOT ota0-current.bin)
bash ~/build/ai-buddy-fw-repo/scripts/check-size.sh <image.bin> factory
```
Flash (same flags as docs/FLASH-AND-ROLLBACK.md):
```sh
es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x410000 <image.bin>
es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 <image.bin>
# otadata is already blank on a healthy table Q device (checked read-only first); if it is not, erase 0xd000 0x2000 and read back all 0xFF
```
Rollback for the launcher: write the previous image back at 0x410000 (`dist/factory-launcher-ai-buddy-0.4.0-lock2.bin`, sha256 `7c8160619e1d1e5096d44d621a2472b2712c2b256215dee232790cb15b75ac92`, or `pre-lock1/factory-base2-0x410000.bin`).

Y-lite bootloader: NOT flashed. It still needs Ignacio's OK for 0x0 (see `docs/REVIEW-Y-lite-bootloader.md`, `docs/QEMU-X9-RESULTS.md`).

## Flashed (2026-12-03 10:28 America/Lima)
Backups verified first (pre-lock1, pre-recovery, pre-watt `ea43d8af`), previous factory (lock2) dumped to `pre-lock21/` (local, not in git), otadata read back blank (0 non-FF bytes). `write-flash` 0x410000 (837,625 B compressed), `verify-flash` digest matched, hard reset: `Defaulting to factory image`, `App version: ai-buddy-launcher-0.4.0-lock2.1`, 0 `E (` lines, no panic. Wi-Fi reconnected, Reloj app ran. Bootloader and table untouched.

## Y-lite bootloader flashed at 0x0 (2026-12-03, America/Lima, Ignacio's OK t1042u)
- `espefuse summary` (read-only): SECURE_BOOT_EN=False, SPI_BOOT_CRYPT_CNT=Disable, WR_DIS=0, download mode and USB-Serial-JTAG download enabled, JTAG not disabled, VDD_SPI 3.3 V. Nothing blocked a plain bootloader write.
- Backup of the old bootloader (0x0..0x8000, read twice, identical): sha256 `75fb4e4465094e4e9ff765738fcb560b7fd5e8bb755a981f43fb75b64f132fb8` (local only; equals `dist/bootloader-ALT-idf5.5.5-32MBhdr.bin` plus 0xFF padding). All other backups re-verified OK before the write.
- Built from the exact device config (`launcher-175c-q` sdkconfig, which reproduces the ALT bootloader byte for byte without the hook) plus `ylite/bootloader_components/ab_exit`: 23,376 B (0x5b50, 29% of the 0x8000 bootloader space free). Header e9 03 02 5f unchanged.
- `write-flash 0x0` (only 23,376 B), `verify-flash` digest matched. Table, factory, NVS, otadata not written.
- Boot: `Defaulting to factory image`, `App version: ai-buddy-launcher-0.4.0-lock2.1`, 0 `E (` lines, no panic, no `ab_exit` line (cold boot with blank otadata is silent by design), otadata still blank, Wi-Fi reconnected.
- QEMU caveat: under QEMU this exact QIO-config bootloader logs `blanking otadata` at a cold boot with blank otadata (the DIO test bootloaders `bY16/bY32` are silent). On the real device it is silent, so it looks like a QEMU QIO flash-read artifact; the hook's token path on hardware is NOT verified (lock2.1 never arms it).
