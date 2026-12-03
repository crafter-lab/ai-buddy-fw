# 0.4.0-lock1: flash request (NOT executed)

Status: waiting for Orca's pre-flash review and Ignacio's explicit OK **for each step**. Nothing has been written to the device.

What it is: launcher 0.4.0-lock1 on **Brookesia 0.6** (fallback; 0.8 is no-go on table Q, spec section 14), for `factory` (0x410000) on table Q.
It adds the Reloj app (analog/digital clock + playful eyes) and Ajustes > Reloj. Renders: `docs/renders/lock1-0.6/`.

| File | Size | sha256 |
|---|---|---|
| `factory-launcher-ai-buddy-0.4.0-lock1.bin` | 3,237,328 B | `86311f4160a3f6234fd4ebe5c3070e72fd423b8136e05a5c0df87ee2d924ae9e` |

The binary is not in git; it sits in Ignacio's local `dist/` next to the earlier images (same place as 0.3.0-base2).

## Device state to start from
The device is stuck in xiaozhi (`ota_0`) after opening Asistente: holding BOOT 3 s does not return. Step 3 below (blank otadata) is what brings it back to the launcher; it does not touch NVS, ota_0 or assets.

## Commands (variables as in docs/FLASH-AND-ROLLBACK.md)
```sh
cd $D && shasum -a 256 -c SHA256SUMS                       # 0. checksums
# 1. write launcher to factory (OK #1)
es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock1.bin
# 2. verify
es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-0.4.0-lock1.bin
# 3. only if verify passed: blank otadata so the bootloader picks factory (OK #2)
es erase-region 0xd000 0x2000
es read-flash 0xd000 0x2000 /tmp/otadata-check.bin && python3 -c "import sys;sys.exit(0 if set(open('/tmp/otadata-check.bin','rb').read())=={255} else 1)" && echo otadata blank
# 4. reset and watch about 60 s locally (do not paste the log anywhere: it has the SSID)
$ES --chip esp32s3 --port $PORT --after hard-reset chip-id
```
Check on the device: launcher shows Asistente, Ajustes, Reloj; Reloj opens the analog clock; tap shows the eyes; long press laughs; Ajustes > Reloj > Digital then reopening Reloj shows the digital face.

## Rollback
- To 0.3.0-base2: repeat steps 1-2 with `factory-launcher-ai-buddy-0.3.0-base2.bin`.
- To xiaozhi: R1 in docs/FLASH-AND-ROLLBACK.md (restore otadata slice).
