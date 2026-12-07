//! Trackpad / Air Pointer (#27, 0.7.0) and Flip-to-Mute for calls.
//! Persists 6 independent pointer tuning parameters (`air_speed`, `air_accel`, `pad_speed`,
//! `pad_accel`, `scroll_speed`, `glide`) in `~/.aibuddy/pointer-prefs.json`.
//! Accessibility permission is checked lazily and only requested when the user enables Pointer.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PointerSettings {
    pub enabled: bool,
    pub flip_to_mute: bool,
    pub air_speed: f32,
    pub air_accel: f32,
    pub pad_speed: f32,
    pub pad_accel: f32,
    pub scroll_speed: f32,
    pub glide: f32,
}

impl Default for PointerSettings {
    fn default() -> Self {
        Self {
            enabled: false,
            flip_to_mute: true,
            air_speed: 1.0,
            air_accel: 0.4,
            pad_speed: 1.0,
            pad_accel: 0.35,
            scroll_speed: 1.0,
            glide: 0.3,
        }
    }
}

#[derive(Clone, Debug, Serialize)]
pub struct PointerSnapshot {
    pub settings: PointerSettings,
    pub accessibility_trusted: bool,
    pub mic_muted: bool,
    pub supported_os: bool,
}

pub struct PointerHub {
    settings: Mutex<PointerSettings>,
    mic_muted: Mutex<bool>,
    prev_input_vol: Mutex<u8>,
}

pub type PointerState = Arc<PointerHub>;

fn prefs_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("pointer-prefs.json")
}

fn load_settings() -> PointerSettings {
    fs::read_to_string(prefs_path())
        .ok()
        .and_then(|s| serde_json::from_str::<PointerSettings>(&s).ok())
        .unwrap_or_default()
}

fn save_settings(s: &PointerSettings) {
    let p = prefs_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(s) {
        let _ = fs::write(p, raw);
    }
}

pub fn clamp_settings(mut s: PointerSettings) -> PointerSettings {
    s.air_speed = s.air_speed.clamp(0.3, 3.0);
    s.air_accel = s.air_accel.clamp(0.0, 2.0);
    s.pad_speed = s.pad_speed.clamp(0.3, 3.0);
    s.pad_accel = s.pad_accel.clamp(0.0, 2.0);
    s.scroll_speed = s.scroll_speed.clamp(0.3, 3.0);
    s.glide = s.glide.clamp(0.0, 1.0);
    s
}

#[cfg(target_os = "macos")]
mod macos_ptr {
    use std::ffi::{c_char, c_int, c_void, CString};
    use std::process::{Command, Stdio};
    use std::sync::OnceLock;

    const RTLD_LAZY: c_int = 0x1;

    #[repr(C)]
    #[derive(Clone, Copy)]
    struct CGPoint {
        x: f64,
        y: f64,
    }

    type FnAxTrusted = unsafe extern "C" fn() -> bool;
    type FnEventCreate = unsafe extern "C" fn(*const c_void) -> *mut c_void;
    type FnEventLoc = unsafe extern "C" fn(*const c_void) -> CGPoint;
    type FnMouseEvent = unsafe extern "C" fn(*const c_void, u32, CGPoint, u32) -> *mut c_void;
    type FnScrollEvent = unsafe extern "C" fn(*const c_void, u32, u32, i32) -> *mut c_void;
    type FnEventPost = unsafe extern "C" fn(u32, *mut c_void);
    type FnCFRelease = unsafe extern "C" fn(*const c_void);

    struct CgApi {
        ax_trusted: Option<FnAxTrusted>,
        create: FnEventCreate,
        get_loc: FnEventLoc,
        mouse: FnMouseEvent,
        scroll: Option<FnScrollEvent>,
        post: FnEventPost,
        release: FnCFRelease,
    }
    unsafe impl Send for CgApi {}
    unsafe impl Sync for CgApi {}

    static CG_API: OnceLock<Option<CgApi>> = OnceLock::new();

    extern "C" {
        fn dlopen(filename: *const c_char, flag: c_int) -> *mut c_void;
        fn dlsym(handle: *mut c_void, symbol: *const c_char) -> *mut c_void;
    }

