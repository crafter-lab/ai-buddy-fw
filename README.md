<div align="center">

<pre>
╔══════════════════════════════════════════════════════════╗
                                                            
   █████╗ ██╗  ██████╗ ██╗   ██╗██████╗ ██████╗ ██╗   ██╗   
  ██╔══██╗██║  ██╔══██╗██║   ██║██╔══██╗██╔══██╗╚██╗ ██╔╝   
  ███████║██║  ██████╔╝██║   ██║██║  ██║██║  ██║ ╚████╔╝    
  ██╔══██║██║  ██╔══██╗██║   ██║██║  ██║██║  ██║  ╚██╔╝     
  ██║  ██║██║  ██████╔╝╚██████╔╝██████╔╝██████╔╝   ██║      
  ╚═╝  ╚═╝╚═╝  ╚═════╝  ╚═════╝ ╚═════╝ ╚═════╝    ╚═╝      
                                                            
                        AI BUDDY OS                         
          round AMOLED  ·  466 × 466  ·  ESP32-S3           
                                                            
╚══════════════════════════════════════════════════════════╝
</pre>

# AI Buddy OS

**A tiny operating system for a round AMOLED desk companion.**

Made by [Ignacio Velásquez (TheVeller)](https://github.com/TheVeller).

[![Launcher](https://img.shields.io/badge/launcher-0.4.2-2ee6a4?style=flat-square&labelColor=111111)](CHANGELOG.md) [![Board](https://img.shields.io/badge/board-ESP32--S3%20AMOLED%201.75C-111111?style=flat-square)](https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm) [![ESP-IDF](https://img.shields.io/badge/ESP--IDF-5.5.5-111111?style=flat-square)](https://github.com/espressif/esp-idf) [![LVGL](https://img.shields.io/badge/LVGL-9.5-111111?style=flat-square)](https://lvgl.io) [![License](https://img.shields.io/badge/license-MIT-047857?style=flat-square&labelColor=111111)](LICENSE)

[Roadmap](docs/plan/ROADMAP.md) · [Changelog](CHANGELOG.md) · [Build](docs/build-flash/BUILD.md) · [QEMU](docs/build-flash/QEMU.md) · [Flash and rollback](docs/build-flash/FLASH-AND-ROLLBACK.md)

### Compatible with

<p>
<img src="docs/design/assets/logos/xiaozhi.png" height="28" alt="xiaozhi.me">
&nbsp;
<img src="docs/design/assets/logos/open-meteo.png" height="28" alt="Open-Meteo">
&nbsp;
<img src="docs/design/assets/logos/ipwhois.png" height="28" alt="ipwho.is">
</p>

Voice is built to talk to [xiaozhi.me](https://xiaozhi.me). The on-device UI is in, but the live round trip is still in testing on the device. Timezone comes from [ipwho.is](https://ipwho.is). Weather comes from [Open-Meteo](https://open-meteo.com).

<img src="docs/design/0.4.2/hero.png" width="900" alt="AI Buddy OS in QEMU: lock face, ring launcher, digital clock with weather, voice, and Música">

<em>Every still and GIF on this page is a real framebuffer frame from the QEMU harness, cropped to the 466 × 466 round panel. Not a mockup.</em>

</div>

## ✨ Why this exists + Features

Phones are a lot of computer for a desk that only needs a face, a clock, a bit of music, and a way to talk to an assistant. AI Buddy OS is a small system for one job: sit on the desk, look alive, and stay out of the way until you reach for it.

It runs on the Waveshare ESP32-S3-Touch-AMOLED-1.75C: a 466 × 466 round screen, a speaker, two mics, and a battery. It boots into a face that blinks, looks around, and changes mood. Swipe up and a ring launcher opens. Turn your finger along the edge to move through the apps. Hold the face, or press BOOT, and the voice UI opens without leaving the OS. The live round trip with xiaozhi.me is still in testing on the device.

Everything you see is drawn in code at runtime: the face, the icons, the clock, and the weather. The whole firmware image is about 1.7 MiB.

| Feature | What you get |
|---|---|
| Face lock screen | Moods, blinks, gaze, and small animations. Five lock screens: face, analog, digital, usage, and always-on. |
| Ring launcher | Thirteen stops on one ring, sized for a finger on a round bezel. **Agentes** opens a second ring. |
| Voice | A native xiaozhi.me client (WebSocket, Opus at 16 kHz) is in the launcher. The listening, thinking, and speaking UI works. The live round trip with xiaozhi.me is still in testing on the device. It reuses the device's existing activation and never logs the token. |
| Weather and time zone | IP geolocation through `ipwho.is` and current weather from Open-Meteo, refreshed every 30 minutes. No GPS and no API keys. Arequipa is the fallback. |
| Wi-Fi that survives phone hotspots | WPA2 and WPA3 (SAE H2E), hidden networks, hotspots that sleep, maximum TX power, and clear error text. Logs show reason codes, never network names. |
| Two languages | Español (default) and English, chosen in **Ajustes > Idioma**. All text lives in one table, `ab_strings.def`. The choice survives a reboot. |
| Música | Play, pause, previous, and next, with built-in tunes rendered by a small synth. No files and no network. When voice is active it takes the speaker. |
| Small by rule | Procedural art first. `tools/scripts/check-size.sh` fails the build on a new bitmap array or an image over the 1.75 MiB budget. |

## 🖼️ Screens

<div align="center">

<img src="docs/design/0.4.2/face.gif" width="260" alt="Lock face looking around, winking, and smiling">
&nbsp;
<img src="docs/design/0.4.2/ring.gif" width="260" alt="Ring launcher turning through Ajustes, Reloj, Caras, Echo, Agentes, and Música">
&nbsp;
<img src="docs/design/0.4.2/voice.gif" width="260" alt="Voice states: connecting, listening, thinking, and speaking">

<em>Face, ring, and voice, animated from the QEMU tour of launcher 0.4.2.</em>

</div>

| Lock screen | Ring launcher | Clock and weather |
|:---:|:---:|:---:|
| <img src="docs/design/0.4.2/lock-face.png" width="240" alt="Lock face with two rounded eyes and a page of dots"> | <img src="docs/design/0.4.2/ring.png" width="240" alt="Ring launcher stopped on Ajustes"> | <img src="docs/design/0.4.2/digital-weather.png" width="240" alt="Digital clock at 07:29 with 19 degrees and a sun-behind-cloud icon"> |
| The face blinks, looks around, and changes mood. Swipe sideways for the analog clock, the digital clock, and usage. | Swipe, or slide a finger along the bezel. **Agentes** opens a second ring. | Time from SNTP. Timezone and weather from your IP address, with Arequipa as the fallback. |

| Voice | Música | Idioma |
|:---:|:---:|:---:|
| <img src="docs/design/0.4.2/voice-listening.png" width="240" alt="Face in the listening state, eyes open, label Escuchando"> | <img src="docs/design/0.4.2/music.png" width="240" alt="Música playing Himno de la Alegría"> | <img src="docs/design/0.4.2/language.png" width="240" alt="Idioma settings with Español selected"> |
| The face listens, thinks, and speaks with the assistant's emotion. Tap to cut in. Swipe down to hang up. | A small player with built-in public-domain tunes. BOOT toggles play while the player is open. | Español or English. Every screen follows the choice. |

<div align="center">

<img src="docs/design/0.4.2/sheet-lang.png" width="900" alt="Español and English: Idioma, Language, Settings, and Music">

<em>The same screens in Español and English. The language setting is stored in nvs_ext and survives a reboot.</em>

<img src="docs/design/0.4.2/sheet-voice.png" width="900" alt="Voice sequence: Conectando, Escuchando, Pensando, and Hablando">

<em>Voice states on the face. Connecting, listening, thinking, and speaking.</em>

</div>

## 🧭 Vision

AI Buddy is planned in phases, from the base OS on the device to a desktop Hub, agents, a mobile app, tunnel apps, an App Store, and games. The plan lives in [docs/ROADMAP.md](docs/ROADMAP.md).

> **Plans and mockups, not shipped UI.** Only Phase 0 is real. Everything else below is a design mockup in Spanish with example data. The full design sheets stay in a private design repo because they carry third-party marks. This page shows only the panels that were checked as public-safe. The other phases get their pictures once the sheets are re-rendered with our own artwork.

<div align="center">

<img src="docs/design/vision/vision-master-public.png" width="900" alt="Overview of the public-safe vision sheets: the Hub menu bar popover, main window and responsive sizes, the Android app first-use flow, Escuchar on the street, headphones relay and connection map, and the real 0.4.2 frames for Phase 0">

<em>Vision overview. Phase 0 is real QEMU frames from 0.4.2. Phases 2 and 4 are plan mockups.</em>

</div>

| Phase | What it is | Picture | State |
|---|---|---|---|
| 0. Base OS | Lock face, ring launcher, clocks, weather, idioma, Música, Escuchar groundwork | <img src="docs/screens/0.4.2/hero.png" width="360" alt="Real 0.4.2 frames: face, ring launcher on Ajustes, digital clock with weather, voice, and Música"> | Shipped (0.4.0 to 0.5.2) |
| 1. Native OS | Ring of 13 stops with submenus, Aprobar overlay outside the ring, Focus with breathing, power and storage | Mockups pending a public-safe re-render | Planned |
| 2. Desktop Hub (Tauri 2) | Mac menu bar app, main window with Escuchar sessions, Windows parity | <a href="docs/design/vision/hub-menubar-popover.png"><img src="docs/design/vision/hub-menubar-popover.png" width="360" alt="Plan mockup of the Hub menu bar icon with two popovers: bridge OK with battery and pairing, and bridge down with a Reconnect button"></a> <a href="docs/design/vision/hub-main-window.png"><img src="docs/design/vision/hub-main-window.png" width="360" alt="Plan mockup of the Hub main window: a list of Escuchar sessions, a local summary with a disabled dry-run card, and module switches"></a> <a href="docs/design/vision/hub-responsive.png"><img src="docs/design/vision/hub-responsive.png" width="360" alt="Plan mockup of the same Hub window at small, default and large sizes"></a> | In progress |
| 3. Agents | Fleet of agents with offices, a mascot each, a shared courtyard, and physical approval | Mockups pending a public-safe re-render | Planned |
| 4. Mobile (Android first, iOS after) | BLE and hotspot use on the street, Escuchar offline queue, audio relay to headphones | <a href="docs/design/vision/mobile-first-use.png"><img src="docs/design/vision/mobile-first-use.png" width="360" alt="Plan mockup of the Android app first use: welcome, nearby devices permission, notifications permission, search, 6-digit code, and paired"></a> <a href="docs/design/vision/mobile-listen-audio.png"><img src="docs/design/vision/mobile-listen-audio.png" width="240" alt="Plan mockup of two Android screens: Escuchar with a recording timer and offline queue, and Audio with a headphones relay switch"></a> <a href="docs/design/vision/mobile-connection-map.png"><img src="docs/design/vision/mobile-connection-map.png" width="360" alt="Plan mockup of the connection chain: device over BLE, Android phone with a Rust core, headphones over A2DP, hotspot or tailnet, and the bridge on the Mac or box"></a> | Planned |
| 5. Tunnel apps | Escuchar close-out, usage panel, Tailscale, Terminal, Reader, Beeper, Home | Mockups pending a public-safe re-render | Escuchar in progress |
| 6. App Store and MCP Apps | Signed packages, web installer, MCP gateways with OAuth by QR and no tokens on the device | Mockups pending a public-safe re-render | Planned |
| 7. Games | Pong, Echo, Radar, maze, spinner, bubbles, easy blocks, and the PokePET mascot | Mockups pending a public-safe re-render | Planned |
| Parked | Mi Band 5 accessory, smartwatch lock face | None | Parked |

The mockups show how a phase should look when it is done. They are not screenshots. When a phase ships, its row switches to real device or QEMU frames.

## 🧩 Surfaces / App tools

| | Name | Role | Status |
|---|---|---|---|
| <img src="docs/design/assets/logos/surface-lock.png" width="20" alt=""> | Lock face | Idle face, clocks, usage, and always-on | In 0.4.2 |
| <img src="docs/design/assets/logos/surface-ring.png" width="20" alt=""> | Ring launcher | One-finger app ring and the Agentes sub-ring | In 0.4.2 |
| <img src="docs/design/assets/logos/surface-voice.png" width="20" alt=""> | Voice | Native xiaozhi.me client on the face. The UI is in; the live round trip is not confirmed on hardware yet. | In testing on device |
| <img src="docs/design/assets/logos/surface-music.png" width="20" alt=""> | Música | Built-in synth player, shared speaker | In 0.4.2 |
| <img src="docs/design/assets/logos/surface-bridge.png" width="20" alt=""> | Voice bridge | Host MCP server so the assistant can leave errands for desktop agents | Sources in this repo |
| <img src="docs/design/assets/logos/surface-qemu.png" width="20" alt=""> | QEMU harness | Scripted UI tour and framebuffer-to-PNG checks before a flash | Sources in this repo |

## 🚫 What it is not

- Not a phone OS, and not a skin over stock xiaozhi-esp32. The assistant runs inside this OS.
- Not a cloud service. This repository is the on-device system and the host-side bridge. The voice model stays behind xiaozhi.me.
- Not a place to store flash backups, tokens, Wi-Fi names, serial logs, or firmware copied from other devices.

## 🏗️ How it works / Architecture

```mermaid
flowchart LR
  subgraph device [Waveshare ESP32-S3]
    OS[AI Buddy OS]
  end
  OS -->|WebSocket and Opus| XZ[xiaozhi.me]
  OS -->|IP geolocation| IP[ipwho.is]
  OS -->|current weather| OM[Open-Meteo]
  OS -->|MCP errands| BR[host-side voice bridge]
  BR --> AG[desktop agents]
```

The OS lives in the `factory` slot at `0x410000`. The build is ESP-IDF 5.5.5, LVGL 9.5, and ESP-Brookesia 0.6. A QEMU harness boots the same image, drives a scripted tour of the UI, and dumps each frame to PNG. A run passes when it has zero `E (` log lines, no panic, and zero stale pixels.

## 🔗 Upstream / Integrations

AI Buddy OS is designed and built by **Ignacio Velásquez (TheVeller)**. It stands on open source work:

| Project | Role | License |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) 5.5.5 | SDK and toolchain | Apache-2.0 |
| Waveshare board support for the 1.75C | Display, touch, audio, and PMU bring-up | See vendor package |
| [ESP-Brookesia](https://github.com/espressif/esp-brookesia) 0.6 | Phone-style app shell | Apache-2.0 |
| [LVGL](https://github.com/lvgl/lvgl) 9.5 | UI toolkit | MIT |
| [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) protocol | Voice websocket and activation | MIT |
| [Hanken Grotesk](https://github.com/indestructible-type/Hanken) | UI typeface | OFL |
| [Open-Meteo](https://open-meteo.com) | Current weather, no API key | Open data |
| [ipwho.is](https://ipwho.is) | IP geolocation and timezone | Public API |

Pinned versions and what is vendored live in [docs/hardware/UPSTREAMS.md](docs/hardware/UPSTREAMS.md).

## 📊 Status

Launcher **0.4.2** is built, clean in QEMU, and flashed to the `factory` slot. The lock face, ring, clocks, weather, language picker, and Música are in that build. The voice UI ships in the same image; the live round trip with xiaozhi.me is still in testing on the device.

| Phase | State |
|---|---|
| Base OS, lock face, ring, idioma, weather, Música | In 0.4.2 |
| Native voice client in the launcher | In testing on device |
| Tilt navigation and raise-to-wake with the IMU | Next |
| Mac companion app, BLE pairing | Next |
| More apps (breathing, terminal, reader) | Later, see the roadmap |

The phase plan is in [docs/plan/ROADMAP.md](docs/plan/ROADMAP.md). The companion will keep tokens in the Keychain, and any outside action will need a tap on the device.

## 🚀 Quick start

You need Docker. The build uses the `espressif/idf:v5.5.5` image, so you do not install ESP-IDF yourself.

```sh
git clone https://github.com/crafter-lab/ai-buddy-fw.git
cd ai-buddy-fw
tools/scripts/wtbuild.sh "$PWD" main          # firmware image + size check
tools/scripts/wtq3.sh "$PWD" demo 480         # same sources in QEMU, frames decoded to PNG
```

Details are in [docs/build-flash/QEMU.md](docs/build-flash/QEMU.md).

To flash, read [docs/build-flash/FLASH-AND-ROLLBACK.md](docs/build-flash/FLASH-AND-ROLLBACK.md) first. The OS lives in the `factory` slot at `0x410000`. Back up the whole flash before you write anything.

## 🛠️ Tech Stack

[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-5.5.5-000000?style=for-the-badge)](https://github.com/espressif/esp-idf) [![LVGL](https://img.shields.io/badge/LVGL-9.5-111111?style=for-the-badge)](https://lvgl.io) [![ESP-Brookesia](https://img.shields.io/badge/ESP--Brookesia-0.6-111111?style=for-the-badge)](https://github.com/espressif/esp-brookesia) [![QEMU](https://img.shields.io/badge/QEMU-xtensa-111111?style=for-the-badge)](docs/build-flash/QEMU.md) [![Docker](https://img.shields.io/badge/Docker-espressif%2Fidf-111111?style=for-the-badge)](https://hub.docker.com/r/espressif/idf)

| Layer | Choice |
|---|---|
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.75C, 32 MB flash, 8 MB octal PSRAM |
| Display and touch | CO5300 AMOLED 466 × 466, CST9217 |
| Audio and power | ES8311 speaker codec, ES7210 microphone ADC, AXP2101 PMU, BOOT and PWR keys |
| Firmware | ESP-IDF 5.5.5, LVGL 9.5, ESP-Brookesia 0.6 |
| Voice | xiaozhi websocket v1, Opus 16 kHz |
| Weather | ipwho.is and Open-Meteo |
| Build | Docker image `espressif/idf:v5.5.5` |
| Harness | `qemu-system-xtensa`, scripts in `tools/scripts/` and `tools/qemu/` |

### Requirements

- Docker, for both the firmware build and the QEMU image
- A Waveshare ESP32-S3-Touch-AMOLED-1.75C if you want to flash a real device
- Read [docs/build-flash/FLASH-AND-ROLLBACK.md](docs/build-flash/FLASH-AND-ROLLBACK.md) before any write to flash

## 📚 Documentation

- [docs/plan/ROADMAP.md](docs/plan/ROADMAP.md) approved phase plan
- [docs/plan/PLAN.md](docs/plan/PLAN.md) full plan, step by step
- [docs/build-flash/BUILD.md](docs/build-flash/BUILD.md) build with Docker `espressif/idf:v5.5.5`
- [docs/build-flash/QEMU.md](docs/build-flash/QEMU.md) QEMU harness
- [docs/build-flash/FLASH-AND-ROLLBACK.md](docs/build-flash/FLASH-AND-ROLLBACK.md) flash and rollback procedures
- [docs/hardware/UPSTREAMS.md](docs/hardware/UPSTREAMS.md) pinned upstreams and what is vendored
- [docs/hardware/BRIDGE.md](docs/hardware/BRIDGE.md) voice bridge
- [CHANGELOG.md](CHANGELOG.md) and [CONTRIBUTING.md](CONTRIBUTING.md)

## 🗂️ Repository map

```
firmware/launcher/     the OS: main/, components/ai_buddy_apps/, tools/, tests/
firmware/partitions/   partition table Q (32 MB)
desktop-app/           the Mac hub: Tauri 2, Rust, menu bar, BLE
bridge/                MCP bridge that lets the assistant leave errands for desktop agents
mobile/                Android/iOS app (planned, Fase 4)
tools/qemu/            QEMU run script, framebuffer decoder, harness patches
tools/scripts/         build, QEMU, and size-check scripts
tools/host-preview/    host-side face preview
dist/                  SHA256SUMS and IMAGE-INFO.txt for each image (binaries go to Releases)
docs/                  vision, plan, decisions, design, hardware, build-flash, history
```

## ⛔ What this repo never holds

Flash backups, serial logs, `.env` files, tokens, Wi-Fi names, and firmware binaries.
It also holds no code, art, or binaries from third-party devices that were used as design references.

## 🏷️ Topics / search keywords

`esp32-s3` · `lvgl` · `esp-idf` · `firmware` · `amoled` · `xiaozhi` · `round-display` · `embedded` · `voice-assistant` · `waveshare`

## 🤝 Contributing

Issues and pull requests are welcome, especially for docs, QEMU coverage, and size budget. Please read [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/plan/ROADMAP.md](docs/plan/ROADMAP.md) first.

Two rules matter more than the rest: draw UI in code instead of shipping bitmaps, and do not write to the device without a clear go-ahead. Run `tools/scripts/check-size.sh` and the QEMU harness before you open a PR.

## 📄 License

[MIT](LICENSE). Copyright (c) 2026 Ignacio Velasquez / crafter-lab.

---

<div align="center">

**with 🖤 by [TheVeller](https://github.com/TheVeller) · [Núcleo Lab](https://github.com/Nucleo-Lab) · [Crafter Station](https://github.com/crafter-station)**

</div>
