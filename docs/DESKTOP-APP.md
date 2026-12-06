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

- **Header version & device-agnostic Control (`control.rs`):** `#ver` in `ui/index.html` now displays `HubSnapshot.app_version` (`env!("CARGO_PKG_VERSION")`, e.g. `0.6.2-a`), while the Python sidecar version (`bridge_version`) stays on the secondary bridge line. The former "Mando HY300" card is now device-agnostic **`Control`** (default UI code `control`; options `remotes` = "Mandos" and `remote_control` = "Control remoto" tracked in `control.rs`), backed by an extensible English-identifier target device registry (`hy300`, `android_tv`, `mac_media` planned) via `control_targets` / `control_select_target`.
- **BLE auto-reconnect & top status pill:** `link::start_supervisor` runs in the background after startup. Whenever a pairing exists in the secret store and the user did not click "Desconectar", it quietly scans and reconnects every 5 s (backing off to 30 s). With an existing macOS Bluetooth bond, the probe write succeeds on the first try; if unbonded after ~20 s in auto mode, it disconnects quietly and fires a single `needs_repair` notification. `link_status` and the `{"kind":"status",...}` event include `reconnecting`, `battery`, `charging`, and `peer_fw` (`ab-link` reads `fw=` from the device `hello`), rendered in the top status pill in `ui/index.html` using CSS classes only (no inline `style=""`).
- **Native notifications (`notify.rs`):** uses `tauri-plugin-notification = "2"` (`notification:default` capability) for pending Claude Code approval requests, unexpected link loss (only when a session was authenticated and not manually disconnected), missing Bluetooth bond, and low device battery (`<= 20 %`, once until charging or `> 25 %`).
- **Claude Code approval bridge (`approve.rs`):** loopback-only `tiny_http` server bound strictly to `127.0.0.1:7431` (never `0.0.0.0`, no tunnels). Authenticates `POST /v1/claude/permission` with constant-time `Authorization: Bearer <token>` comparison against Keychain item `com.aibuddy.hub.bridge` / `hook-token`. Routes one request at a time to the paired device (`ask` < 255 B wire budget, 50 s wait, `cancel` on timeout/override, `{}` fallback when disconnected or busy). The Mac UI displays the active request and a **"Responder en la terminal"** cancel button; allowing is only possible from an authenticated `answer ok=1` tapped on the device. The command hook (`~/.aibuddy/claude-permission-hook.sh`, `0700`) writes stdin to a `0600` temp file, reads the token from Keychain at runtime, passes the header to `curl --config -` via stdin (never argv or env vars), and always exits `0`. The installer backs up `~/.claude/settings.json` to `settings.json.aibuddy-backup-<ts>` before adding/removing only the AI Buddy entry under `hooks.PermissionRequest`.

### Cross-platform portability architecture (Tauri 2)

To keep future Android, Windows, and Linux ports straightforward, the desktop app separates shared core logic from OS-specific adapters:

| Layer | Files | Portability notes |
|---|---|---|
| **Shared core (platform-free Rust + TS)** | `hub/link` (`ab-link`), `link.rs` (reconnect supervisor, session state, battery/fw tracking), `notify.rs` (notification policy & hysteresis), `approve.rs` (approval state machine, line-budget formatter, loopback bridge), `ui/index.html` | Zero macOS APIs; compiles cleanly across targets. |
| **OS adapters** | `desktop-app/src-tauri/src/platform.rs` | Isolates secret storage (`secret_get`/`secret_set`/`secret_del`, backed by `security-framework` on macOS; ready for Android Keystore / Windows Credential Manager / Secret Service) and bridge token provisioning (`/usr/bin/security -i` stdin on macOS). |
| **Tauri plugins (mobile-ready)** | `tauri-plugin-blec` (BLE central on macOS/Windows/Linux/Android/iOS), `tauri-plugin-notification` (native notifications on desktop & mobile) | Chosen specifically so the same plugin APIs work on Android and iOS without rewriting the core. |
| **Desktop-only plugins** | `tauri-plugin-autostart` (`#[cfg(desktop)]`), minimal tray menu (`#[cfg(desktop)]`) | Gated behind `#[cfg(desktop)]` so mobile builds exclude them cleanly. Full menu-bar popover remains mockup-only until approved. |
