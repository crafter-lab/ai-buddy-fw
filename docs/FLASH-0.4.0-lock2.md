# 0.4.0-lock1: flash request (NOT executed)

Status: waiting for Ignacio's explicit OK **for each step**. Nothing has been written to the device. Orca's pre-flash verdict is recorded in `docs/council/` (see the lock1 review).

What it is: launcher 0.4.0-lock1 on **Brookesia 0.6** (fallback; 0.8 is no-go on table Q, spec section 14), for `factory` (0x410000) on table Q.
It adds the Reloj app (analog/digital clock + playful eyes) and Ajustes > Reloj. Renders: `docs/renders/lock1-0.6/`.

| File | Size | sha256 |
|---|---|---|
| `factory-launcher-ai-buddy-0.4.0-lock1.bin` | 3,237,328 B | `86311f4160a3f6234fd4ebe5c3070e72fd423b8136e05a5c0df87ee2d924ae9e` |

The binary is not in git; it sits in Ignacio's local `dist/` next to the earlier images.

## Real current device state (as of 2026-12-02 23:40, Lima)
- `ota_0` (0x20000) holds **Watt 0.2.1**, and `otadata` points to it. So the device boots Watt today, not xiaozhi and not the launcher.
- `factory` (0x410000) holds the **launcher 0.3.0-base2** (still intact, but not booted while otadata points to ota_0).
- Backups from before Watt are in `~/build/ai-buddy-fw-backup/pre-watt/` (otadata, nvs, nvs_ext, ota_0 = xiaozhi) and the full 32 MB dump plus slices in `~/build/ai-buddy-fw-backup/`.

## Known behaviour to expect after the flash
The launcher's Asistente app hands off to `ota_0`. `ota_0` now holds Watt, which has no "BOOT returns to launcher" patch. **Opening Asistente will boot Watt and leave the device in Watt until otadata is erased again** (step 3 below, USB needed). Until xiaozhi ab1 is back in `ota_0`, do not tap Asistente. This is the same stuck state as before, not a new fault.

## Commands (variables as in docs/FLASH-AND-ROLLBACK.md)
All backups stay local in `~/build/ai-buddy-fw-backup/`. Never upload or commit them (the repo ignores that folder).
```sh
cd $D && shasum -a 256 -c SHA256SUMS                        # 0. checksums of the images
mkdir -p ~/build/ai-buddy-fw-backup/pre-lock1 && chmod 700 ~/build/ai-buddy-fw-backup/pre-lock1
PL=~/build/ai-buddy-fw-backup/pre-lock1

# 1. backup of what is there now (read only, OK #1 for the USB session)
es read-flash 0x410000 0x3f0000 $PL/factory-base2-0x410000.bin     # must be 4,128,768 B
es read-flash 0xd000   0x2000   $PL/otadata-current-0xd000.bin     # must be 8,192 B (points to ota_0/Watt)
es read-flash 0x9000   0x4000   $PL/nvs-0x9000.bin                 # contains Wi-Fi credentials: local only
es read-flash 0x10000  0x10000  $PL/nvs_ext-0x10000.bin
chmod 600 $PL/*; ls -l $PL; shasum -a 256 $PL/* > $PL/SHA256SUMS
# the factory dump must start with magic E9; compare to the base2 image:
cmp <(head -c 3123872 $PL/factory-base2-0x410000.bin) $D/factory-launcher-ai-buddy-0.3.0-base2.bin && echo "backup == base2"

# 2. write + verify the new launcher (OK #2)
es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock1.bin
es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock1.bin

# 3. only if verify passed: blank otadata so the bootloader picks factory (OK #3)
es erase-region 0xd000 0x2000
es read-flash 0xd000 0x2000 /tmp/otadata-check.bin && python3 -c "import sys;sys.exit(0 if set(open('/tmp/otadata-check.bin','rb').read())=={255} else 1)" && echo otadata blank

# 4. reset and watch about 60 s locally (do not paste the log anywhere: it has the SSID)
$ES --chip esp32s3 --port $PORT --after hard-reset chip-id
```
Check on the device: launcher shows Asistente, Ajustes, Reloj; Reloj opens the analog clock; tap shows the eyes; long press laughs; Ajustes > Reloj > Digital then reopening Reloj shows the digital face. Do not tap Asistente (see above).

## Rollback
- **Launcher back to base2** (only 0x410000): `es write-flash ... 0x410000 $PL/factory-base2-0x410000.bin` then `verify-flash` with the same file.
- **Back to Watt** (device state before this flash): `es write-flash ... 0xd000 $PL/otadata-current-0xd000.bin` then `verify-flash`. Boots `ota_0` (Watt) again; NVS untouched.
- **Back to xiaozhi:** R1 in docs/FLASH-AND-ROLLBACK.md (restore `slices/otadata-0xd000.bin`), but ota_0 holds Watt now, so first restore xiaozhi into ota_0 from `pre-watt/ota0-current.bin` (0x20000) and ask first.
- NVS is never written by steps 2 and 3; the nvs dump in step 1 is only a safety copy.
