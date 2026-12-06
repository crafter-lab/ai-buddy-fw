# Desktop app: one AI Buddy app (decision, 2026-12-06)

**Canonical directory: `desktop-app/`** (Tauri 2, product "AI Buddy", bundle id `com.aibuddy.hub`).
That is the app on Ignacio's Mac (canonical install: `/Applications/AI Buddy.app`; 0.5.2 lived in `~/Applications`): it supervises the
`bridge.py` sidecar (Escuchar bridge), has the Login Item (autostart plugin) and the module list.

`hub/app/` (product "AI Buddy Hub", id `lab.crafter.aibuddy.hub`, 0.6.0) is the phase-2 prototype of the hub link: pairing,
hello, the simulator connection and the remote keys. It must **not** ship as a second app. Plan:
1. Fold `hub/app` into `desktop-app`: the Rust commands (`connect_sim`, `pair`, `hello`, `unpair`, `send_remote`, the pump) move
   into `desktop-app/src-tauri/src/hub.rs` (it already has a hub module), the UI becomes "Dispositivo / Emparejar / Mando"
   sections of `desktop-app/ui/index.html`. Same name, same bundle id, so the Login Item and app data stay.
2. Pairing keys go to the macOS Keychain (not the JSON store `hub/app` uses today); the device keeps its side in NVS. Never
   printed, never committed.
3. Before replacing the installed app: copy it to `~/build/ai-buddy-private/app-backup-<date>/`; do not touch its app data or
   other Keychain items.
4. `hub/app` stays in the tree as reference until the merge lands, then is removed in a normal commit.

## Done in 0.6.1, 0.6.1-a and 0.6.1-b (2026-12-06)

0.6.1-b (t439u): pairing is a guided chain with visible steps and errors (see CHANGELOG). The log is `~/build/escuchar-bridge/logs/hub-link.log`.

0.6.1-a (t435u): the three SAS numbers are 0..99 on both sides (was 0..59 in 0.6.1). Upgrade the firmware and the app together.


- `desktop-app/src-tauri/src/link.rs` is the hub link, Mac role (`ab-link` from `hub/link`). Two transports: BLE Nordic UART
  to the real device (through the same `tauri-plugin-blec` handler the app already had) and TCP to the simulator
  (`hub/sim`, `127.0.0.1:7421`, a client connection; the app listens on nothing). Commands: `link_status`,
  `link_connect_ble`, `link_connect_sim`, `link_disconnect`, `link_pair`, `link_hello`, `link_unpair`, `link_send_remote`.
- Keychain: generic passwords under service `com.aibuddy.hub.link`, accounts `mac-id` (random id of this Mac) and
  `device-pairing` (peer id + K). K never reaches the web view, the logs or a file. "Olvidar" deletes that item only.
- UI: cards "Aparato (enlace hub v1)" (connect, pair, the 3 numbers to dial, forget) and "Mando HY300" (12 keys sent as
  `rc k=...`; the device forwards them to the projector over its own BLE HID link when Mando is connected).
- Same name, bundle id and Login Item; `bridge.py` supervisor, Escuchar BLE card, sessions and modules unchanged. Version 0.6.1-b (SAS range 0..99; 0.6.1 firmware and app used 0..59 and must be upgraded together).
- The only visible copy is `/Applications/AI Buddy.app` (same bundle id). Backups stay zipped under `~/build/ai-buddy-private/app-backup-*/`. `npm run build:mac` installs there and removes the bundle from `src-tauri/target/` so Launchpad does not list a second copy. Rollback: quit the app, unzip a backup and `ditto` it over `/Applications/AI Buddy.app`.
- Note: the window CSP blocks inline `style=""` attributes (Tauri adds nonces), so new markup uses classes.

### Pairing with the device (firmware 0.6.1-b, `AB_HUB_LINK` on)
1. On the device: Desktop › Emparejar Mac, and leave it open. It advertises "AI Buddy" and accepts `pair1` only on that screen.
2. In the app: "Conectar BLE". The app scans, connects and then waits for the Bluetooth bond: macOS shows a system alert
   (passkey entry) and the device shows the 6-digit PIN in big amber digits ("PIN BLUETOOTH"). Type it in the macOS alert
   within 2 minutes. This PIN is not the three numbers. Later connections reuse the bond and skip it.
