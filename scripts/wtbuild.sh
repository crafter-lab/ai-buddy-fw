#!/bin/bash
# usage: wtbuild.sh <worktree-path> <label> [extra idf.py -D flags...]
# Builds the launcher of ANY repo worktree in its own scratch tree work/wt-<label> (docker espressif/idf:v5.5.5), runs check-size, prints sha256.
# Env: OVERLAY=<dir>  (extra files rsynced over components/ai_buddy_apps and main AFTER the worktree sources; use for PRIVATE art, never committed)
#      YLITE_BL=1     (also copies firmware/launcher/ylite/bootloader_components in, so the bootloader gets the Y-lite hook; build only, never flashed by workers)
set -e
WT=$1; L=$2; shift 2; R=$WT/firmware/launcher; B=$HOME/build/ai-buddy-fw/work; W=$B/wt-$L
[ -d "$R" ] || { echo "no $R"; exit 2; }
if [ ! -d $W ]; then mkdir -p $W; rsync -a --exclude build --exclude components/ai_buddy_apps --exclude main $B/launcher-opt/ $W/; fi
rsync -a --delete $R/components/ai_buddy_apps/ $W/components/ai_buddy_apps/
rsync -a --delete $R/main/ $W/main/
cp $R/version.txt $W/ 2>/dev/null || true
cp $R/sdkconfig.defaults $W/sdkconfig.defaults; [ -f $R/sdkconfig.defaults.opt ] && cat $R/sdkconfig.defaults.opt >> $W/sdkconfig.defaults || true
if [ -n "$OVERLAY" ]; then rsync -a $OVERLAY/ $W/; fi
if [ -d "$R/lvgl-fonts" ] && [ -d "$W/managed_components/lvgl__lvgl/src/font" ]; then
    if ! head -n 2 "$W/managed_components/lvgl__lvgl/src/font/lv_font_montserrat_22.c" 2>/dev/null | grep -q "Subset"; then
        python3 "$R/tools/subset_montserrat.py" --verify "$W/managed_components/lvgl__lvgl/src/font" "$R/lvgl-fonts"
    fi
    cp "$R"/lvgl-fonts/lv_font_montserrat_*.c "$W/managed_components/lvgl__lvgl/src/font/"
fi
rm -rf $W/bootloader_components; [ -n "$YLITE_BL" ] && cp -R $R/ylite/bootloader_components $W/bootloader_components || true
rm -f $W/sdkconfig; mkdir -p $B/size
FL="$*"
docker run --rm --network none -v $HOME/build/ai-buddy-fw:/w -w /w/work/wt-$L espressif/idf:v5.5.5 bash -lc "source /opt/esp/idf/export.sh >/dev/null 2>&1 && idf.py set-target esp32s3 >/dev/null 2>&1 && idf.py $FL build 2>&1 | tail -25" > $B/size/wt-$L-build.log 2>&1 || true
tail -6 $B/size/wt-$L-build.log
IMG=$W/build/esp-brookesia.bin; [ -f $IMG ] || { echo "BUILD FAILED, see $B/size/wt-$L-build.log"; exit 1; }
ls -l $IMG; shasum -a 256 $IMG; bash $WT/scripts/check-size.sh $IMG factory; bash $WT/scripts/check-size.sh --sources
