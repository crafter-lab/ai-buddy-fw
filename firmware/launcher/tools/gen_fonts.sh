#!/bin/bash
# Regenerates the subset fonts (4 bpp, NOT compressed). Do not enable RLE compression: LVGL decompresses glyphs through
# shared static state, which is not thread safe with CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=2 (garbled glyphs seen in QEMU).
# Fonts are the only bitmap data the launcher keeps (project rule: procedural first, see CONTRIBUTING.md).
# Needs node (npx) only; run from firmware/launcher:  bash tools/gen_fonts.sh
set -e
OUT=components/ai_buddy_apps/fonts
HANKEN_RANGE='0x20-0x7E,0xA1,0xBF,0xC1,0xC9,0xCD,0xD1,0xD3,0xDA,0xDC,0xE1,0xE9,0xED,0xF1,0xF3,0xFA,0xFC,0xB7,0x2026,0xB0'
for s in 14 16 22 30; do
  npx -y lv_font_conv@1.5.2 --font tools/fonts/HankenGrotesk.ttf -r "$HANKEN_RANGE" --size $s --bpp 4 --no-compress --format lvgl \
      --lv-include lvgl.h -o $OUT/ab_font_hanken_$s.c
done
# clock digits: 0-9, ':' and '-' (placeholder "--"). 2 bpp, not compressed (same reason).
npx -y lv_font_conv@1.5.2 --font tools/fonts/Montserrat-SemiBold.ttf --size 150 --bpp 2 --no-compress --format lvgl \
    --range 0x2D,0x30-0x3A --lv-include lvgl.h -o $OUT/ab_font_digits_150.c
# 0.5.8 Desktop: pairing code and dial value (digits only, 4 bpp for a clean edge at this size)
npx -y lv_font_conv@1.5.2 --font tools/fonts/Montserrat-SemiBold.ttf --size 64 --bpp 4 --no-compress --format lvgl \
    --range 0x2D,0x30-0x3A --lv-include lvgl.h -o $OUT/ab_font_digits_64.c
