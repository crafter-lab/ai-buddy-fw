# 0.4.0-lock2: flash request (NOT executed)

Status: waiting for Ignacio's explicit OK **for each step**. Nothing has been written to the device. Replaces the lock1 request (lock1 was never flashed). Orca's pre-flash verdict (OK-TO-ASK, with the must-fix items applied here) is in `docs/council/`.

What it is: launcher 0.4.0-lock2 on **Brookesia 0.6** (fallback; 0.8 is no-go on table Q, spec section 14), for `factory` (0x410000) on table Q.
Same features as lock1 (Reloj app: analog/digital clock + playful eyes, Ajustes > Reloj) plus the SWE and Orca fixes and the size diet (3.24 MB to 1.36 MB). Renders: `docs/renders/lock2-0.6/`.

| File | Size | sha256 |
|---|---|---|
| `factory-launcher-ai-buddy-0.4.0-lock2.bin` | 1,355,008 B | `7c8160619e1d1e5096d44d621a2472b2712c2b256215dee232790cb15b75ac92` |

The binary is not in git; it sits in Ignacio's local `dist/` next to the earlier images.

## Real current device state (as of 2026-12-02 23:40, Lima)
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
