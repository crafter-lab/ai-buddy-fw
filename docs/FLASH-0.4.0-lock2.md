# 0.4.0-lock2: flash record (EXECUTED 2026-12-03, launcher running)

Status: **done.** lock2 is in `factory` and boots (see the history below). The plan text further down is the original request, kept for reference. Its "current device state" section was **wrong**: see the history.

What it is: launcher 0.4.0-lock2 on **Brookesia 0.6** (fallback; 0.8 is no-go on table Q, spec section 14), for `factory` (0x410000) on table Q.
Same features as lock1 (Reloj app: analog/digital clock + playful eyes, Ajustes > Reloj) plus the SWE and Orca fixes and the size diet (3.24 MB to 1.36 MB). Renders: `docs/renders/lock2-0.6/`.

| File | Size | sha256 |
|---|---|---|
| `factory-launcher-ai-buddy-0.4.0-lock2.bin` | 1,355,008 B | `7c8160619e1d1e5096d44d621a2472b2712c2b256215dee232790cb15b75ac92` |

The binary is not in git; it sits in Ignacio's local `dist/` next to the earlier images.

## What really happened (2026-12-03, Lima, approved by Ignacio for each step)
1. **08:43, read-only backup** to `~/build/ai-buddy-fw-backup/pre-lock1/`. The factory dump matched base2.
2. **08:43, lock2 written and verified at 0x410000**, then **0xd000 to 0xf000 erased**.
3. **08:44, boot check: the board ran Watt, not the launcher.** Read-only checks showed that Watt's desktop app (2026-12-02 ~21:30) had replaced the bootloader at 0x0 (Watt's IDF 5.5.5 build, 16 MB header) and the partition table (Arduino 16 MB: nvs 0x9000/0x5000, otadata 0xe000, app0 0x10000 Watt, app1 0x310000 empty, ffat 0x610000, coredump 0xff0000, **no factory**).
   - The lock2 write landed in Watt's empty app1.
   - The erase hit the last, empty page of Watt's NVS and sector 0 of Watt's otadata.
   - Watt kept booting. Analysis and Orca's recovery plan: `docs/REVIEW-Y-lite-bootloader.md`.
4. **09:25 to 09:29, recovery** (Ignacio OK, ota_0 = xiaozhi). Backups are local only, in `~/build/ai-buddy-fw-backup/pre-recovery/` (600 permissions, SHA256SUMS).
   1. eFuse summary, read-only: no secure boot, no flash encryption (`SPI_BOOT_CRYPT_CNT` 0), download modes enabled, all key purposes USER.
   2. Read-only backup of 0x0 to 0x10000, Watt app0 (3 MB, equal to `watt.bin`) and ffat (0x610000, 0x9e0000).
   3. `pre-watt/ota0-current-full.bin` (2,981,888 B, sha256 `ea43d8af...944580c`) written and verified at 0x20000.
   4. `pre-watt/nvs.bin` at 0x9000 and `pre-watt/nvs_ext.bin` at 0x10000, written and verified.
   5. Assets at 0x800000 checked: internally consistent (header checksum valid, 24 files). It differs from `dist/assets-xiaozhi-v2.5.2-es-ES.bin` in 2,049 bytes across 4 sectors, so it is a different revision, not damage. Left untouched.
   6. lock2 at 0x410000 re-verified (digest matched). Otadata 0xd000/0x2000 erased and confirmed blank.
   7. **Last, in one command:** `write-flash --flash-mode dio --flash-freq 80m --flash-size 32MB 0x0 dist/bootloader-ALT-idf5.5.5-32MBhdr.bin 0x8000 dist/partition-table-Q.bin`, then verify-flash (digest matched). The header read back as `e9 03 02 5f`, and 0x8000 equals table Q.
5. **09:30, boot check (summary only, the log stays local):** `SPI Flash Size: 32MB`, 8-entry table Q, "Defaulting to factory image", app loaded from 0x410000, `App version: ai-buddy-launcher-0.4.0-lock2`. 0 errors and no panic, abort or WDT in 45 s. ota_0 (xiaozhi) and factory re-verified afterwards (digest matched).

Leftovers:
- 0xf000 (`phy_init` in table Q) still holds 4 bytes from Watt's otadata. The image does not read PHY data from that partition, so this is harmless.
- Watt's BLE bond is gone (Watt's NVS was replaced by the pre-Watt NVS).
- Watt's native state can be restored from `pre-recovery/` if ever needed (not planned: Watt has no license).

