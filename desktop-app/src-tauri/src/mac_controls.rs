//! System desktop controls (0.5.0, DialKit #72): display brightness, system volume/mute,
//! media playback (`mac_media`), and optional regular-app switcher (app names only, never window titles).
//! OS-specific calls are isolated under `#[cfg(target_os = "macos")]` with clean fallbacks for
//! Windows, Linux, Android, and iOS.
use serde::Serialize;
use serde_json::{json, Value};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize)]
pub struct MacControlsStateView {
    pub supported_os: bool,
    pub brightness: Option<u8>,
    pub brightness_supported: bool,
    pub volume: u8,
    pub muted: bool,
    pub now_playing_title: String,
    pub now_playing_artist: String,
    pub now_playing_app: String,
    pub now_playing_playing: bool,
    pub app_switcher_enabled: bool,
    pub apply_virtual_to_host: bool,
    pub running_apps: Vec<String>,
}

#[derive(Default)]
struct PendingAudio {
    vol: Option<u8>,
    mute: Option<bool>,
}

pub struct MacControlsHub {
    pub app_switcher_enabled: AtomicBool,
    pub apply_virtual_to_host: AtomicBool,
    pub last_brightness: Mutex<Option<u8>>,
    pub last_volume: Mutex<u8>,
    pub last_muted: AtomicBool,
    audio_q: Arc<(Mutex<PendingAudio>, Condvar)>,
}

pub type MacControlsState = Arc<MacControlsHub>;

pub fn new_state() -> MacControlsState {
    let audio_q = Arc::new((Mutex::new(PendingAudio::default()), Condvar::new()));
    let worker_q = Arc::clone(&audio_q);
    // Dedicated coalescing audio worker: spinning the puck's bezel NEVER blocks BLE notifications
    // and never queues stale osascript bursts (always applies the latest target volume/mute).
    std::thread::spawn(move || {
        let (lock, cv) = &*worker_q;
        loop {
            let (vol, mute) = {
                let mut g = lock.lock().unwrap();
                while g.vol.is_none() && g.mute.is_none() {
                    g = cv.wait(g).unwrap();
                }
                (g.vol.take(), g.mute.take())
            };
            if let Some(v) = vol {
                let _ = macos_hw::set_volume(v);
            }
            if let Some(m) = mute {
                let _ = macos_hw::set_muted(m);
            }
        }
    });
    Arc::new(MacControlsHub {
        app_switcher_enabled: AtomicBool::new(false),
        apply_virtual_to_host: AtomicBool::new(false),
        last_brightness: Mutex::new(macos_hw::get_brightness()),
        last_volume: Mutex::new(macos_hw::get_volume().0),
        last_muted: AtomicBool::new(false),
        audio_q,
    })
}

// ---- macOS Display Brightness via dynamically loaded DisplayServices (zero paid SDKs, zero external binaries) ----

#[cfg(target_os = "macos")]
mod macos_hw {
    use std::ffi::{c_char, c_float, c_int, c_void, CString};
    use std::process::{Command, Stdio};

    type CGDirectDisplayID = u32;
    type FnMainDisplay = unsafe extern "C" fn() -> CGDirectDisplayID;
    type FnGetBright = unsafe extern "C" fn(CGDirectDisplayID, *mut c_float) -> c_int;
    type FnSetBright = unsafe extern "C" fn(CGDirectDisplayID, c_float) -> c_int;

    const RTLD_LAZY: c_int = 0x1;
    extern "C" {
        fn dlopen(filename: *const c_char, flag: c_int) -> *mut c_void;
        fn dlsym(handle: *mut c_void, symbol: *const c_char) -> *mut c_void;
    }

    unsafe fn main_display_id() -> Option<CGDirectDisplayID> {
        let p = CString::new("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics").ok()?;
        let h = dlopen(p.as_ptr(), RTLD_LAZY);
        if h.is_null() {
            return None;
        }
        let s = CString::new("CGMainDisplayID").ok()?;
        let f = dlsym(h, s.as_ptr());
        if f.is_null() {
            return None;
        }
        let func: FnMainDisplay = std::mem::transmute(f);
        Some(func())
    }

