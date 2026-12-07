//! Hub link v1, Mac role (hub/PROTOCOL.md), folded in from the hub/app prototype (0.6.1).
//! Transports: BLE Nordic UART to the real device (tauri-plugin-blec, the same handler the rest of the app uses) and TCP to
//! the simulator (`hub/sim`, 127.0.0.1:7421). The pairing key K lives only in this process and in the OS secret store
//! (`platform::secret_*`, service `com.aibuddy.hub.link`); it never reaches the UI, the logs or a file.
use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde_json::json;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpStream;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Emitter, Manager, State};
use tauri_plugin_blec::models::{ScanFilter, WriteType};
use uuid::Uuid;

pub const MIN_FW: &str = "0.6.2-a";
const FAR_AFTER_FAILS: u32 = 3;

const KC_SERVICE: &str = "com.aibuddy.hub.link";
const NUS_SVC: Uuid = Uuid::from_u128(0x6E400001_B5A3_F393_E0A9_E50E24DCCA9E);
const NUS_RX: Uuid = Uuid::from_u128(0x6E400002_B5A3_F393_E0A9_E50E24DCCA9E); // Mac writes
const NUS_TX: Uuid = Uuid::from_u128(0x6E400003_B5A3_F393_E0A9_E50E24DCCA9E); // device notifies
// The puck advertises the Omi audio UUID (NUS is on GATT only). Scans must accept either.
const OMI_SVC: Uuid = Uuid::from_u128(0x19b10000_e8f2_537e_4f6c_d104768a1214);

enum Conn {
    Sim(TcpStream),
    Ble(String),
    Lan(TcpStream),
    Virtual(std::sync::mpsc::Sender<crate::sim::SimCmd>),
}
pub struct LinkHub {
    link: Mutex<Link>,
    conn: Mutex<Option<Conn>>,
    /// Authenticated LAN WebSocket tunnel toggle & listener state (#23, 0.5.0).
    lan_enabled: Arc<AtomicBool>,
    lan_listening: Arc<AtomicBool>,
    /// Stable Mac id loaded once at startup (reused by embedded virtual device without re-reading Keychain).
    mac_id_str: String,
    /// True while embedded `ab-sim` virtual mode is active (pauses real BLE supervisor and isolates real Keychain pairing).
    virtual_mode: AtomicBool,
    /// True when the user clicked "Simular caída" in Virtual mode.
    virtual_dropped: AtomicBool,
    /// Preserves the real Keychain pairing in memory while Virtual mode runs with an ephemeral key.
    real_pairing_backup: Mutex<Option<Pairing>>,
    /// Latest snapshot from the embedded virtual device.
    virtual_snap: Arc<Mutex<crate::sim::SimSnapshot>>,
    /// Last Control remoto key & target sent (shown on the circular device mirror in both Real and Virtual modes).
    last_remote_key: Mutex<String>,
    last_remote_target: Mutex<String>,
    /// Remaining SAS confirmation attempts in the current pairing wizard session (starts at 3).
    sas_attempts_left: AtomicU8,
    /// 0 idle, 1 pair1 sent (waiting for the device), 2 numbers shown (waiting for the dial), 3 finished.
    phase: AtomicU8,
    /// Bumped on every new connection, so old watchdogs stop.
    epoch: AtomicU64,
    /// The BLE link is encrypted (the NUS write went through after macOS bonding).
    enc: AtomicBool,
    /// True while a manual disconnect is in effect (supervisor pauses auto-reconnect).
    manual_disconnect: AtomicBool,
    /// Guards against overlapping BLE scan/connect attempts.
    connecting: AtomicBool,
    /// True when the supervisor is waiting or scanning to reconnect.
    reconnecting: AtomicBool,
    /// True when the current BLE attempt was started by auto-reconnect (quiet, log only).
    auto_mode: AtomicBool,
    /// True while a session is authenticated; cleared on disconnect (gates link_lost notification).
    was_up: AtomicBool,
    /// Ensures needs_repair notification is sent at most once until a session succeeds or user retries.
    needs_repair_sent: AtomicBool,
    /// Last battery percentage reported by the device (-1 when unknown).
    battery_pct: AtomicI32,
    /// Last charging flag reported by the device.
    battery_chg: AtomicBool,
    /// Consecutive failed background reconnect attempts (switches UI state to "far" once >= FAR_AFTER_FAILS).
    fail_streak: AtomicU32,
    /// Structured blocking error `(code, Spanish message)` surfaced in explicit "error" state.
    last_error: Mutex<Option<(String, String)>>,
    /// Shared app shutdown flag (suppresses spurious link_lost notifications on quit).
    stopping: Arc<AtomicBool>,
}
pub type LinkState = Arc<LinkHub>;

struct ConnectingGuard(Arc<LinkHub>);
impl Drop for ConnectingGuard {
    fn drop(&mut self) {
        self.0.connecting.store(false, Ordering::SeqCst);
    }
}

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

// ---- Secret store via platform adapter (Keychain on macOS) ----
fn kc_get(account: &str) -> Option<Vec<u8>> {
    crate::platform::secret_get(KC_SERVICE, account)
}
fn kc_set(account: &str, v: &[u8]) -> bool {
    crate::platform::secret_set(KC_SERVICE, account, v)
}
fn kc_del(account: &str) {
    crate::platform::secret_del(KC_SERVICE, account);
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

pub fn new_state(stopping: Arc<AtomicBool>) -> LinkState {
    let pairing = load_pairing();
    let has_pairing = pairing.is_some();
    let mid = mac_id();
    let link = Link::new(Role::Mac, &mid, "Mac (AI Buddy)", env!("CARGO_PKG_VERSION"), pairing.clone(), os_rng());
    Arc::new(LinkHub {
        link: Mutex::new(link),
        conn: Mutex::new(None),
        lan_enabled: Arc::new(AtomicBool::new(true)),
        lan_listening: Arc::new(AtomicBool::new(false)),
        mac_id_str: mid,
        virtual_mode: AtomicBool::new(false),
        virtual_dropped: AtomicBool::new(false),
        real_pairing_backup: Mutex::new(pairing),
        virtual_snap: Arc::new(Mutex::new(crate::sim::SimSnapshot::default())),
        last_remote_key: Mutex::new(String::new()),
        last_remote_target: Mutex::new(String::new()),
        sas_attempts_left: AtomicU8::new(3),
        phase: AtomicU8::new(0),
        epoch: AtomicU64::new(0),
        enc: AtomicBool::new(false),
        manual_disconnect: AtomicBool::new(false),
        connecting: AtomicBool::new(false),
        reconnecting: AtomicBool::new(has_pairing),
        auto_mode: AtomicBool::new(false),
        was_up: AtomicBool::new(false),
        needs_repair_sent: AtomicBool::new(false),
        battery_pct: AtomicI32::new(-1),
        battery_chg: AtomicBool::new(false),
        fail_streak: AtomicU32::new(0),
        last_error: Mutex::new(None),
        stopping,
    })
}

fn parse_fw(s: &str) -> Option<(u32, u32, u32, String)> {
    let trimmed = s.trim().trim_start_matches('v');
    if trimmed.is_empty() {
        return None;
    }
    let (core, pre) = match trimmed.split_once('-') {
        Some((c, p)) => (c, p.to_string()),
        None => (trimmed, String::new()),
    };
    let mut parts = core.split('.');
    let major = parts.next()?.parse::<u32>().ok()?;
    let minor = parts.next()?.parse::<u32>().ok()?;
    let patch = parts.next().unwrap_or("0").parse::<u32>().ok()?;
    Some((major, minor, patch, pre))
}

/// Checks whether the device firmware meets MIN_FW (e.g. "0.6.2-a").
/// Returns None when firmware is unknown (not yet connected).
pub fn fw_compatible(peer_fw: &str) -> Option<bool> {
    let (maj, min, pat, pre) = parse_fw(peer_fw)?;
    let (mmaj, mmin, mpat, mpre) = parse_fw(MIN_FW)?;
    match (maj, min, pat).cmp(&(mmaj, mmin, mpat)) {
        std::cmp::Ordering::Greater => Some(true),
        std::cmp::Ordering::Less => Some(false),
        std::cmp::Ordering::Equal => {
            if pre.is_empty() {
                Some(true) // release 0.6.2 >= 0.6.2-a
            } else if mpre.is_empty() {
                Some(false)
            } else {
                Some(pre >= mpre)
            }
        }
    }
}

fn set_error(hub: &LinkHub, code: &str, msg: &str) {
    if let Ok(mut g) = hub.last_error.lock() {
        *g = Some((code.to_string(), msg.to_string()));
    }
}

fn clear_error(hub: &LinkHub) {
    if let Ok(mut g) = hub.last_error.lock() {
        *g = None;
    }
}

fn compute_state(
    paired: bool,
    up: bool,
    conn: bool,
    connecting: bool,
    reconnecting: bool,
    manual: bool,
    fail_streak: u32,
    has_blocking_error: bool,
) -> &'static str {
    if !paired {
        return "unpaired";
    }
    if up {
        return "connected";
    }
    if has_blocking_error {
        return "error";
    }
    if manual {
        return "disconnected";
    }
    if fail_streak >= FAR_AFTER_FAILS {
        return "far";
    }
    if conn || connecting {
        return "searching";
    }
    if reconnecting {
        return "reconnecting";
    }
    "searching"
}

