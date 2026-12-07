//! Tailscale read-only status observer (#83, 0.8.0).
//! Reads `tailscale status --json` locally (never reads or transmits auth keys) and pushes
//! compact `@net ts=on|off peers=<n>` summaries to the device.
use serde::Serialize;
use serde_json::Value;
use std::process::{Command, Stdio};
use tauri::{AppHandle, State};

#[derive(Clone, Debug, Serialize)]
pub struct TailscaleStatus {
    pub installed: bool,
    pub running: bool,
    pub backend_state: String,
    pub host_name: String,
    pub tailscale_ip: String,
    pub peers_online: usize,
    pub peers_total: usize,
    pub note: String,
}

pub fn parse_status_json(raw: &str) -> TailscaleStatus {
    let Ok(v) = serde_json::from_str::<Value>(raw) else {
        return TailscaleStatus {
            installed: true,
            running: false,
            backend_state: "Unknown".into(),
            host_name: String::new(),
            tailscale_ip: String::new(),
            peers_online: 0,
            peers_total: 0,
            note: "Salida JSON de Tailscale no legible.".into(),
        };
    };
    let backend = v
        .get("BackendState")
        .and_then(|x| x.as_str())
        .unwrap_or("Stopped")
        .to_string();
    let running = backend == "Running";
    let self_obj = v.get("Self");
    let host_name = self_obj
        .and_then(|s| s.get("HostName"))
        .and_then(|x| x.as_str())
        .unwrap_or("")
        .to_string();
    let tailscale_ip = self_obj
        .and_then(|s| s.get("TailscaleIPs"))
        .and_then(|x| x.as_array())
        .and_then(|arr| arr.iter().filter_map(|i| i.as_str()).find(|ip| ip.contains('.')))
        .unwrap_or("")
        .to_string();
    let mut online = 0usize;
    let mut total = 0usize;
    if let Some(peers) = v.get("Peer").and_then(|p| p.as_object()) {
        for (_k, peer) in peers {
            total += 1;
            if peer.get("Online").and_then(|o| o.as_bool()).unwrap_or(false) {
                online += 1;
            }
        }
    }
    let note = if running {
        format!("Tailnet activa ({online}/{total} pares en línea)")
    } else {
        format!("Estado Tailscale: {backend}")
    };
    TailscaleStatus {
        installed: true,
        running,
        backend_state: backend,
        host_name,
        tailscale_ip,
        peers_online: online,
        peers_total: total,
        note,
    }
}

pub fn query_local() -> TailscaleStatus {
    let candidates = ["/usr/local/bin/tailscale", "/opt/homebrew/bin/tailscale", "tailscale"];
    for bin in candidates {
        if let Ok(out) = Command::new(bin)
            .args(["status", "--json"])
            .stderr(Stdio::null())
            .output()
        {
            if out.status.success() {
                let raw = String::from_utf8_lossy(&out.stdout);
                return parse_status_json(&raw);
            }
        }
    }
    TailscaleStatus {
        installed: false,
        running: false,
        backend_state: "NotInstalled".into(),
        host_name: String::new(),
        tailscale_ip: String::new(),
        peers_online: 0,
        peers_total: 0,
        note: "Tailscale CLI no detectado en este equipo.".into(),
    }
}

#[tauri::command]
pub fn tailscale_status() -> TailscaleStatus {
    query_local()
}

pub fn push_to_device(app: &AppHandle, link: &crate::link::LinkState) -> TailscaleStatus {
    let st = query_local();
    if crate::link::session_is_up(link) {
        let ts = if st.running { "on" } else { "off" };
        let peers = st.peers_online.to_string();
        let tot = st.peers_total.to_string();
        let host: String = st.host_name.chars().take(24).collect();
        let ip: String = st.tailscale_ip.chars().take(20).collect();
        let _ = crate::link::send_msg(
            app,
            link,
            "net",
            &[("ts", ts), ("peers", &peers), ("tot", &tot), ("host", &host), ("ip", &ip)],
        );
    }
    st
}

#[tauri::command]
pub fn tailscale_push_device(
    app: AppHandle,
    link: State<'_, crate::link::LinkState>,
) -> Result<TailscaleStatus, String> {
    Ok(push_to_device(&app, &link))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_tailscale_json_safely() {
        let sample = r#"{
            "BackendState": "Running",
            "Self": { "HostName": "mac-ignacio", "TailscaleIPs": ["100.64.0.10", "fd7a::1"] },
            "Peer": {
                "p1": { "Online": true },
                "p2": { "Online": false },
                "p3": { "Online": true }
            }
        }"#;
        let st = parse_status_json(sample);
        assert!(st.running);
        assert_eq!(st.host_name, "mac-ignacio");
        assert_eq!(st.tailscale_ip, "100.64.0.10");
        assert_eq!(st.peers_online, 2);
        assert_eq!(st.peers_total, 3);
    }
}
