//! MCP Apps Gateway (Phase 6 · #34, #36, #55) and Escuchar Dictionary / Notion Gate (#31 · 0.9.0).
//! Maritime + Composio registry for the 7 approved connectors with ZERO OAuth/API tokens ever sent
//! to the ESP32-S3 device.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::fs;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct McpFeedItem {
    pub connector_id: String,
    pub title: String,
    pub subtitle: String,
    pub url: String,
}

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
    #[serde(default)]
    pub live_items: Vec<McpFeedItem>,
    #[serde(default)]
    pub last_sync_note: String,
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
        live_items: Vec::new(),
        last_sync_note: "Listo para consultar GitHub y Google Workspace desde el Mac (0 tokens al aparato).".into(),
    }
}

/// Parses GitHub CLI JSON (`gh api /notifications` or `gh search issues --json`) into token-free feed items.
pub fn parse_github_items_json(raw: &str) -> Vec<McpFeedItem> {
    let Ok(val) = serde_json::from_str::<Value>(raw) else {
        return Vec::new();
    };
    let Some(arr) = val.as_array() else {
        return Vec::new();
    };
    let mut out = Vec::new();
    for item in arr.iter().take(5) {
        if let Some(subj) = item.get("subject") {
            let title = subj.get("title").and_then(|v| v.as_str()).unwrap_or("Notificación GitHub");
            let kind = subj.get("type").and_then(|v| v.as_str()).unwrap_or("GitHub");
            let repo = item
                .get("repository")
                .and_then(|r| r.get("full_name"))
                .and_then(|v| v.as_str())
                .unwrap_or("github");
            let url = item
                .get("repository")
                .and_then(|r| r.get("html_url"))
                .and_then(|v| v.as_str())
                .unwrap_or("https://github.com/notifications");
            out.push(McpFeedItem {
                connector_id: "github".into(),
                title: title.chars().take(72).collect(),
                subtitle: format!("{repo} · {kind}"),
                url: url.to_string(),
            });
        } else if let Some(title) = item.get("title").and_then(|v| v.as_str()) {
            let repo = item
                .get("repository")
                .and_then(|r| r.get("nameWithOwner"))
                .and_then(|v| v.as_str())
                .unwrap_or("github");
            let url = item
                .get("url")
                .and_then(|v| v.as_str())
                .unwrap_or("https://github.com");
            out.push(McpFeedItem {
                connector_id: "github".into(),
                title: title.chars().take(72).collect(),
                subtitle: format!("{repo} · Issue/PR"),
                url: url.to_string(),
            });
        }
    }
    out
}

fn find_bin(candidates: &[&str]) -> Option<String> {
    for c in candidates {
        if std::path::Path::new(c).exists() {
            return Some((*c).to_string());
        }
    }
    None
}

fn run_github_live_sync() -> (bool, Vec<McpFeedItem>, String) {
    let Some(gh) = find_bin(&["/opt/homebrew/bin/gh", "/usr/local/bin/gh", "/usr/bin/gh"]) else {
        return (false, Vec::new(), "gh CLI no encontrado".into());
    };
    let auth_ok = Command::new(&gh)
        .args(["auth", "status"])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !auth_ok {
        return (false, Vec::new(), "GitHub CLI sin sesión activa".into());
    }
    // 1. Try unread notifications first (authenticated via macOS keyring, zero tokens exposed).
    if let Ok(out) = Command::new(&gh)
        .args(["api", "/notifications?per_page=5"])
        .stderr(Stdio::null())
        .output()
    {
        if out.status.success() {
            let items = parse_github_items_json(&String::from_utf8_lossy(&out.stdout));
            if !items.is_empty() {
                return (true, items, "GitHub OAuth real (notificaciones activas)".into());
            }
        }
    }
    // 2. Fallback to open issues/PRs authored by the authenticated user.
    if let Ok(out) = Command::new(&gh)
        .args(["search", "issues", "--author=@me", "--state=open", "--limit", "5", "--json", "title,repository,url"])
        .stderr(Stdio::null())
        .output()
    {
        if out.status.success() {
            let items = parse_github_items_json(&String::from_utf8_lossy(&out.stdout));
            return (true, items, "GitHub OAuth real (issues/PRs abiertos)".into());
        }
    }
    (true, Vec::new(), "GitHub OAuth listo (sin elementos pendientes)".into())
}

fn check_gws_live_ready() -> (bool, String) {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let npm_gws = format!("{home}/.npm-global/bin/gws");
    let Some(gws) = find_bin(&[&npm_gws, "/opt/homebrew/bin/gws", "/usr/local/bin/gws"]) else {
        return (false, "Correo, Calendario y Drive en Hub local".into());
    };
    let ok = Command::new(&gws)
        .args(["auth", "status"])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if ok {
        (true, "Google Workspace OAuth autenticado en Mac (0 tokens al aparato)".into())
    } else {
        (false, "gws instalado; autentica en Mac para activar agenda en vivo".into())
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
pub fn mcp_sync_live(
    app: AppHandle,
    st: State<'_, McpAppsState>,
    link: State<'_, crate::link::LinkState>,
) -> McpAndEscucharState {
    let (gh_ready, gh_items, gh_note) = run_github_live_sync();
    let (gws_ready, gws_note) = check_gws_live_ready();
    let snap = {
        let mut g = st.lock().unwrap();
        for c in g.connectors.iter_mut() {
            if c.id == "github" {
                c.oauth_local_ready = gh_ready;
                c.note = gh_note.clone();
            } else if c.id == "gws" {
                c.oauth_local_ready = gws_ready;
                c.note = gws_note.clone();
            }
        }
        g.live_items = gh_items;
        g.last_sync_note = format!(
            "MCP en vivo: {} elementos GitHub · GWS {} · 0 tokens al aparato",
            g.live_items.len(),
            if gws_ready { "OK" } else { "pendiente" }
        );
        save_state(&g);
        g.clone()
    };
    if crate::link::session_is_up(&link) {
        let summary = build_device_summary(&snap.connectors);
        let cnt = snap.live_items.len().to_string();
        let _ = crate::link::send_msg(&app, &link, "mcp", &[("on", &summary), ("n", &cnt)]);
    }
    let _ = app.emit("mcp_apps", &snap);
    snap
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

        let gh_sample = r#"[{"subject":{"title":"Fix BLE queue","type":"PullRequest"},"repository":{"full_name":"crafter-lab/ai-buddy-fw","html_url":"https://github.com/crafter-lab/ai-buddy-fw"}}]"#;
        let items = parse_github_items_json(gh_sample);
        assert_eq!(items.len(), 1);
        assert_eq!(items[0].connector_id, "github");
        assert!(items[0].title.contains("Fix BLE queue"));
    }
}
