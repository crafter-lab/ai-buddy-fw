//! Hub link v1, Mac role (hub/PROTOCOL.md), folded in from the hub/app prototype (0.6.1).
//! Transports: BLE Nordic UART to the real device (tauri-plugin-blec, the same handler the rest of the app uses) and TCP to
//! the simulator (`hub/sim`, 127.0.0.1:7421). The pairing key K lives only in this process and in the macOS Keychain
//! (service `com.aibuddy.hub.link`); it never reaches the UI, the logs or a file.
use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde_json::json;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpStream;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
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
    /// 0 idle, 1 pair1 sent (waiting for the device), 2 numbers shown (waiting for the dial), 3 finished.
    phase: AtomicU8,
    /// Bumped on every new connection, so old watchdogs stop.
    epoch: AtomicU64,
    /// The BLE link is encrypted (the NUS write went through after macOS bonding).
    enc: AtomicBool,
}
pub type LinkState = Arc<LinkHub>;

// ---- Log: ~/build/escuchar-bridge/logs/hub-link.log. One line per pairing step; types and results only, never keys,
// numbers, PINs or device ids. ----
fn log_file() -> PathBuf {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join("build").join("escuchar-bridge").join("logs").join("hub-link.log")
}
fn stamp() -> String {
    let d = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default();
    #[cfg(unix)]
    {
        let secs = d.as_secs() as libc::time_t;
        let mut tm: libc::tm = unsafe { std::mem::zeroed() };
        unsafe { libc::localtime_r(&secs, &mut tm) };
        format!(
            "{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}",
            tm.tm_year + 1900,
            tm.tm_mon + 1,
            tm.tm_mday,
            tm.tm_hour,
            tm.tm_min,
            tm.tm_sec,
            d.subsec_millis()
        )
    }
    #[cfg(not(unix))]
    {
        format!("{}.{:03}", d.as_secs(), d.subsec_millis())
    }
}
pub fn llog(msg: &str) {
    let path = log_file();
    if let Some(dir) = path.parent() {
        let _ = std::fs::create_dir_all(dir);
    }
    if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(path) {
        let _ = writeln!(f, "{} [link] {}", stamp(), msg);
    }
}
fn step(app: &AppHandle, id: &str, state: &str, note: &str) {
    llog(&format!("step {id} {state}: {note}"));
    let _ = app.emit("link", json!({"kind": "step", "id": id, "state": state, "note": note}));
}
fn fail(app: &AppHandle, msg: &str) {
    llog(&format!("ERROR: {msg}"));
    let _ = app.emit("link", json!({"kind": "error", "msg": msg}));
}
fn first_token(s: &str) -> &str {
    s.split(|c: char| c == ' ' || c == '\n' || c == '\r').next().unwrap_or("")
}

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
    Arc::new(LinkHub { link: Mutex::new(link), conn: Mutex::new(None), phase: AtomicU8::new(0), epoch: AtomicU64::new(0), enc: AtomicBool::new(false) })
}

fn write_out(app: &AppHandle, hub: &LinkHub, lines: Vec<String>) {
    if lines.is_empty() {
        return;
    }
    let mut g = hub.conn.lock().unwrap();
    match g.as_mut() {
        Some(Conn::Sim(s)) => {
            for l in lines {
                llog(&format!("tx {} ({} B) via sim", first_token(&l), l.len()));
                let _ = s.write_all(format!("{l}\n").as_bytes());
            }
        }
        Some(Conn::Ble(addr)) => {
            let addr = addr.clone();
            let app = app.clone();
            tauri::async_runtime::spawn(async move {
                let Ok(h) = tauri_plugin_blec::get_handler() else { return };
                for l in lines {
                    let tok = first_token(&l).to_string();
                    let bytes = format!("{l}\n").into_bytes();
                    let mut n_ok = 0;
                    for chunk in bytes.chunks(20) {   // fits the smallest ATT MTU; the device reassembles up to '\n'
                        if let Err(e) = h.send_data_to(&addr, NUS_RX, Some(NUS_SVC), chunk, WriteType::WithResponse).await {
                            fail(&app, &format!("Falló la escritura {tok} al aparato (trozo {n_ok}): {e}"));
                            return;
                        }
                        n_ok += 1;
                    }
                    llog(&format!("tx {tok} ({} B in {n_ok} writes) ok", bytes.len()));
                }
            });
        }
        None => llog("tx dropped: no connection"),
    }
}