3. Once the link is encrypted the app sends `pair1` by itself and shows 3 numbers (0..99). Turn the bezel to each one and
   tap; after the third tap the device checks them. Green "Emparejado con el Mac" = K saved in NVS; the app says
   "¡Emparejado! Clave guardada en el Llavero" and opens the session (`hello`/`auth`).
4. Every step has a line in the app's checklist, every failure a red message, and a line in
   `~/build/escuchar-bridge/logs/hub-link.log` (types and results only). The device logs `link rx/tx @type` on USB.
This needs a person at the device (dial + taps), by design.

## Done in 0.6.2-a (2026-12-06)

- **Header version & device-agnostic Control remoto (`control.rs`):** `#ver` in `ui/index.html` now displays `HubSnapshot.app_version` (`env!("CARGO_PKG_VERSION")`, e.g. `0.6.2-a`), while the Python sidecar version (`bridge_version`) stays on the secondary bridge line. The former "Mando HY300" card is now device-agnostic **`Control remoto`** (UI code `remote_control`, chosen by Ignacio) with the target device selector underneath, backed by an extensible English-identifier target device registry (`hy300`, `android_tv`, `mac_media` planned) via `control_targets` / `control_select_target`.
- **BLE auto-reconnect & top status pill:** `link::start_supervisor` runs in the background after startup. Whenever a pairing exists in the secret store and the user did not click "Desconectar", it quietly scans and reconnects every 5 s (backing off to 30 s). With an existing macOS Bluetooth bond, the probe write succeeds on the first try; if unbonded after ~20 s in auto mode, it disconnects quietly and fires a single `needs_repair` notification. `link_status` and the `{"kind":"status",...}` event include `reconnecting`, `battery`, `charging`, and `peer_fw` (`ab-link` reads `fw=` from the device `hello`), rendered in the top status pill in `ui/index.html` using CSS classes only (no inline `style=""`).
- **Native notifications (`notify.rs`):** uses `tauri-plugin-notification = "2"` (`notification:default` capability) for pending Claude Code approval requests, unexpected link loss (only when a session was authenticated and not manually disconnected), missing Bluetooth bond, and low device battery (`<= 20 %`, once until charging or `> 25 %`).
- **Claude Code approval bridge (`approve.rs`):** loopback-only `tiny_http` server bound strictly to `127.0.0.1:7431` (never `0.0.0.0`, no tunnels). Authenticates `POST /v1/claude/permission` with constant-time `Authorization: Bearer <token>` comparison against Keychain item `com.aibuddy.hub.bridge` / `hook-token`. Routes one request at a time to the paired device (`ask` < 255 B wire budget, 50 s wait, `cancel` on timeout/override, `{}` fallback when disconnected or busy). The Mac UI displays the active request and a **"Responder en la terminal"** cancel button; allowing is only possible from an authenticated `answer ok=1` tapped on the device. The command hook (`~/.aibuddy/claude-permission-hook.sh`, `0700`) writes stdin to a `0600` temp file, reads the token from Keychain at runtime, passes the header to `curl --config -` via stdin (never argv or env vars), and always exits `0`. The installer backs up `~/.claude/settings.json` to `settings.json.aibuddy-backup-<ts>` before adding/removing only the AI Buddy entry under `hooks.PermissionRequest`.

## Done in desktop app 0.4.0 (2026-12-06, Wave A redesign)