pub fn status_payload(hub: &LinkHub) -> serde_json::Value {
    let l = hub.link.lock().unwrap();
    let vmode = hub.virtual_mode.load(Ordering::SeqCst);
    let vdrop = hub.virtual_dropped.load(Ordering::SeqCst);
    let via = match hub.conn.lock().unwrap().as_ref() {
        Some(Conn::Sim(_)) => "sim",
        Some(Conn::Ble(_)) => "ble",
        Some(Conn::Lan(_)) => "lan",
        Some(Conn::Virtual(_)) => if vdrop { "" } else { "virtual" },
        None => "",
    };
    let paired = l.pairing.is_some();
    let up = l.session_up();
    let conn = !via.is_empty();
    let manual = hub.manual_disconnect.load(Ordering::SeqCst);
    let connecting = hub.connecting.load(Ordering::SeqCst);
    let reconnecting = if vmode {
        vdrop
    } else {
        paired && !up && !manual && (hub.reconnecting.load(Ordering::SeqCst) || connecting)
    };
    let fail_streak = hub.fail_streak.load(Ordering::SeqCst);
    let bat = hub.battery_pct.load(Ordering::SeqCst);
    let chg = hub.battery_chg.load(Ordering::SeqCst);
    let low_battery = bat >= 0 && bat <= crate::notify::LOW_BATTERY && !chg;
    let last_err = hub.last_error.lock().ok().and_then(|g| g.clone());
    let (err_code, err_msg) = match last_err {
        Some((c, m)) => (Some(c), Some(m)),
        None => (None, None),
    };
    let blocking_err = matches!(
        err_code.as_deref(),
        Some("needs_repair" | "not_paired" | "auth_failed" | "bt_unavailable")
    );
    let state = compute_state(paired, up, conn, connecting, reconnecting, manual, fail_streak, blocking_err);
    let compat = fw_compatible(&l.peer_fw);
    let last_rk = hub.last_remote_key.lock().map(|g| g.clone()).unwrap_or_default();
    let last_rt = hub.last_remote_target.lock().map(|g| g.clone()).unwrap_or_default();
    let sim_snap = hub.virtual_snap.lock().map(|g| g.clone()).unwrap_or_default();
    let sas_left = hub.sas_attempts_left.load(Ordering::SeqCst);
    json!({
        "kind": "status",
        "mode": if vmode { "virtual" } else { "real" },
        "virtual_dropped": vdrop,
        "state": state,
        "conn": conn,
        "via": via,
        "paired": paired,
        "up": up,
        "pairing": l.pairing_in_progress(),
        "reconnecting": reconnecting,
        "manual_disconnect": manual,
        "fail_streak": fail_streak,
        "battery": if bat >= 0 { serde_json::Value::from(bat) } else { serde_json::Value::Null },
        "charging": chg,
        "low_battery": low_battery,
        "peer_fw": l.peer_fw,
        "min_fw": MIN_FW,
        "fw_compatible": compat,
        "last_error_code": err_code,
        "last_error_msg": err_msg,
        "last_remote_key": last_rk,
        "last_remote_target": last_rt,
        "sas_attempts_left": sas_left,
        "sim": sim_snap,
    })
}

fn emit_status(app: &AppHandle, hub: &LinkHub) {
    let _ = app.emit("link", status_payload(hub));
}

pub fn session_is_up(hub: &LinkHub) -> bool {
    hub.link.lock().unwrap().session_up()
}

pub fn send_msg(app: &AppHandle, hub: &LinkHub, ty: &str, kv: &[(&str, &str)]) -> Result<(), String> {
    hub.link.lock().unwrap().send(ty, kv).map_err(|e| e.to_string())?;
    pump(app, hub);
    Ok(())
}

