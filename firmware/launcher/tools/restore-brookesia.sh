#!/bin/bash
# Rebuilds components/brookesia_core from public sources so a clean clone builds (SWE review item 3).
#   upstream  espressif/esp-brookesia @ 5794458c96cd (2025-10-28), directory core/brookesia_core (version 0.6.0-beta2)
#   + patches/0001  Waveshare 1.75C variant (LVGL 9.5 fixes, no AI-framework deps, wallpaper off)
#   + patches/0002  ai-buddy slim (drops the upstream default stylesheet: 21 fonts + ~40 images, about 700 KB)
# Run from anywhere:  bash firmware/launcher/tools/restore-brookesia.sh
set -euo pipefail
cd "$(dirname "$0")/.."
UP=https://github.com/espressif/esp-brookesia
COMMIT=5794458c96cad0f8ea639f67351d0ecca9b54500
TREE=e8aeefc59ccfe2e953e127b9005c944d2273ba29      # git tree id of core/brookesia_core at $COMMIT
DEST=components/brookesia_core
[ -e "$DEST" ] && { echo "$DEST already exists; remove it first" >&2; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
git clone -q --filter=blob:none --no-checkout "$UP" "$T/eb"
GOT=$(git -C "$T/eb" rev-parse "$COMMIT:core/brookesia_core")
[ "$GOT" = "$TREE" ] || { echo "tree id mismatch: $GOT != $TREE" >&2; exit 1; }
mkdir -p "$DEST"
git -C "$T/eb" archive "$COMMIT" core/brookesia_core | tar -x -C "$T"
cp -R "$T/core/brookesia_core/." "$DEST/"
for p in patches/*.patch; do ( cd "$DEST" && patch -p1 -s < "../../$p" ); echo "applied $p"; done
echo "brookesia_core restored in $DEST"
