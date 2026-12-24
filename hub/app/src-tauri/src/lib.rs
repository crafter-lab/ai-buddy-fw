//! Simulator transport and link state. Only protocol events reach the Hub UI.
mod windows;
#[cfg(target_os = "macos")]
mod platform {
    pub mod macos {
        pub mod menu;
        pub mod tray;
    }
}
mod agents;
mod device_serial;
mod local_env;
mod mcps;
mod tailscale;

use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde_json::json;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpStream;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager, State};

struct Hub {
    link: Link,
    conn: Option<TcpStream>,
    generation: u64,
}
type HubState = Arc<Mutex<Hub>>;

fn store_path(app: &AppHandle) -> Option<std::path::PathBuf> {
    app.path()
        .app_data_dir()
        .ok()
        .map(|d| d.join("sim-pairing.txt"))
}
fn load_pairing(app: &AppHandle) -> Option<Pairing> {
    let s = std::fs::read_to_string(store_path(app)?).ok()?;
    let mut it = s.split_whitespace();
    let peer_id = it.next()?.to_string();
    let k = it.next()?;
    let mut key = [0u8; 32];
    for i in 0..32 {
        key[i] = u8::from_str_radix(k.get(2 * i..2 * i + 2)?, 16).ok()?;
    }
    Some(Pairing {
        peer_id,
        peer_name: "AI Buddy".into(),
        key,
    })
}
fn save_pairing(app: &AppHandle, p: &Option<Pairing>) {
    let Some(path) = store_path(app) else { return };
    match p {
        Some(p) => {
            let _ = std::fs::create_dir_all(path.parent().unwrap());
            let _ = std::fs::write(&path, format!("{} {}\n", p.peer_id, ab_link::hex(&p.key)));
        }
        None => {
            let _ = std::fs::remove_file(path);
        }
    }
}

fn emit(app: &AppHandle, event: serde_json::Value) {
    let _ = app.emit_to("main", "link", event);
}
fn connection(app: &AppHandle, on: bool) {
    emit(app, json!({"kind":"conn","on":on}));
}
impl Hub {
    fn current(&self, generation: u64) -> bool {
        self.generation == generation && self.conn.is_some()
    }
    fn disconnect(&mut self) {
        if let Some(socket) = self.conn.take() {
            let _ = socket.shutdown(std::net::Shutdown::Both);
        }
        self.link.disconnected();
    }
    fn flush_lines(&mut self) -> std::io::Result<()> {
        for line in self.link.take_out() {
            let socket = self.conn.as_mut().ok_or(std::io::ErrorKind::NotConnected)?;
            socket.write_all(format!("{line}\n").as_bytes())?;
        }
        Ok(())
    }
}

// Serialize protocol transitions, writes and notifications for a single generation.
fn pump(app: &AppHandle, hub: &mut Hub) -> Result<(), String> {
    for e in hub.link.take_events() {
        let event = match e {
            Event::PairSas(s) => json!({"kind":"sas","sas":s}),
            Event::Paired => {
                save_pairing(app, &hub.link.pairing);
                hub.link.mac_hello();
                json!({"kind":"pairing","paired":true})
            }
            Event::PairFailed => json!({"kind":"pair_failed"}),
            Event::SessionUp => json!({"kind":"session","up":true}),
            Event::NotPaired => json!({"kind":"session","up":false,"why":"not paired"}),
            Event::AuthFailed => json!({"kind":"session","up":false,"why":"authentication failed"}),
            Event::Msg { ty, kv } => json!({"kind":"msg","ty":ty,"kv":kv}),
        };
        emit(app, event);
    }
    hub.flush_lines().map_err(|e| {
        hub.disconnect();
        connection(app, false);
        format!("Simulator write failed: {e}. Reconnect to continue.")
    })
}

#[tauri::command]
fn hub_status(app: AppHandle, hub: State<HubState>) -> serde_json::Value {
    let h = hub.lock().unwrap();
    json!({"connected":h.conn.is_some(),"paired":h.link.pairing.is_some(),"up":h.link.session_up(),"path":store_path(&app)})
}

