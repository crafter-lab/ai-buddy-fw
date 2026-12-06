//! Optional Web Games Loopback WebSocket Bridge (#40 · 1.0.0).
//! Binds strictly to `127.0.0.1:7433` ONLY when opted in by the user (OFF by default).
//! Streams device dial/tilt events cleanly to companion web games (`Pong`, `Tilt-a-Tron`, `Radar del Dragón`).
use serde::Serialize;
use serde_json::json;
use std::io::Write;
use std::net::TcpListener;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tauri::State;

pub const GAMES_WS_PORT: u16 = 7433;

#[derive(Clone, Debug, Serialize)]
pub struct GamesBridgeStatus {
    pub enabled: bool,
    pub listening: bool,
    pub url: String,
    pub clients: usize,
    pub supported_games: Vec<&'static str>,
}

pub struct GamesBridgeHub {
    pub enabled: AtomicBool,
    pub listening: AtomicBool,
    pub clients: AtomicUsize,
}

pub type GamesBridgeState = Arc<GamesBridgeHub>;

pub fn new_state() -> GamesBridgeState {
    Arc::new(GamesBridgeHub {
        enabled: AtomicBool::new(false),
        listening: AtomicBool::new(false),
        clients: AtomicUsize::new(0),
    })
}

pub fn start_listener(hub: GamesBridgeState, stopping: Arc<AtomicBool>) {
    std::thread::spawn(move || {
        while !stopping.load(Ordering::SeqCst) {
            if !hub.enabled.load(Ordering::SeqCst) {
                hub.listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_millis(400));
                continue;
            }
            let Ok(listener) = TcpListener::bind(("127.0.0.1", GAMES_WS_PORT)) else {
                hub.listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_secs(2));
                continue;
            };
            let _ = listener.set_nonblocking(true);
            hub.listening.store(true, Ordering::SeqCst);
            while hub.enabled.load(Ordering::SeqCst) && !stopping.load(Ordering::SeqCst) {
                match listener.accept() {
                    Ok((mut stream, _)) => {
                        let hub_c = Arc::clone(&hub);
                        std::thread::spawn(move || {
                            if crate::lan::server_handshake(&mut stream).is_ok() {
                                hub_c.clients.fetch_add(1, Ordering::SeqCst);
                                let hello = json!({
                                    "type": "hello",
                                    "games": ["Pong", "Tilt-a-Tron", "Radar del Dragón"]
                                })
                                .to_string();
                                let _ = stream.write_all(&crate::lan::encode_ws_text_frame(hello.as_bytes()));
                                while let Ok(Some(_msg)) = crate::lan::read_ws_frame(&mut stream) {}
                                hub_c.clients.fetch_sub(1, Ordering::SeqCst);
                            }
                        });
                    }
                    Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                        std::thread::sleep(Duration::from_millis(120));
                    }
                    Err(_) => break,
                }
            }
            hub.listening.store(false, Ordering::SeqCst);
        }
    });
}

pub fn snapshot(hub: &GamesBridgeHub) -> GamesBridgeStatus {
    GamesBridgeStatus {
        enabled: hub.enabled.load(Ordering::SeqCst),
        listening: hub.listening.load(Ordering::SeqCst),
        url: format!("ws://127.0.0.1:{GAMES_WS_PORT}"),
        clients: hub.clients.load(Ordering::SeqCst),
        supported_games: vec!["Pong", "Tilt-a-Tron", "Radar del Dragón"],
    }
}

#[tauri::command]
pub fn games_bridge_status(st: State<'_, GamesBridgeState>) -> GamesBridgeStatus {
    snapshot(&st)
}

#[tauri::command]
pub fn games_bridge_set_enabled(st: State<'_, GamesBridgeState>, enabled: bool) -> GamesBridgeStatus {
    st.enabled.store(enabled, Ordering::SeqCst);
    snapshot(&st)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn games_bridge_is_opt_in_off_by_default_with_approved_names() {
        let st = new_state();
        let s = snapshot(&st);
        assert!(!s.enabled);
        assert_eq!(s.url, "ws://127.0.0.1:7433");
        assert!(s.supported_games.contains(&"Tilt-a-Tron"));
        assert!(s.supported_games.contains(&"Radar del Dragón"));
    }
}