## Device state assumed by the original request (2026-12-02 23:40, Lima; WRONG, see above)
- `ota_0` (0x20000) holds **Watt 0.2.1**, and `otadata` points to it. So the device boots Watt today, not xiaozhi and not the launcher.
- `factory` (0x410000) holds the **launcher 0.3.0-base2** (intact, but not booted while otadata points to ota_0).
- Backups from before Watt are in `~/build/ai-buddy-fw-backup/pre-watt/` (otadata, nvs, nvs_ext, ota_0 = xiaozhi; use `ota0-current-full.bin`, NOT `ota0-current.bin`, which is truncated by 1,904 B) and the full 32 MB dump plus slices in `~/build/ai-buddy-fw-backup/`.

## Known behaviour to expect after the flash
The launcher's Asistente app hands off to `ota_0`, which now holds Watt. Since lock2 the handoff blanks otadata first and selects `ota_0` as PENDING_VERIFY (design X, `ab_boot.c`). If Watt never marks itself valid, a reset or power cut returns to the launcher. **If Watt marks itself valid (Arduino-ESP32 does this before `setup()` unless the sketch opts out), the device stays in Watt until otadata is erased over USB (step 3).** QEMU could not settle this: Watt asserts at start-up in QEMU before reaching that code. The universal PWR exit (#8, design Y-lite) is only prototyped in QEMU and is **not** in this image. Until then, do not tap Asistente unless a USB cable and this doc are at hand.

## Commands (variables as in docs/FLASH-AND-ROLLBACK.md)
All backups stay local in `~/build/ai-buddy-fw-backup/`. Never upload or commit them (the repo ignores that folder).
```sh
cd $D && shasum -a 256 -c SHA256SUMS                        # 0. checksums of the images
mkdir -p ~/build/ai-buddy-fw-backup/pre-lock1 && chmod 700 ~/build/ai-buddy-fw-backup/pre-lock1
PL=~/build/ai-buddy-fw-backup/pre-lock1
FL="--flash-mode keep --flash-freq keep --flash-size keep"  # never let esptool rewrite the image header

# 1. backup of what is there now (read only, OK #1 for the USB session). The factory region FIRST.
es read-flash 0x410000 0x3f0000 $PL/factory-base2-0x410000.bin     # must be 4,128,768 B
es read-flash 0xd000   0x2000   $PL/otadata-current-0xd000.bin     # must be 8,192 B (points to ota_0/Watt)
es read-flash 0x9000   0x4000   $PL/nvs-0x9000.bin                 # contains Wi-Fi credentials: local only
es read-flash 0x10000  0x10000  $PL/nvs_ext-0x10000.bin
chmod 600 $PL/*; ls -l $PL; shasum -a 256 $PL/* > $PL/SHA256SUMS
# the factory dump must start with magic E9 and equal the base2 image:
cmp <(head -c 3123872 $PL/factory-base2-0x410000.bin) $D/factory-launcher-ai-buddy-0.3.0-base2.bin && echo "backup == base2"

# 2. write + verify the new launcher (OK #2)
es write-flash  $FL 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock2.bin
es verify-flash $FL 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock2.bin

# 3. only if verify passed: blank otadata so the bootloader picks factory (OK #3)
es erase-region 0xd000 0x2000
es read-flash 0xd000 0x2000 $PL/otadata-after-erase.bin && python3 -c "import sys;sys.exit(0 if set(open(sys.argv[1],'rb').read())=={255} else 1)" $PL/otadata-after-erase.bin && echo otadata blank

# 4. reset and watch about 60 s locally (do not paste the log anywhere: it has the SSID)
$ES --chip esp32s3 --port $PORT --after hard-reset chip-id
```
Check on the device: launcher shows Asistente, Ajustes, Reloj; the status bar shows no wrong time before Wi-Fi sync; Reloj opens the analog clock (hidden hands until the time is real, then hands); tap shows the eyes; long press laughs; Ajustes > Reloj > Digital then reopening Reloj shows the digital face (`--` until synced). Do not tap Asistente (see above).

## Rollback
All with `$FL` and followed by `verify-flash` with the same file.
- **Launcher back to base2** (only 0x410000): `es write-flash $FL 0x410000 $PL/factory-base2-0x410000.bin`.
- **Back to Watt** (device state before this flash): `es write-flash $FL 0xd000 $PL/otadata-current-0xd000.bin`. Boots `ota_0` (Watt) again; NVS untouched.
- **Back to xiaozhi:** `ota_0` holds Watt now, so first restore xiaozhi into ota_0 from `~/build/ai-buddy-fw-backup/pre-watt/ota0-current-full.bin` at 0x20000 (2,981,888 B; identical to `dist/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin` over its first 2,975,600 B), verify, then R1 in docs/FLASH-AND-ROLLBACK.md (otadata). Ask first.
- NVS is never written by steps 2 and 3; the nvs dump in step 1 is only a safety copy.