    pub fn get_brightness() -> Option<u8> {
        unsafe {
            let did = main_display_id()?;
            let p = CString::new("/System/Library/PrivateFrameworks/DisplayServices.framework/DisplayServices").ok()?;
            let h = dlopen(p.as_ptr(), RTLD_LAZY);
            if h.is_null() {
                return None;
            }
            let s = CString::new("DisplayServicesGetBrightness").ok()?;
            let f = dlsym(h, s.as_ptr());
            if f.is_null() {
                return None;
            }
            let func: FnGetBright = std::mem::transmute(f);
            let mut val: c_float = -1.0;
            if func(did, &mut val) == 0 && (0.0..=1.0).contains(&val) {
                Some((val * 100.0).round().clamp(0.0, 100.0) as u8)
            } else {
                None
            }
        }
    }

    pub fn set_brightness(pct: u8) -> Result<u8, String> {
        let clamped = pct.min(100);
        unsafe {
            let did = main_display_id().ok_or("No pude identificar la pantalla principal.")?;
            let p = CString::new("/System/Library/PrivateFrameworks/DisplayServices.framework/DisplayServices")
                .map_err(|e| e.to_string())?;
            let h = dlopen(p.as_ptr(), RTLD_LAZY);
            if h.is_null() {
                return Err("Brillo no disponible en este monitor (pantalla externa o sin DisplayServices).".into());
            }
            let s = CString::new("DisplayServicesSetBrightness").map_err(|e| e.to_string())?;
            let f = dlsym(h, s.as_ptr());
            if f.is_null() {
                return Err("DisplayServicesSetBrightness no disponible.".into());
            }
            let func: FnSetBright = std::mem::transmute(f);
            let rc = func(did, (clamped as f32) / 100.0);
            if rc == 0 {
                Ok(clamped)
            } else {
                Err("Este monitor no acepta control de brillo integrado.".into())
            }
        }
    }

    fn run_osa(script: &str) -> Option<String> {
        let out = Command::new("/usr/bin/osascript")
            .args(["-e", script])
            .stderr(Stdio::null())
            .output()
            .ok()?;
        if out.status.success() {
            Some(String::from_utf8_lossy(&out.stdout).trim().to_string())
        } else {
            None
        }
    }

    pub fn get_volume() -> (u8, bool) {
        let Some(raw) = run_osa("get volume settings") else {
            return (50, false);
        };
        let mut vol = 50u8;
        let mut muted = false;
        for part in raw.split(',') {
            let p = part.trim();
            if let Some(v) = p.strip_prefix("output volume:") {
                if let Ok(n) = v.trim().parse::<u8>() {
                    vol = n.min(100);
                }
            } else if let Some(m) = p.strip_prefix("output muted:") {
                muted = m.trim() == "true";
            }
        }
        (vol, muted)
    }

    pub fn set_volume(pct: u8) -> Result<u8, String> {
        let clamped = pct.min(100);
        run_osa(&format!("set volume output volume {clamped}"))
            .map(|_| clamped)
            .ok_or_else(|| "No pude ajustar el volumen de macOS.".to_string())
    }

    pub fn set_muted(muted: bool) -> Result<bool, String> {
        let flag = if muted { "true" } else { "false" };
        run_osa(&format!("set volume output muted {flag}"))
            .map(|_| muted)
            .ok_or_else(|| "No pude cambiar el estado de silencio.".to_string())
    }