    fn load_api() -> Option<&'static CgApi> {
        CG_API
            .get_or_init(|| unsafe {
                let p_cg = CString::new("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics").ok()?;
                let h_cg = dlopen(p_cg.as_ptr(), RTLD_LAZY);
                if h_cg.is_null() { return None; }
                let sym = |h: *mut c_void, name: &str| -> *mut c_void {
                    CString::new(name).ok().map(|s| dlsym(h, s.as_ptr())).unwrap_or(std::ptr::null_mut())
                };
                let f_create = sym(h_cg, "CGEventCreate");
                let f_loc = sym(h_cg, "CGEventGetLocation");
                let f_mouse = sym(h_cg, "CGEventCreateMouseEvent");
                let f_scroll = sym(h_cg, "CGEventCreateScrollWheelEvent");
                let f_post = sym(h_cg, "CGEventPost");
                let f_rel = sym(h_cg, "CFRelease");
                if f_create.is_null() || f_loc.is_null() || f_mouse.is_null() || f_post.is_null() || f_rel.is_null() {
                    return None;
                }
                let ax_trusted = CString::new("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
                    .ok()
                    .map(|p| dlopen(p.as_ptr(), RTLD_LAZY))
                    .filter(|h| !h.is_null())
                    .map(|h| sym(h, "AXIsProcessTrusted"))
                    .filter(|f| !f.is_null())
                    .map(|f| std::mem::transmute::<*mut c_void, FnAxTrusted>(f));
                Some(CgApi {
                    ax_trusted,
                    create: std::mem::transmute(f_create),
                    get_loc: std::mem::transmute(f_loc),
                    mouse: std::mem::transmute(f_mouse),
                    scroll: if f_scroll.is_null() { None } else { Some(std::mem::transmute(f_scroll)) },
                    post: std::mem::transmute(f_post),
                    release: std::mem::transmute(f_rel),
                })
            })
            .as_ref()
    }

    pub fn is_accessibility_trusted() -> bool {
        load_api()
            .and_then(|a| a.ax_trusted)
            .map(|f| unsafe { f() })
            .unwrap_or(false)
    }