/// Pushes current Mac brightness/volume/mute state to the connected device (`@ctlstate`, hub/PROTOCOL.md).
pub fn push_ctlstate(app: &AppHandle, hub: &LinkHub, bright: u8, vol: u8, mute: bool) -> Result<(), String> {
    if !session_is_up(hub) {
        return Ok(());
    }
    let bs = bright.min(100).to_string();
    let vs = vol.min(100).to_string();
    let ms = if mute { "1" } else { "0" };
    send_msg(app, hub, "ctlstate", &[("bright", &bs), ("vol", &vs), ("mute", ms)])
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
        Some(Conn::Lan(s)) => {
            for l in lines {
                llog(&format!("tx {} ({} B) via lan", first_token(&l), l.len()));
                let frame = crate::lan::encode_ws_text_frame(l.as_bytes());
                let _ = s.write_all(&frame);
            }
        }
        Some(Conn::Virtual(tx)) => {
            for l in lines {
                llog(&format!("tx {} ({} B) via virtual", first_token(&l), l.len()));
                let _ = tx.send(crate::sim::SimCmd::NetLine(l));
            }
        }
        Some(Conn::Ble(addr)) => {
            use std::sync::OnceLock;
            use tokio::sync::mpsc::{unbounded_channel, UnboundedSender};
            type BleJob = (String, AppHandle, bool, Vec<String>);
            static BLE_TX_Q: OnceLock<UnboundedSender<BleJob>> = OnceLock::new();
            let tx = BLE_TX_Q.get_or_init(|| {
                let (tx, mut rx) = unbounded_channel::<BleJob>();
                tauri::async_runtime::spawn(async move {
                    while let Some((addr, app, quiet, lines)) = rx.recv().await {
                        let Ok(h) = tauri_plugin_blec::get_handler() else { continue };
                        for l in lines {
                            let tok = first_token(&l).to_string();
                            let bytes = format!("{l}\n").into_bytes();
                            let mut n_ok = 0;
                            let mut failed = false;
                            for chunk in bytes.chunks(20) {   // fits the smallest ATT MTU; strictly serialized per line
                                if let Err(e) = h.send_data_to(&addr, NUS_RX, Some(NUS_SVC), chunk, WriteType::WithResponse).await {
                                    if quiet {
                                        llog(&format!("tx {tok} failed (chunk {n_ok}): {e}"));
                                    } else {
                                        fail(&app, &format!("Falló la escritura {tok} al aparato (trozo {n_ok}): {e}"));
                                    }
                                    failed = true;
                                    break;
                                }
                                n_ok += 1;
                            }
                            if failed { break; }
                            llog(&format!("tx {tok} ({} B in {n_ok} writes) ok", bytes.len()));
                        }
                    }
                });
                tx
            });
            let _ = tx.send((addr.clone(), app.clone(), hub.auto_mode.load(Ordering::SeqCst), lines));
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
    let mut status_dirty = false;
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
                hub.sas_attempts_left.store(3, Ordering::SeqCst);
                step(app, "sas", "ok", "El aparato confirmó los números (pair5 verificado)");
                let ok = if hub.virtual_mode.load(Ordering::SeqCst) {
                    true
                } else {
                    if let Ok(mut b) = hub.real_pairing_backup.lock() {
                        *b = pairing.clone();
                    }
                    save_pairing(&pairing)
                };
                if ok {
                    step(app, "keychain", "ok", "Clave guardada en el Llavero de macOS");
                } else {
                    step(app, "keychain", "fail", "No pude guardar la clave en el Llavero");
                    fail(app, "Emparejado, pero no pude guardar la clave en el Llavero de macOS: vuelve a emparejar y acepta el acceso al Llavero.");
                }
                let _ = app.emit("link", json!({"kind": "pairing", "paired": true, "keychain": ok}));
                hub.link.lock().unwrap().mac_hello();
                status_dirty = true;
                json!({"kind": "paired", "keychain": ok})
            }
            Event::PairFailed => {
                hub.phase.store(3, Ordering::SeqCst);
                let left = if why == "numbers" {
                    let prev = hub.sas_attempts_left.load(Ordering::SeqCst);
                    let next = prev.saturating_sub(1);
                    hub.sas_attempts_left.store(next, Ordering::SeqCst);
                    next
                } else {
                    hub.sas_attempts_left.load(Ordering::SeqCst)
                };
                let msg = match why.as_str() {
                    "not_pairing" => "El aparato no está en Desktop › Emparejar Mac. Ábrelo, déjalo abierto y pulsa Emparejar.".to_string(),
                    "numbers" if left > 0 => format!("Los números no coinciden. Te quedan {left} intentos: pulsa «Pedir nuevos números» y vuelve a marcarlos."),
                    "numbers" => "Los números fallaron 3 veces. Vuelve al paso 1 para abrir un nuevo emparejamiento.".to_string(),
                    other => format!("El emparejamiento falló ({other}). Pulsa Emparejar para reintentar."),
                };
                step(app, "sas", "fail", &msg);
                fail(app, &msg);
                status_dirty = true;
                json!({"kind": "pair_failed", "why": why, "msg": msg, "attempts_left": left})
            }
            Event::SessionUp => {
                hub.was_up.store(true, Ordering::SeqCst);
                hub.reconnecting.store(false, Ordering::SeqCst);
                hub.needs_repair_sent.store(false, Ordering::SeqCst);
                hub.fail_streak.store(0, Ordering::SeqCst);
                clear_error(hub);
                llog("session: up (hello/auth ok)");
                if let Some(mc) = app.try_state::<crate::mac_controls::MacControlsState>() {
                    let view = crate::mac_controls::snapshot(&mc);
                    let bs = view.brightness.unwrap_or(70).to_string();
                    let vs = view.volume.to_string();
                    let ms = if view.muted { "1" } else { "0" };
                    let _ = hub.link.lock().unwrap().send("ctlstate", &[("bright", &bs), ("vol", &vs), ("mute", ms)]);
                }
                // 0.6.5-a: push real Tailscale (@net) and AI Environments (@env) on a background thread.
                {
                    let app_bg = app.clone();
                    std::thread::spawn(move || {
                        std::thread::sleep(Duration::from_millis(450));
                        if let Some(lnk) = app_bg.try_state::<crate::link::LinkState>() {
                            let _ = crate::tailscale::push_to_device(&app_bg, &lnk);
                            if let Some(envs) = app_bg.try_state::<crate::ai_envs::AiEnvsState>() {
                                let _ = crate::ai_envs::check_and_push(&app_bg, &envs, &lnk);
                            }
                            if let Some(ag) = app_bg.try_state::<crate::agents::AgentsState>() {
                                let _ = crate::agents::refresh_live_and_push(&app_bg, &ag, &lnk);
                            }
                        }
                    });
                }
                status_dirty = true;
                json!({"kind": "session", "up": true})
            }
            Event::NotPaired => {
                llog("session: the device does not know this Mac (paired=0)");
                set_error(
                    hub,
                    "not_paired",
                    "El aparato no reconoce este Mac. Vuelve a emparejar desde Ajustes > Avanzado.",
                );
                status_dirty = true;
                json!({"kind": "session", "up": false, "why": "not_paired"})
            }
            Event::AuthFailed => {
                llog("session: auth failed");
                set_error(
                    hub,
                    "auth_failed",
                    "La clave guardada en este Mac no coincide con el aparato. Vuelve a emparejar desde Ajustes > Avanzado.",
                );
                status_dirty = true;
                json!({"kind": "session", "up": false, "why": "auth"})
            }
            Event::Msg { ty, kv } => {
                llog(&format!("rx msg {ty}"));
                if ty == "bat" {
                    let pct = kv.iter().find(|(k, _)| k == "p").and_then(|(_, v)| v.parse::<i32>().ok()).unwrap_or(-1);
                    let chg = kv.iter().find(|(k, _)| k == "chg").map(|(_, v)| v == "1").unwrap_or(false);
                    hub.battery_pct.store(pct, Ordering::SeqCst);
                    hub.battery_chg.store(chg, Ordering::SeqCst);
                    crate::notify::battery(app, pct, chg);
                    status_dirty = true;
                } else if ty == "state" {
                    if let Some(pct) = kv.iter().find(|(k, _)| k == "bat").and_then(|(_, v)| v.parse::<i32>().ok()) {
                        hub.battery_pct.store(pct, Ordering::SeqCst);
                        let chg = hub.battery_chg.load(Ordering::SeqCst);
                        crate::notify::battery(app, pct, chg);
                        status_dirty = true;
                    }
                } else if ty == "answer" {
                    if let Some(id) = kv.iter().find(|(k, _)| k == "id").map(|(_, v)| v.as_str()) {
                        let ok = kv.iter().find(|(k, _)| k == "ok").map(|(_, v)| v == "1").unwrap_or(false);
                        let handled_ta = app
                            .try_state::<crate::tunnel_apps::TunnelAppsState>()
                            .map(|ta| {
                                let ok_ta = crate::tunnel_apps::on_physical_answer(app, &ta, id, ok);
                                if ok_ta {
                                    if let Some(lnk) = app.try_state::<crate::link::LinkState>() {
                                        crate::tunnel_apps::push_home_to_device(app, &ta, &lnk);
                                        crate::tunnel_apps::push_chat_to_device(app, &ta, &lnk);
                                    }
                                }
                                ok_ta
                            })
                            .unwrap_or(false);
                        if !handled_ta {
                            if let Some(st) = app.try_state::<crate::approve::ApproveState>() {
                                crate::approve::on_answer(app, &st, id, ok);
                            }
                        }
                    }
                } else if ty == "ctl" {
                    let k = kv.iter().find(|(a, _)| a == "k").map(|(_, v)| v.as_str()).unwrap_or("");
                    let v = kv.iter().find(|(a, _)| a == "v").map(|(_, v)| v.as_str()).unwrap_or("");
                    if let Some(mc) = app.try_state::<crate::mac_controls::MacControlsState>() {
                        let from_virtual = hub.virtual_mode.load(Ordering::SeqCst);
                        let _ = crate::mac_controls::apply_device_ctl(app, &mc, k, v, from_virtual);
                    }
                } else if ty == "agent" {
                    let a = kv.iter().find(|(k, _)| k == "a").map(|(_, v)| v.as_str()).unwrap_or("");
                    let s = kv.iter().find(|(k, _)| k == "s").map(|(_, v)| v.as_str()).unwrap_or("idle");
                    if let Some(ag) = app.try_state::<crate::agents::AgentsState>() {
                        crate::agents::update_agent_status(app, &ag, a, s);
                    }
                } else if ty == "pet_state" {
                    let g = |k: &str| kv.iter().find(|(a, _)| a == k).and_then(|(_, v)| v.parse::<u8>().ok()).unwrap_or(80);
                    if let Some(ag) = app.try_state::<crate::agents::AgentsState>() {
                        crate::agents::apply_device_pet_state(app, &ag, g("c"), g("a"), g("e"), g("o"));
                    }
                } else if ty == "cfg_state" || ty == "alarm_state" || ty == "focus" {
                    if let Some(cfg) = app.try_state::<crate::device_cfg::DeviceCfgState>() {
                        crate::device_cfg::apply_device_msg(app, &cfg, &ty, &kv);
                    }
                } else if ty == "ms" || ty == "tilt" {
                    if let Some(ptr) = app.try_state::<crate::pointer::PointerState>() {
                        crate::pointer::handle_pointer_msg(app, &ptr, &ty, &kv);
                    }
                } else if ty == "pres" {
                    if let Some(ptr) = app.try_state::<crate::pointer::PointerState>() {
                        crate::pointer::handle_presenter_msg(app, &ptr, &kv);
                    }
                } else if ty == "laser" {
                    if let Some(lz) = app.try_state::<crate::laser::LaserState>() {
                        crate::laser::handle_laser_msg(app, &lz, &kv);
                    }
                } else if ty == "net_req" {
                    let app_bg = app.clone();
                    std::thread::spawn(move || {
                        if let Some(lnk) = app_bg.try_state::<crate::link::LinkState>() {
                            let _ = crate::tailscale::push_to_device(&app_bg, &lnk);
                        }
                    });
                } else if ty == "tcmd" {
                    let id = kv.iter().find(|(k, _)| k == "id").map(|(_, v)| v.clone()).unwrap_or_else(|| "git".into());
                    if let (Some(ta), Some(lnk)) = (
                        app.try_state::<crate::tunnel_apps::TunnelAppsState>(),
                        app.try_state::<crate::link::LinkState>(),
                    ) {
                        crate::tunnel_apps::handle_device_term_cmd(app, &ta, &lnk, id);
                    }
                } else if ty == "rreq" || ty == "rpage" || ty == "rlink" {
                    if let (Some(ta), Some(lnk)) = (
                        app.try_state::<crate::tunnel_apps::TunnelAppsState>(),
                        app.try_state::<crate::link::LinkState>(),
                    ) {
                        crate::tunnel_apps::handle_device_reader_msg(app, &ta, &lnk, &ty, &kv);
                    }
                } else if ty == "creq" || ty == "cnav" || ty == "csend" {
                    if let (Some(ta), Some(lnk)) = (
                        app.try_state::<crate::tunnel_apps::TunnelAppsState>(),
                        app.try_state::<crate::link::LinkState>(),
                    ) {
                        crate::tunnel_apps::handle_device_chat_msg(app, &ta, &lnk, &ty, &kv);
                    }
                } else if ty == "hreq" || ty == "hact" {
                    if let (Some(ta), Some(lnk)) = (
                        app.try_state::<crate::tunnel_apps::TunnelAppsState>(),
                        app.try_state::<crate::link::LinkState>(),
                    ) {
                        crate::tunnel_apps::handle_device_home_msg(app, &ta, &lnk, &ty, &kv);
                    }
                } else if ty == "uso_req" {
                    let app_bg = app.clone();
                    std::thread::spawn(move || {
                        if let (Some(ag), Some(lnk)) = (
                            app_bg.try_state::<crate::agents::AgentsState>(),
                            app_bg.try_state::<crate::link::LinkState>(),
                        ) {
                            let _ = crate::agents::refresh_live_and_push(&app_bg, &ag, &lnk);
                        }
                    });
                } else if ty == "flip" {
                    let down = kv.iter().find(|(k, _)| k == "down").map(|(_, v)| v == "1").unwrap_or(false);
                    if let Some(ptr) = app.try_state::<crate::pointer::PointerState>() {
                        crate::pointer::handle_flip(app, &ptr, down);
                    }
                }
                json!({"kind": "msg", "ty": ty, "kv": kv})
            }
        };
        let _ = app.emit("link", p);
    }
    if status_dirty {
        emit_status(app, hub);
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
                emit_status(&app, &hub);
                return;
            }
            if ph == 2 && waited > 180 {
                hub.phase.store(3, Ordering::SeqCst);
                hub.link.lock().unwrap().disconnected();
                step(&app, "sas", "fail", "Sin confirmación en el aparato en 3 min");
                fail(&app, "No se marcaron los números en el aparato a tiempo. Pulsa Emparejar para empezar otra vez.");
                emit_status(&app, &hub);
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
    emit_status(app, hub);
    pump(app, hub);
}

