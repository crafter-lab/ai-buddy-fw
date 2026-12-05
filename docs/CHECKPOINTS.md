# Flash checkpoints (every flashed build is restorable)

Rule (Ignacio, t1054u): for each flash keep the exact `.bin` + sha256 (the `.bin` goes to GitHub Releases, the sha256 to `dist/SHA256SUMS`), tag the commit `checkpoint-<date>-<name>`, add one row here with a one-line restore command. The previous image must always be restorable.
`es` = `~/build/.venv-esptool/bin/esptool --port /dev/cu.usbmodem101`. App-slot restores need no extra approval; any **0x0 / 0x8000 / erase** restore needs Ignacio's OK.
Before any flash: `shasum -a 256 -c SHA256SUMS` in `~/build/ai-buddy-fw-backup/pre-lock1`, `pre-recovery`, `pre-lock21`, `pre-ylite` (local backups, never committed) and the saved copy of the original `ota0-current-full.bin` (local backup, never committed).

| Date (America/Lima) | Name | Tag | Slot | dist file | sha256 | Restore (previous state) |
|---|---|---|---|---|---|---|
| 2026-12-03 10:28 | lock2.1 (Asistente hidden) | `checkpoint-20261203-lock2.1` | factory 0x410000 | `dist/factory-launcher-ai-buddy-0.4.0-lock2.1.bin` | `8fb222cf…05adbb` | back to lock2: `es write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x410000 dist/factory-launcher-ai-buddy-0.4.0-lock2.bin` (sha `7c816061…`) |
| 2026-12-03 10:3x | Y-lite bootloader (hook) | `checkpoint-20261203-ylite-bl` | bootloader 0x0 | `dist/bootloader-ylite-idf5.5.5-32MBhdr.bin` | `cb7c7572…820c16` | back to plain: `es write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 dist/bootloader-ALT-idf5.5.5-32MBhdr.bin` (**0x0: needs Ignacio's OK**) |

Note: the exact `.bin` files named in `dist file` are attached to GitHub Releases (not stored in git); verify them against `dist/SHA256SUMS` before any flash. The tag `checkpoint-20261203-baseline-lock2.1-ylite` marks the commit that carried every image needed to restore the then-current device (lock2.1 + Y-lite bootloader + lock2 + ALT bootloader).

Builds that use local-only art are checkpointed outside this repository with the same rules (tag `checkpoint-<date>-<name>`, exact image + sha256, one-line restore). Their restore target is always the public row above.

### Public clean milestones (2026-12-04 to 2026-12-05)

| Date (America/Lima) | Name | Tag | Slot | Size | Notes |
|---|---|---|---|---|---|
| 2026-12-04 | 0.4.9 resources + host-preview | `v0.4.9` | factory 0x410000 | 1,804,880 B | DMA double-buf, A8 halo cache, AbPerf v2, `tools/host-preview/` |
| 2026-12-05 | 0.5.2 Escuchar + Tauri 2 Hub | `v0.5.2` | factory 0x410000 | 2,071,952 B | Modo Escuchar BLE/LittleFS/LAN HMAC, ES7210 startup mute, `desktop-app/` Tauri 2 scaffold, ROADMAP v5 |