    pub fn send_media_action(action: &str) -> Result<String, String> {
        match action {
            "vol_up" => {
                let (v, _) = get_volume();
                let next = v.saturating_add(6).min(100);
                set_volume(next)?;
                return Ok(format!("Volumen {next} %"));
            }
            "vol_down" => {
                let (v, _) = get_volume();
                let next = v.saturating_sub(6);
                set_volume(next)?;
                return Ok(format!("Volumen {next} %"));
            }
            "mute" => {
                let (_, m) = get_volume();
                set_muted(!m)?;
                return Ok(if !m { "Silenciado" } else { "Audio activo" }.into());
            }
            _ => {}
        }
        let script = match action {
            "play_pause" | "ok" => {
                r#"if application "Spotify" is running then
                    tell application "Spotify" to playpause
                    return "Spotify"
                else if application "Music" is running then
                    tell application "Music" to playpause
                    return "Music"
                else
                    return "none"
                end if"#
            }
            "next" | "right" => {
                r#"if application "Spotify" is running then
                    tell application "Spotify" to next track
                    return "Spotify"
                else if application "Music" is running then
                    tell application "Music" to next track
                    return "Music"
                else
                    return "none"
                end if"#
            }
            "prev" | "left" => {
                r#"if application "Spotify" is running then
                    tell application "Spotify" to previous track
                    return "Spotify"
                else if application "Music" is running then
                    tell application "Music" to previous track
                    return "Music"
                else
                    return "none"
                end if"#
            }
            _ => return Err("Acción multimedia no soportada.".into()),
        };
        match run_osa(script).as_deref() {
            Some("none") | None => Ok("Sin reproductor activo (abre Music o Spotify)".into()),
            Some(app) => Ok(format!("Enviado a {app}")),
        }
    }

