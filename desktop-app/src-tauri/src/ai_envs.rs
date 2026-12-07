//! AI Environments catalog (#24, 0.8.0): Mac local, box-linux, Maritime, Cua.
//! Performs lightweight non-intrusive local/endpoint health checks and pushes compact `@env` summaries.
use serde::{Deserialize, Serialize};
use std::net::{SocketAddr, TcpStream};
use std::sync::{Arc, Mutex};
use std::time::Duration;
use tauri::{AppHandle, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AiEnvEntry {
    pub id: String,
    pub name: String,
    pub kind: String,
    pub endpoint: String,
    pub status: String, // "online" | "standby" | "offline"
    pub note: String,
}

pub type AiEnvsState = Arc<Mutex<Vec<AiEnvEntry>>>;

pub fn default_envs() -> Vec<AiEnvEntry> {
    vec![
        AiEnvEntry {
            id: "mac_local".into(),
            name: "Mac local".into(),
            kind: "local".into(),
            endpoint: "127.0.0.1:7431".into(),
            status: "online".into(),
            note: "Hub Tauri + aprobaciones Claude Code locales".into(),
        },
        AiEnvEntry {
            id: "box_linux".into(),
            name: "box-linux".into(),
            kind: "tailnet".into(),
            endpoint: "ssh / tailnet".into(),
            status: "standby".into(),
            note: "Servidor Linux remoto sobre Tailscale".into(),
        },
        AiEnvEntry {
            id: "maritime".into(),
            name: "Maritime".into(),
            kind: "mcp".into(),
            endpoint: "Pasarela MCP local".into(),
            status: "standby".into(),
            note: "Conectores externos (0 tokens en el aparato)".into(),
        },
        AiEnvEntry {
            id: "cua".into(),
            name: "Cua".into(),
            kind: "sandbox".into(),
            endpoint: "Contenedor local / nube".into(),
            status: "standby".into(),
            note: "Entorno sandbox aislado para agentes".into(),
        },
    ]
}

pub fn new_state() -> AiEnvsState {
    Arc::new(Mutex::new(default_envs()))
}

fn tcp_alive(addr: &str) -> bool {
    let Ok(sa) = addr.parse::<SocketAddr>() else {
        return false;
    };
    TcpStream::connect_timeout(&sa, Duration::from_millis(250)).is_ok()
}

pub fn probe_all(list: &mut [AiEnvEntry], ts_running: bool) {
    for env in list.iter_mut() {
        match env.id.as_str() {
            "mac_local" => {
                env.status = if tcp_alive("127.0.0.1:7431") {
                    "online".into()
                } else {
                    "standby".into()
                };
            }
            "box_linux" => {
                env.status = if ts_running { "online".into() } else { "offline".into() };
            }
            _ => {}
        }
    }
}

#[tauri::command]
pub fn ai_envs_get(st: State<'_, AiEnvsState>) -> Vec<AiEnvEntry> {
    st.lock().unwrap().clone()
}

pub fn check_and_push(
    app: &AppHandle,
    st: &AiEnvsState,
    link: &crate::link::LinkState,
) -> Vec<AiEnvEntry> {
    let ts = crate::tailscale::query_local();
    let list = {
        let mut g = st.lock().unwrap();
        probe_all(&mut g, ts.running);
        g.clone()
    };
    if crate::link::session_is_up(link) {
        let code = |id: &str| -> &str {
            match list.iter().find(|e| e.id == id).map(|e| e.status.as_str()) {
                Some("online") => "on",
                Some("standby") => "st",
                _ => "off",
            }
        };
        let up_count = list.iter().filter(|e| e.status == "online").count().to_string();
        let n_str = list.len().to_string();
        let _ = crate::link::send_msg(
            app,
            link,
            "env",
            &[
                ("up", &up_count),
                ("n", &n_str),
                ("mac", code("mac_local")),
                ("box", code("box_linux")),
                ("mar", code("maritime")),
                ("cua", "off"),
            ],
        );
    }
    list
}

#[tauri::command]
pub fn ai_envs_check(
    app: AppHandle,
    st: State<'_, AiEnvsState>,
    link: State<'_, crate::link::LinkState>,
) -> Vec<AiEnvEntry> {
    check_and_push(&app, &st, &link)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn catalog_contains_four_expected_ai_envs() {
        let list = default_envs();
        let ids: Vec<&str> = list.iter().map(|e| e.id.as_str()).collect();
        assert_eq!(ids, vec!["mac_local", "box_linux", "maritime", "cua"]);
    }
}
