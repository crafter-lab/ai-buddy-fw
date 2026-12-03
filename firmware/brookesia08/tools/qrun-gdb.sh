# QEMU run with a gdb shim: QEMU never reports BBPLL calibration done, so the USB-Serial-JTAG
# connection monitor (secondary console) would spin forever in rtc_clk_bbpll_configure().
# The shim returns early from rtc_clk_bbpll_add_consumer(); the emulated PLL is already running.
T=${1:-600}; TAG=${2:-run2}
source /opt/esp/idf/export.sh >/dev/null 2>&1
B=/w/build-qemu; O=/w/qemu-out; cd $B
esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o $O/flash-$TAG.bin --flash_mode dio --flash_freq 80m --flash_size 16MB \
  0x0 bootloader/bootloader.bin 0x8000 $O/pt16.bin 0x20000 ab_super_spike.bin 0x6a0000 littlefs_data.bin >/dev/null
Q=$(ls -d /opt/esp/tools/qemu-xtensa/*/qemu/bin)/qemu-system-xtensa
timeout $T $Q -nographic -machine esp32s3 -drive file=$O/flash-$TAG.bin,if=mtd,format=raw -global driver=ssi_psram,property=is_octal,value=true -m 8M -s -S > $O/qemu-$TAG.log 2>&1 &
QP=$!
sleep 2
cat > /tmp/shim.gdb <<'G'
set confirm off
set pagination off
target remote :1234
break rtc_clk_bbpll_add_consumer
commands
silent
printf "GDB_SHIM: skip rtc_clk_bbpll_add_consumer\n"
return
continue
end
continue
G
timeout $((T-3)) xtensa-esp32s3-elf-gdb -batch -x /tmp/shim.gdb $B/ab_super_spike.elf > $O/gdb-$TAG.log 2>&1
wait $QP
echo QEMU_DONE >> $O/qemu-$TAG.log
rm -f $O/flash-$TAG.bin