/// Sends queued lines and turns link events into UI events. Never forwards keys or raw lines.
fn pump(app: &AppHandle, hub: &LinkHub) {
    let (out, events, pairing, why) = {
        let mut l = hub.link.lock().unwrap();
        (l.take_out(), l.take_events(), l.pairing.clone(), l.last_fail.clone())
    };
    write_out(app, hub, out);
    for e in events {
        let p = match e {
            Event::PairSas(s) => {
                hub.phase.store(2, Ordering::SeqCst);
                step(app, "pair", "ok", "El aparato contestó (pair2/pair4, compromiso verificado)");
                step(app, "sas", "doing", "Marca en el aparato los tres números que ves aquí");
                json!({"kind": "sas", "sas": s})
            }
            Event::Paired => {
                hub.phase.store(3, Ordering::SeqCst);
                step(app, "sas", "ok", "El aparato confirmó los números (pair5 verificado)");
                let ok = save_pairing(&pairing);
                if ok {
                    step(app, "keychain", "ok", "Clave guardada en el Llavero de macOS");
                } else {
                    step(app, "keychain", "fail", "No pude guardar la clave en el Llavero");
                    fail(app, "Emparejado, pero no pude guardar la clave en el Llavero de macOS: vuelve a emparejar y acepta el acceso al Llavero.");
                }
                let _ = app.emit("link", json!({"kind": "pairing", "paired": true, "keychain": ok}));
                hub.link.lock().unwrap().mac_hello();
                json!({"kind": "paired", "keychain": ok})
            }
            Event::PairFailed => {
                hub.phase.store(3, Ordering::SeqCst);
                let msg = match why.as_str() {
                    "not_pairing" => "El aparato no está en Desktop › Emparejar Mac. Ábrelo, déjalo abierto y pulsa Emparejar.".to_string(),
                    "numbers" => "Los números que marcaste en el aparato no coinciden con los de aquí. Pulsa Emparejar y vuelve a marcarlos.".to_string(),
                    other => format!("El emparejamiento falló ({other}). Pulsa Emparejar para reintentar."),
                };
                step(app, "sas", "fail", &msg);
                fail(app, &msg);
                json!({"kind": "pair_failed", "why": why, "msg": msg})
            }
            Event::SessionUp => {
                llog("session: up (hello/auth ok)");
                json!({"kind": "session", "up": true})
            }
            Event::NotPaired => {
                llog("session: the device does not know this Mac (paired=0)");
                json!({"kind": "session", "up": false, "why": "not_paired"})
            }
            Event::AuthFailed => {
                llog("session: auth failed");
                json!({"kind": "session", "up": false, "why": "auth"})
            }
            Event::Msg { ty, kv } => {
                llog(&format!("rx msg {ty}"));
                json!({"kind": "msg", "ty": ty, "kv": kv})
            }
        };
        let _ = app.emit("link", p);
    }
    let more = hub.link.lock().unwrap().take_out();
    write_out(app, hub, more);
}