fn on_lost(app: &AppHandle, hub: &LinkHub) {
    let had = hub.conn.lock().unwrap().is_some();
    let phase = hub.phase.load(Ordering::SeqCst);
    let enc = hub.enc.load(Ordering::SeqCst);
    let was_up = hub.was_up.swap(false, Ordering::SeqCst);
    let manual = hub.manual_disconnect.load(Ordering::SeqCst);
    let auto = hub.auto_mode.load(Ordering::SeqCst);
    let paired = {
        let mut l = hub.link.lock().unwrap();
        l.disconnected();
        l.pairing.is_some()
    };
    *hub.conn.lock().unwrap() = None;
    hub.battery_pct.store(-1, Ordering::SeqCst);
    hub.battery_chg.store(false, Ordering::SeqCst);
    if let Some(lz) = app.try_state::<crate::laser::LaserState>() {
        crate::laser::hide(app, &lz);
    }
    llog(&format!("link lost (was_connected={had} was_up={was_up} encrypted={enc} pair_phase={phase} manual={manual} auto={auto})"));
    if !auto && !manual {
        if had && !enc {
            fail(app, "El aparato cortó el enlace antes de cifrarlo. macOS pide el PIN de 6 dígitos que muestra el AI Buddy en pantalla (tienes 2 minutos); si no lo escribiste a tiempo, pulsa Conectar BLE otra vez y escríbelo en cuanto aparezca.");
        } else if had && (phase == 1 || phase == 2) {
            fail(app, "Se perdió el enlace con el aparato durante el emparejamiento. Pulsa Conectar BLE para reintentar.");
        }
    }
    if was_up && !manual && !hub.stopping.load(Ordering::SeqCst) {
        crate::notify::link_lost(app);
    }
    if let Some(st) = app.try_state::<crate::approve::ApproveState>() {
        crate::approve::on_link_lost(app, &st);
    }
    hub.reconnecting.store(paired && !manual, Ordering::SeqCst);
    hub.phase.store(0, Ordering::SeqCst);
    let _ = app.emit("link", json!({"kind": "conn", "on": false}));
    emit_status(app, hub);
}

