# ai-buddy-fw

Firmware, tooling and docs for the **AI buddy**: a round-AMOLED desk companion that talks to a
fleet of AI agents (Pana, Grok Bot, Cue, Instinct, OpenBot, Orca, T3 Code) through a voice bridge.

> Status: 2026-12-02. Launcher `0.3.0-base2` is flashed in `factory` and boots cleanly. The device
> still runs the original xiaozhi 2.5.2 in `ota_0`. The patched xiaozhi (`ab1`) is built but not flashed.

## Hardware

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.75C |
| SoC / memory | ESP32-S3, **32 MB flash**, 8 MB octal PSRAM |
| Display | CO5300 AMOLED, 466x466, round (SPI/QSPI) |
| Touch | CST9217 |
| PMU | AXP2101 (battery, power key) |
| Buttons | BOOT (GPIO0), PWR |

## Software layout

- **Launcher** (`firmware/launcher`): ESP-IDF 5.5.5 + LVGL 9.5 + ESP-Brookesia phone UI. Lives in the `factory` slot.
  Home with agent icons, Ajustes (Wi-Fi shared with xiaozhi through NVS, brightness, volume, About), Asistente (hands over to xiaozhi).
- **xiaozhi** (stock `78/xiaozhi-esp32` v2.5.2, ES-es, IDF 6.1.1): the voice assistant, lives in `ota_0`.
  `firmware/xiaozhi/*.patch` (`ab1`) adds BOOT-hold-3-s to return to the launcher.
- **Voice bridge** (`bridge/`): MCP server that lets the device leave errands for the agents (runs on the Grok Bot box, not on the device).
- **QEMU harness** (`qemu/`): boots images in `qemu-system-xtensa` to catch crashes before flashing.

## Partition table Q (32 MB)

`firmware/partitions/ai-buddy-32m-Q.csv`

| Name | Type | Offset | Size |
|---|---|---|---|
| nvs | data/nvs | 0x9000 | 0x4000 |
| otadata | data/ota | 0xd000 | 0x2000 |
| phy_init | data/phy | 0xf000 | 0x1000 |
| nvs_ext | data/nvs | 0x10000 | 0x10000 |
| ota_0 | app/ota_0 | 0x20000 | 0x3f0000 |
| factory | app/factory | 0x410000 | 0x3f0000 |
| assets | data/spiffs | 0x800000 | 0x800000 |
| storage | data/spiffs | 0x1000000 | 0x1000000 |

Everything executable or mmap'd stays below 0x1000000. The bootloader must carry a 32 MB flash header.

## Boot logic

The bootloader reads `otadata`:

- **otadata blank/invalid** -> boots `factory` = the **launcher**.
- **otadata valid, seq pointing to ota_0** -> boots `ota_0` = **xiaozhi**.

Today the otadata slice is erased, so the device boots the launcher. Restoring the otadata slice
brings xiaozhi back (this is the rollback). With the `ab1` xiaozhi, holding BOOT for 3 s and releasing
returns to the launcher. With stock xiaozhi there is no way back to the launcher except a serial flash.

## Repository map

```
firmware/launcher/     our launcher sources (main/, components/ai_buddy_apps/, tools/) , history replayed commit by commit
firmware/xiaozhi/      patch over xiaozhi-esp32 49b4380 + partition CSV
firmware/partitions/   partition table Q
qemu/                  QEMU run script, framebuffer decoder, harness patch
bridge/                voice MCP bridge + voz-watch (sources only, no secrets)
dist/                  SHA256SUMS + IMAGE-INFO.txt of every image (binaries live in GitHub Releases)
docs/                  build, QEMU, flash/rollback, upstreams, council reviews, history, renders
scripts/               backup-commit.sh, sync-from-workspace.sh
```

## Docs

- [docs/ROADMAP.md](docs/ROADMAP.md) approved phase plan (base OS, lock/power, apps, store, games)
- [docs/BUILD.md](docs/BUILD.md) build with Docker `espressif/idf:v5.5.5` (launcher) and `v6.1.1` (xiaozhi)
- [docs/QEMU.md](docs/QEMU.md) QEMU harness
- [docs/FLASH-AND-ROLLBACK.md](docs/FLASH-AND-ROLLBACK.md) flash and rollback procedures (placeholders only)
- [docs/UPSTREAMS.md](docs/UPSTREAMS.md) pinned upstreams and what is vendored
- [docs/BRIDGE.md](docs/BRIDGE.md) voice bridge
- [docs/council/](docs/council) Orca reviews and COUNCIL-LOG
- [CHANGELOG.md](CHANGELOG.md)

## What is never in this repo

Flash backups and slices (they hold Wi-Fi credentials in NVS), serial logs (contain the SSID), `.env` files and tokens,
build output, vendored upstream checkouts, and firmware binaries (these go to GitHub Releases).
Do not add Watt (the puck) code, art, name or binaries: it is a third-party reference only.

## License

This repository is licensed under the MIT License. See [LICENSE](LICENSE).

Watt, the puck, is a third-party product used as a UX reference only. It is **not** part of this project and is **not** covered by this MIT license. Do not copy or redistribute its code, art, name or binaries here. See [docs/ROADMAP.md](docs/ROADMAP.md).