/// Starts pairing (pair1) and watches it: if the device never answers or never gets the dial, say so.
fn start_pairing(app: &AppHandle, hub: &Arc<LinkHub>) {
    hub.phase.store(1, Ordering::SeqCst);
    step(app, "pair", "doing", "Pidiendo emparejar al aparato (pair1)");
    hub.link.lock().unwrap().mac_pair();
    pump(app, hub);
    let epoch = hub.epoch.load(Ordering::SeqCst);
    let (app, hub) = (app.clone(), Arc::clone(hub));
    tauri::async_runtime::spawn(async move {
        let mut last_phase = 1;
        let mut since = Instant::now();
        loop {
            tokio::time::sleep(Duration::from_millis(500)).await;
            if hub.epoch.load(Ordering::SeqCst) != epoch {
                return;
            }
            let ph = hub.phase.load(Ordering::SeqCst);
            if ph == 0 || ph == 3 {
                return;
            }
            if ph != last_phase {
                last_phase = ph;
                since = Instant::now();
            }
            let waited = since.elapsed().as_secs();
            if ph == 1 && waited > 15 {
                hub.phase.store(3, Ordering::SeqCst);
                hub.link.lock().unwrap().disconnected();
                step(&app, "pair", "fail", "El aparato no contestó a pair1 en 15 s");
                fail(&app, "El aparato no contestó. Comprueba que sigue abierta Desktop › Emparejar Mac y pulsa Emparejar de nuevo.");
                return;
            }
            if ph == 2 && waited > 180 {
                hub.phase.store(3, Ordering::SeqCst);
                hub.link.lock().unwrap().disconnected();
                step(&app, "sas", "fail", "Sin confirmación en el aparato en 3 min");
                fail(&app, "No se marcaron los números en el aparato a tiempo. Pulsa Emparejar para empezar otra vez.");
                return;
            }
        }
    });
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
    llog(&format!("connected via {how}; Mac {} in the Keychain", if paired { "has a pairing" } else { "has no pairing" }));
    let _ = app.emit("link", json!({"kind": "conn", "on": true, "via": how}));
    let _ = app.emit("link", json!({"kind": "pairing", "paired": paired}));
    pump(app, hub);
}
fn on_lost(app: &AppHandle, hub: &LinkHub) {
    let had = hub.conn.lock().unwrap().is_some();
    let phase = hub.phase.load(Ordering::SeqCst);
    let enc = hub.enc.load(Ordering::SeqCst);
    hub.link.lock().unwrap().disconnected();
    *hub.conn.lock().unwrap() = None;
    llog(&format!("link lost (was_connected={had} encrypted={enc} pair_phase={phase})"));
    if had && !enc {
        fail(app, "El aparato cortó el enlace antes de cifrarlo. macOS pide el PIN de 6 dígitos que muestra el AI Buddy en pantalla (tienes 2 minutos); si no lo escribiste a tiempo, pulsa Conectar BLE otra vez y escríbelo en cuanto aparezca.");
    } else if had && (phase == 1 || phase == 2) {
        fail(app, "Se perdió el enlace con el aparato durante el emparejamiento. Pulsa Conectar BLE para reintentar.");
    }
    hub.phase.store(0, Ordering::SeqCst);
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
    llog("connect sim: 127.0.0.1");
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
/// After connecting, macOS must bond with the device (LE Secure Connections, passkey entry): it shows a system
/// alert that asks for the 6-digit PIN printed on the AI Buddy screen. Nothing can be written to the device
/// before that, so the next step runs in the background (`secure_and_pair`) and reports every stage.
#[tauri::command]
pub async fn link_connect_ble(app: AppHandle, hub: State<'_, LinkState>) -> Result<String, String> {
    llog("=== Conectar BLE pressed ===");
    let hub: Arc<LinkHub> = Arc::clone(&hub);
    hub.epoch.fetch_add(1, Ordering::SeqCst);
    hub.phase.store(0, Ordering::SeqCst);
    hub.enc.store(false, Ordering::SeqCst);
    let h = tauri_plugin_blec::get_handler().map_err(|e| {
        fail(&app, &format!("Bluetooth no disponible: {e}"));
        e.to_string()
    })?;
    if matches!(hub.conn.lock().unwrap().as_ref(), Some(Conn::Ble(_))) {
        llog("already connected: dropping the old BLE link first");
        *hub.conn.lock().unwrap() = None;
        let _ = h.disconnect().await;
        tokio::time::sleep(Duration::from_millis(500)).await;
    }
    step(&app, "scan", "doing", "Buscando el AI Buddy por Bluetooth");
    let mut found: Option<String> = h
        .connected_devices()
        .await
        .into_iter()
        .find(|d| is_hub_puck(&d.name))
        .map(|d| d.address);
    if found.is_some() {
        llog("scan: an AI Buddy is already connected to this Mac");
    } else {
        let (tx, mut rx) = tokio::sync::mpsc::channel(16);
        h.discover(Some(tx), 6000, ScanFilter::AnyService(vec![OMI_SVC, NUS_SVC]), false)
            .await
            .map_err(|e| {
                fail(&app, &format!("No pude escanear Bluetooth: {e}"));
                e.to_string()
            })?;
        let deadline = Instant::now() + Duration::from_secs(7);
        let mut seen = 0usize;
        while found.is_none() && Instant::now() < deadline {
            match tokio::time::timeout(Duration::from_millis(500), rx.recv()).await {
                Ok(Some(list)) => {
                    seen = seen.max(list.len());
                    found = list.into_iter().find(|d| is_hub_puck(&d.name)).map(|d| d.address);
                }
                Ok(None) => break,
                Err(_) => {}
            }
        }
        let _ = h.stop_scan().await;
        llog(&format!("scan: {seen} BLE devices with Omi/NUS seen, AI Buddy {}", if found.is_some() { "found" } else { "NOT found" }));
    }
    let Some(addr) = found else {
        let m = "No veo el aparato. En el AI Buddy abre Desktop › Emparejar Mac y déjalo abierto (solo anuncia Bluetooth en esa pantalla); luego pulsa Conectar BLE.";
        step(&app, "scan", "fail", m);
        fail(&app, m);
        return Err(m.into());
    };
    step(&app, "scan", "ok", "AI Buddy encontrado");
    step(&app, "connect", "doing", "Conectando por BLE");
    let hub_d = Arc::clone(&hub);
    let app_d = app.clone();
    if let Err(e) = h
        .connect(&addr, tauri_plugin_blec::OnDisconnectHandler::from_sync(move || on_lost(&app_d, &hub_d)), false)
        .await
    {
        let m = format!("No pude conectar con el aparato: {e}");
        step(&app, "connect", "fail", &m);
        fail(&app, &m);
        return Err(m);
    }
    let hub_n = Arc::clone(&hub);
    let app_n = app.clone();
    if let Err(e) = h
        .subscribe_to(&addr, NUS_TX, Some(NUS_SVC), move |data: Vec<u8>| {
            let head = std::str::from_utf8(&data).ok().filter(|s| s.starts_with('@')).map(first_token).unwrap_or("(continuación)").to_string();
            llog(&format!("rx notify {} B {}", data.len(), head));
            hub_n.link.lock().unwrap().feed(&data);
            pump(&app_n, &hub_n);
        })
        .await
    {
        let m = format!("Conectado, pero sin canal del enlace (NUS): {e}");
        step(&app, "connect", "fail", &m);
        fail(&app, &m);
        let _ = h.disconnect().await;
        return Err(m);
    }
    *hub.conn.lock().unwrap() = Some(Conn::Ble(addr.clone()));
    step(&app, "connect", "ok", "Conectado por BLE y suscrito al canal del aparato");
    let _ = app.emit("link", json!({"kind": "conn", "on": true, "via": "ble"}));
    let (app2, hub2) = (app.clone(), Arc::clone(&hub));
    tauri::async_runtime::spawn(async move { secure_and_pair(app2, hub2, addr).await });
    Ok("AI Buddy".into())
}

/// Waits for macOS to bond (PIN typed by the user), then starts the session or the pairing.
async fn secure_and_pair(app: AppHandle, hub: Arc<LinkHub>, addr: String) {
    let epoch = hub.epoch.load(Ordering::SeqCst);
    step(&app, "encrypt", "doing", "macOS va a pedir un PIN de 6 dígitos: es el que muestra el AI Buddy en su pantalla. Escríbelo en el diálogo de macOS.");
    let _ = app.emit("link", json!({"kind": "need_pin"}));
    let Ok(h) = tauri_plugin_blec::get_handler() else { return };
    let deadline = Instant::now() + Duration::from_secs(110);
    let mut last = String::new();
    let mut tries = 0u32;
    loop {
        if hub.epoch.load(Ordering::SeqCst) != epoch || hub.conn.lock().unwrap().is_none() {
            llog("encrypt: link gone before the PIN was accepted");
            return;   // on_lost already reported it
        }
        tries += 1;
        match tokio::time::timeout(Duration::from_secs(10), h.send_data_to(&addr, NUS_RX, Some(NUS_SVC), b"\n", WriteType::WithResponse)).await {
            Ok(Ok(_)) => {
                llog(&format!("encrypt: probe write accepted after {tries} tries: link is encrypted"));
                break;
            }
            Ok(Err(e)) => {
                let s = e.to_string();
                if s != last {
                    llog(&format!("encrypt: probe write refused (not bonded yet): {s}"));
                    last = s;
                }
            }
            Err(_) => {
                if tries == 1 || tries % 6 == 0 {
                    llog("encrypt: probe write still pending (waiting for the PIN)");
                }
            }
        }
        if Instant::now() > deadline {
            let m = "No se completó el PIN de Bluetooth en 2 minutos. Pulsa Conectar BLE y escribe el PIN del aparato en el diálogo de macOS.";
            step(&app, "encrypt", "fail", m);
            fail(&app, m);
            let _ = h.disconnect().await;
            return;
        }
        tokio::time::sleep(Duration::from_secs(1)).await;
    }
    hub.enc.store(true, Ordering::SeqCst);
    step(&app, "encrypt", "ok", "Enlace cifrado con el aparato (PIN aceptado)");
    on_connected(&app, &hub, "ble");
    let paired = hub.link.lock().unwrap().pairing.is_some();
    if !paired {
        start_pairing(&app, &hub);
    } else {
        step(&app, "pair", "ok", "Este Mac ya está emparejado: abriendo sesión");
    }
}

#[tauri::command]
pub async fn link_disconnect(app: AppHandle, hub: State<'_, LinkState>) -> Result<(), String> {
    llog("Desconectar pressed");
    hub.enc.store(true, Ordering::SeqCst);   // a deliberate disconnect is not an error
    hub.phase.store(0, Ordering::SeqCst);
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
    llog("Emparejar pressed");
    if hub.conn.lock().unwrap().is_none() {
        let m = "Primero conecta con el aparato (Conectar BLE)";
        fail(&app, m);
        return Err(m.into());
    }
    if matches!(hub.conn.lock().unwrap().as_ref(), Some(Conn::Ble(_))) && !hub.enc.load(Ordering::SeqCst) {
        let m = "Falta el PIN de Bluetooth: escribe en el diálogo de macOS el PIN de 6 dígitos que muestra el AI Buddy.";
        fail(&app, m);
        return Err(m.into());
    }
    let hub: Arc<LinkHub> = Arc::clone(&hub);
    start_pairing(&app, &hub);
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
    llog("Olvidar pressed: Keychain pairing removed");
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
