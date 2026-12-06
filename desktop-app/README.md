# AI Buddy Hub (`desktop-app/`, Tauri 2)

Aplicación multiplataforma (**macOS → Windows → Android → iOS**) basada en **Tauri 2** (núcleo Rust + UI web ligera). Centraliza la conexión con el aparato AI Buddy y agrupa todas las apps túnel como módulos enchufables (`docs/hub-architecture.md`).

## Qué incluye en 0.5.2
- **Supervisión de sidecar:** arranca y vigila `~/build/escuchar-bridge/bridge.py` (reinicia en 2 s si muere) + Login Item (`tauri-plugin-autostart`).
- **BLE multiplataforma:** integrado `tauri-plugin-blec` (OSS; `btleplug` en macOS/Windows/iOS + backend nativo Android) + `NSBluetoothAlwaysUsageDescription` en `src-tauri/Info.plist` + botón **Emparejar BLE** con campo efímero de passkey de 6 dígitos (nunca guardado ni logueado).
- **Hub modular (`src-tauri/src/hub.rs`):** contrato `HubModule` con `escuchar` activo y `terminal`, `lector`, `beeper`, `iot`, `mcp`, `uso` registrados.
- **Notion solo dry-run:** botón **Aprobar a Notion** deshabilitado hasta la aprobación explícita de Ignacio; permite inspeccionar `notion-payload.json`.
- **Logs:** `~/build/escuchar-bridge/logs/` (sin secretos, sin claves, sin passkeys).

## Build local (macOS, firma ad-hoc, sin Developer ID ni notarización)
```bash
npm install
npm run build:mac
```
Instala la única copia visible en `/Applications/AI Buddy.app` y quita el bundle de `target/` (Launchpad no debe listar un segundo icono).
