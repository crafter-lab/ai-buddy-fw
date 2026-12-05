# Size report: launcher 0.4.0-lock1 to 0.4.0-lock2 (2026-12-03, Lima)

Partition table unchanged (Q). Image = `build/esp-brookesia.bin` of `firmware/launcher`, ESP-IDF 5.5.5, Brookesia 0.6.0-beta2, LVGL 9.5.0. Every row was built and measured; QEMU re-check at the end (no panic).

## (a) Binary: before and after, per item

| Step | What | Image (B) | Delta (B) |
|---|---|---|---|
| lock1 | baseline (never flashed) | 3,237,328 | |
| 1 | procedural icons (`ab_icons.c`) replace the Ajustes and Reloj bitmaps and the Asistente icon; the Pana sprites and bitmap agent icons are only built with `AB_SHOW_AGENTS=1` | 3,089,760 | -147,568 |
| 2 | slim patch on `Phone::_default_stylesheet_dark` (upstream default stylesheet linked 21 maison_neue fonts and about 40 images even with our own stylesheet) + own stylesheet headers | 2,606,768 | -482,992 |
| 3 | config diet: LVGL widgets and fonts not used, LVGL logs and demos off, SquareLine off, Montserrat only 14/18/22, assertions silent | 1,736,768 | -870,000 |
| 4 | `-Os` (`CONFIG_COMPILER_OPTIMIZATION_SIZE`) | 1,377,472 | -359,296 |
| 5 | fonts: clock digits 150 px at 2 bpp with the `-` glyph (was 4 bpp), LVGL font decompressor off, Hanken 4 bpp uncompressed, plus the time-valid placeholder, boot selection helper and SUN/PARTLY weather code | **1,355,008** | -22,464 |

Total: **3,237,328 to 1,355,008 B (-1,882,320 B, -58.1 %)**. That is 32.8 % of the 0x3f0000 slot (4,128,768 B) and 73.8 % of the factory budget (1.75 MiB, CONTRIBUTING.md). Free in the slot: 2.77 MB.

Tried and reverted: RLE-compressed fonts (Hanken RLE plus 4 bpp compressed digits) gave 1,333,488 B (-21,520 B more), but LVGL decompresses glyphs through shared static state, which is not thread safe with `CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=2`: QEMU frames showed garbled glyphs ("Segundos", "Acerca de", the temperature). Uncompressed fonts, or one draw unit, are the safe choices; we keep two draw units and uncompressed fonts. `gen_fonts.sh` and `sdkconfig.defaults` say so.

Largest contributors now (`idf.py size-components`): LVGL 234 KB, Wi-Fi stack (`net80211`, `pp`, `wpa_supplicant`, `lwip`, `mbedcrypto`, `phy`) about 460 KB, Brookesia core 121 KB, our apps 108 KB, `esp_app_format` 100 KB (alignment filler of the app descriptor, not data), libc 56 KB. Fonts in flash: Montserrat 22 KB-class (3 sizes, 62 KB), digits 22.7 KB, Hanken 4 sizes.

Open choices: `-Os` slows LVGL software drawing somewhat while code runs from PSRAM XIP (QEMU cannot measure fps; check on the board). Runtime log level stays INFO for serial bring-up (WARN as maximum would save a few KB; not adopted).

## (b) Assets partition (0x800000, 8 MiB)

The launcher has no assets of its own and writes nothing there. The partition is xiaozhi's: about 2.85 MiB used (CJK font 2.49 MiB, wake-word models 0.28 MiB, emoji 0.08 MiB), so about 5.1 MiB is free. Converting those items is not ours to do: they are third-party content that xiaozhi mmaps in the format it expects. Our own bitmap assets in the launcher were removed instead (step 1) and the rest are fonts (steps 3, 5). The project budget for `assets` is 4 MiB in total, 256 KiB ours.

## (c) Could a trimmed 0.8 fit the 4.13 MB factory slot?

No. The trimmed 0.8 spike is 4,762,096 B (-Os, fewer fonts, no Wi-Fi, no audio; spec section 14). Moving fonts and images to `assets` saves at most about 0.28 MB, which leaves about 4.48 MB, above 4,128,768 B before Wi-Fi and audio are linked. The 0.6 launcher after this diet is 1.35 MB with Wi-Fi. Recommendation for #42 stays: stay on 0.6, no table change (Orca agrees).
