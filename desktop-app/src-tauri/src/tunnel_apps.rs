//! Tunnel Apps Engine (Phase 5 · #30, #53, #84, #33, #32, #54, #85 · 0.9.0).
//! Host-side engines for Terminal (32x16 grid), Reader (clean pagination), Chat/Beeper drafts,
//! and Home Automation.
//! PHYSICAL SAFETY RULE: External side-effect actions (sending a Beeper/Chat message, unlocking
//! a Home Automation lock, or publishing to Notion) MUST wait for an authenticated `answer ok=1`
//! physically tapped on the AI Buddy; Mac UI can only queue/cancel them.
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PendingPhysicalAction {
    pub ask_id: String,
    pub kind: String,   // "chat_send" | "home_sensitive" | "notion_publish"
    pub target: String,
    pub summary: String,
    pub status: String, // "waiting_device" | "approved" | "denied" | "cancelled"
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct HomeDevice {
    pub id: String,
    pub name: String,
    pub sensitive: bool,
    pub on: bool,
}

#[derive(Clone, Debug, Serialize)]
pub struct TunnelAppsSnapshot {
    pub terminal_lines: Vec<String>,
    pub reader_title: String,
    pub reader_pages: Vec<String>,
    pub reader_page_idx: usize,
    pub home_devices: Vec<HomeDevice>,
    pub actions: Vec<PendingPhysicalAction>,
}

pub struct TunnelAppsHub {
    seq: AtomicU64,
    terminal_lines: Mutex<Vec<String>>,
    reader_title: Mutex<String>,
    reader_pages: Mutex<Vec<String>>,
    reader_page_idx: Mutex<usize>,
    home_devices: Mutex<Vec<HomeDevice>>,
    actions: Mutex<Vec<PendingPhysicalAction>>,
    pending_home_toggle: Mutex<HashMap<String, String>>, // ask_id -> home_device_id
}

pub type TunnelAppsState = Arc<TunnelAppsHub>;

pub fn new_state() -> TunnelAppsState {
    Arc::new(TunnelAppsHub {
        seq: AtomicU64::new(1),
        terminal_lines: Mutex::new(vec![
            "AI Buddy Terminal 32x16 listo".into(),
            "Usa un comando seguro para vista".into(),
        ]),
        reader_title: Mutex::new("Nota de ejemplo".into()),
        reader_pages: Mutex::new(paginate_reader(
            "El modo Lector envía texto limpio paginado al aparato con máximo una imagen de 466 px.",
            120,
        )),
        reader_page_idx: Mutex::new(0),
        home_devices: Mutex::new(vec![
            HomeDevice { id: "desk_lamp".into(), name: "Luz escritorio".into(), sensitive: false, on: true },
            HomeDevice { id: "studio_ac".into(), name: "Clima estudio".into(), sensitive: false, on: false },
            HomeDevice { id: "front_lock".into(), name: "Cerradura puerta".into(), sensitive: true, on: true },
        ]),
        actions: Mutex::new(Vec::new()),
        pending_home_toggle: Mutex::new(HashMap::new()),
    })
}

/// Formats arbitrary command output into a bounded 32-column x 16-row screen grid.
pub fn format_terminal_grid(raw: &str) -> Vec<String> {
    let mut lines = Vec::new();
    for line in raw.lines() {
        let mut cur = String::new();
        for ch in line.chars() {
            if ch.is_control() {
                continue;
            }
            cur.push(ch);
            if cur.chars().count() >= 32 {
                lines.push(std::mem::take(&mut cur));
                if lines.len() >= 16 {
                    return lines;
                }
            }
        }
        if !cur.is_empty() || lines.is_empty() {
            lines.push(cur);
            if lines.len() >= 16 {
                return lines;
            }
        }
    }
    if lines.is_empty() {
        lines.push("(sin salida)".into());
    }
    lines
}

/// Cleanly paginates text for the round display without splitting words unnecessarily.
pub fn paginate_reader(text: &str, max_chars: usize) -> Vec<String> {
    let cap = max_chars.max(40);
    let mut pages = Vec::new();
    let mut cur = String::new();
    for word in text.split_whitespace() {
        let extra = if cur.is_empty() { word.len() } else { word.len() + 1 };
        if !cur.is_empty() && cur.len() + extra > cap {
            pages.push(std::mem::take(&mut cur));
        }
        if !cur.is_empty() {
            cur.push(' ');
        }
        cur.push_str(word);
    }
    if !cur.is_empty() {
        pages.push(cur);
    }
    if pages.is_empty() {
        pages.push("(texto vacío)".into());
    }
    pages
}

pub fn snapshot(hub: &TunnelAppsHub) -> TunnelAppsSnapshot {
    TunnelAppsSnapshot {
        terminal_lines: hub.terminal_lines.lock().unwrap().clone(),
        reader_title: hub.reader_title.lock().unwrap().clone(),
        reader_pages: hub.reader_pages.lock().unwrap().clone(),
        reader_page_idx: *hub.reader_page_idx.lock().unwrap(),
        home_devices: hub.home_devices.lock().unwrap().clone(),
        actions: hub.actions.lock().unwrap().clone(),
    }
}

fn next_ask_id(hub: &TunnelAppsHub) -> String {
    let n = hub.seq.fetch_add(1, Ordering::SeqCst);
    format!("ta{n:03}")
}

/// Processes a physically signed `@answer id=... ok=1|0` from the device.
/// Only this function can approve a sensitive Tunnel App action.
pub fn on_physical_answer(app: &AppHandle, hub: &TunnelAppsHub, ask_id: &str, ok: bool) -> bool {
    let mut matched = false;
    {
        let mut list = hub.actions.lock().unwrap();
        if let Some(act) = list.iter_mut().find(|a| a.ask_id == ask_id && a.status == "waiting_device") {
            act.status = if ok { "approved".into() } else { "denied".into() };
            matched = true;
        }
    }
    if matched && ok {
        if let Some(dev_id) = hub.pending_home_toggle.lock().unwrap().remove(ask_id) {
            let mut devs = hub.home_devices.lock().unwrap();
            if let Some(d) = devs.iter_mut().find(|x| x.id == dev_id) {
                d.on = !d.on;
            }
        }
    } else if matched {
        hub.pending_home_toggle.lock().unwrap().remove(ask_id);
    }
    if matched {
        let _ = app.emit("tunnel_apps", snapshot(hub));
    }
    matched
}

#[tauri::command]
pub fn tunnel_apps_get(st: State<'_, TunnelAppsState>) -> TunnelAppsSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn tunnel_terminal_run(app: AppHandle, st: State<'_, TunnelAppsState>, preset: String) -> Result<TunnelAppsSnapshot, String> {
    let (bin, args): (&str, &[&str]) = match preset.as_str() {
        "date" => ("/bin/date", &[]),
        "uptime" => ("/usr/bin/uptime", &[]),
        "uname" => ("/usr/bin/uname", &["-smr"]),
        _ => return Err("Comando fuera de la lista segura de vista previa.".into()),
    };
    let out = Command::new(bin)
        .args(args)
        .stderr(Stdio::null())
        .output()
        .map_err(|e| e.to_string())?;
    let text = String::from_utf8_lossy(&out.stdout);
    *st.terminal_lines.lock().unwrap() = format_terminal_grid(&text);
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_reader_load(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    title: String,
    body: String,
) -> TunnelAppsSnapshot {
    *st.reader_title.lock().unwrap() = if title.trim().is_empty() { "Lectura".into() } else { title.trim().chars().take(48).collect() };
    *st.reader_pages.lock().unwrap() = paginate_reader(&body, 120);
    *st.reader_page_idx.lock().unwrap() = 0;
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    snap
}

#[tauri::command]
pub fn tunnel_chat_queue_draft(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    recipient: String,
    message: String,
) -> Result<TunnelAppsSnapshot, String> {
    if recipient.trim().is_empty() || message.trim().is_empty() {
        return Err("Escribe destinatario y mensaje antes de pedir confirmación física.".into());
    }
    if !crate::link::session_is_up(&link) {
        return Err("Conecta el AI Buddy (o modo Virtual) para confirmar el envío físicamente.".into());
    }
    let ask_id = next_ask_id(&st);
    let summary: String = format!("{}: {}", recipient.trim(), message.trim()).chars().take(64).collect();
    crate::link::send_msg(
        &app,
        &link,
        "ask",
        &[
            ("id", &ask_id),
            ("kind", "approve"),
            ("a", "Beeper"),
            ("title", &format!("Enviar a {}", recipient.trim().chars().take(24).collect::<String>())),
            ("body", &message.trim().chars().take(48).collect::<String>()),
        ],
    )?;
    {
        let mut list = st.actions.lock().unwrap();
        list.insert(
            0,
            PendingPhysicalAction {
                ask_id,
                kind: "chat_send".into(),
                target: recipient.trim().to_string(),
                summary,
                status: "waiting_device".into(),
            },
        );
        list.truncate(12);
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_home_toggle(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    device_id: String,
) -> Result<TunnelAppsSnapshot, String> {
    let (found, sensitive, name) = {
        let mut devs = st.home_devices.lock().unwrap();
        if let Some(d) = devs.iter_mut().find(|x| x.id == device_id) {
            if !d.sensitive {
                d.on = !d.on;
                (true, false, d.name.clone())
            } else {
                (true, true, d.name.clone())
            }
        } else {
            (false, false, String::new())
        }
    };
    if !found {
        return Err("Dispositivo de Home Automation desconocido.".into());
    }
    if sensitive {
        if !crate::link::session_is_up(&link) {
            return Err("Las acciones sensibles (cerradura) requieren confirmación física en el AI Buddy.".into());
        }
        let ask_id = next_ask_id(&st);
        crate::link::send_msg(
            &app,
            &link,
            "ask",
            &[
                ("id", &ask_id),
                ("kind", "approve"),
                ("a", "Home"),
                ("title", &format!("Cambiar {name}")),
                ("body", "Acción sensible · requiere toque físico"),
            ],
        )?;
        st.pending_home_toggle.lock().unwrap().insert(ask_id.clone(), device_id);
        let mut list = st.actions.lock().unwrap();
        list.insert(
            0,
            PendingPhysicalAction {
                ask_id,
                kind: "home_sensitive".into(),
                target: name.clone(),
                summary: format!("Confirmación física para {name}"),
                status: "waiting_device".into(),
            },
        );
        list.truncate(12);
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    Ok(snap)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn terminal_grid_caps_at_32x16_and_reader_paginates() {
        let long_line = "a".repeat(80);
        let grid = format_terminal_grid(&long_line);
        assert!(grid.len() <= 16);
        assert!(grid.iter().all(|l| l.chars().count() <= 32));

        let pages = paginate_reader("uno dos tres cuatro cinco seis siete ocho nueve diez once doce", 20);
        assert!(pages.len() >= 2);
    }
}
