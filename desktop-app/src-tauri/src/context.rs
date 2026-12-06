//! Context Layer (#73, 0.7.0): frontmost-app observer reading ONLY `bundleIdentifier` (never window titles).
//! Maps active app bundle IDs to device face/mode (`@face m=<mode>`) with user-editable rules.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Duration;
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
pub struct ContextRule {
    pub bundle_id: String,
    pub label: String,
    pub face_mode: String, // "agents" | "media" | "call" | "focus" | "idle"
}

#[derive(Clone, Debug, Serialize)]
pub struct ContextSnapshot {
    pub enabled: bool,
    pub frontmost_bundle: String,
    pub active_mode: String,
    pub rules: Vec<ContextRule>,
}

pub struct ContextHub {
    pub enabled: AtomicBool,
    pub frontmost_bundle: Mutex<String>,
    pub active_mode: Mutex<String>,
    pub rules: Mutex<Vec<ContextRule>>,
}

pub type ContextState = Arc<ContextHub>;

fn rules_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("context-rules.json")
}

pub fn default_rules() -> Vec<ContextRule> {
    vec![
        ContextRule { bundle_id: "com.apple.Terminal".into(), label: "Terminal".into(), face_mode: "agents".into() },
        ContextRule { bundle_id: "com.googlecode.iterm2".into(), label: "iTerm2".into(), face_mode: "agents".into() },
        ContextRule { bundle_id: "com.todesktop.230313mzl4w4u92".into(), label: "Cursor".into(), face_mode: "agents".into() },
        ContextRule { bundle_id: "com.microsoft.VSCode".into(), label: "VS Code".into(), face_mode: "agents".into() },
        ContextRule { bundle_id: "com.spotify.client".into(), label: "Spotify".into(), face_mode: "media".into() },
        ContextRule { bundle_id: "com.apple.Music".into(), label: "Apple Music".into(), face_mode: "media".into() },
        ContextRule { bundle_id: "us.zoom.xos".into(), label: "Zoom".into(), face_mode: "call".into() },
        ContextRule { bundle_id: "com.apple.FaceTime".into(), label: "FaceTime".into(), face_mode: "call".into() },
    ]
}

fn load_rules() -> Vec<ContextRule> {
    fs::read_to_string(rules_path())
        .ok()
        .and_then(|s| serde_json::from_str::<Vec<ContextRule>>(&s).ok())
        .filter(|v| !v.is_empty())
        .unwrap_or_else(default_rules)
}

fn save_rules(rules: &[ContextRule]) {
    let p = rules_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(rules) {
        let _ = fs::write(p, raw);
    }
}

pub fn new_state() -> ContextState {
    Arc::new(ContextHub {
        enabled: AtomicBool::new(false),
        frontmost_bundle: Mutex::new(String::new()),
        active_mode: Mutex::new("idle".into()),
        rules: Mutex::new(load_rules()),
    })
}

pub fn match_mode(bundle_id: &str, rules: &[ContextRule]) -> String {
    let needle = bundle_id.trim();
    rules
        .iter()
        .find(|r| r.bundle_id.eq_ignore_ascii_case(needle))
        .map(|r| r.face_mode.clone())
        .unwrap_or_else(|| "idle".into())
}

#[cfg(target_os = "macos")]
fn read_frontmost_bundle_id() -> Option<String> {
    use std::process::{Command, Stdio};
    // Strictly reads ONLY bundle identifier of frontmost process; NEVER reads window titles.
    let out = Command::new("/usr/bin/osascript")
        .args([
            "-e",
            "tell application \"System Events\" to get bundle identifier of first application process whose frontmost is true",
        ])
        .stderr(Stdio::null())
        .output()
        .ok()?;
    if !out.status.success() {
        return None;
    }
    let s = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if s.is_empty() || s == "missing value" { None } else { Some(s) }
}

#[cfg(not(target_os = "macos"))]
fn read_frontmost_bundle_id() -> Option<String> {
    None
}

pub fn snapshot(hub: &ContextHub) -> ContextSnapshot {
    ContextSnapshot {
        enabled: hub.enabled.load(Ordering::SeqCst),
        frontmost_bundle: hub.frontmost_bundle.lock().unwrap().clone(),
        active_mode: hub.active_mode.lock().unwrap().clone(),
        rules: hub.rules.lock().unwrap().clone(),
    }
}

pub fn start_observer(
    app: AppHandle,
    ctx: ContextState,
    link: crate::link::LinkState,
    stopping: Arc<AtomicBool>,
) {
    std::thread::spawn(move || {
        while !stopping.load(Ordering::SeqCst) {
            if !ctx.enabled.load(Ordering::SeqCst) {
                std::thread::sleep(Duration::from_millis(800));
                continue;
            }
            if let Some(bid) = read_frontmost_bundle_id() {
                let changed = {
                    let mut fb = ctx.frontmost_bundle.lock().unwrap();
                    if *fb != bid {
                        *fb = bid.clone();
                        true
                    } else {
                        false
                    }
                };
                if changed {
                    let mode = {
                        let rules = ctx.rules.lock().unwrap();
                        match_mode(&bid, &rules)
                    };
                    let mode_changed = {
                        let mut am = ctx.active_mode.lock().unwrap();
                        if *am != mode {
                            *am = mode.clone();
                            true
                        } else {
                            false
                        }
                    };
                    if mode_changed && crate::link::session_is_up(&link) {
                        let _ = crate::link::send_msg(&app, &link, "face", &[("m", &mode)]);
                    }
                    let _ = app.emit("context", snapshot(&ctx));
                }
            }
            std::thread::sleep(Duration::from_millis(1500));
        }
    });
}

#[tauri::command]
pub fn context_get(st: State<'_, ContextState>) -> ContextSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn context_set_enabled(app: AppHandle, st: State<'_, ContextState>, enabled: bool) -> ContextSnapshot {
    st.enabled.store(enabled, Ordering::SeqCst);
    let snap = snapshot(&st);
    let _ = app.emit("context", &snap);
    snap
}

#[tauri::command]
pub fn context_save_rules(
    app: AppHandle,
    st: State<'_, ContextState>,
    rules: Vec<ContextRule>,
) -> ContextSnapshot {
    let clean: Vec<ContextRule> = rules
        .into_iter()
        .filter(|r| !r.bundle_id.trim().is_empty())
        .take(24)
        .collect();
    {
        let mut g = st.rules.lock().unwrap();
        *g = if clean.is_empty() { default_rules() } else { clean };
        save_rules(&g);
    }
    let snap = snapshot(&st);
    let _ = app.emit("context", &snap);
    snap
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn context_matches_bundle_ids_without_titles() {
        let rules = default_rules();
        assert_eq!(match_mode("com.apple.Terminal", &rules), "agents");
        assert_eq!(match_mode("com.spotify.client", &rules), "media");
        assert_eq!(match_mode("us.zoom.xos", &rules), "call");
        assert_eq!(match_mode("com.unknown.app", &rules), "idle");
    }
}