#[tauri::command]
pub fn link_status(hub: State<LinkState>) -> serde_json::Value {
    status_payload(&hub)
}

/// Switches between Real hardware mode (BLE NUS + real Keychain pairing) and embedded Virtual mode
/// (`ab-sim` running in-process over an in-memory channel with an ephemeral RAM key).
/// Real Keychain pairing is never modified or deleted when toggling Virtual mode.
#[tauri::command]
pub async fn link_set_mode(
    app: AppHandle,
    hub: State<'_, LinkState>,
    mode: String,
) -> Result<serde_json::Value, String> {
    let want_virtual = match mode.as_str() {
        "virtual" => true,
        "real" => false,
        _ => return Err("Modo inválido (usa 'real' o 'virtual').".into()),
    };
    let already_virtual = hub.virtual_mode.load(Ordering::SeqCst);
    if want_virtual == already_virtual {
        return Ok(status_payload(&hub));
    }

    if want_virtual {
        llog("mode: switching to embedded virtual ab-sim");
        hub.virtual_mode.store(true, Ordering::SeqCst);
        hub.virtual_dropped.store(false, Ordering::SeqCst);
        hub.reconnecting.store(false, Ordering::SeqCst);
        hub.fail_streak.store(0, Ordering::SeqCst);
        clear_error(&hub);

        // Disconnect any live BLE/TCP transport cleanly without firing a link_lost notification.
        let was_ble = matches!(hub.conn.lock().unwrap().as_ref(), Some(Conn::Ble(_)));
        hub.was_up.store(false, Ordering::SeqCst);
        *hub.conn.lock().unwrap() = None;
        if was_ble {
            if let Ok(h) = tauri_plugin_blec::get_handler() {
                let _ = h.disconnect().await;
            }
        }
        if let Some(st) = app.try_state::<crate::approve::ApproveState>() {
            crate::approve::on_link_lost(&app, &st);
        }

        // Preserve real Keychain pairing in memory and install an isolated ephemeral RAM pairing.
        let mut eph_key = [0u8; 32];
        let _ = getrandom::getrandom(&mut eph_key);
        {
            let mut l = hub.link.lock().unwrap();
            let real_p = l.pairing.clone();
            if let Ok(mut b) = hub.real_pairing_backup.lock() {
                *b = real_p;
            }
            l.disconnected();
            l.pairing = Some(Pairing {
                peer_id: crate::sim::SIM_DEV_ID.into(),
                peer_name: "AI Buddy (virtual)".into(),
                key: eph_key,
            });
        }

        let hub_out = Arc::clone(&hub);
        let app_out = app.clone();
        let app_snap = app.clone();
        let hub_drop = Arc::clone(&hub);
        let app_drop = app.clone();
        let tx = crate::sim::spawn_virtual_device(
            hub.mac_id_str.clone(),
            eph_key,
            Arc::clone(&hub.virtual_snap),
            move |line| {
                let hub_c = Arc::clone(&hub_out);
                let app_c = app_out.clone();
                tauri::async_runtime::spawn(async move {
                    if !hub_c.virtual_mode.load(Ordering::SeqCst)
                        || hub_c.virtual_dropped.load(Ordering::SeqCst)
                    {
                        return;
                    }
                    hub_c.link.lock().unwrap().feed(format!("{line}\n").as_bytes());
                    pump(&app_c, &hub_c);
                });
            },
            move |snap| {
                let _ = app_snap.emit("sim", snap);
            },
            move |dropped| {
                let hub_c = Arc::clone(&hub_drop);
                let app_c = app_drop.clone();
                tauri::async_runtime::spawn(async move {
                    if !hub_c.virtual_mode.load(Ordering::SeqCst) {
                        return;
                    }
                    hub_c.virtual_dropped.store(dropped, Ordering::SeqCst);
                    if dropped {
                        hub_c.was_up.store(false, Ordering::SeqCst);
                        hub_c.link.lock().unwrap().disconnected();
                        if let Some(st) = app_c.try_state::<crate::approve::ApproveState>() {
                            crate::approve::on_link_lost(&app_c, &st);
                        }
                        emit_status(&app_c, &hub_c);
                    } else {
                        hub_c.link.lock().unwrap().disconnected();
                        hub_c.link.lock().unwrap().mac_hello();
                        emit_status(&app_c, &hub_c);
                        pump(&app_c, &hub_c);
                    }
                });
            },
        );

        *hub.conn.lock().unwrap() = Some(Conn::Virtual(tx));
        on_connected(&app, &hub, "virtual");
        Ok(status_payload(&hub))
    } else {
        llog("mode: switching back to Real hardware mode");
        if let Some(Conn::Virtual(tx)) = hub.conn.lock().unwrap().take() {
            let _ = tx.send(crate::sim::SimCmd::Stop);
        }
        hub.virtual_mode.store(false, Ordering::SeqCst);
        hub.virtual_dropped.store(false, Ordering::SeqCst);
        hub.was_up.store(false, Ordering::SeqCst);
        hub.battery_pct.store(-1, Ordering::SeqCst);
        hub.battery_chg.store(false, Ordering::SeqCst);
        hub.fail_streak.store(0, Ordering::SeqCst);
        clear_error(&hub);

        if let Some(st) = app.try_state::<crate::approve::ApproveState>() {
            crate::approve::on_link_lost(&app, &st);
        }

        let restored = hub
            .real_pairing_backup
            .lock()
            .ok()
            .and_then(|g| g.clone())
            .or_else(load_pairing);
        let has_real = restored.is_some();
        {
            let mut l = hub.link.lock().unwrap();
            l.disconnected();
            l.peer_fw.clear();
            l.pairing = restored;
        }
        let manual = hub.manual_disconnect.load(Ordering::SeqCst);
        hub.reconnecting.store(has_real && !manual, Ordering::SeqCst);
        emit_status(&app, &hub);
        Ok(status_payload(&hub))
    }
}

/// Sends a virtual device tap (Allow) or turn-back+tap (Deny) ONLY when embedded Virtual mode is active.
/// Strictly rejects calls in Real mode so allowing real hardware prompts remains physical-tap-only.
#[tauri::command]
pub fn sim_answer(hub: State<'_, LinkState>, allow: bool) -> Result<(), String> {
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        return Err("Solo disponible en modo Virtual (ab-sim). En modo Real solo el toque físico en el AI Buddy responde.".into());
    }
    let g = hub.conn.lock().unwrap();
    let Some(Conn::Virtual(tx)) = g.as_ref() else {
        return Err("El simulador embebido no está conectado.".into());
    };
    tx.send(crate::sim::SimCmd::Answer(allow))
        .map_err(|_| "No pude enviar la acción al simulador embebido.".to_string())
}