#[tauri::command]
fn connect_sim(app: AppHandle, hub: State<HubState>, port: u16) -> Result<(), String> {
    let socket = TcpStream::connect(("127.0.0.1", port))
        .map_err(|_| "Simulator unavailable. Start ab-sim and try again.")?;
    socket
        .set_write_timeout(Some(std::time::Duration::from_secs(3)))
        .map_err(|e| e.to_string())?;
    let _ = socket.set_nodelay(true);
    let reader = socket.try_clone().map_err(|e| e.to_string())?;
    let generation = {
        let mut h = hub.lock().unwrap();
        h.disconnect();
        h.generation += 1;
        h.conn = Some(socket);
        connection(&app, true);
        h.link.mac_hello();
        pump(&app, &mut h)?;
        h.generation
    };
    let state = Arc::clone(&hub);
    std::thread::spawn(move || {
        for line in BufReader::new(reader).lines() {
            let Ok(line) = line else { break };
            let mut h = state.lock().unwrap();
            if !h.current(generation) {
                return;
            }
            h.link.feed(format!("{line}\n").as_bytes());
            if let Err(e) = pump(&app, &mut h) {
                drop(h);
                windows::report(&app, e);
                return;
            }
        }
        let mut h = state.lock().unwrap();
        if h.current(generation) {
            h.disconnect();
            connection(&app, false);
        }
    });
    Ok(())
}
#[tauri::command]
fn pair(app: AppHandle, hub: State<HubState>) -> Result<(), String> {
    let mut h = hub.lock().unwrap();
    if h.conn.is_none() {
        return Err("Connect the simulator first.".into());
    }
    h.link.mac_pair();
    emit(&app, json!({"kind":"session","up":false,"why":"pairing"}));
    pump(&app, &mut h)
}
#[tauri::command]
fn hello(app: AppHandle, hub: State<HubState>) -> Result<(), String> {
    let mut h = hub.lock().unwrap();
    if h.conn.is_none() {
        return Err("Connect the simulator first.".into());
    }
    if h.link.pairing.is_none() {
        return Err("Pair the simulator first.".into());
    }
    h.link.mac_hello();
    emit(
        &app,
        json!({"kind":"session","up":false,"why":"reconnecting"}),
    );
    pump(&app, &mut h)
}
#[tauri::command]
fn unpair(app: AppHandle, hub: State<HubState>) {
    let mut h = hub.lock().unwrap();
    h.link.unpair();
    save_pairing(&app, &None);
    emit(&app, json!({"kind":"pairing","paired":false}));
}
/// Remote preview: asks the device to send one HID action to the projector (the device holds the HID link, not the Mac).
#[tauri::command]
fn send_remote(app: AppHandle, hub: State<HubState>, key: String) -> Result<(), String> {
    const KEYS: [&str; 12] = [
        "up",
        "down",
        "left",
        "right",
        "ok",
        "back",
        "home",
        "menu",
        "vol_up",
        "vol_down",
        "mute",
        "play_pause",
    ];
    if !KEYS.contains(&key.as_str()) {
        return Err("Unknown key".into());
    }
    let mut h = hub.lock().unwrap();
    h.link
        .send("rc", &[("k", &key)])
        .map_err(|e| e.to_string())?;
    pump(&app, &mut h)?;
    Ok(())
}

pub fn run() {
    tauri::Builder::default()
        .setup(|app| {
            let link = Link::new(
                Role::Mac,
                "hubmac01",
                "Mac (Hub)",
                env!("CARGO_PKG_VERSION"),
                load_pairing(app.handle()),
                os_rng(),
            );
            app.manage(Arc::new(Mutex::new(Hub {
                link,
                conn: None,
                generation: 0,
            })));
            windows::setup(
                app.get_webview_window("main")
                    .expect("configured Hub window"),
            )?;
            #[cfg(target_os = "macos")]
            {
                platform::macos::menu::install(app.handle())?;
                platform::macos::tray::install(app.handle())?;
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            hub_status,
            connect_sim,
            pair,
            hello,
            unpair,
            send_remote,
            windows::open_feed,
            windows::open_patio,
            windows::open_dms,
            windows::open_dm,
            windows::open_external,
            windows::get_web_hub_url,
            windows::save_web_hub_url,
            device_serial::list_serial_ports,
            device_serial::get_firmware_info,
            device_serial::send_serial_command,
            tailscale::get_tailscale_status,
            mcps::list_local_mcps,
            agents::get_local_agents,
            agents::run_patio_poll_now,
            agents::restart_patio_watcher
        ])
        .build(tauri::generate_context!())
        .expect("error building AI Buddy Hub")
        .run(|_app, _event| {
            #[cfg(target_os = "macos")]
            if let tauri::RunEvent::Reopen { .. } = _event {
                windows::dispatch(_app, "hub")
            }
        });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::{Shutdown, TcpListener};

    fn connected() -> (Hub, TcpStream) {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let stream = TcpStream::connect(listener.local_addr().unwrap()).unwrap();
        let peer = listener.accept().unwrap().0;
        (
            Hub {
                link: Link::new(Role::Mac, "hubmac01", "Mac", "test", None, os_rng()),
                conn: Some(stream),
                generation: 2,
            },
            peer,
        )
    }

    #[test]
    fn stale_reader_cannot_own_replacement() {
        let (mut hub, _peer) = connected();
        assert!(!hub.current(1));
        assert!(hub.current(2));
        hub.disconnect();
        assert!(!hub.current(2));
    }

    #[test]
    fn failed_write_returns_error_and_discards_queued_lines() {
        let (mut hub, _peer) = connected();
        hub.conn
            .as_ref()
            .unwrap()
            .shutdown(Shutdown::Write)
            .unwrap();
        hub.link.mac_pair();
        assert!(hub.flush_lines().is_err());
        assert!(hub.link.take_out().is_empty());
    }
}
