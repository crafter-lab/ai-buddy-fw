#!/bin/bash
# preview.sh <v4|grok|mine|skin:id> <mood|all> [t_ms [-m mood_ms] [-b blink_ms]] [-o dir] [-l level]
# Fast host preview of faces and skins (seconds, no QEMU). First run builds LVGL natively (about a minute, cached in build/).
# Env: LVGL, SDK_H (sdkconfig.h of a firmware build), OVERLAY (private art dir, read by path), see Makefile.
set -e; D=$(cd "$(dirname "$0")" && pwd); cd "$D"
make -s -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" >&2
exec "$D/build/preview" "$@"