#[tauri::command]
pub fn sim_set_battery(hub: State<'_, LinkState>, pct: u8, charging: bool) -> Result<(), String> {
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        return Err("Cambia al modo Virtual (ab-sim) para simular batería.".into());
    }
    let g = hub.conn.lock().unwrap();
    let Some(Conn::Virtual(tx)) = g.as_ref() else {
        return Err("El simulador embebido no está conectado.".into());
    };
    tx.send(crate::sim::SimCmd::SetBattery(pct.min(100), charging))
        .map_err(|_| "No pude actualizar la batería simulada.".to_string())
}

#[tauri::command]
pub fn sim_toggle_drop(hub: State<'_, LinkState>) -> Result<bool, String> {
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        return Err("Cambia al modo Virtual (ab-sim) para simular desconexión.".into());
    }
    let currently_dropped = hub.virtual_dropped.load(Ordering::SeqCst);
    let next_drop = !currently_dropped;
    let g = hub.conn.lock().unwrap();
    let Some(Conn::Virtual(tx)) = g.as_ref() else {
        return Err("El simulador embebido no está conectado.".into());
    };
    let cmd = if next_drop {
        crate::sim::SimCmd::DisconnectLink
    } else {
        crate::sim::SimCmd::ReconnectLink
    };
    tx.send(cmd)
        .map_err(|_| "No pude cambiar el estado de enlace del simulador.".to_string())?;
    Ok(next_drop)
}

#[tauri::command]
pub fn sim_dial(hub: State<'_, LinkState>, kind: String, value: u8) -> Result<(), String> {
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        return Err("Cambia al modo Virtual (ab-sim) para probar el dial virtual.".into());
    }
    if kind != "bright" && kind != "vol" {
        return Err("Tipo de dial inválido (usa 'bright' o 'vol').".into());
    }
    let g = hub.conn.lock().unwrap();
    let Some(Conn::Virtual(tx)) = g.as_ref() else {
        return Err("El simulador embebido no está conectado.".into());
    };
    tx.send(crate::sim::SimCmd::Dial(kind, value.min(100)))
        .map_err(|_| "No pude enviar el dial al simulador embebido.".to_string())
}

#[tauri::command]
pub fn sim_set_mute(hub: State<'_, LinkState>, muted: bool) -> Result<(), String> {
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        return Err("Cambia al modo Virtual (ab-sim) para probar silencio virtual.".into());
    }
    let g = hub.conn.lock().unwrap();
    let Some(Conn::Virtual(tx)) = g.as_ref() else {
        return Err("El simulador embebido no está conectado.".into());
    };
    tx.send(crate::sim::SimCmd::SetMute(muted))
        .map_err(|_| "No pude enviar silencio al simulador embebido.".to_string())
}

#[tauri::command]
pub fn lan_status(hub: State<'_, LinkState>) -> crate::lan::LanStatus {
    let ip = crate::lan::detect_lan_ip();
    let enabled = hub.lan_enabled.load(Ordering::SeqCst);
    let listening = hub.lan_listening.load(Ordering::SeqCst);
    crate::lan::LanStatus {
        enabled,
        listening,
        port: crate::lan::LAN_WS_PORT,
        url: format!("ws://{ip}:{}", crate::lan::LAN_WS_PORT),
        local_ip: ip,
    }
}

#[tauri::command]
pub fn lan_set_enabled(hub: State<'_, LinkState>, enabled: bool) -> crate::lan::LanStatus {
    hub.lan_enabled.store(enabled, Ordering::SeqCst);
    if !enabled {
        let mut g = hub.conn.lock().unwrap();
        if matches!(g.as_ref(), Some(Conn::Lan(_))) {
            *g = None;
        }
    }
    lan_status(hub)
}

#[tauri::command]
pub fn link_connect_sim(app: AppHandle, hub: State<LinkState>, port: u16) -> Result<(), String> {
    llog("connect sim: 127.0.0.1");
    hub.manual_disconnect.store(false, Ordering::SeqCst);
    hub.auto_mode.store(false, Ordering::SeqCst);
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
    name.starts_with("AI Buddy") && !name.contains("Mando") && !name.contains("Control") && !name.contains("Remote")
}

