#!/usr/bin/env bash
# Refresh tracked copies from the working trees (read-only on the sources).
# WS = the dev workspace (default ~/build/ai-buddy-fw). Does not touch the device.
set -euo pipefail
cd "$(dirname "$0")/.."
WS="${WS:-$HOME/build/ai-buddy-fw}"
L="$WS/work/launcher-175c-q-min"
for p in CMakeLists.txt main components/ai_buddy_apps tools partitions.csv sdkconfig.defaults dependencies.lock version.txt; do
  rm -rf "firmware/launcher/$p"; mkdir -p "firmware/launcher/$(dirname "$p")"; cp -R "$L/$p" "firmware/launcher/$(dirname "$p")/"
done
rsync -a --exclude='*.bin' --exclude='*.elf' --exclude='*.log' "$WS/docs-council/" docs/council/
cp "$WS/dist/SHA256SUMS" "$WS/dist/IMAGE-INFO.txt" dist/
cp "$WS/qemu-run/run.sh" "$WS/qemu-run/fbdecode.py" "$WS/qemu-run/pt-qemu.csv" tools/qemu/
X="$WS/work/xiaozhi-175c-es-ab1"
rm -f firmware/xiaozhi/0001-*.patch; git -C "$X" format-patch -1 -o "$PWD/firmware/xiaozhi" >/dev/null
echo "synced from $WS (bridge/ is copied by hand from the box: see docs/hardware/BRIDGE.md)"
