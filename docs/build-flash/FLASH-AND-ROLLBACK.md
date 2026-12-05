# Flash and rollback

**Every write to the device needs the owner's explicit OK for that step.** Do not flash from an unattended script.
Never publish or upload the full-flash backup or any slice of it: NVS holds Wi-Fi credentials. Never paste serial logs anywhere (they contain the SSID).

```sh
ES=<PATH_TO>/esptool            # esptool 5.x
PORT=<PORT>                     # e.g. /dev/cu.usbmodemXXXX ; re-detect with: ls /dev/cu.usbmodem*
D=<PATH_TO>/dist                # directory with the binaries from the GitHub Release
BK=<PATH_TO>/full-32MB-backup.bin   # your own full dump, kept OUTSIDE the repo
S=<PATH_TO>/slices                  # slices cut from BK, outside the repo, chmod 700
es() { $ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after no-reset "$@"; }
```

Always: `cd $D && shasum -a 256 -c SHA256SUMS` first. Never use `idf.py flash` or `merged-binary.bin` (see BUILD.md). Never use `--erase-all`.
Download mode if the port does not appear: hold BOOT, tap RESET, release BOOT.

## 0. Backup (read only)
```sh
$ES --chip esp32s3 --port $PORT --baud 921600 read-flash 0 0x2000000 $BK && chmod 600 $BK
shasum -a 256 $BK
mkdir -p $S && chmod 700 $S
dd if=$BK of=$S/otadata-0xd000.bin bs=4096 skip=13 count=2    # must be 8192 B
dd if=$BK of=$S/0x0-0x9000.bin     bs=4096 skip=0  count=9    # bootloader + original table, must be 36864 B
dd if=$BK of=$S/0xd000-0x10000.bin bs=4096 skip=13 count=3    # otadata + phy_init, must be 12288 B
```
The slices exclude `nvs` (0x9000-0xd000), which can change after the dump.

## A. Launcher only (what was done for 0.3.0-base2)
Precondition: partition table Q and a 32 MB-header bootloader already on the device; xiaozhi in `ota_0` stays untouched.
```sh
es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-<VERSION>.bin
es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 $D/factory-launcher-ai-buddy-<VERSION>.bin
# only if verify passed: erase otadata so the bootloader falls back to factory
es erase-region 0xd000 0x2000
es read-flash 0xd000 0x2000 /tmp/otadata-check.bin && python3 -c "import sys;sys.exit(0 if set(open('/tmp/otadata-check.bin','rb').read())=={255} else 1)" && echo otadata blank
$ES --chip esp32s3 --port $PORT --after hard-reset chip-id   # hard reset; then capture serial ~60 s: no panic, stack HWM line, boots from factory
```

## B. Add the patched xiaozhi (ab1) to ota_0 (needs a separate OK)
```sh
es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x20000 $D/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin
es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x20000 $D/ota0-xiaozhi-v2.5.2-ab1-175c-es-ES.bin
```
With ab1, holding BOOT 3 s and releasing returns to the launcher.

## Rollback
- **R1, back to xiaozhi (otadata only, 8 KB):**
  ```sh
  es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0xd000 $S/otadata-0xd000.bin
  es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0xd000 $S/otadata-0xd000.bin
  ```
  xiaozhi boots again from `ota_0` with its Wi-Fi and activation (NVS untouched).
- **R2, undo the table/bootloader change (not NVS, not ota_0, not assets):**
  ```sh
  es write-flash  --flash-mode keep --flash-freq keep --flash-size keep 0x0 $S/0x0-0x9000.bin 0xd000 $S/0xd000-0x10000.bin
  es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 $S/0x0-0x9000.bin 0xd000 $S/0xd000-0x10000.bin
  ```
  Bootloader and table are restored together (a 16 MB bootloader must not meet a table that declares `storage` at 32 MB).
- **R3, full restore (also brings back the NVS of the dump time; ask first):**
  ```sh
  es write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 $BK
  es verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 $BK
  ```
The ROM USB-JTAG of the ESP32-S3 cannot be overwritten, so R3 is always possible.

## Order that has been proven
1. Bootloader (IDF 5.5.5, 32 MB header) + table Q + launcher in factory, device still boots xiaozhi.
2. Blank otadata -> boots the launcher; cold boot check (hold PWR 4 s, power on).
3. (optional) ab1 xiaozhi in ota_0.

Original plans, in Spanish, with exact historical checksums: `docs/history/FLASH-AND-ROLLBACK-PLAN-NOT-EXECUTED-v2.md`.
