#!/bin/bash
# usage: wtqemu.sh <worktree-path> <label> <qemu-seconds> [extra idf.py -D flags...]
# Builds the worktree launcher WITH the lock2.1 QEMU display/gesture harness (qemu/launcher-lock21-qemu-harness.patch applied to a scratch copy; falls back with a clear error if hunks fail),
# runs it in QEMU (stdin closed) and decodes the frames. Output: work/wtq-<label>/ , qemu-run/wtq-<label>.log, frames in qemu-run/wtq-<label>-frames/. Env OVERLAY/YLITE_BL as wtbuild.sh.
set -e
WT=$1; L=$2; S=$3; shift 3; B=$HOME/build/ai-buddy-fw/work; W=$B/wtq-$L; R=$WT/firmware/launcher
if [ ! -d $W ]; then mkdir -p $W; rsync -a --exclude build --exclude components/ai_buddy_apps --exclude main $B/launcher-opt/ $W/; fi
rsync -a --delete $R/components/ai_buddy_apps/ $W/components/ai_buddy_apps/; rsync -a --delete $R/main/ $W/main/
cp $R/version.txt $W/ 2>/dev/null || true
cp $R/sdkconfig.defaults $W/sdkconfig.defaults; [ -f $R/sdkconfig.defaults.opt ] && cat $R/sdkconfig.defaults.opt >> $W/sdkconfig.defaults || true
[ -n "$OVERLAY" ] && rsync -a $OVERLAY/ $W/ || true
(cd $W && patch -p1 --no-backup-if-mismatch < $WT/tools/qemu/launcher-lock21-qemu-harness.patch) || { echo "HARNESS PATCH FAILED: adapt tools/qemu/launcher-lock21-qemu-harness.patch to your changes (see work/wtq-$L)"; exit 3; }
rm -rf $W/bootloader_components; [ -n "$YLITE_BL" ] && cp -R $R/ylite/bootloader_components $W/bootloader_components || true
rm -f $W/sdkconfig; mkdir -p $HOME/build/ai-buddy-fw/qemu-run
FL="$*"
docker run --rm -v $HOME/build/ai-buddy-fw:/w -w /w/work/wtq-$L espressif/idf:v5.5.5 bash -lc "source /opt/esp/idf/export.sh >/dev/null 2>&1 && idf.py set-target esp32s3 >/dev/null 2>&1 && idf.py $FL build 2>&1 | tail -6"
docker run --rm -v $HOME/build/ai-buddy-fw:/w espressif/idf:v5.5.5 bash -c "bash /w/qemu-tools/run-lock1.sh work/wtq-$L/build $S wtq-$L.log < /dev/null"
LOG=$HOME/build/ai-buddy-fw/qemu-run/wtq-$L.log
echo "frames: $(grep -ac FBEND $LOG)  E-lines: $(grep -ac 'E (' $LOG)  panic: $(grep -aciE 'Guru|abort\(\)|Backtrace' $LOG)  done: $(grep -ac QEMU_DONE $LOG)"
python3 $HOME/build/ai-buddy-fw/qemu-run/fbdecode.py $LOG $HOME/build/ai-buddy-fw/qemu-run/wtq-$L-frames | tail -3
