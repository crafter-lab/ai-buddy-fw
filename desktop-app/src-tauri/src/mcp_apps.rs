//! MCP Apps Gateway (Phase 6 · #34, #36, #55) and Escuchar Dictionary / Notion Gate (#31 · 0.9.0).
//! Maritime + Composio registry for the 7 approved connectors with ZERO OAuth/API tokens ever sent
//! to the ESP32-S3 device.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct McpConnector {
    pub id: String,
    pub name: String,
    pub gateway: String, // "Maritime" | "Composio"
    pub enabled: bool,
    pub oauth_local_ready: bool,
    pub note: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct McpAndEscucharState {
    pub connectors: Vec<McpConnector>,
    pub dictionary: Vec<String>,
    pub notion_dry_run_default: bool,
}

pub type McpAppsState = Arc<Mutex<McpAndEscucharState>>;

fn store_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("mcp-apps.json")
}

pub fn default_state() -> McpAndEscucharState {
    McpAndEscucharState {
        connectors: vec![
            McpConnector { id: "gws".into(), name: "Google Workspace".into(), gateway: "Maritime".into(), enabled: true, oauth_local_ready: true, note: "Correo, Calendario y Drive en Hub local".into() },
            McpConnector { id: "notion".into(), name: "Notion".into(), gateway: "Maritime".into(), enabled: true, oauth_local_ready: true, note: "Dry-run por defecto; publicar exige toque físico".into() },
            McpConnector { id: "granola".into(), name: "Granola".into(), gateway: "Maritime".into(), enabled: false, oauth_local_ready: false, note: "Notas de reuniones en Hub".into() },
            McpConnector { id: "fathom".into(), name: "Fathom".into(), gateway: "Maritime".into(), enabled: false, oauth_local_ready: false, note: "Resúmenes de videollamadas".into() },
            McpConnector { id: "firecrawl".into(), name: "Firecrawl".into(), gateway: "Composio".into(), enabled: false, oauth_local_ready: false, note: "Extracción web limpia para Lector".into() },
            McpConnector { id: "exa".into(), name: "Exa".into(), gateway: "Composio".into(), enabled: false, oauth_local_ready: false, note: "Búsqueda semántica en Hub".into() },
            McpConnector { id: "github".into(), name: "GitHub".into(), gateway: "Composio".into(), enabled: true, oauth_local_ready: true, note: "Issues y PRs (escritura con confirmación)".into() },
        ],
        dictionary: vec!["AI Buddy".into(), "Meta Muse".into(), "PokePET".into(), "Ignacio".into(), "Lima".into()],
        notion_dry_run_default: true,
    }
}

fn load_state() -> McpAndEscucharState {
    fs::read_to_string(store_path())
        .ok()
        .and_then(|s| serde_json::from_str::<McpAndEscucharState>(&s).ok())
        .filter(|st| st.connectors.len() == 7)
        .unwrap_or_else(default_state)
}

fn save_state(st: &McpAndEscucharState) {
    let p = store_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(st) {
        let _ = fs::write(p, raw);
    }
}

pub fn new_state() -> McpAppsState {
    Arc::new(Mutex::new(load_state()))
}

/// Builds a token-free compact wire summary of enabled MCP connectors for `@mcp`.
pub fn build_device_summary(connectors: &[McpConnector]) -> String {
    connectors
        .iter()
        .filter(|c| c.enabled)
        .map(|c| c.id.as_str())
        .collect::<Vec<_>>()
        .join(",")
}

#[tauri::command]
pub fn mcp_apps_get(st: State<'_, McpAppsState>) -> McpAndEscucharState {
    st.lock().unwrap().clone()
}

#[tauri::command]
pub fn mcp_connector_toggle(
    app: AppHandle,
    st: State<'_, McpAppsState>,
    link: State<'_, crate::link::LinkState>,
    connector_id: String,
    enabled: bool,
) -> Result<McpAndEscucharState, String> {
    let snap = {
        let mut g = st.lock().unwrap();
        let Some(c) = g.connectors.iter_mut().find(|x| x.id == connector_id) else {
            return Err("Conector MCP desconocido.".into());
        };
        c.enabled = enabled;
        save_state(&g);
        g.clone()
    };
    if crate::link::session_is_up(&link) {
        let summary = build_device_summary(&snap.connectors);
        let _ = crate::link::send_msg(&app, &link, "mcp", &[("on", &summary)]);
    }
    let _ = app.emit("mcp_apps", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn escuchar_dict_add(
    app: AppHandle,
    st: State<'_, McpAppsState>,
    term: String,
) -> Result<McpAndEscucharState, String> {
    let clean: String = term.trim().chars().take(40).collect();
    if clean.is_empty() {
        return Err("Escribe un nombre propio o término para el diccionario.".into());
    }
    let snap = {
        let mut g = st.lock().unwrap();
        if !g.dictionary.iter().any(|x| x.eq_ignore_ascii_case(&clean)) {
            g.dictionary.push(clean);
            g.dictionary.truncate(64);
            save_state(&g);
        }
        g.clone()
    };
    let _ = app.emit("mcp_apps", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn escuchar_dict_remove(
    app: AppHandle,
    st: State<'_, McpAppsState>,
    term: String,
) -> McpAndEscucharState {
    let snap = {
        let mut g = st.lock().unwrap();
        g.dictionary.retain(|x| !x.eq_ignore_ascii_case(term.trim()));
        save_state(&g);
        g.clone()
    };
    let _ = app.emit("mcp_apps", &snap);
    snap
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mcp_gateway_has_seven_connectors_and_zero_tokens_in_device_summary() {
        let st = default_state();
        assert_eq!(st.connectors.len(), 7);
        assert!(st.notion_dry_run_default);
        let summary = build_device_summary(&st.connectors);
        assert!(summary.contains("gws"));
        assert!(summary.contains("notion"));
        assert!(!summary.contains("token"));
        assert!(!summary.contains("Bearer"));
    }
}
