//! Native Rust Escuchar HTTP/HMAC Engine (#79, 0.8.0).
//! Runs directly inside the Tauri binary without requiring Python (`bridge.py`), ready for desktop
//! and mobile (Android/iOS). Binds strictly on loopback (`127.0.0.1:7420`, falling back to `7422`
//! when legacy `bridge.py` is already listening on `7420`).
use serde::Serialize;
use serde_json::json;
use std::fs;
use std::io::Read;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU16, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use subtle::ConstantTimeEq;
use tauri::State;
use tiny_http::{Header, Method, Response, Server, StatusCode};

pub const RUST_ESCUCHAR_PRIMARY_PORT: u16 = 7420;
pub const RUST_ESCUCHAR_FALLBACK_PORT: u16 = 7422;

#[derive(Clone, Debug, Serialize)]
pub struct EscucharRustStatus {
    pub running: bool,
    pub port: u16,
    pub engine: String,
    pub ingested_sessions: usize,
}

pub struct EscucharRustHub {
    pub running: AtomicBool,
    pub port: AtomicU16,
    pub ingested_sessions: AtomicUsize,
    pub sessions_dir: PathBuf,
}

pub type EscucharRustState = Arc<EscucharRustHub>;

pub fn new_state(sessions_dir: PathBuf) -> EscucharRustState {
    Arc::new(EscucharRustHub {
        running: AtomicBool::new(false),
        port: AtomicU16::new(0),
        ingested_sessions: AtomicUsize::new(0),
        sessions_dir,
    })
}

fn check_bearer(header_val: Option<&str>, expected: &str) -> bool {
    let Some(h) = header_val else { return false };
    let Some(tok) = h.strip_prefix("Bearer ").map(str::trim) else {
        return false;
    };
    !expected.is_empty() && tok.as_bytes().ct_eq(expected.as_bytes()).into()
}

fn json_resp(code: u16, body: serde_json::Value) -> Response<std::io::Cursor<Vec<u8>>> {
    let bytes = body.to_string().into_bytes();
    let hdr = Header::from_bytes("Content-Type", "application/json").unwrap();
    Response::from_data(bytes)
        .with_status_code(StatusCode(code))
        .with_header(hdr)
}

fn handle_request(
    mut req: tiny_http::Request,
    hub: &EscucharRustHub,
    token: &str,
) {
    let url = req.url().to_string();
    let method = req.method().clone();
    if method == Method::Get && url == "/v1/health" {
        let _ = req.respond(json_resp(
            200,
            json!({
                "ok": true,
                "engine": "rust-native",
                "version": env!("CARGO_PKG_VERSION"),
                "port": hub.port.load(Ordering::SeqCst),
            }),
        ));
        return;
    }
    if method == Method::Post && url == "/v1/sessions/ingest" {
        let auth = req
            .headers()
            .iter()
            .find(|h| h.field.as_str().as_str().eq_ignore_ascii_case("Authorization"))
            .map(|h| h.value.as_str());
        if !check_bearer(auth, token) {
            let _ = req.respond(json_resp(401, json!({"ok": false, "error": "unauthorized"})));
            return;
        }
        let mut raw = String::new();
        let _ = req.as_reader().take(32768).read_to_string(&mut raw);
        let parsed: serde_json::Value = serde_json::from_str(&raw).unwrap_or_else(|_| json!({}));
        let ts = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        let sid = parsed
            .get("session_id")
            .and_then(|v| v.as_str())
            .filter(|s| s.starts_with("esc-") && !s.contains('/') && !s.contains(".."))
            .map(String::from)
            .unwrap_or_else(|| format!("esc-rust-{ts}"));
        let title = parsed
            .get("title")
            .and_then(|v| v.as_str())
            .unwrap_or("Sesión Escuchar (Rust)");
        let dur = parsed.get("duration_sec").and_then(|v| v.as_f64()).unwrap_or(0.0);
        let dir = hub.sessions_dir.join(&sid);
        let _ = fs::create_dir_all(&dir);
        let meta = json!({
            "session_id": sid,
            "title": title,
            "started_at": format!("{ts}"),
            "duration_sec": dur,
            "status": "ready",
            "fw": parsed.get("fw").and_then(|v| v.as_str()).unwrap_or("rust-native"),
        });
        let _ = fs::write(dir.join("meta.json"), meta.to_string());
        hub.ingested_sessions.fetch_add(1, Ordering::SeqCst);
        let _ = req.respond(json_resp(200, json!({"ok": true, "session_id": sid})));
        return;
    }
    let _ = req.respond(json_resp(404, json!({"ok": false, "error": "not_found"})));
}

