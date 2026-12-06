//! Device-agnostic Control target registry (0.6.2-a, shared core).
//! Keeps all target identifiers in English so new controlled devices (projectors, TV boxes, media hosts)
//! can be registered cleanly without tying the UI or link protocol to a single hardware model.
use serde::Serialize;
use serde_json::{json, Value};
use std::sync::{Arc, Mutex};
use tauri::State;

pub const DEFAULT_UI_CODE: &str = "remote_control";
pub const DEFAULT_UI_LABEL: &str = "Control remoto";

#[derive(Clone, Debug, Serialize)]
pub struct UiNameOption {
    pub code: &'static str,
    pub label: &'static str,
    pub note: &'static str,
}

pub const UI_NAME_OPTIONS: &[UiNameOption] = &[
    UiNameOption {
        code: "remote_control",
        label: "Control remoto",
        note: "Seleccionado por Ignacio; familiar, con la lista de destinos debajo.",
    },
    UiNameOption {
        code: "control",
        label: "Control",
        note: "Alternativa corta para anillo.",
    },
    UiNameOption {
        code: "remotes",
        label: "Mandos",
        note: "Alternativa en plural.",
    },
];

#[derive(Clone, Debug, Serialize)]
pub struct ControlTarget {
    pub id: &'static str,
    pub name: &'static str,
    pub category: &'static str,
    pub transport: &'static str,
    pub status: &'static str,
    pub note: &'static str,
}

const DEFAULT_TARGETS: &[ControlTarget] = &[
    ControlTarget {
        id: "hy300",
        name: "Proyector HY300",
        category: "projector",
        transport: "ble_hid",
        status: "ready",
        note: "BLE HID (HOGP) / IR NEC · hardware externo pendiente de prueba",
    },
    ControlTarget {
        id: "android_tv",
        name: "Android TV / TV Box",
        category: "tv_box",
        transport: "ble_hid",
        status: "ready",
        note: "BLE HID estándar (flechas, OK, atrás, volumen, puntero)",
    },
    ControlTarget {
        id: "mac_media",
        name: "Media del Mac",
        category: "computer",
        transport: "hub_link",
        status: "ready",
        note: "Reproducción y volumen nativos en el Mac vía Hub (DialKit #72)",
    },
];

pub struct ControlRegistry {
    targets: Vec<ControlTarget>,
    selected_id: Mutex<String>,
}

pub type ControlState = Arc<ControlRegistry>;

pub fn new_state() -> ControlState {
    let default_id = DEFAULT_TARGETS.first().map(|t| t.id).unwrap_or("hy300");
    Arc::new(ControlRegistry {
        targets: DEFAULT_TARGETS.to_vec(),
        selected_id: Mutex::new(default_id.to_string()),
    })
}

impl ControlRegistry {
    pub fn list(&self) -> &[ControlTarget] {
        &self.targets
    }

    pub fn find(&self, id: &str) -> Option<&ControlTarget> {
        self.targets.iter().find(|t| t.id == id)
    }

    pub fn selected_id(&self) -> String {
        self.selected_id.lock().unwrap().clone()
    }

    pub fn select(&self, id: &str) -> Result<ControlTarget, String> {
        let Some(target) = self.find(id) else {
            return Err("dispositivo destino desconocido".into());
        };
        if target.status != "ready" {
            return Err("dispositivo destino aún planificado".into());
        }
        *self.selected_id.lock().unwrap() = target.id.to_string();
        Ok(target.clone())
    }
}

#[tauri::command]
pub fn control_targets(ctrl: State<'_, ControlState>) -> Value {
    json!({
        "ui_code": DEFAULT_UI_CODE,
        "ui_label": DEFAULT_UI_LABEL,
        "ui_options": UI_NAME_OPTIONS,
        "selected_id": ctrl.selected_id(),
        "targets": ctrl.list(),
    })
}

#[tauri::command]
pub fn control_select_target(ctrl: State<'_, ControlState>, target_id: String) -> Result<ControlTarget, String> {
    ctrl.select(&target_id)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn registry_defaults_and_selection() {
        assert_eq!(DEFAULT_UI_CODE, "remote_control");
        assert_eq!(DEFAULT_UI_LABEL, "Control remoto");
        let reg = new_state();
        assert_eq!(reg.selected_id(), "hy300");
        assert!(reg.list().len() >= 2);
        assert!(reg.find("android_tv").is_some());
        let picked = reg.select("android_tv").expect("android_tv should be selectable");
        assert_eq!(picked.id, "android_tv");
        assert_eq!(reg.selected_id(), "android_tv");
        let picked_mac = reg.select("mac_media").expect("mac_media should be selectable in 0.5.0");
        assert_eq!(picked_mac.id, "mac_media");
        assert_eq!(reg.selected_id(), "mac_media");
        assert!(reg.select("nonexistent").is_err());
    }
}
