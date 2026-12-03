# Flash checkpoints (every flashed build is restorable)

Rule (Ignacio, t1054u): for each flash keep the exact `.bin` + sha256 in `dist/` (committed), tag the commit `checkpoint-<date>-<name>`, add one row here with a one-line restore command. The previous image must always be restorable.
`es` = `~/build/.venv-esptool/bin/esptool --port /dev/cu.usbmodem101`. App-slot restores need no extra approval; any **0x0 / 0x8000 / erase** restore needs Ignacio's OK.
Before any flash: `shasum -a 256 -c SHA256SUMS` in `~/build/ai-buddy-fw-backup/pre-lock1`, `pre-recovery`, `pre-lock21`, `pre-ylite` (local backups, never committed) and pre-watt `ota0-current-full.bin` sha starts `ea43d8af`.

| Date (America/Lima) | Name | Tag | Slot | dist file | sha256 | Restore (previous state) |
|---|---|---|---|---|---|---|
| 2026-12-03 10:28 | lock2.1 (Asistente hidden) | `checkpoint-20261203-lock2.1` | factory 0x410000 | `dist/factory-launcher-ai-buddy-0.4.0-lock2.1.bin` | `8fb222cf…05adbb` | back to lock2: `es write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 dist/factory-launcher-ai-buddy-0.4.0-lock2.bin` (sha `7c816061…`) |
| 2026-12-03 10:3x | Y-lite bootloader (hook) | `checkpoint-20261203-ylite-bl` | bootloader 0x0 | `dist/bootloader-ylite-idf5.5.5-32MBhdr.bin` | `cb7c7572…820c16` | back to plain: `es write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 dist/bootloader-ALT-idf5.5.5-32MBhdr.bin` (**0x0: needs Ignacio's OK**) |

Note: tags `checkpoint-20261203-lock2.1` and `checkpoint-20261203-ylite-bl` mark the source commits, whose `dist/*.bin` were still git-ignored (fixed later: `!dist/*.bin`). The tag `checkpoint-20261203-baseline-lock2.1-ylite` marks the first commit that contains every image needed to restore the current device (lock2.1 + Y-lite bootloader + lock2 + ALT bootloader).

Private overlay builds (not part of this repo) are checkpointed in a separate local-only repository on the Mac with the same rules (tag `checkpoint-<date>-<name>`, exact image + sha256, one-line restore). Their restore target is always the public row above.

| 2026-12-03 18:4x | lock3 (private face overlay build) | `checkpoint-20261203-lock3` | factory 0x410000 | image is PRIVATE (contains the private face): see the private checkpoints repo | `1910676…e548d7` | previous image: lock2.1 + private face, restore from the private repo; public base: `es write-flash 0x410000 dist/factory-launcher-ai-buddy-0.4.0-lock2.1.bin` |

The tag `checkpoint-20261203-lock3` marks the public source commit of lock3 (lock screen layer, PWR GPIO3 sensing, Ajustes > Pantalla de bloqueo / Giroscopio / Color, QEMU partial-render harness).
