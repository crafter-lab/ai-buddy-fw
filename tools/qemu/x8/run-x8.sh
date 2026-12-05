#!/bin/bash
# #8 QEMU tests (docker espressif/idf:v5.5.5, repo mounted at /w). usage: run-x8.sh <label> <factory.bin> <ota0.bin> <seconds>
# env: BOOT=<bootloader.bin> RESUME=1 (reuse the flash file = power cycle) SUFFIX=<log suffix>
# Builds a 16 MB flash image: bootloader (rollback enabled), table Q, factory, ota_0 app.
set -e
L=$1; F=$2; O=$3; S=${4:-45}; source /opt/esp/idf/export.sh >/dev/null 2>&1
B=/w/work/x8/boot; BL=${BOOT:-$B/bootloader.bin}; mkdir -p /w/qemu-run
python /opt/esp/idf/components/partition_table/gen_esp32part.py /w/qemu-run/pt-qemu.csv /w/qemu-run/pt-qemu.bin >/dev/null
ARGS="0x0 $BL 0x8000 /w/qemu-run/pt-qemu.bin 0x410000 $F 0x20000 $O"
[ -n "$RESUME" ] && [ -f /w/qemu-run/flash-$L.bin ] || esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o /w/qemu-run/flash-$L.bin --flash_mode dio --flash_freq 80m --flash_size 16MB $ARGS >/dev/null 2>&1
Q=$(ls -d /opt/esp/tools/qemu-xtensa/*/qemu/bin)/qemu-system-xtensa
timeout $S $Q -nographic -machine esp32s3 -drive file=/w/qemu-run/flash-$L.bin,if=mtd,format=raw -global driver=ssi_psram,property=is_octal,value=true -m 8M > /w/qemu-run/$L${SUFFIX}.log 2>&1 || true
echo "== $L"; grep -a "ab_exit\|X8_\|falling back\|ota data\|Loaded app\|rollback\|ROLLBACK\|abort()\|Rebooting\|boot: " /w/qemu-run/$L${SUFFIX}.log | grep -av "^I (.*) boot: \(ESP-IDF\|compile\|Multicore\|chip\|efuse\|Mini\|Mini\|SPI\|Enabling\|Partition\|End of\|## \)" | head -${LINES_MAX:-60}