/// Connects to the puck over BLE Nordic UART: first any already-connected "AI Buddy",
/// then a scan. In `auto` mode (supervisor reconnect), it runs quietly (log only) without emitting
/// pairing checklist steps or UI error banners.
pub async fn connect_ble(app: AppHandle, hub: Arc<LinkHub>, auto: bool) -> Result<String, String> {
    if hub.connecting.compare_exchange(false, true, Ordering::SeqCst, Ordering::SeqCst).is_err() {
        return Err("Ya hay una conexión BLE en curso".into());
    }
    let _guard = ConnectingGuard(Arc::clone(&hub));

    if auto {
        if hub.conn.lock().unwrap().is_some() || hub.manual_disconnect.load(Ordering::SeqCst) {
            return Ok("skip".into());
        }
        llog("auto-reconnect: scanning for AI Buddy");
    } else {
        llog("=== Conectar BLE pressed ===");
        hub.manual_disconnect.store(false, Ordering::SeqCst);
        hub.needs_repair_sent.store(false, Ordering::SeqCst);
        hub.reconnecting.store(false, Ordering::SeqCst);
        hub.fail_streak.store(0, Ordering::SeqCst);
        clear_error(&hub);
    }

    hub.auto_mode.store(auto, Ordering::SeqCst);
    hub.epoch.fetch_add(1, Ordering::SeqCst);
    hub.phase.store(0, Ordering::SeqCst);
    hub.enc.store(false, Ordering::SeqCst);

    let h = tauri_plugin_blec::get_handler().map_err(|e| {
        set_error(&hub, "bt_unavailable", "Bluetooth no está disponible en este Mac. Actívalo en Ajustes del Sistema.");
        emit_status(&app, &hub);
        if auto {
            llog(&format!("auto-reconnect: Bluetooth unavailable: {e}"));
        } else {
            fail(&app, &format!("Bluetooth no disponible: {e}"));
        }
        e.to_string()
    })?;

    if !auto && matches!(hub.conn.lock().unwrap().as_ref(), Some(Conn::Ble(_))) {
        llog("already connected: dropping the old BLE link first");
        *hub.conn.lock().unwrap() = None;
        let _ = h.disconnect().await;
        tokio::time::sleep(Duration::from_millis(500)).await;
    }

    if !auto {
        step(&app, "scan", "doing", "Buscando el AI Buddy por Bluetooth");
    }
    let mut found: Option<String> = h
        .connected_devices()
        .await
        .into_iter()
        .find(|d| is_hub_puck(&d.name))
        .map(|d| d.address);
    if found.is_some() {
        llog("scan: an AI Buddy is already connected to this Mac");
    } else {
        let scan_ms = if auto { 4500 } else { 6000 };
        let (tx, mut rx) = tokio::sync::mpsc::channel(16);
        h.discover(Some(tx), scan_ms, ScanFilter::AnyService(vec![OMI_SVC, NUS_SVC]), false)
            .await
            .map_err(|e| {
                if auto {
                    llog(&format!("auto-reconnect: scan failed: {e}"));
                } else {
                    fail(&app, &format!("No pude escanear Bluetooth: {e}"));
                }
                e.to_string()
            })?;
        let deadline = Instant::now() + Duration::from_millis(scan_ms + 1000);
        let mut seen = 0usize;
        while found.is_none() && Instant::now() < deadline {
            if auto && hub.manual_disconnect.load(Ordering::SeqCst) {
                let _ = h.stop_scan().await;
                return Err("cancelled".into());
            }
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
        if !auto {
            step(&app, "scan", "fail", m);
            fail(&app, m);
        }
        return Err(m.into());
    };
    if auto && hub.manual_disconnect.load(Ordering::SeqCst) {
        return Err("cancelled".into());
    }
    if !auto {
        step(&app, "scan", "ok", "AI Buddy encontrado");
        step(&app, "connect", "doing", "Conectando por BLE");
    }
    let hub_d = Arc::clone(&hub);
    let app_d = app.clone();
    if let Err(e) = h
        .connect(&addr, tauri_plugin_blec::OnDisconnectHandler::from_sync(move || on_lost(&app_d, &hub_d)), false)
        .await
    {
        let m = format!("No pude conectar con el aparato: {e}");
        if auto {
            llog(&format!("auto-reconnect: connect failed: {e}"));
        } else {
            step(&app, "connect", "fail", &m);
            fail(&app, &m);
        }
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
        if auto {
            llog(&format!("auto-reconnect: NUS subscribe failed: {e}"));
        } else {
            step(&app, "connect", "fail", &m);
            fail(&app, &m);
        }
        let _ = h.disconnect().await;
        return Err(m);
    }
    *hub.conn.lock().unwrap() = Some(Conn::Ble(addr.clone()));
    if !auto {
        step(&app, "connect", "ok", "Conectado por BLE y suscrito al canal del aparato");
    } else {
        llog("auto-reconnect: BLE connected and subscribed to NUS");
    }
    let _ = app.emit("link", json!({"kind": "conn", "on": true, "via": "ble"}));
    emit_status(&app, &hub);
    let (app2, hub2) = (app.clone(), Arc::clone(&hub));
    tauri::async_runtime::spawn(async move { secure_and_pair(app2, hub2, addr, auto).await });
    Ok("AI Buddy".into())
}

#[tauri::command]
pub async fn link_connect_ble(app: AppHandle, hub: State<'_, LinkState>) -> Result<String, String> {
    connect_ble(app, Arc::clone(&hub), false).await
}

/// Waits for macOS to bond (PIN typed by the user, or instant reuse of an existing bond),
/// then starts the session or the pairing.
async fn secure_and_pair(app: AppHandle, hub: Arc<LinkHub>, addr: String, auto: bool) {
    let epoch = hub.epoch.load(Ordering::SeqCst);
    if !auto {
        step(&app, "encrypt", "doing", "macOS va a pedir un PIN de 6 dígitos: es el que muestra el AI Buddy en su pantalla. Escríbelo en el diálogo de macOS.");
        let _ = app.emit("link", json!({"kind": "need_pin"}));
    }
    let Ok(h) = tauri_plugin_blec::get_handler() else { return };
    let deadline = Instant::now() + Duration::from_secs(if auto { 20 } else { 110 });
    let probe_timeout = Duration::from_secs(if auto { 6 } else { 10 });
    let mut last = String::new();
    let mut tries = 0u32;
    loop {
        if hub.epoch.load(Ordering::SeqCst) != epoch || hub.conn.lock().unwrap().is_none() {
            llog("encrypt: link gone before encryption completed");
            return;   // on_lost already handled it
        }
        tries += 1;
        match tokio::time::timeout(probe_timeout, h.send_data_to(&addr, NUS_RX, Some(NUS_SVC), b"\n", WriteType::WithResponse)).await {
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
                    llog("encrypt: probe write still pending (waiting for bond/PIN)");
                }
            }
        }
        if Instant::now() > deadline {
            if auto {
                llog("auto-reconnect: probe write not accepted within 20 s; disconnecting and notifying needs_repair");
                hub.enc.store(true, Ordering::SeqCst); // suppress manual error banner
                set_error(
                    &hub,
                    "needs_repair",
                    "macOS ya no tiene el vínculo Bluetooth con el aparato. Vuelve a emparejar desde Ajustes > Avanzado.",
                );
                let _ = h.disconnect().await;
                if hub.conn.lock().unwrap().is_some() {
                    on_lost(&app, &hub);
                } else {
                    emit_status(&app, &hub);
                }
                if !hub.needs_repair_sent.swap(true, Ordering::SeqCst) {
                    crate::notify::needs_repair(&app);
                }
            } else {
                let m = "No se completó el PIN de Bluetooth en 2 minutos. Pulsa Conectar BLE y escribe el PIN del aparato en el diálogo de macOS.";
                step(&app, "encrypt", "fail", m);
                fail(&app, m);
                let _ = h.disconnect().await;
            }
            return;
        }
        tokio::time::sleep(Duration::from_secs(1)).await;
    }
    hub.enc.store(true, Ordering::SeqCst);
    hub.needs_repair_sent.store(false, Ordering::SeqCst);
    if !auto {
        step(&app, "encrypt", "ok", "Enlace cifrado con el aparato (PIN aceptado)");
    }
    on_connected(&app, &hub, "ble");
    let paired = hub.link.lock().unwrap().pairing.is_some();
    if !paired {
        if !auto {
            start_pairing(&app, &hub);
        }
    } else if !auto {
        step(&app, "pair", "ok", "Este Mac ya está emparejado: abriendo sesión");
    }
}

