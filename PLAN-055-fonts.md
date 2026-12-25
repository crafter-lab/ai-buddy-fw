# 0.5.5 launcher item (b) — Montserrat subsets

## Glyph manifest

Each size keeps U+0020–U+007E inclusive (95 printable ASCII characters), U+00B0 (degree) and U+2022 (bullet).
The theme renders runtime text such as SSIDs and weather. A corpus of screenshots cannot establish its alphabet.
The source ASCII cmap ends at U+007E despite the generator command ending at 0x7F. Preserve the existing tab/space behavior.
Add exactly the following LV_SYMBOL glyphs. Hex values are Unicode code points from the pinned LVGL 9.5 lv_symbol_def.h.

| Size | Symbols in addition to the 97 common glyphs | Total mapped |
| --- | --- | ---: |
| 14 | OK F00C | 98 |
| 18 | OK F00C, CLOSE F00D, LEFT F053, RIGHT F054, KEYBOARD F11C, BACKSPACE F55A, NEW_LINE F8A2 | 104 |
| 22 | AUDIO F001, LIST F00B, OK F00C, REFRESH F021, VOLUME_MAX F028, IMAGE F03E, TINT F043, PREV F048, PLAY F04B, PAUSE F04C, STOP F04D, NEXT F051, LEFT F053, EYE_OPEN F06E, KEYBOARD F11C, WIFI F1EB | 113 |

## Evidence for the split

- Search launcher main, ai_buddy_apps, the gate's private overlay and staged Brookesia for LV_SYMBOL_, literal private-use characters, UTF-8 byte escapes, Unicode escapes and Montserrat references. Follow assignments, tables, format arguments and inherited text styles to the drawing object.
- In ab_settings.cpp the menu table feeds sym() at 22, as do back and Wi-Fi rows. The password textarea uses 22. The keyboard sets 18. The ES/EN T_PRESS_TO_CONNECT entries in ab_strings.def each interpolate OK into a 14 px label.
- At 22, ab_ring.cpp draws the approval check, ab_music_ui.cpp draws PREV/PLAY/PAUSE/NEXT, and ab_escuchar_ui.cpp switches AUDIO/STOP. QEMU's LEFT label searches refer to the existing back button.
- Cross-check the resolved factory sdkconfig against LVGL src/widgets and src/themes/default. The enabled keyboard/buttonmatrix uses lv_keyboard.c's lower, upper, special and numeric string tables. Uppercase supplies CLOSE, both letter maps supply NEW_LINE. The enabled textarea supplies BULLET for password masking.
- Dropdown, calendar, menu, msgbox, checkbox, Pinyin and Arabic/Persian support are off. Brookesia phone is enabled and speaker is off, so its separate keyboard maps add no glyphs. Recheck the staged files and resolved settings on each dependency/config update.
- Preserve Hanken's role for localized prose. Existing Montserrat has no Spanish accented letters. Decode adjacent C strings and both language columns when auditing future changes.

## Lossless generator

1. In the implementation commit, add a small deterministic Python tool under firmware/launcher/tools/ and check in its three C outputs under components/ai_buddy_apps/fonts/ (relative to firmware/launcher). Pin hashes of the three original src/font/lv_font_montserrat_*.c inputs from the gate's LVGL tree. Fail on unknown layout or absent requested code points.
2. Resolve each code point through the original FORMAT0_TINY and SPARSE_TINY cmaps. Preserve reserved descriptor 0, assign dense new IDs in Unicode order, and copy each glyph_bitmap byte span from its old bitmap_index to the next original index (array end for the last glyph). Space has zero bytes.
3. Copy each glyph_dsc verbatim except for its new bitmap_index. Preserve the packed 4-bpp data, advances, bearings and box dimensions. Emit an ASCII contiguous cmap and a sorted sparse cmap with offsets relative to its first code point. Verify their lookup domains exactly match the manifest.
4. Index both original left/right kerning class maps by old glyph ID to emit maps in new ID order including 0. Preserve class numbers, class counts, signed class-pair matrix and kern_scale. Preserve font callbacks, bitmap format, line height, baseline, underline, subpixel and other font metadata.
5. Run generation twice and compare output bytes. Independently compare old/new LVGL lookups, decoded glyph alpha masks, metrics and pair advances for every retained ordered pair, including terminal glyphs with next=0. This catches kerning and cmap errors even on uncaptured screens.