- **Decoupled SemVer & Changelog:** the desktop app now tracks its own SemVer (`0.4.0` in `desktop-app/package.json`, `desktop-app/src-tauri/tauri.conf.json`, and `desktop-app/src-tauri/Cargo.toml`) independent of ESP32-S3 firmware (`0.6.2-a`), with full history and minimum-firmware matrix in `desktop-app/CHANGELOG.md`. The window header shows `App v0.4.0` and the device status pill shows `fw 0.6.2-a` separately.
- **Native macOS UI with portable fallback:** external `desktop-app/ui/theme.css`, `style.css`, and `app.js` under strict CSP (`style-src 'self'; script-src 'self'`, zero inline styles). Uses system font (`-apple-system` / SF Pro, 13 pt body, 11.5 pt secondary), automatic system Light/Dark (`prefers-color-scheme`), system `AccentColor` (fallback `#007AFF` / `#0A84FF`), grouped System Settings rows (`10 px` radius, `44 px` min row height, `38 x 22 px` switches), `titleBarStyle: "Overlay"` with inset traffic lights (`x: 15, y: 20`), and macOS sidebar vibrancy (`Effect::Sidebar`, `EffectState::FollowsWindowActiveState`) isolated in `platform::apply_window_style`. Non-macOS targets and `prefers-reduced-transparency` fall back cleanly to solid system surfaces; windows narrower than `680 px` collapse the sidebar into a compact top tab strip for mobile readiness.
- **Pair-once wizard and quiet daily flow:** when unpaired, the app opens a guided 4-step wizard (Prepare device, macOS 6-digit Bluetooth PIN, confirm 3 SAS numbers `00..99`, Done + Login Item). Once paired, the app launches directly into **Dispositivo** with silent auto-connect and background auto-reconnect; pairing/forget/diagnostics live inside **Ajustes > Avanzado** (`<details>` collapsed by default).
- **Six sections & explicit states:** Dispositivo, Control remoto (`remote_control`, target list directly under the heading + keyboard shortcuts), Aprobaciones (active pending card with "Responder en la terminal", hook toggle, and bounded 15-item in-memory session history storing tool name + decision only), Escuchar (local sessions + Notion dry-run preview), Notificaciones (persisted per-category preferences in `~/.aibuddy/notify-prefs.json` + `notify_test`), and Ajustes (General + Avanzado). Link states in `link.rs`: `unpaired`, `searching`, `connected`, `reconnecting`, `far` (after 3 failed background scans, with "Buscar ahora" via `link_reconnect_now`), `disconnected`, and `error` with clear action, plus `low_battery` and `fw_compatible` against `MIN_FW = "0.6.2-a"`.

## Done in desktop app 1.0.0 (2026-12-06)

- **Signed App Store (`#35/#38/#56`, `store.rs`):** local package catalog verifying canonical SHA-256 manifests and `ECDSA-P256-SHA256` signature envelopes before install (`Pomodoro Pro`, `Tilt-a-Tron`, `Radar del Dragón`, `Lector RSS limpio`, `DialKit Studio`).
- **Safe Firmware Updater Guardrails (`fw_updater.rs`):** enforces by design that updates target ONLY `0x410000` (hard rejection of `0x0`, `0x8000`, `0xd000`, or full flash erase), SHA-256 file verification, `<= 2,621,440 B` budget, mandatory pre-flash backup directory, battery `>= 25 %` or USB-C, and automatic pause during audio/Escuchar activity.
- **Optional Web Games Loopback WS Bridge (`#40`, `games_bridge.rs`):** opt-in (OFF by default) `ws://127.0.0.1:7433` server for `Pong`, `Tilt-a-Tron`, and `Radar del Dragón`.
- **Skipped/deferred (external credentials or hardware):** paid Apple Developer ID notarization, physical HY300 projector verification, and Windows machine build validation (`#74`).

## Done in desktop app 0.9.0 (2026-12-06)

- **Tunnel Apps Engine (Phase 5 · `#30/#53/#84/#33/#32/#54/#85`, `tunnel_apps.rs`):** Terminal 32x16 bounded grid formatter, Reader clean text pagination, Chat/Beeper draft queue, and Home Automation controls. Sensitive/external actions strictly require a physically signed `answer ok=1` from the AI Buddy (`tunnel_apps::on_physical_answer`).
- **MCP Apps Gateway & Escuchar Dictionary (Phase 6 · `#34/#36/#55/#31`, `mcp_apps.rs`):** Maritime & Composio registry for all 7 connectors (`Google Workspace`, `Notion`, `Granola`, `Fathom`, `Firecrawl`, `Exa`, `GitHub`) enforcing **0 tokens on device**, plus persistent Escuchar proper-nouns dictionary and dry-run-by-default Notion gate.

## Done in desktop app 0.8.0 (2026-12-06)

- **Tailscale (`#83`, `tailscale.rs`):** read-only `tailscale status --json` parser (zero keys sent to device) pushing `@net ts=on|off peers=<n>` to the device.
- **AI Environments (`#24`, `ai_envs.rs`):** catalog (`Mac local`, `box-linux`, `Maritime`, `Cua`) with lightweight health checks and `@env` summary push.
- **Native Rust Escuchar HTTP/HMAC Engine (`#79`, `escuchar_rust.rs`):** embedded loopback server (`127.0.0.1:7420`, fallback `7422` if legacy `bridge.py` occupies `7420`) with `/v1/health` and constant-time Bearer-authenticated `/v1/sessions/ingest`, removing hard Python dependency for desktop and mobile targets.
- **Windows parity (`#74`):** OS-specific code remains isolated behind `#[cfg(target_os = "macos")]`; native Windows binary verification skipped until a Windows test machine is available.