pub fn start_server(hub: EscucharRustState, stopping: Arc<AtomicBool>) {
    let token = crate::platform::bridge_token().unwrap_or_default();
    std::thread::spawn(move || {
        let (server, port) = match Server::http(("127.0.0.1", RUST_ESCUCHAR_PRIMARY_PORT)) {
            Ok(s) => (s, RUST_ESCUCHAR_PRIMARY_PORT),
            Err(_) => match Server::http(("127.0.0.1", RUST_ESCUCHAR_FALLBACK_PORT)) {
                Ok(s) => (s, RUST_ESCUCHAR_FALLBACK_PORT),
                Err(_) => return,
            },
        };
        hub.port.store(port, Ordering::SeqCst);
        hub.running.store(true, Ordering::SeqCst);
        while !stopping.load(Ordering::SeqCst) {
            match server.recv_timeout(Duration::from_millis(400)) {
                Ok(Some(req)) => handle_request(req, &hub, &token),
                Ok(None) => {}
                Err(_) => break,
            }
        }
        hub.running.store(false, Ordering::SeqCst);
    });
}

#[tauri::command]
pub fn escuchar_rust_status(st: State<'_, EscucharRustState>) -> EscucharRustStatus {
    EscucharRustStatus {
        running: st.running.load(Ordering::SeqCst),
        port: st.port.load(Ordering::SeqCst),
        engine: "rust-native".into(),
        ingested_sessions: st.ingested_sessions.load(Ordering::SeqCst),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rust_escuchar_health_and_bearer_auth_work() {
        let tmp = std::env::temp_dir().join("aibuddy-escuchar-rust-test");
        let _ = fs::remove_dir_all(&tmp);
        let hub = new_state(tmp.clone());
        let server = Server::http("127.0.0.1:0").unwrap();
        let port = server.server_addr().to_ip().unwrap().port();
        hub.port.store(port, Ordering::SeqCst);
        hub.running.store(true, Ordering::SeqCst);
        let hub2 = Arc::clone(&hub);
        let handle = std::thread::spawn(move || {
            for _ in 0..3 {
                if let Ok(req) = server.recv() {
                    handle_request(req, &hub2, "test-secret-token");
                }
            }
        });

        let h: serde_json::Value = ureq::get(&format!("http://127.0.0.1:{port}/v1/health"))
            .call()
            .unwrap()
            .into_json()
            .unwrap();
        assert_eq!(h["ok"], true);
        assert_eq!(h["engine"], "rust-native");

        let unauth = ureq::post(&format!("http://127.0.0.1:{port}/v1/sessions/ingest"))
            .send_json(json!({"session_id": "esc-test-1"}));
        assert!(unauth.is_err());

        let ok_resp: serde_json::Value = ureq::post(&format!("http://127.0.0.1:{port}/v1/sessions/ingest"))
            .set("Authorization", "Bearer test-secret-token")
            .send_json(json!({"session_id": "esc-test-1", "title": "Prueba Rust", "duration_sec": 42}))
            .unwrap()
            .into_json()
            .unwrap();
        assert_eq!(ok_resp["ok"], true);
        assert!(tmp.join("esc-test-1").join("meta.json").exists());
        assert_eq!(hub.ingested_sessions.load(Ordering::SeqCst), 1);

        handle.join().unwrap();
        let _ = fs::remove_dir_all(&tmp);
    }
}
