#!/bin/bash
# usage: run.sh <build_dir_rel_to_/w> <seconds> <out>
B=/w/$1; T=$2; O=/w/qemu-run/$3
source /opt/esp/idf/export.sh >/dev/null 2>&1
cd $B
python /opt/esp/idf/components/partition_table/gen_esp32part.py /w/qemu-run/pt-qemu.csv /w/qemu-run/pt-qemu.bin >/dev/null 2>&1
esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o /w/qemu-run/flash-$3.bin --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 bootloader/bootloader.bin 0x8000 /w/qemu-run/pt-qemu.bin 0x410000 ${4:-esp-brookesia.bin} >/dev/null 2>&1
Q=$(ls -d /opt/esp/tools/qemu-xtensa/*/qemu/bin)/qemu-system-xtensa
timeout $T $Q -nographic -machine esp32s3 -drive file=/w/qemu-run/flash-$3.bin,if=mtd,format=raw -global driver=ssi_psram,property=is_octal,value=true -m ${PSRAM:-8M} > $O 2>&1
echo QEMU_DONE $? >> $O
