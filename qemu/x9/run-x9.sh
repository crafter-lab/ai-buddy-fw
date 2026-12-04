#!/bin/bash
# #8 Y-lite QEMU tests (docker espressif/idf:v5.5.5; $W = work dir mounted at /w, repo at /r).
# usage: run-x9.sh <label> <bootloader.bin> <factory.bin> <ota0.bin> <seconds>   env: MUT=<mutation> RESUME=1 (power cycle: reuse flash file)
set -e
L=$1; BL=$2; F=$3; O=$4; S=${5:-30}; source /opt/esp/idf/export.sh >/dev/null 2>&1
D=/w/work/x9/run; mkdir -p $D
python /opt/esp/idf/components/partition_table/gen_esp32part.py /r/qemu/pt-qemu.csv $D/pt.bin >/dev/null
if [ -z "$RESUME" ] || [ ! -f $D/flash-$L.bin ]; then
  esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o $D/flash-$L.bin --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 $BL 0x8000 $D/pt.bin 0x410000 $F 0x20000 $O >/dev/null 2>&1
  [ -n "$MUT" ] && python /r/qemu/x9/mutate.py $D/flash-$L.bin $MUT
fi
Q=$(ls -d /opt/esp/tools/qemu-xtensa/*/qemu/bin)/qemu-system-xtensa
SUF=${SUFFIX:-}
timeout $S $Q -nographic -machine esp32s3 -drive file=$D/flash-$L.bin,if=mtd,format=raw -global driver=ssi_psram,property=is_octal,value=true -m 8M < /dev/null > $D/$L$SUF.log 2>&1 || true
echo "== $L$SUF"
grep -a "ab_exit\|X8_\|partition table\|Partition table\|rst:\|Rebooting\|boot: Loaded\|boot: .*image\|Image\|checksum\|abort()" $D/$L$SUF.log | grep -av "X8_OTA0 alive" | head -${LINES_MAX:-40}
python - <<PY
d=open("$D/flash-$L.bin","rb").read()[0xd000:0xf000]
print("otadata after: non-FF bytes =", sum(1 for c in d if c!=0xff))
PY
