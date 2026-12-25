use serde::{Deserialize, Serialize};
use serde_json::{json, Value};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ModuleMetadata {
    pub id: String,
    pub name: String,
    pub version: String,
    pub enabled: bool,
    pub capabilities: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DeviceEnvelope {
    pub module: String,
    pub transport: String,
    pub device_id: Option<String>,
    pub kind: String,
    pub payload: Value,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ModuleStatus {
    pub id: String,
    pub name: String,
    pub state: String,
    pub summary: String,
    pub metrics: Value,
}

/// Contrato estándar de módulo del AI Buddy Hub (docs/hub-architecture.md).
pub trait HubModule: Send + Sync {
    fn metadata(&self) -> ModuleMetadata;
    fn on_device_message(&self, msg: DeviceEnvelope) -> Result<Option<DeviceEnvelope>, String>;
    fn send_to_device(&self, kind: &str, payload: Value) -> Result<DeviceEnvelope, String>;
    fn status(&self) -> ModuleStatus;
}

pub struct EscucharModule;

impl HubModule for EscucharModule {
    fn metadata(&self) -> ModuleMetadata {
        ModuleMetadata {
            id: "escuchar".into(),
            name: "Modo Escuchar".into(),
            version: "escuchar-if-v1".into(),
            enabled: true,
            capabilities: vec![
                "http-lan".into(),
                "ble-omi".into(),
                "ble-nus".into(),
                "whisper-local".into(),
                "ollama-local".into(),
                "notion-dry-run".into(),
            ],
        }
    }

    fn on_device_message(&self, msg: DeviceEnvelope) -> Result<Option<DeviceEnvelope>, String> {
        Ok(Some(DeviceEnvelope {
            module: "escuchar".into(),
            transport: msg.transport,
            device_id: msg.device_id,
            kind: "escuchar.ack".into(),
            payload: json!({ "of": msg.kind, "ok": true }),
        }))
    }

    fn send_to_device(&self, kind: &str, payload: Value) -> Result<DeviceEnvelope, String> {
        Ok(DeviceEnvelope {
            module: "escuchar".into(),
            transport: "ble-nus".into(),
            device_id: None,
            kind: kind.into(),
            payload,
        })
    }

    fn status(&self) -> ModuleStatus {
        ModuleStatus {
            id: "escuchar".into(),
            name: "Modo Escuchar".into(),
            state: "ready".into(),
            summary: "Activo vía sidecar bridge.py (LAN HMAC :7420) + BLE Omi/NUS".into(),
            metrics: json!({ "notion_write": "disabled_dry_run" }),
        }
    }
}

pub struct PlannedModule {
    id: &'static str,
    name: &'static str,
    summary: &'static str,
    capabilities: &'static [&'static str],
}

impl PlannedModule {
    pub const fn new(
        id: &'static str,
        name: &'static str,
        summary: &'static str,
        capabilities: &'static [&'static str],
    ) -> Self {
        Self { id, name, summary, capabilities }
    }
}

impl HubModule for PlannedModule {
    fn metadata(&self) -> ModuleMetadata {
        ModuleMetadata {
            id: self.id.into(),
            name: self.name.into(),
            version: "0.1.0-planned".into(),
            enabled: false,
            capabilities: self.capabilities.iter().map(|s| (*s).into()).collect(),
        }
    }

    fn on_device_message(&self, _msg: DeviceEnvelope) -> Result<Option<DeviceEnvelope>, String> {
        Err(format!("módulo '{}' planificado (aún no habilitado)", self.id))
    }

    fn send_to_device(&self, _kind: &str, _payload: Value) -> Result<DeviceEnvelope, String> {
        Err(format!("módulo '{}' planificado (aún no habilitado)", self.id))
    }

    fn status(&self) -> ModuleStatus {
        ModuleStatus {
            id: self.id.into(),
            name: self.name.into(),
            state: "ready".into(),
            summary: self.summary.into(),
            metrics: json!({}),
        }
    }
}

pub struct HubRegistry {
    modules: Vec<Box<dyn HubModule>>,
}

impl HubRegistry {
    pub fn default_hub() -> Self {
        Self {
            modules: vec![
                Box::new(EscucharModule),
                Box::new(PlannedModule::new("terminal", "Terminal", "PTY en host + grilla ANSI en AI Buddy", &["wss"])),
                Box::new(PlannedModule::new("lector", "Lector", "Artículos limpios (texto + máx 1 imagen)", &["wss"])),
                // 1.4.8: starts as planned; lib.rs hub_snapshot overrides it with the live Beeper MCP state.
                Box::new(PlannedModule::new("beeper", "Beeper", "Chats texto; envío solo con toque físico", &["wss"])),
                Box::new(PlannedModule::new("iot", "IoT / Home Assistant", "Control local; acciones sensibles con toque", &["wss"])),
                Box::new(PlannedModule::new("mcp", "MCP Gateway", "Pasarela MCP compartida + self.* del aparato", &["wss", "mcp"])),
                Box::new(PlannedModule::new("uso", "Panel de uso", "Tokens, costos y cuotas por agente/conector", &["http-lan", "wss"])),
            ],
        }
    }

    pub fn statuses(&self) -> Vec<ModuleStatus> {
        self.modules.iter().map(|m| m.status()).collect()
    }
}
