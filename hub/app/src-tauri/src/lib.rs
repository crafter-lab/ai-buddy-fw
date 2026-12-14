//! AI Buddy Hub core: owns the hub link (Mac role) and one transport.
//! Transport today: TCP to the device simulator on 127.0.0.1 (`hub/sim`). Next: BLE NUS (#29) and the LAN socket (#23),
//! both carrying the same lines. The pairing key stays in this process (Keychain in 2.0-b); it never reaches the UI.
mod patio;

use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde_json::json;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpStream;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager, State};

struct Hub {
    link: Mutex<Link>,
    conn: Mutex<Option<TcpStream>>,
}
type HubState = Arc<Hub>;

fn store_path(app: &AppHandle) -> Option<std::path::PathBuf> {
    // 2.0-a: test-only store for the simulator pairing, in the app data dir. 2.0-b moves real device keys to the Keychain.
    app.path().app_data_dir().ok().map(|d| d.join("sim-pairing.txt"))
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
    Some(Pairing { peer_id, peer_name: "AI Buddy".into(), key })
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

/// Sends queued lines and turns link events into UI events. Never forwards keys or raw lines.
fn pump(app: &AppHandle, hub: &Hub) {
    let (out, events, pairing) = {
        let mut l = hub.link.lock().unwrap();
        (l.take_out(), l.take_events(), l.pairing.clone())
    };
    if let Some(s) = hub.conn.lock().unwrap().as_mut() {
        for l in out {
            let _ = s.write_all(format!("{l}\n").as_bytes());
        }
    }
    for e in events {
        let p = match e {
            Event::PairSas(s) => json!({"kind": "sas", "sas": s}),
            Event::Paired => {
                save_pairing(app, &pairing);
                let _ = app.emit("link", json!({"kind": "pairing", "paired": true, "peer": pairing.as_ref().map(|p| p.peer_name.clone())}));
                // start a session right away
                hub.link.lock().unwrap().mac_hello();
                json!({"kind": "paired"})
            }
            Event::PairFailed => json!({"kind": "pair_failed"}),
            Event::SessionUp => json!({"kind": "session", "up": true}),
            Event::NotPaired => json!({"kind": "session", "up": false, "why": "not_paired"}),
            Event::AuthFailed => json!({"kind": "session", "up": false, "why": "auth"}),
            Event::Msg { ty, kv } => json!({"kind": "msg", "ty": ty, "kv": kv}),
        };
        let _ = app.emit("link", p);
    }
    // a hello queued above still has to go out
    let more = hub.link.lock().unwrap().take_out();
    if let Some(s) = hub.conn.lock().unwrap().as_mut() {
        for l in more {
            let _ = s.write_all(format!("{l}\n").as_bytes());
        }
    }
}

#[tauri::command]
fn connect_sim(app: AppHandle, hub: State<HubState>, port: u16) -> Result<(), String> {
    let s = TcpStream::connect(("127.0.0.1", port)).map_err(|_| "Simulador no disponible (arranca `ab-sim`)".to_string())?;
    let _ = s.set_nodelay(true);
    let r = s.try_clone().map_err(|e| e.to_string())?;
    *hub.conn.lock().unwrap() = Some(s);
    let paired = {
        let mut l = hub.link.lock().unwrap();
        l.disconnected();
        if l.pairing.is_some() {
            l.mac_hello();
        }
        l.pairing.as_ref().map(|p| p.peer_name.clone())
    };
    let _ = app.emit("link", json!({"kind": "conn", "on": true}));
    let _ = app.emit("link", json!({"kind": "pairing", "paired": paired.is_some(), "peer": paired}));
    pump(&app, &hub);
    let hub2 = Arc::clone(&hub);
    let app2 = app.clone();
    std::thread::spawn(move || {
        for line in BufReader::new(r).lines() {
            let Ok(line) = line else { break };
            hub2.link.lock().unwrap().feed(format!("{line}\n").as_bytes());
            pump(&app2, &hub2);
        }
        hub2.link.lock().unwrap().disconnected();
        *hub2.conn.lock().unwrap() = None;
        let _ = app2.emit("link", json!({"kind": "conn", "on": false}));
    });
    Ok(())
}

#[tauri::command]
fn pair(app: AppHandle, hub: State<HubState>) -> Result<(), String> {
    if hub.conn.lock().unwrap().is_none() {
        return Err("Primero conecta con el aparato".into());
    }
    hub.link.lock().unwrap().mac_pair();
    pump(&app, &hub);
    Ok(())
}

#[tauri::command]
fn hello(app: AppHandle, hub: State<HubState>) -> Result<(), String> {
    hub.link.lock().unwrap().mac_hello();
    pump(&app, &hub);
    Ok(())
}

#[tauri::command]
fn unpair(app: AppHandle, hub: State<HubState>) {
    hub.link.lock().unwrap().unpair();
    save_pairing(&app, &None);
    let _ = app.emit("link", json!({"kind": "pairing", "paired": false}));
}

/// Remote preview: asks the device to send one HID action to the projector (the device holds the HID link, not the Mac).
#[tauri::command]
fn send_remote(app: AppHandle, hub: State<HubState>, key: String) -> Result<(), String> {
    const KEYS: [&str; 12] = ["up", "down", "left", "right", "ok", "back", "home", "menu", "vol_up", "vol_down", "mute", "play_pause"];
    if !KEYS.contains(&key.as_str()) {
        return Err("tecla desconocida".into());
    }
    hub.link.lock().unwrap().send("rc", &[("k", &key)]).map_err(|e| e.to_string())?;
    pump(&app, &hub);
    Ok(())
}

pub fn run() {
    tauri::Builder::default()
        .setup(|app| {
            let pairing = load_pairing(app.handle());
            let link = Link::new(Role::Mac, "hubmac01", "Mac (Hub)", env!("CARGO_PKG_VERSION"), pairing, os_rng());
            app.manage(Arc::new(Hub { link: Mutex::new(link), conn: Mutex::new(None) }) as HubState);
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![connect_sim, pair, hello, unpair, send_remote, patio::open_patio, patio::open_patio_browser, patio::cache_private_art])
        .run(tauri::generate_context!())
        .expect("error while running AI Buddy Hub");
}
