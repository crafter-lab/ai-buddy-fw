//! Hub link v1, Mac role (hub/PROTOCOL.md), folded in from the hub/app prototype (0.6.1).
//! Transports: BLE Nordic UART to the real device (tauri-plugin-blec, the same handler the rest of the app uses) and TCP to
//! the simulator (`hub/sim`, 127.0.0.1:7421). The pairing key K lives only in this process and in the macOS Keychain
//! (service `com.aibuddy.hub.link`); it never reaches the UI, the logs or a file.
use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde_json::json;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpStream;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};
use tauri_plugin_blec::models::{ScanFilter, WriteType};
use uuid::Uuid;

const KC_SERVICE: &str = "com.aibuddy.hub.link";
const NUS_SVC: Uuid = Uuid::from_u128(0x6E400001_B5A3_F393_E0A9_E50E24DCCA9E);
const NUS_RX: Uuid = Uuid::from_u128(0x6E400002_B5A3_F393_E0A9_E50E24DCCA9E); // Mac writes
const NUS_TX: Uuid = Uuid::from_u128(0x6E400003_B5A3_F393_E0A9_E50E24DCCA9E); // device notifies
// The puck advertises the Omi audio UUID (NUS is on GATT only). Scans must accept either.
const OMI_SVC: Uuid = Uuid::from_u128(0x19b10000_e8f2_537e_4f6c_d104768a1214);

enum Conn {
    Sim(TcpStream),
    Ble(String),
}
pub struct LinkHub {
    link: Mutex<Link>,
    conn: Mutex<Option<Conn>>,
}
pub type LinkState = Arc<LinkHub>;

// ---- Keychain (login keychain, generic passwords) ----
fn kc_get(account: &str) -> Option<Vec<u8>> {
    security_framework::passwords::get_generic_password(KC_SERVICE, account).ok()
}
fn kc_set(account: &str, v: &[u8]) -> bool {
    security_framework::passwords::set_generic_password(KC_SERVICE, account, v).is_ok()
}
fn kc_del(account: &str) {
    let _ = security_framework::passwords::delete_generic_password(KC_SERVICE, account);
}
fn mac_id() -> String {
    if let Some(v) = kc_get("mac-id").and_then(|v| String::from_utf8(v).ok()) {
        if v.len() == 12 {
            return v;
        }
    }
    let mut b = [0u8; 6];
    let _ = getrandom::getrandom(&mut b);
    let id = format!("mac{}", &ab_link::hex(&b)[..9]);
    kc_set("mac-id", id.as_bytes());
    id
}
fn load_pairing() -> Option<Pairing> {
    let s = String::from_utf8(kc_get("device-pairing")?).ok()?;
    let mut it = s.split_whitespace();
    let peer_id = it.next()?.to_string();
    let k = it.next()?;
    let mut key = [0u8; 32];
    for (i, b) in key.iter_mut().enumerate() {
        *b = u8::from_str_radix(k.get(2 * i..2 * i + 2)?, 16).ok()?;
    }
    Some(Pairing { peer_id, peer_name: "AI Buddy".into(), key })
}
fn save_pairing(p: &Option<Pairing>) -> bool {
    match p {
        Some(p) => kc_set("device-pairing", format!("{} {}", p.peer_id, ab_link::hex(&p.key)).as_bytes()),
        None => {
            kc_del("device-pairing");
            true
        }
    }
}

pub fn new_state() -> LinkState {
    let link = Link::new(Role::Mac, &mac_id(), "Mac (AI Buddy)", env!("CARGO_PKG_VERSION"), load_pairing(), os_rng());
    Arc::new(LinkHub { link: Mutex::new(link), conn: Mutex::new(None) })
}

