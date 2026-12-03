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
