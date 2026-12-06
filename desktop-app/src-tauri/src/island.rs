//! macOS Dynamic Island / Notch ambient overlay (0.7.0, approved by Ignacio).
//! Non-intrusive top-centered transparent overlay with 5 high-value states (`idle`, `ears`,
//! `allow`, `low_battery`, `expanded`). Enforces the physical safety rule: NEVER exposes an
//! Allow button on Mac (only "En terminal" cancel; only a physical tap on AI Buddy allows).
//! Toggleable in Ajustes (`~/.aibuddy/island-prefs.json`); automatic no-op on non-macOS/mobile.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use tauri::{AppHandle, Emitter, Manager, State};

pub const ISLAND_WIDTH: f64 = 340.0;
pub const ISLAND_HEIGHT: f64 = 112.0;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct IslandPrefs {
    pub enabled: bool,
}

impl Default for IslandPrefs {
    fn default() -> Self {
        Self {
            enabled: cfg!(target_os = "macos"),
        }
    }
}

pub struct IslandHub {
    pub enabled: AtomicBool,
}

pub type IslandState = Arc<IslandHub>;

fn prefs_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("island-prefs.json")
}

fn load_prefs() -> IslandPrefs {
    fs::read_to_string(prefs_path())
        .ok()
        .and_then(|s| serde_json::from_str::<IslandPrefs>(&s).ok())
        .unwrap_or_default()
}

fn save_prefs(p: &IslandPrefs) {
    let path = prefs_path();
    if let Some(dir) = path.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(p) {
        let _ = fs::write(path, raw);
    }
}

pub fn new_state() -> IslandState {
    let p = load_prefs();
    Arc::new(IslandHub {
        enabled: AtomicBool::new(cfg!(target_os = "macos") && p.enabled),
    })
}

pub fn ensure_window(app: &AppHandle, show: bool) {
    #[cfg(not(target_os = "macos"))]
    {
        let _ = (app, show);
        return;
    }
    #[cfg(target_os = "macos")]
    {
        if let Some(win) = app.get_webview_window("island") {
            if show {
                let _ = win.show();
            } else {
                let _ = win.hide();
            }
            return;
        }
        if !show {
            return;
        }
        let mut x = 520.0;
        if let Ok(Some(mon)) = app.primary_monitor() {
            let scale = mon.scale_factor();
            let sw = (mon.size().width as f64) / scale;
            x = ((sw - ISLAND_WIDTH) / 2.0).max(0.0);
        }
        let _ = tauri::WebviewWindowBuilder::new(
            app,
            "island",
            tauri::WebviewUrl::App("island.html".into()),
        )
        .title("AI Buddy Island")
        .inner_size(ISLAND_WIDTH, ISLAND_HEIGHT)
        .position(x, 0.0)
        .decorations(false)
        .transparent(true)
        .shadow(false)
        .resizable(false)
        .always_on_top(true)
        .skip_taskbar(true)
        .visible(true)
        .build();
    }
}

#[tauri::command]
pub fn island_get(st: State<'_, IslandState>) -> IslandPrefs {
    IslandPrefs {
        enabled: st.enabled.load(Ordering::SeqCst),
    }
}

#[tauri::command]
pub fn island_set_enabled(app: AppHandle, st: State<'_, IslandState>, enabled: bool) -> IslandPrefs {
    let eff = cfg!(target_os = "macos") && enabled;
    st.enabled.store(eff, Ordering::SeqCst);
    let prefs = IslandPrefs { enabled: eff };
    save_prefs(&prefs);
    ensure_window(&app, eff);
    let _ = app.emit("island_prefs", &prefs);
    prefs
}

#[tauri::command]
pub fn island_open_main(app: AppHandle, view: Option<String>) {
    if let Some(w) = app.get_webview_window("main") {
        let _ = w.show();
        let _ = w.set_focus();
    }
    if let Some(v) = view {
        let _ = app.emit("navigate_view", v);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn island_dimensions_and_defaults() {
        assert!(ISLAND_WIDTH >= 300.0 && ISLAND_HEIGHT >= 96.0);
        let d = IslandPrefs::default();
        assert_eq!(d.enabled, cfg!(target_os = "macos"));
    }
}