## Done in desktop app 0.7.0 (2026-12-06)

- **Trackpad / Pointer & Flip-to-Mute (`#27`, `pointer.rs`):** dynamically loaded CoreGraphics/ApplicationServices pointer driver on macOS (`AXIsProcessTrusted` checked lazily, Accessibility opened only on user request), 6 persisted tuning parameters (`air_speed`, `air_accel`, `pad_speed`, `pad_accel`, `scroll_speed`, `glide` + reset), and `@flip` microphone mute during calls.
- **Context Layer (`#73`, `context.rs`):** lightweight frontmost-app observer reading ONLY `bundleIdentifier` (never window titles), mapping apps to `@face` modes with persisted rules.
- **Rich Menu Bar & macOS Dynamic Island / Notch Overlay (`island.rs`, `island.html/css/js`, approved by Ignacio):** expanded tray menu with direct navigation + transparent top-centered ambient overlay on macOS (toggleable in Ajustes, automatic no-op on non-macOS) with 5 states (`idle`, `ears`, `allow`, `low_battery`, `expanded`). Enforces the physical safety rule strictly: ZERO Allow buttons exist in the Island or Menu Bar.

## Done in desktop app 0.6.0 (2026-12-06)

- **16-Agent Fleet, Patio, Original MIT Pixel Sprites & Usage (`#76`, `#77`, `#86`, `agents.rs`, `sprites.js`):** added the **Agentes y Patio** view with the exact 16-entry roster including **Meta Muse** (never "Musa") and `Tu mascota`, 16 original MIT `12x12` pixel-art SVG mascots (plus optional local user overlay `~/.aibuddy/sprites.json`), live `idle`/`busy`/`wait` status synced over `@agent`, and local per-agent usage tracking pushed over `@usage` (zero tokens sent to the device).
- **PokePET (`agents.rs`):** 4 persistent care bars (`Comida`, `Ánimo`, `Energía`, `Orden`) with interactive care actions synced over `@pet_state`.
- **Remote Device Settings, Alarm & Focus (`#66`, `#67`, `#71`, `device_cfg.rs`):** AMOLED brightness, speaker volume, click tones, language (`ES`/`EN`), gyroscope, AOD, LittleFS usage readout, local alarm (`HH:MM` + toggle), and Focus timer wired over `@cfg_set`, `@alarm_set`, and `@focus` in `link.rs` and `sim.rs`.

## Done in desktop app 0.5.0 (2026-12-06)

- **Mac Controls & DialKit (`#72`, `mac_controls.rs`, `control.rs`, `sim.rs`):** added the **Controles del Mac** sidebar view with dynamic `DisplayServices` screen brightness on macOS, system volume/mute, Apple Music / Spotify Now Playing & playback controls, and an opt-in visible-app switcher (app names only, never window titles). Promoted `mac_media` from `planned` to `ready` in `Control remoto` so volume/mute/play-pause/next/prev work immediately on the host Mac. Wired bidirectional `@ctl` / `@ctlstate` sync in `link.rs` and the embedded `ab-sim` virtual device (host application of virtual dial events is opt-in, off by default).
- **Authenticated LAN WebSocket tunnel (`#23`, `lan.rs`, `link.rs`):** clean-room RFC 6455 WebSocket listener on port `7432` carrying `ab-link` lines (`hello`/`auth` + per-sequence HMAC, never trusting LAN implicitly), toggleable from **Controles del Mac**.
- **QR pairing option (`#26`, `qr_pair.rs`):** collapsible `AB1:<dev_id>:<pk_64hex>:<code_32hex>` payload validator + just-in-time camera scan in Wizard Step 1.

## Done in desktop app 0.4.2 (2026-12-06)