fn write_out(hub: &LinkHub, lines: Vec<String>) {
    if lines.is_empty() {
        return;
    }
    let mut g = hub.conn.lock().unwrap();
    match g.as_mut() {
        Some(Conn::Sim(s)) => {
            for l in lines {
                let _ = s.write_all(format!("{l}\n").as_bytes());
            }
        }
        Some(Conn::Ble(addr)) => {
            let addr = addr.clone();
            tauri::async_runtime::spawn(async move {
                let Ok(h) = tauri_plugin_blec::get_handler() else { return };
                for l in lines {
                    let bytes = format!("{l}\n").into_bytes();
                    for chunk in bytes.chunks(20) {   // fits the smallest ATT MTU; the device reassembles up to '\n'
                        if h.send_data_to(&addr, NUS_RX, Some(NUS_SVC), chunk, WriteType::WithResponse).await.is_err() {
                            return;
                        }
                    }
                }
            });
        }
        None => {}
    }
}

/// Sends queued lines and turns link events into UI events. Never forwards keys or raw lines.
fn pump(app: &AppHandle, hub: &LinkHub) {
    let (out, events, pairing) = {
        let mut l = hub.link.lock().unwrap();
        (l.take_out(), l.take_events(), l.pairing.clone())
    };
    write_out(hub, out);
    for e in events {
        let p = match e {
            Event::PairSas(s) => json!({"kind": "sas", "sas": s}),
            Event::Paired => {
                let ok = save_pairing(&pairing);
                let _ = app.emit("link", json!({"kind": "pairing", "paired": true, "keychain": ok}));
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
    let more = hub.link.lock().unwrap().take_out();
    write_out(hub, more);
}

fn on_connected(app: &AppHandle, hub: &LinkHub, how: &str) {
    let paired = {
        let mut l = hub.link.lock().unwrap();
        l.disconnected();
        if l.pairing.is_some() {
            l.mac_hello();
        }
        l.pairing.is_some()
    };
    let _ = app.emit("link", json!({"kind": "conn", "on": true, "via": how}));
    let _ = app.emit("link", json!({"kind": "pairing", "paired": paired}));
    pump(app, hub);
}
fn on_lost(app: &AppHandle, hub: &LinkHub) {
    hub.link.lock().unwrap().disconnected();
    *hub.conn.lock().unwrap() = None;
    let _ = app.emit("link", json!({"kind": "conn", "on": false}));
}

#[tauri::command]
pub fn link_status(hub: State<LinkState>) -> serde_json::Value {
    let l = hub.link.lock().unwrap();
    let via = match hub.conn.lock().unwrap().as_ref() {
        Some(Conn::Sim(_)) => "sim",
        Some(Conn::Ble(_)) => "ble",
        None => "",
    };
    json!({"conn": !via.is_empty(), "via": via, "paired": l.pairing.is_some(), "up": l.session_up(), "pairing": l.pairing_in_progress()})
}

#[tauri::command]
pub fn link_connect_sim(app: AppHandle, hub: State<LinkState>, port: u16) -> Result<(), String> {
    let s = TcpStream::connect(("127.0.0.1", port)).map_err(|_| "Simulador no disponible (arranca `ab-sim`)".to_string())?;
    let _ = s.set_nodelay(true);
    let r = s.try_clone().map_err(|e| e.to_string())?;
    *hub.conn.lock().unwrap() = Some(Conn::Sim(s));
    on_connected(&app, &hub, "sim");
    let hub2 = Arc::clone(&hub);
    std::thread::spawn(move || {
        for line in BufReader::new(r).lines() {
            let Ok(line) = line else { break };
            hub2.link.lock().unwrap().feed(format!("{line}\n").as_bytes());
            pump(&app, &hub2);
        }
        on_lost(&app, &hub2);
    });
    Ok(())
}

fn is_hub_puck(name: &str) -> bool {
    name.starts_with("AI Buddy") && !name.contains("Mando")
}

/// Connects to the puck over BLE Nordic UART: first any already-connected "AI Buddy",
/// then a 6 s scan. The advertisement carries the Omi UUID (NUS is only on GATT), so
/// the scan matches Omi or NUS, then the name "AI Buddy".
#[tauri::command]
pub async fn link_connect_ble(app: AppHandle, hub: State<'_, LinkState>) -> Result<String, String> {
    let h = tauri_plugin_blec::get_handler().map_err(|e| e.to_string())?;
    let mut found: Option<String> = h
        .connected_devices()
        .await
        .into_iter()
        .find(|d| is_hub_puck(&d.name))
        .map(|d| d.address);
    if found.is_none() {
        let (tx, mut rx) = tokio::sync::mpsc::channel(16);
        h.discover(Some(tx), 6000, ScanFilter::AnyService(vec![OMI_SVC, NUS_SVC]), false)
            .await
            .map_err(|e| e.to_string())?;
        let deadline = std::time::Instant::now() + std::time::Duration::from_secs(7);
        while found.is_none() && std::time::Instant::now() < deadline {
            match tokio::time::timeout(std::time::Duration::from_millis(500), rx.recv()).await {
                Ok(Some(list)) => {
                    found = list.into_iter().find(|d| is_hub_puck(&d.name)).map(|d| d.address);
                }
                Ok(None) => break,
                Err(_) => {}
            }
        }
        let _ = h.stop_scan().await;
    }
    let addr = found.ok_or("No veo el aparato: deja abierta Desktop › Emparejar Mac en el AI Buddy (solo anuncia BLE en esa pantalla)")?;
    let hub_d = Arc::clone(&hub);
    let app_d = app.clone();
    h.connect(&addr, tauri_plugin_blec::OnDisconnectHandler::from_sync(move || on_lost(&app_d, &hub_d)), false)
        .await
        .map_err(|e| format!("No pude conectar: {e}"))?;
    let hub_n = Arc::clone(&hub);
    let app_n = app.clone();
    h.subscribe_to(&addr, NUS_TX, Some(NUS_SVC), move |data: Vec<u8>| {
        hub_n.link.lock().unwrap().feed(&data);
        pump(&app_n, &hub_n);
    })
    .await
    .map_err(|e| format!("Sin canal del enlace: {e}"))?;
    *hub.conn.lock().unwrap() = Some(Conn::Ble(addr.clone()));
    on_connected(&app, &hub, "ble");
    Ok("AI Buddy".into())
}

#[tauri::command]
pub async fn link_disconnect(app: AppHandle, hub: State<'_, LinkState>) -> Result<(), String> {
    let _ = hub.link.lock().unwrap().send("bye", &[]);
    pump(&app, &hub);
    let ble = matches!(hub.conn.lock().unwrap().as_ref(), Some(Conn::Ble(_)));
    if ble {
        if let Ok(h) = tauri_plugin_blec::get_handler() {
            let _ = h.disconnect().await;
        }
    }
    on_lost(&app, &hub);
    Ok(())
}

#[tauri::command]
pub fn link_pair(app: AppHandle, hub: State<LinkState>) -> Result<(), String> {
    if hub.conn.lock().unwrap().is_none() {
        return Err("Primero conecta con el aparato".into());
    }
    hub.link.lock().unwrap().mac_pair();
    pump(&app, &hub);
    Ok(())
}

#[tauri::command]
pub fn link_hello(app: AppHandle, hub: State<LinkState>) -> Result<(), String> {
    hub.link.lock().unwrap().mac_hello();
    pump(&app, &hub);
    Ok(())
}

#[tauri::command]
pub fn link_unpair(app: AppHandle, hub: State<LinkState>) {
    hub.link.lock().unwrap().unpair();
    save_pairing(&None);
    let _ = app.emit("link", json!({"kind": "pairing", "paired": false}));
}

/// Mando: asks the device to send one HID action to the projector (the device holds the HID link, not the Mac).
#[tauri::command]
pub fn link_send_remote(app: AppHandle, hub: State<LinkState>, key: String) -> Result<(), String> {
    const KEYS: [&str; 12] = ["up", "down", "left", "right", "ok", "back", "home", "menu", "vol_up", "vol_down", "mute", "play_pause"];
    if !KEYS.contains(&key.as_str()) {
        return Err("tecla desconocida".into());
    }
    hub.link.lock().unwrap().send("rc", &[("k", &key)]).map_err(|e| e.to_string())?;
    pump(&app, &hub);
    Ok(())
}
