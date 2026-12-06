//! Notification policy (shared core, 0.4.0). Decides when to tell the user something; delivery goes through
//! tauri-plugin-notification, which also exists on Android and iOS, so the policy and preferences port unchanged.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Manager, State};
use tauri_plugin_notification::NotificationExt;

static LOW_SENT: AtomicBool = AtomicBool::new(false);
pub const LOW_BATTERY: i32 = 20;

fn default_true() -> bool {
    true
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct NotifyPrefs {
    #[serde(default = "default_true")]
    pub approval_pending: bool,
    #[serde(default = "default_true")]
    pub link_lost: bool,
    #[serde(default = "default_true")]
    pub low_battery: bool,
    #[serde(default = "default_true")]
    pub needs_repair: bool,
}

impl Default for NotifyPrefs {
    fn default() -> Self {
        Self {
            approval_pending: true,
            link_lost: true,
            low_battery: true,
            needs_repair: true,
        }
    }
}

pub type NotifyState = Arc<Mutex<NotifyPrefs>>;

fn prefs_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("notify-prefs.json")
}

fn load_prefs_from(path: &Path) -> NotifyPrefs {
    let Ok(raw) = fs::read_to_string(path) else {
        return NotifyPrefs::default();
    };
    serde_json::from_str(&raw).unwrap_or_default()
}

fn save_prefs_to(path: &Path, prefs: &NotifyPrefs) -> Result<(), String> {
    if let Some(dir) = path.parent() {
        fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    }
    let body = serde_json::to_string_pretty(prefs).map_err(|e| e.to_string())?;
    fs::write(path, format!("{body}\n")).map_err(|e| e.to_string())
}

pub fn new_state() -> NotifyState {
    Arc::new(Mutex::new(load_prefs_from(&prefs_path())))
}

fn current_prefs(app: &AppHandle) -> NotifyPrefs {
    app.try_state::<NotifyState>()
        .and_then(|st| st.lock().ok().map(|g| g.clone()))
        .unwrap_or_default()
}

pub fn send(app: &AppHandle, title: &str, body: &str) {
    crate::link::llog(&format!("notify: {title}"));
    let _ = app.notification().builder().title(title).body(body).show();
}

pub fn approval_pending(app: &AppHandle, what: &str) {
    if !current_prefs(app).approval_pending {
        return;
    }
    send(
        app,
        "Claude Code pide permiso",
        &format!("{what} · toca el AI Buddy para permitir, o gira atrás para denegar"),
    );
}

pub fn link_lost(app: &AppHandle) {
    if !current_prefs(app).link_lost {
        return;
    }
    send(
        app,
        "AI Buddy desconectado",
        "Se perdió el enlace con el aparato. Reconectando sola en cuanto vuelva a estar cerca.",
    );
}

pub fn needs_repair(app: &AppHandle) {
    if !current_prefs(app).needs_repair {
        return;
    }
    send(
        app,
        "AI Buddy: vuelve a emparejar",
        "macOS ya no tiene el enlace Bluetooth con el aparato. Abre AI Buddy en Ajustes > Avanzado para volver a emparejar.",
    );
}

/// Battery report from the device: notifies once when it drops to LOW_BATTERY or less (not charging), re-arms above +5.
pub fn battery(app: &AppHandle, pct: i32, charging: bool) {
    if pct < 0 {
        return;
    }
    if charging || pct > LOW_BATTERY + 5 {
        LOW_SENT.store(false, Ordering::SeqCst);
    } else if pct <= LOW_BATTERY && !LOW_SENT.swap(true, Ordering::SeqCst) {
        if current_prefs(app).low_battery {
            send(app, "AI Buddy con batería baja", &format!("Queda {pct} %. Conéctalo a USB-C."));
        }
    }
}

#[tauri::command]
pub fn notify_prefs_get(state: State<'_, NotifyState>) -> NotifyPrefs {
    state.lock().map(|g| g.clone()).unwrap_or_default()
}

#[tauri::command]
pub fn notify_prefs_set(state: State<'_, NotifyState>, prefs: NotifyPrefs) -> Result<NotifyPrefs, String> {
    save_prefs_to(&prefs_path(), &prefs)?;
    if let Ok(mut g) = state.lock() {
        *g = prefs.clone();
    }
    Ok(prefs)
}

#[tauri::command]
pub fn notify_test(app: AppHandle) -> Result<(), String> {
    send(&app, "AI Buddy", "Las notificaciones del sistema están activas.");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn defaults_are_all_enabled_and_partial_json_fills_missing_fields() {
        let def = NotifyPrefs::default();
        assert!(def.approval_pending && def.link_lost && def.low_battery && def.needs_repair);

        let partial: NotifyPrefs = serde_json::from_str(r#"{"link_lost": false}"#).unwrap();
        assert!(partial.approval_pending);
        assert!(!partial.link_lost);
        assert!(partial.low_battery);
        assert!(partial.needs_repair);
    }

    #[test]
    fn prefs_round_trip_to_disk() {
        let dir = std::env::temp_dir().join(format!("aibuddy-notify-test-{}", std::process::id()));
        let file = dir.join("notify-prefs.json");
        let want = NotifyPrefs {
            approval_pending: true,
            link_lost: false,
            low_battery: true,
            needs_repair: false,
        };
        save_prefs_to(&file, &want).expect("save prefs");
        let got = load_prefs_from(&file);
        assert_eq!(got, want);
        let _ = fs::remove_dir_all(&dir);
    }
}
