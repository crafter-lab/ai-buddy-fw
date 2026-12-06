# Desktop app: one AI Buddy app (decision, 2026-12-06)

**Canonical directory: `desktop-app/`** (Tauri 2, product "AI Buddy", bundle id `com.aibuddy.hub`).
That is the app installed on Ignacio's Mac (`~/Applications/AI Buddy.app`, 0.5.2, ad-hoc signed, Dec 5): it supervises the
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