- **Embedded `ab-sim` virtual device & circular mirror (`sim.rs`, `link.rs`, `ui/`):** added a native macOS **Vista del aparato** card in **Dispositivo** with a `Real | Virtual (ab-sim)` segmented control.
  - **Real mode:** mirrors live BLE status, battery, charging state, last `Control remoto` key, and any pending `¿Permitir?` card (read-only; `sim_answer` is strictly rejected unless `virtual_mode == true`, preserving the physical-tap-only safety rule for real hardware).
  - **Virtual mode (`ab-sim` in-process):** runs a real `ab_link::Link` (`Role::Dev`) worker thread over an in-memory `mpsc` channel (`Conn::Virtual`, zero open TCP ports) using an ephemeral RAM key so real Keychain pairing is never modified or deleted. Supports virtual tap/deny for `¿Permitir?` cards, battery/USB-C simulation, simulated disconnect/reconnect, and live `Control remoto` echo. Switching back to `Real` immediately restores the real Keychain pairing and resumes background BLE reconnection.
- **3-attempt SAS counter in wizard UI:** tracks remaining SAS attempts (`Intentos disponibles: N de 3`) cleanly during Step 3.

## Done in desktop app 0.4.1 (2026-12-06)

- **macOS Keychain without re-prompts on local rebuilds (`platform.rs`):** `secret_get`, `secret_set`, and `secret_del` now delegate Keychain I/O on macOS to Apple-signed `/usr/bin/security` via interactive stdin (`-i`, never `argv`, env vars, or disk) with `-T /usr/bin/security`, matching the pattern already used by `bridge_token()`. Because `/usr/bin/security`'s code signature does not change when `AI Buddy.app` is rebuilt ad-hoc (`"signingIdentity": "-"`), local rebuilds no longer trigger a macOS `SecurityAgent` dialog on every build. Legacy items created before `0.4.1` by `security_framework` are migrated transparently on first read (one-time prompt if needed, then never again). `scripts/install-mac.sh` also supports optional stable signing via `AI_BUDDY_SIGN_IDENTITY` or a local `"AI Buddy Local Dev"` identity when available.
- **Approval queue and harmless test card (`approve.rs`):** added a bounded pending queue (`MAX_QUEUE = 4`) so concurrent Claude Code `PermissionRequest` calls wait cleanly in order instead of dropping immediately (draining immediately with `{}` fallback on link loss or timeout), plus a **"Probar en el aparato"** button (`approve_send_test`) that sends a harmless `Prueba de tarjeta` ask to verify the physical `¿Permitir?` card without executing anything on the Mac. The physical safety rule stays intact (no Allow button in the Mac UI).

### macOS Keychain prompts on local ad-hoc builds (`signingIdentity: "-"`)

Before `0.4.1`, local ad-hoc builds (`"signingIdentity": "-"`) generated a new CDHash on every rebuild, causing macOS to re-prompt for `com.aibuddy.hub.link`. Starting in `0.4.1`, delegating Keychain access to `/usr/bin/security` with `-T /usr/bin/security` eliminates rebuild prompts without requiring a paid Developer ID certificate. For public releases (`1.0.0`), an Apple Developer ID + notarization will provide a stable designated requirement natively.

### Cross-platform portability architecture (Tauri 2)

To keep future Android, Windows, and Linux ports straightforward, the desktop app separates shared core logic from OS-specific adapters:

| Layer | Files | Portability notes |
|---|---|---|
| **Shared core (platform-free Rust + JS/CSS)** | `hub/link` (`ab-link`), `link.rs` (reconnect supervisor, explicit states, battery/fw compatibility), `notify.rs` (notification policy, hysteresis, persisted prefs), `approve.rs` (approval state machine, session history, loopback bridge), `control.rs` (target registry), `ui/{index.html,theme.css,style.css,app.js}` | Zero macOS APIs; solid-surface fallback and responsive `< 680 px` layout ready for desktop & mobile. |
| **OS adapters** | `desktop-app/src-tauri/src/platform.rs` | Isolates secret storage (`secret_get`/`secret_set`/`secret_del`), bridge token provisioning (`/usr/bin/security -i` stdin on macOS), and native window chrome (`apply_window_style` applies macOS `Effect::Sidebar` vibrancy and is a clean no-op elsewhere). |
| **Tauri plugins (mobile-ready)** | `tauri-plugin-blec` (BLE central on macOS/Windows/Linux/Android/iOS), `tauri-plugin-notification` (native notifications on desktop & mobile) | Chosen specifically so the same plugin APIs work on Android and iOS without rewriting the core. |
| **Desktop-only plugins** | `tauri-plugin-autostart` (`#[cfg(desktop)]`), minimal tray menu (`#[cfg(desktop)]`) | Gated behind `#[cfg(desktop)]` so mobile builds exclude them cleanly. Full menu-bar popover remains mockup-only until approved. |
