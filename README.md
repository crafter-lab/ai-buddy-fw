<div align="center">

# AI Buddy OS

**A tiny operating system for a round AMOLED desk companion.**<br>
Made by Ignacio Velásquez (TheVeller).

<img src="docs/screens/0.4.2/hero.png" width="900" alt="AI Buddy OS in QEMU: face lock screen, ring launcher, digital clock with weather, and Música">

<sub>Every screenshot on this page is a real framebuffer frame from the QEMU harness, not a mockup.</sub>

</div>

## What it is

AI Buddy OS runs on the Waveshare ESP32-S3-Touch-AMOLED-1.75C, a 466 × 466 round screen with a speaker, two mics, and a battery.
It boots into a face that blinks, looks around, and reacts.
Swipe up and a ring launcher opens.
Turn your finger along the edge to move through the apps.
Hold the face, or press BOOT, and you talk to the assistant (xiaozhi.me) without leaving the OS.

Everything you see is drawn in code at runtime: the face, the icons, the clock, and the weather.
The whole image is about 1.7 MiB.

## Screens

| Lock screen | Ring launcher | Clock and weather |
|:---:|:---:|:---:|
| <img src="docs/screens/0.4.2/lock-face.png" width="240"> | <img src="docs/screens/0.4.2/ring.png" width="240"> | <img src="docs/screens/0.4.2/digital-weather.png" width="240"> |
| The face blinks, looks around, and changes mood. Swipe sideways for the analog clock, the digital clock, and usage. | Thirteen stops on one ring. Swipe, or slide a finger along the bezel. **Agentes** opens a second ring. | Time from SNTP. Timezone and weather from your IP address, with Arequipa as the fallback. |

| Voice | Música | Idioma |
|:---:|:---:|:---:|
| <img src="docs/screens/0.4.2/voice-listening.png" width="240"> | <img src="docs/screens/0.4.2/music.png" width="240"> | <img src="docs/screens/0.4.2/language-en.png" width="240"> |
| The face listens, thinks, and speaks with the assistant's emotion. Tap to cut in. Swipe down to hang up. | A small player with built-in tunes rendered by a synth. No files, no network. | Español or English. Every screen follows the choice, and it survives a reboot. |

## Features

- **Face lock screen.** Moods, blinks, gaze, and small animations. Five lock screens: face, analog, digital, usage, and always-on.
- **Ring launcher.** One-finger navigation made for a round screen.
- **Voice.** A native xiaozhi.me client (WebSocket, Opus at 16 kHz). It reuses the device's existing activation. It never logs the token.
- **Weather and time zone.** IP geolocation through `ipwho.is` and current weather from Open-Meteo, refreshed every 30 minutes. No GPS and no API keys.
- **Wi-Fi that survives phone hotspots.** WPA2 and WPA3 (SAE H2E), hidden networks, hotspots that sleep, maximum TX power, and clear error text. Logs show reason codes, never network names.
- **Two languages.** Español (default) and English, chosen in **Ajustes > Idioma**. All text lives in one table, `ab_strings.def`, and a host test checks that both languages use the same format fields and only glyphs the font has.
- **Música.** Play, pause, previous, and next. BOOT toggles play while the player is open. The assistant takes the speaker when you talk.
- **Small by rule.** Procedural art first. `scripts/check-size.sh` fails the build on a new bitmap array or an image over the 1.75 MiB budget.

## Hardware

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-S3-Touch-AMOLED-1.75C |
| SoC and memory | ESP32-S3, 32 MB flash, 8 MB octal PSRAM |
| Display | CO5300 AMOLED, 466 × 466, round |
| Touch | CST9217 |
| Audio | ES8311 speaker codec, ES7210 microphone ADC |
| Power | AXP2101 PMU, BOOT and PWR keys |

## Build and run

You need Docker. The build uses the `espressif/idf:v5.5.5` image, so you do not install ESP-IDF.

```sh
scripts/wtbuild.sh "$PWD" main          # firmware image + size check
scripts/wtq3.sh "$PWD" demo 480         # same sources in QEMU, frames decoded to PNG
```

The QEMU harness drives a scripted tour of the UI and dumps each frame.
A run passes when it has zero `E (` log lines, no panic, and zero stale pixels.
Details are in [docs/QEMU.md](docs/QEMU.md).

To flash, read [docs/FLASH-AND-ROLLBACK.md](docs/FLASH-AND-ROLLBACK.md) first.
The OS lives in the `factory` slot at `0x410000`. Back up the whole flash before you write anything.

## Layout

```
firmware/launcher/     the OS: main/, components/ai_buddy_apps/, tools/, tests/
firmware/partitions/   partition table Q (32 MB)
qemu/                  QEMU run script, framebuffer decoder, harness patch
bridge/                MCP bridge that lets the assistant leave errands for desktop agents
dist/                  SHA256SUMS and IMAGE-INFO.txt for each image (binaries go to Releases)
docs/                  roadmap, build, QEMU, flash and rollback, upstreams, renders
scripts/               build, QEMU, and size-check scripts
```

## Roadmap

The phase plan is in [docs/ROADMAP.md](docs/ROADMAP.md).
Next up: tilt navigation and raise-to-wake with the IMU, then a Mac companion app that pairs over BLE.
The companion keeps tokens in the Keychain, and any outside action needs a tap on the device.

## What this repo never holds

Flash backups, serial logs, `.env` files, tokens, Wi-Fi names, and firmware binaries.
It also holds no code, art, or binaries from third-party devices that were used as design references.

## Credits

AI Buddy OS is designed and built by **Ignacio Velásquez (TheVeller)**.

It stands on open source work: ESP-IDF, the Waveshare board support package, and ESP-Brookesia (Apache-2.0, Espressif and Waveshare), LVGL (MIT), the xiaozhi-esp32 protocol (MIT), and Hanken Grotesk (OFL).
Pinned versions are in [docs/UPSTREAMS.md](docs/UPSTREAMS.md).

## License

MIT. See [LICENSE](LICENSE).
