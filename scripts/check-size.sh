#!/bin/bash
# CI-style size gate for the project rule "procedural first, size budget per partition" (CONTRIBUTING.md).
#   scripts/check-size.sh <image.bin> [factory|ota_0|ota_1]   image size vs the budget of its partition
#   scripts/check-size.sh --sources                           fails if a NEW bitmap image array is added (see ALLOW below)
# Exit 0 = within budget. No network, no tools beyond bash/stat/grep.
set -euo pipefail
SLOT=0x3f0000   # 4,128,768 B, both app slots of table Q / Q-OTA
HARD=$((SLOT))
# factory / ota_1: launcher target 2.50 MiB (ROADMAP v5); ota_0: 90 % of the slot
budget_of() { case "$1" in factory|ota_1) echo $((2560*1024));; ota_0) echo $((3600*1024));; *) echo "unknown partition $1" >&2; exit 3;; esac; }

if [ "${1:-}" = "--sources" ]; then
  cd "$(dirname "$0")/.."
  # legacy bitmap arrays that are still allowed (agent build only, to be replaced by procedural art, see ROADMAP "Reglas del proyecto")
  ALLOW='firmware/launcher/components/ai_buddy_apps/assets/(ab_icons_112|ab_pana_states)\.c'
  BAD=$(grep -rlE 'lv_image_dsc_t +[A-Za-z0-9_]+ *= *\{' firmware --include='*.c' --include='*.cpp' --include='*.h' \
        | grep -vE "$ALLOW" | grep -vE 'components/brookesia_core/' | grep -vE '/managed_components/' || true)
  if [ -n "$BAD" ]; then echo "FAIL: new bitmap image arrays (draw it procedurally, or justify in CONTRIBUTING.md):"; echo "$BAD"; exit 1; fi
  echo "OK: no new bitmap image arrays"; exit 0
fi

IMG=${1:?usage: check-size.sh <image.bin> [factory|ota_0|ota_1]}
PART=${2:-factory}
SZ=$(stat -c %s "$IMG" 2>/dev/null || stat -f %z "$IMG")
B=$(budget_of "$PART")
printf '%s: %d B, budget %d B (%d%%), hard limit %d B (%d%%)\n' "$PART" "$SZ" "$B" $((SZ*100/B)) "$HARD" $((SZ*100/HARD))
[ "$SZ" -le "$HARD" ] || { echo "FAIL: does not fit the slot"; exit 2; }
[ "$SZ" -le "$B" ]    || { echo "FAIL: over the project budget"; exit 1; }
echo "OK"