    pub fn read_now_playing() -> (String, String, String, bool) {
        let script = r#"if application "Spotify" is running then
            tell application "Spotify"
                if player state is playing then
                    return "1|Spotify|" & (name of current track as text) & "|" & (artist of current track as text)
                else if player state is paused then
                    return "0|Spotify|" & (name of current track as text) & "|" & (artist of current track as text)
                end if
            end tell
        else if application "Music" is running then
            tell application "Music"
                if player state is playing then
                    return "1|Music|" & (name of current track as text) & "|" & (artist of current track as text)
                else if player state is paused then
                    return "0|Music|" & (name of current track as text) & "|" & (artist of current track as text)
                end if
            end tell
        end if
        return """#;
        let Some(raw) = run_osa(script) else {
            return (String::new(), String::new(), String::new(), false);
        };
        let parts: Vec<&str> = raw.splitn(4, '|').collect();
        if parts.len() == 4 {
            (
                parts[2].to_string(),
                parts[3].to_string(),
                parts[1].to_string(),
                parts[0] == "1",
            )
        } else {
            (String::new(), String::new(), String::new(), false)
        }
    }

    /// Returns visible GUI application names only (never window titles).
    pub fn list_running_apps() -> Vec<String> {
        let script = r#"tell application "System Events" to get name of every application process whose background only is false"#;
        let Some(raw) = run_osa(script) else {
            return Vec::new();
        };
        raw.split(',')
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty() && s != "AI Buddy")
            .take(16)
            .collect()
    }

    pub fn activate_app(name: &str) -> Result<(), String> {
        if name.is_empty()
            || name.len() > 64
            || name.chars().any(|c| c.is_control() || c == '"' || c == '\\')
        {
            return Err("Nombre de app inválido.".into());
        }
        run_osa(&format!("tell application \"{name}\" to activate"))
            .map(|_| ())
            .ok_or_else(|| format!("No pude activar {name}."))
    }
}

#[cfg(not(target_os = "macos"))]
mod macos_hw {
    pub fn get_brightness() -> Option<u8> { None }
    pub fn set_brightness(_pct: u8) -> Result<u8, String> { Err("Control de brillo pendiente en este SO.".into()) }
    pub fn get_volume() -> (u8, bool) { (50, false) }
    pub fn set_volume(pct: u8) -> Result<u8, String> { Ok(pct.min(100)) }
    pub fn set_muted(muted: bool) -> Result<bool, String> { Ok(muted) }
    pub fn send_media_action(_action: &str) -> Result<String, String> { Ok("No disponible en este SO".into()) }
    pub fn read_now_playing() -> (String, String, String, bool) { (String::new(), String::new(), String::new(), false) }
    pub fn list_running_apps() -> Vec<String> { Vec::new() }
    pub fn activate_app(_name: &str) -> Result<(), String> { Err("Solo disponible en escritorio macOS.".into()) }
}

pub fn snapshot(st: &MacControlsHub) -> MacControlsStateView {
    let bright = macos_hw::get_brightness();
    let (vol, muted) = macos_hw::get_volume();
    if let Ok(mut b) = st.last_brightness.lock() {
        *b = bright;
    }
    if let Ok(mut v) = st.last_volume.lock() {
        *v = vol;
    }
    st.last_muted.store(muted, Ordering::SeqCst);
    let (title, artist, app_name, playing) = macos_hw::read_now_playing();
    let switcher_on = st.app_switcher_enabled.load(Ordering::SeqCst);
    let apps = if switcher_on {
        macos_hw::list_running_apps()
    } else {
        Vec::new()
    };
    MacControlsStateView {
        supported_os: cfg!(target_os = "macos"),
        brightness: bright,
        brightness_supported: bright.is_some(),
        volume: vol,
        muted,
        now_playing_title: title,
        now_playing_artist: artist,
        now_playing_app: app_name,
        now_playing_playing: playing,
        app_switcher_enabled: switcher_on,
        apply_virtual_to_host: st.apply_virtual_to_host.load(Ordering::SeqCst),
        running_apps: apps,
    }
}

/// Applies one `@ctl k=... v=...` message received from the device (or virtual sim when opted in).
/// Fast non-blocking hot path: C DisplayServices brightness (~1 ms) + coalesced audio worker for
/// volume/mute, emitting lightweight cached UI state so spinning the puck's bezel stays instant.
pub fn apply_device_ctl(
    app: &AppHandle,
    st: &MacControlsHub,
    kind: &str,
    val: &str,
    from_virtual: bool,
) -> (u8, u8, bool) {
    let allow_host = !from_virtual || st.apply_virtual_to_host.load(Ordering::SeqCst);
    match kind {
        "bright" => {
            if let Ok(n) = val.parse::<u8>() {
                let clamped = n.min(100);
                if allow_host {
                    let _ = macos_hw::set_brightness(clamped);
                }
                if let Ok(mut b) = st.last_brightness.lock() {
                    *b = Some(clamped);
                }
            }
        }
        "vol" => {
            if let Ok(n) = val.parse::<u8>() {
                let clamped = n.min(100);
                if allow_host {
                    let (lock, cv) = &*st.audio_q;
                    if let Ok(mut q) = lock.lock() {
                        q.vol = Some(clamped);
                        cv.notify_one();
                    }
                }
                if let Ok(mut v) = st.last_volume.lock() {
                    *v = clamped;
                }
            }
        }
        "mute" => {
            let m = val == "1" || val == "true";
            if allow_host {
                let (lock, cv) = &*st.audio_q;
                if let Ok(mut q) = lock.lock() {
                    q.mute = Some(m);
                    cv.notify_one();
                }
            }
            st.last_muted.store(m, Ordering::SeqCst);
        }
        "media" => {
            if allow_host {
                let act = val.to_string();
                std::thread::spawn(move || {
                    let _ = macos_hw::send_media_action(&act);
                });
            }
        }
        _ => {}
    }
    let bright = st.last_brightness.lock().ok().and_then(|g| *g);
    let vol = st.last_volume.lock().map(|g| *g).unwrap_or(50);
    let muted = st.last_muted.load(Ordering::SeqCst);
    let view = MacControlsStateView {
        supported_os: cfg!(target_os = "macos"),
        brightness: bright,
        brightness_supported: bright.is_some(),
        volume: vol,
        muted,
        now_playing_title: String::new(),
        now_playing_artist: String::new(),
        now_playing_app: String::new(),
        now_playing_playing: false,
        app_switcher_enabled: st.app_switcher_enabled.load(Ordering::SeqCst),
        apply_virtual_to_host: st.apply_virtual_to_host.load(Ordering::SeqCst),
        running_apps: Vec::new(),
    };
    let _ = app.emit("mac_controls", &view);
    (bright.unwrap_or(70), vol, muted)
}

pub fn send_media_key_for_remote(key: &str) -> Result<String, String> {
    macos_hw::send_media_action(key)
}

#[tauri::command]
pub fn mac_controls_get(st: State<'_, MacControlsState>) -> MacControlsStateView {
    snapshot(&st)
}

#[tauri::command]
pub fn mac_controls_set_brightness(
    app: AppHandle,
    st: State<'_, MacControlsState>,
    link: State<'_, crate::link::LinkState>,
    value: u8,
) -> Result<MacControlsStateView, String> {
    let v = macos_hw::set_brightness(value)?;
    if let Ok(mut b) = st.last_brightness.lock() {
        *b = Some(v);
    }
    let view = snapshot(&st);
    let _ = crate::link::push_ctlstate(&app, &link, view.brightness.unwrap_or(v), view.volume, view.muted);
    let _ = app.emit("mac_controls", &view);
    Ok(view)
}

#[tauri::command]
pub fn mac_controls_set_volume(
    app: AppHandle,
    st: State<'_, MacControlsState>,
    link: State<'_, crate::link::LinkState>,
    value: u8,
) -> Result<MacControlsStateView, String> {
    let v = macos_hw::set_volume(value)?;
    if let Ok(mut lv) = st.last_volume.lock() {
        *lv = v;
    }
    let view = snapshot(&st);
    let _ = crate::link::push_ctlstate(&app, &link, view.brightness.unwrap_or(70), view.volume, view.muted);
    let _ = app.emit("mac_controls", &view);
    Ok(view)
}

#[tauri::command]
pub fn mac_controls_set_muted(
    app: AppHandle,
    st: State<'_, MacControlsState>,
    link: State<'_, crate::link::LinkState>,
    muted: bool,
) -> Result<MacControlsStateView, String> {
    let m = macos_hw::set_muted(muted)?;
    st.last_muted.store(m, Ordering::SeqCst);
    let view = snapshot(&st);
    let _ = crate::link::push_ctlstate(&app, &link, view.brightness.unwrap_or(70), view.volume, view.muted);
    let _ = app.emit("mac_controls", &view);
    Ok(view)
}

#[tauri::command]
pub fn mac_controls_media(app: AppHandle, st: State<'_, MacControlsState>, action: String) -> Result<Value, String> {
    let note = macos_hw::send_media_action(&action)?;
    let view = snapshot(&st);
    let _ = app.emit("mac_controls", &view);
    Ok(json!({ "note": note, "state": view }))
}

#[tauri::command]
pub fn mac_controls_set_prefs(
    st: State<'_, MacControlsState>,
    app_switcher_enabled: bool,
    apply_virtual_to_host: bool,
) -> MacControlsStateView {
    st.app_switcher_enabled.store(app_switcher_enabled, Ordering::SeqCst);
    st.apply_virtual_to_host.store(apply_virtual_to_host, Ordering::SeqCst);
    snapshot(&st)
}

#[tauri::command]
pub fn mac_controls_activate_app(st: State<'_, MacControlsState>, name: String) -> Result<(), String> {
    if !st.app_switcher_enabled.load(Ordering::SeqCst) {
        return Err("Activa el conmutador rápido de apps primero.".into());
    }
    macos_hw::activate_app(&name)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_prefs_keep_virtual_host_apply_and_switcher_off() {
        let st = new_state();
        assert!(!st.app_switcher_enabled.load(Ordering::SeqCst));
        assert!(!st.apply_virtual_to_host.load(Ordering::SeqCst));
    }
}
