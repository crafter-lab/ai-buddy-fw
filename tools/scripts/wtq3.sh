#!/bin/bash
# usage: wtq3.sh <worktree-path> <label> <qemu-seconds> [extra idf.py -D flags...]
# Builds the launcher of a worktree WITH the in-tree QEMU harness (-DAB_QEMU=1, partial-render virtual display), runs it in QEMU
# (stdin closed) and decodes the frames. Output: work/wtq3-<label>/, qemu-run/wtq3-<label>.log, frames in qemu-run/wtq3-<label>-frames/.
# Env OVERLAY=<dir> rsynced over the sources (PRIVATE art, never committed). One heavy job at a time.
set -e
WT=$1; L=$2; S=$3; shift 3; B=$HOME/build/ai-buddy-fw/work; W=$B/wtq3-$L; R=$WT/firmware/launcher
if [ ! -d $W ]; then mkdir -p $W; rsync -a --exclude build --exclude components/ai_buddy_apps --exclude main $B/launcher-opt/ $W/; fi
rsync -a --delete $R/components/ai_buddy_apps/ $W/components/ai_buddy_apps/; rsync -a --delete $R/main/ $W/main/
cp $R/version.txt $W/ 2>/dev/null || true
cp $R/sdkconfig.defaults $W/sdkconfig.defaults; [ -f $R/sdkconfig.defaults.opt ] && cat $R/sdkconfig.defaults.opt >> $W/sdkconfig.defaults || true
cat >> $W/sdkconfig.defaults <<'QCFG'
# QEMU harness only (no PSRAM XIP, heap poisoning on)
# CONFIG_SPIRAM_FETCH_INSTRUCTIONS is not set
# CONFIG_SPIRAM_RODATA is not set
# CONFIG_SPIRAM_XIP_FROM_PSRAM is not set
CONFIG_HEAP_POISONING_COMPREHENSIVE=y
QCFG
[ -n "$OVERLAY" ] && rsync -a $OVERLAY/ $W/ || true
rm -rf $W/bootloader_components; rm -f $W/sdkconfig; mkdir -p $HOME/build/ai-buddy-fw/qemu-run
FL="-DAB_QEMU=1 $*"
docker run --rm -v $HOME/build/ai-buddy-fw:/w -w /w/work/wtq3-$L espressif/idf:v5.5.5 bash -lc "source /opt/esp/idf/export.sh >/dev/null 2>&1 && idf.py set-target esp32s3 >/dev/null 2>&1 && idf.py $FL build 2>&1 | tail -12" | tee $HOME/build/ai-buddy-fw/work/size/wtq3-$L-build.log
[ -f $W/build/esp-brookesia.bin ] || { echo "BUILD FAILED"; exit 1; }
docker run --rm -v $HOME/build/ai-buddy-fw:/w espressif/idf:v5.5.5 bash -c "bash /w/qemu-tools/run-lock1.sh work/wtq3-$L/build $S wtq3-$L.log < /dev/null"
LOG=$HOME/build/ai-buddy-fw/qemu-run/wtq3-$L.log
echo "frames: $(grep -ac FBEND $LOG)  E-lines: $(grep -ac 'E (' $LOG)  panic: $(grep -aciE 'Guru|abort\(\)|Backtrace' $LOG)  done: $(grep -ac 'scenario done' $LOG)"
grep -a "AB_PARTIAL_CHECK\|AB_UNALIGNED" $LOG | sed 's/\x1b\[[0-9;]*m//g' | sort | uniq -c | head -60
python3 $HOME/build/ai-buddy-fw/qemu-run/fbdecode.py $LOG $HOME/build/ai-buddy-fw/qemu-run/wtq3-$L-frames | tail -3
