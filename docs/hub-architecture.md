# Arquitectura del AI Buddy Hub (`desktop-app/`)

Fecha: 2026-12-05 (America/Lima). Estado: v0.5.2 (base multiplataforma).

## Objetivo
Un **único punto de conexión ("Hub")** entre el aparato AI Buddy (ESP32-S3) y los dispositivos de Ignacio: **macOS primero → Windows → Android → iOS**, construido sobre **Tauri 2** (núcleo en Rust + UI web ligera). Todas las apps túnel viven como **módulos enchufables** dentro del mismo Hub, de modo que:
- El firmware siempre habla con **un solo endpoint** (hoy HTTP LAN `:7420` con HMAC-SHA256 + BLE Omi/NUS; después túnel WSS).
- Windows, Android e iOS heredan los mismos módulos y el mismo contrato sin duplicar lógica.
- Ningún secreto (clave HMAC, tokens de Notion/Beeper/MCP, passkeys BLE) sale del host ni entra al repositorio.

## Capas del Hub

```text
+----------------------------------------------------------------------+
|  UI Web (Tauri 2 WebView: bandeja/ventana desktop + vistas mobile)   |
|  - Estado del Hub & últimos equipos                                  |
|  - Paneles de módulo: Escuchar | Terminal | Lector | Beeper | IoT    |
|    | MCP Gateway | Panel de uso                                      |
+-------------------------------+--------------------------------------+
                                | Tauri IPC (commands + events)
+-------------------------------v--------------------------------------+
|  Rust Core (HubRouter + ModuleRegistry + SidecarSupervisor)          |
|  - Transportes hacia el AI Buddy:                                    |
|      1) HTTP LAN :7420 (HMAC-SHA256, RFC1918 only; hoy vía sidecar   |
|         bridge.py supervisado; migración incremental a Rust después) |
|      2) BLE (tauri-plugin-blec: btleplug en macOS/Windows/iOS +      |
|         backend nativo Android; permiso NSBluetoothAlwaysUsageDesc)  |
|      3) Túnel WSS (Fase 3/4, autenticado por dispositivo)            |
+-------------------------------+--------------------------------------+
                                | trait HubModule
        +-----------------------+-----------------------+
        v                       v                       v
  [escuchar]               [terminal]             [beeper / lector /
  (activo en 0.5.2)        (Fase 4)                iot / mcp / uso]
```

## Interfaz estándar de módulo (`HubModule`)

Todo módulo túnel implementa exactamente el mismo contrato en Rust (`desktop-app/src-tauri/src/hub.rs`), con proyección JSON hacia la UI web:

```rust
pub struct ModuleMetadata {
    pub id: &'static str,           // "escuchar" | "terminal" | "lector" | "beeper" | "iot" | "mcp" | "uso"
    pub name: &'static str,         // Nombre legible en la UI
    pub version: &'static str,      // Versión del contrato del módulo
    pub enabled: bool,              // Activo en esta compilación
    pub capabilities: &'static [&'static str], // ej. ["http-lan", "ble-omi", "ble-nus", "wss"]
}

pub struct DeviceEnvelope {
    pub module: String,             // ID de módulo destino/origen
    pub transport: String,          // "http-lan" | "ble-nus" | "ble-omi" | "wss"
    pub device_id: Option<String>,  // IP LAN o identificador efímero de sesión (nunca MAC/puck ID en logs)
    pub kind: String,               // ej. "escuchar.start", "terminal.key", "ui.action"
    pub payload: serde_json::Value, // Cuerpo tipado JSON (o metadatos de frame binario)
}

pub struct ModuleStatus {
    pub id: String,
    pub name: String,
    pub state: String,              // "ready" | "degraded" | "planned" | "disabled"
    pub summary: String,            // Una línea para barra/menú
    pub metrics: serde_json::Value, // Contadores específicos del módulo
}

pub trait HubModule: Send + Sync {
    /// 1. Registrar: metadatos y rutas/comandos que posee el módulo.
    fn metadata(&self) -> ModuleMetadata;

    /// 2. Recibir del device: procesa un mensaje entrante desde BLE/LAN/WSS.
    fn on_device_message(&self, msg: DeviceEnvelope) -> Result<Option<DeviceEnvelope>, String>;

    /// 3. Mandar al device: prepara un sobre saliente hacia el transporte activo.
    fn send_to_device(&self, kind: &str, payload: serde_json::Value) -> Result<DeviceEnvelope, String>;

    /// 4. Estado: snapshot seguro (sin secretos) para la UI y telemetría.
    fn status(&self) -> ModuleStatus;
}
```

## Registro de módulos (orden de implementación)

| Orden | Módulo | Estado en 0.5.2 | Transporte principal | Notas |
|---|---|---|---|---|
| 1 | `escuchar` | **Activo** (sidecar `bridge.py` + `ble_client.py` / `tauri-plugin-blec`) | HTTP LAN HMAC + BLE Omi/NUS | Whisper local (`medium` int8), resumen Ollama local, Notion solo dry-run hasta aprobación |
| 2 | `terminal` | Registrado (`planned`) | WSS túnel / NUS | PTY en host, grilla ANSI delgada en el aparato |
| 3 | `lector` | Registrado (`planned`) | WSS túnel | Extracción legible en host, texto + máx 1 imagen 466 px |
| 4 | `beeper` | Registrado (`planned`) | WSS túnel | Token solo en el host; enviar exige toque físico en el AI Buddy |
| 5 | `iot` | Registrado (`planned`) | WSS túnel | Home Assistant / dispositivos locales; acciones sensibles piden toque |
| 6 | `mcp` | Registrado (`planned`) | WSS túnel | Pasarela MCP compartida (Composio, Maritime, agentes) + `self.*` del aparato |
| 7 | `uso` | Registrado (`planned`) | HTTP LAN / WSS | Panel de tokens, costos y cuotas por agente/conector |

## Estrategia de transición (0.5.2 → multiplataforma)
1. **Hoy (0.5.2 macOS):** el núcleo Rust de Tauri 2 supervisa `~/build/escuchar-bridge/bridge.py` como sidecar (auto-reinicio + Login Item), expone `HubRegistry` con los 7 módulos (Escuchar activo, 6 registrados como `planned`), solicita el permiso Bluetooth de macOS desde la propia app (`NSBluetoothAlwaysUsageDescription`) y muestra la UI mínima (estado del puente, último equipo, sesiones con resumen, Emparejar BLE con passkey, Aprobar a Notion deshabilitado/dry-run).
2. **Siguiente (Windows):** mismo repo `desktop-app/` compilado con Tauri 2 + `tauri-plugin-blec` (backend WinRT) y mismo núcleo `escuchar-bridge/` (Python/Rust).
3. **Después (Android → iOS):** `tauri android build` / `tauri ios build` sobre el mismo código UI + `HubModule` en Rust + `tauri-plugin-blec` nativo, migrando progresivamente el receptor HTTP/ABEC de `bridge.py` a Rust puro para no depender de Python en móvil.