    pub fn open_accessibility_prefs() {
        let _ = Command::new("/usr/bin/open")
            .arg("x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn();
    }

    /// Moves cursor by `(dx, dy)` and optionally posts click (`1`=left, `2`=right) or vertical scroll (`scroll`).
    pub fn apply_mouse(dx: f64, dy: f64, click: u8, scroll: i32) {
        let Some(api) = load_api() else { return };
        if !api.ax_trusted.map(|f| unsafe { f() }).unwrap_or(false) {
            return;
        }
        unsafe {
            let cur_ev = (api.create)(std::ptr::null());
            if cur_ev.is_null() { return; }
            let mut pt = (api.get_loc)(cur_ev);
            (api.release)(cur_ev);

            if dx.abs() > 0.01 || dy.abs() > 0.01 {
                pt.x = (pt.x + dx).max(0.0);
                pt.y = (pt.y + dy).max(0.0);
                let mv = (api.mouse)(std::ptr::null(), 5 /* kCGEventMouseMoved */, pt, 0);
                if !mv.is_null() {
                    (api.post)(0 /* kCGHIDEventTap */, mv);
                    (api.release)(mv);
                }
            }
            if click == 1 {
                let d = (api.mouse)(std::ptr::null(), 1 /* LeftDown */, pt, 0);
                let u = (api.mouse)(std::ptr::null(), 2 /* LeftUp */, pt, 0);
                if !d.is_null() { (api.post)(0, d); (api.release)(d); }
                if !u.is_null() { (api.post)(0, u); (api.release)(u); }
            } else if click == 2 {
                let d = (api.mouse)(std::ptr::null(), 3 /* RightDown */, pt, 1);
                let u = (api.mouse)(std::ptr::null(), 4 /* RightUp */, pt, 1);
                if !d.is_null() { (api.post)(0, d); (api.release)(d); }
                if !u.is_null() { (api.post)(0, u); (api.release)(u); }
            }
            if scroll != 0 {
                if let Some(sc_fn) = api.scroll {
                    let ev = sc_fn(std::ptr::null(), 1 /* kCGScrollEventUnitLine */, 1, scroll);
                    if !ev.is_null() {
                        (api.post)(0, ev);
                        (api.release)(ev);
                    }
                }
            }
        }
    }

    pub fn set_input_volume(vol: u8) {
        let _ = Command::new("/usr/bin/osascript")
            .args(["-e", &format!("set volume input volume {}", vol.min(100))])
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    }

    pub fn get_input_volume() -> u8 {
        let Ok(out) = Command::new("/usr/bin/osascript")
            .args(["-e", "input volume of (get volume settings)"])
            .stderr(Stdio::null())
            .output()
        else {
            return 60;
        };
        String::from_utf8_lossy(&out.stdout)
            .trim()
            .parse::<u8>()
            .unwrap_or(60)
            .min(100)
    }
}

#[cfg(not(target_os = "macos"))]
mod macos_ptr {
    pub fn is_accessibility_trusted() -> bool { false }
    pub fn open_accessibility_prefs() {}
    pub fn apply_mouse(_dx: f64, _dy: f64, _click: u8, _scroll: i32) {}
    pub fn set_input_volume(_vol: u8) {}
    pub fn get_input_volume() -> u8 { 60 }
}

pub fn new_state() -> PointerState {
    Arc::new(PointerHub {
        settings: Mutex::new(load_settings()),
        mic_muted: Mutex::new(false),
        prev_input_vol: Mutex::new(60),
    })
}

pub fn snapshot(hub: &PointerHub) -> PointerSnapshot {
    PointerSnapshot {
        settings: hub.settings.lock().unwrap().clone(),
        accessibility_trusted: macos_ptr::is_accessibility_trusted(),
        mic_muted: *hub.mic_muted.lock().unwrap(),
        supported_os: cfg!(target_os = "macos"),
    }
}

/// Applies `@ms` / `@tilt` pointer packet from device with nonlinear acceleration curve.
pub fn handle_pointer_msg(hub: &PointerHub, ty: &str, kv: &[(String, String)]) {
    let settings = hub.settings.lock().unwrap().clone();
    if !settings.enabled {
        return;
    }
    let get_f = |k: &str| -> f64 {
        kv.iter().find(|(a, _)| a == k).and_then(|(_, v)| v.parse::<f64>().ok()).unwrap_or(0.0)
    };
    let (speed, accel) = if ty == "tilt" {
        (settings.air_speed as f64, settings.air_accel as f64)
    } else {
        (settings.pad_speed as f64, settings.pad_accel as f64)
    };
    let raw_dx = get_f("dx");
    let raw_dy = get_f("dy");
    let mag = (raw_dx * raw_dx + raw_dy * raw_dy).sqrt();
    let gain = speed * (1.0 + accel * (mag / 18.0).min(1.5));
    let dx = raw_dx * gain;
    let dy = raw_dy * gain;
    let click = kv.iter().find(|(a, _)| a == "c").and_then(|(_, v)| v.parse::<u8>().ok()).unwrap_or(0);
    let scroll = (get_f("sc") * (settings.scroll_speed as f64)).round() as i32;
    macos_ptr::apply_mouse(dx, dy, click, scroll);
}

/// Applies `@flip down=1|0` from device IMU on a background thread so BLE notifications never stall.
pub fn handle_flip(app: &AppHandle, hub: &PointerHub, face_down: bool) {
    let enabled = hub.settings.lock().unwrap().flip_to_mute;
    if !enabled {
        return;
    }
    *hub.mic_muted.lock().unwrap() = face_down;
    let prev = *hub.prev_input_vol.lock().unwrap();
    let _ = app.emit("pointer", snapshot(hub));
    std::thread::spawn(move || {
        if face_down {
            macos_ptr::set_input_volume(0);
        } else {
            macos_ptr::set_input_volume(prev.max(50));
        }
    });
}

#[tauri::command]
pub fn pointer_get(st: State<'_, PointerState>) -> PointerSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn pointer_set(app: AppHandle, st: State<'_, PointerState>, settings: PointerSettings) -> PointerSnapshot {
    let clean = clamp_settings(settings);
    {
        let mut g = st.lock_settings();
        *g = clean;
        save_settings(&g);
    }
    let snap = snapshot(&st);
    let _ = app.emit("pointer", &snap);
    snap
}

#[tauri::command]
pub fn pointer_reset(app: AppHandle, st: State<'_, PointerState>) -> PointerSnapshot {
    let def = PointerSettings::default();
    {
        let mut g = st.lock_settings();
        *g = def;
        save_settings(&g);
    }
    let snap = snapshot(&st);
    let _ = app.emit("pointer", &snap);
    snap
}

#[tauri::command]
pub fn pointer_open_accessibility() {
    macos_ptr::open_accessibility_prefs();
}

impl PointerHub {
    fn lock_settings(&self) -> std::sync::MutexGuard<'_, PointerSettings> {
        self.settings.lock().unwrap()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pointer_settings_clamp_bounds_and_default_disabled() {
        let def = PointerSettings::default();
        assert!(!def.enabled);
        assert!(def.flip_to_mute);
        let wild = clamp_settings(PointerSettings {
            enabled: true,
            flip_to_mute: true,
            air_speed: 99.0,
            air_accel: -5.0,
            pad_speed: 0.01,
            pad_accel: 10.0,
            scroll_speed: 5.0,
            glide: 2.0,
        });
        assert!((wild.air_speed - 3.0).abs() < 0.001);
        assert!((wild.air_accel - 0.0).abs() < 0.001);
        assert!((wild.pad_speed - 0.3).abs() < 0.001);
        assert!((wild.glide - 1.0).abs() < 0.001);
    }
}