/// Starts the background auto-reconnect supervisor: if a pairing exists, there is no active connection
/// and the user did not manually disconnect, quietly scans and reconnects every 5 s with backoff to 30 s.
pub fn start_supervisor(app: AppHandle, hub: Arc<LinkHub>, stopping: Arc<AtomicBool>) {
    // Authenticated LAN WebSocket listener (#23): accepts device Wi-Fi WS connections when not in Virtual mode.
    let lan_hub = Arc::clone(&hub);
    let lan_app = app.clone();
    crate::lan::spawn_lan_ws_listener(
        crate::lan::LAN_WS_PORT,
        Arc::clone(&hub.lan_enabled),
        Arc::clone(&hub.lan_listening),
        Arc::clone(&stopping),
        move |mut stream| {
            if lan_hub.virtual_mode.load(Ordering::SeqCst) {
                return;
            }
            let Ok(writer) = stream.try_clone() else { return };
            *lan_hub.conn.lock().unwrap() = Some(Conn::Lan(writer));
            on_connected(&lan_app, &lan_hub, "lan");
            loop {
                match crate::lan::read_ws_frame(&mut stream) {
                    Ok(Some(text)) => {
                        for line in text.lines() {
                            if !line.trim().is_empty() {
                                lan_hub.link.lock().unwrap().feed(format!("{line}\n").as_bytes());
                                pump(&lan_app, &lan_hub);
                            }
                        }
                    }
                    _ => break,
                }
            }
            on_lost(&lan_app, &lan_hub);
        },
    );

    tauri::async_runtime::spawn(async move {
        tokio::time::sleep(Duration::from_secs(2)).await;
        let mut backoff: u64 = 5;
        let mut saw_up = false;
        while !stopping.load(Ordering::SeqCst) {
            if hub.virtual_mode.load(Ordering::SeqCst) {
                tokio::time::sleep(Duration::from_secs(1)).await;
                continue;
            }
            let (paired, connected, up, manual, busy) = {
                let l = hub.link.lock().unwrap();
                (
                    l.pairing.is_some(),
                    hub.conn.lock().unwrap().is_some(),
                    l.session_up(),
                    hub.manual_disconnect.load(Ordering::SeqCst),
                    hub.connecting.load(Ordering::SeqCst),
                )
            };
            if up {
                saw_up = true;
                backoff = 5;
                if hub.reconnecting.swap(false, Ordering::SeqCst) {
                    emit_status(&app, &hub);
                }
                tokio::time::sleep(Duration::from_secs(2)).await;
                continue;
            }
            if !paired || manual {
                saw_up = false;
                backoff = 5;
                if hub.reconnecting.swap(false, Ordering::SeqCst) {
                    emit_status(&app, &hub);
                }
                tokio::time::sleep(Duration::from_secs(2)).await;
                continue;
            }
            if connected || busy {
                tokio::time::sleep(Duration::from_secs(2)).await;
                continue;
            }
            if saw_up {
                saw_up = false;
                backoff = 5;
            }
            if !hub.reconnecting.swap(true, Ordering::SeqCst) {
                emit_status(&app, &hub);
            }
            match connect_ble(app.clone(), Arc::clone(&hub), true).await {
                Ok(_) => {
                    // Let secure_and_pair + hello/auth finish before the next check.
                    tokio::time::sleep(Duration::from_secs(5)).await;
                }
                Err(_) => {
                    let prev = hub.fail_streak.fetch_add(1, Ordering::SeqCst);
                    if prev + 1 == FAR_AFTER_FAILS {
                        emit_status(&app, &hub);
                    }
                    let wait = backoff;
                    backoff = (backoff * 2).min(30);
                    let deadline = Instant::now() + Duration::from_secs(wait);
                    while Instant::now() < deadline && !stopping.load(Ordering::SeqCst) {
                        if hub.conn.lock().unwrap().is_some()
                            || hub.manual_disconnect.load(Ordering::SeqCst)
                            || hub.fail_streak.load(Ordering::SeqCst) == 0
                        {
                            break;
                        }
                        tokio::time::sleep(Duration::from_secs(1)).await;
                    }
                }
            }
        }
    });
}

#[tauri::command]
pub async fn link_disconnect(app: AppHandle, hub: State<'_, LinkState>) -> Result<(), String> {
    llog("Desconectar pressed");
    hub.manual_disconnect.store(true, Ordering::SeqCst);
    hub.reconnecting.store(false, Ordering::SeqCst);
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

/// Triggers an immediate silent reconnect attempt without opening pairing steps.
#[tauri::command]
pub async fn link_reconnect_now(app: AppHandle, hub: State<'_, LinkState>) -> Result<(), String> {
    llog("Buscar ahora pressed: resetting backoff and trying quiet reconnect");
    hub.manual_disconnect.store(false, Ordering::SeqCst);
    hub.needs_repair_sent.store(false, Ordering::SeqCst);
    hub.fail_streak.store(0, Ordering::SeqCst);
    clear_error(&hub);
    hub.reconnecting.store(true, Ordering::SeqCst);
    emit_status(&app, &hub);
    let hub_clone = Arc::clone(&hub);
    let app_clone = app.clone();
    tauri::async_runtime::spawn(async move {
        if connect_ble(app_clone.clone(), Arc::clone(&hub_clone), true).await.is_err() {
            hub_clone.fail_streak.fetch_add(1, Ordering::SeqCst);
            emit_status(&app_clone, &hub_clone);
        }
    });
    Ok(())
}

#[tauri::command]
pub fn link_unpair(app: AppHandle, hub: State<LinkState>) {
    llog("Olvidar pressed: Keychain pairing removed");
    hub.reconnecting.store(false, Ordering::SeqCst);
    hub.needs_repair_sent.store(false, Ordering::SeqCst);
    hub.fail_streak.store(0, Ordering::SeqCst);
    hub.sas_attempts_left.store(3, Ordering::SeqCst);
    clear_error(&hub);
    if let Ok(mut b) = hub.real_pairing_backup.lock() {
        *b = None;
    }
    if !hub.virtual_mode.load(Ordering::SeqCst) {
        hub.link.lock().unwrap().unpair();
    }
    save_pairing(&None);
    let _ = app.emit("link", json!({"kind": "pairing", "paired": false}));
    emit_status(&app, &hub);
}

/// Control: asks the device to send one HID/IR action to the selected target device (the device holds the target link).
#[tauri::command]
pub fn link_send_remote(app: AppHandle, hub: State<LinkState>, key: String, target: Option<String>) -> Result<(), String> {
    const KEYS: [&str; 13] = ["up", "down", "left", "right", "ok", "back", "home", "menu", "vol_up", "vol_down", "mute", "play_pause", "power"];
    if !KEYS.contains(&key.as_str()) {
        return Err("tecla desconocida".into());
    }
    let clean_target = target.filter(|t| !t.is_empty() && t.len() <= 24 && t.chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-'));
    if let Ok(mut rk) = hub.last_remote_key.lock() {
        *rk = key.clone();
    }
    if let Ok(mut rt) = hub.last_remote_target.lock() {
        *rt = clean_target.clone().unwrap_or_else(|| "hy300".into());
    }
    if clean_target.as_deref() == Some("mac_media") {
        let _ = crate::mac_controls::send_media_key_for_remote(&key);
        if session_is_up(&hub) {
            let _ = hub.link.lock().unwrap().send("rc", &[("k", &key), ("t", "mac_media")]);
            pump(&app, &hub);
        }
        emit_status(&app, &hub);
        return Ok(());
    }
    if let Some(ref tid) = clean_target {
        hub.link.lock().unwrap().send("rc", &[("k", &key), ("t", tid)]).map_err(|e| e.to_string())?;
    } else {
        hub.link.lock().unwrap().send("rc", &[("k", &key)]).map_err(|e| e.to_string())?;
    }
    emit_status(&app, &hub);
    pump(&app, &hub);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn fw_compatibility_check() {
        assert_eq!(fw_compatible(""), None);
        assert_eq!(fw_compatible("0.6.2-a"), Some(true));
        assert_eq!(fw_compatible("0.6.2-b"), Some(true));
        assert_eq!(fw_compatible("0.6.2"), Some(true));
        assert_eq!(fw_compatible("0.6.3-a"), Some(true));
        assert_eq!(fw_compatible("0.7.0"), Some(true));
        assert_eq!(fw_compatible("0.6.1-b"), Some(false));
        assert_eq!(fw_compatible("0.5.0"), Some(false));
    }

    #[test]
    fn explicit_state_transitions() {
        assert_eq!(compute_state(false, false, false, false, false, false, 0, false), "unpaired");
        assert_eq!(compute_state(true, true, true, false, false, false, 0, false), "connected");
        assert_eq!(compute_state(true, false, false, false, true, false, 0, true), "error");
        assert_eq!(compute_state(true, false, false, false, false, true, 0, false), "disconnected");
        assert_eq!(compute_state(true, false, false, false, true, false, 3, false), "far");
        assert_eq!(compute_state(true, false, false, true, true, false, 1, false), "searching");
        assert_eq!(compute_state(true, false, false, false, true, false, 1, false), "reconnecting");
    }
}