## Factory and SDL wiring

- Add a launcher-specific default choice to the pinned LVGL Kconfig with no built-in font select. Select it in sdkconfig.defaults, remove the stock default selection and disable CONFIG_LV_FONT_MONTSERRAT_14/18/22. The existing DEFAULT_MONTSERRAT_14 choice forcibly selects 14.
- In LVGL's shared lv_conf_kconfig.h, map the new choice to CONFIG_LV_FONT_DEFAULT as (&lv_font_montserrat_14) and define LV_FONT_CUSTOM_DECLARE to expand to three LV_FONT_DECLARE(...) invocations. Both C and C++ units must see the declarations through lv_font.h.
- Export the original three lv_font_montserrat_* names from the app font files, using a public LVGL include and omitting the upstream built-in enable guards. Both app CMake lists already glob fonts/*.c.
- Extend the three guards in Brookesia getLvInternalFontBySize() to accept the launcher choice. Otherwise 18/22 requests lose their switch cases. Assert requests for 14/18/22 resolve to the corresponding addresses and lv_font_get_default() resolves to 14.
- Keep dependency edits as versioned patches under firmware/launcher/patches/. Wire tools/scripts/preflash-gate.sh to apply them to the scratch LVGL and Brookesia trees after staging and before idf.py set-target. Use the same patch step for factory staging outside the gate. The gate does not automatically apply repository patches.
- The sim receives the patched dependency trees and factory build/config/sdkconfig.h. Reconfigure both globs from clean staging. Inspect resolved macros and factory/host link maps for one definition per font from ai_buddy_apps and zero stock font payloads.

## Acceptance and risks

- Pin a complete reference frame set captured from release/0.5.4 (0863fc8), including both scenario parts and approval frames. Record baseline SHA, harness revision, frame names/count, overlay and flags. Reproduce that capture first if provenance or coverage is uncertain.
- Run tools/scripts/preflash-gate.sh on the future implementation commit with WORKTREE set to this checkout, GOLDENS set explicitly to the 0.5.4 frames and an empty extras allowlist. The script defaults to 0.5.3 and stages a committed snapshot.
- Require a passing factory build, partition/heap checks and both SDL scenarios. Require threshold 0, AA ignoring off, no masks, no skipped full frames, strict names, and zero changed pixels, missing frames or extras. Keep report.tsv with the build SHA.
- Supplement the frame gate with ES/EN settings, Wi-Fi scan and password entry (lower, upper, special and numeric maps), masked bullet, music controls, escuchar states and ring approval. Compare against the same 0.5.4 inputs and capture timing.
- Keep LV_USE_FONT_PLACEHOLDER enabled. Instrument baseline/candidate host glyph resolution for the effective font and code point, including symbol-only labels. Require zero missing manifest glyphs and zero new fallback/placeholder events on identical input. Inspect the keyboard and icon frames for boxes. Existing unsupported dynamic Unicode can already produce them.
- The three stock objects total 61,927 B. Counting dropped bitmap bytes in the pinned sources gives 5,206 + 7,677 + 9,108 = 21,991 B before descriptor/cmap/class-map reductions. Expect roughly 22–25 KiB less flash. Measure the font object contributions and final factory .bin delta against the same parent, overlay and flags; linker alignment can change the binary delta.
- Main regression risks are missed table/format uses, widget or locale changes, renumbered kerning, and a stale overlay or host config. Keep the manifest and exhaustive lookup check alongside the generator and review both whenever fonts, widgets or dependencies change.
