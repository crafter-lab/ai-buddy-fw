//! Trackpad / Air Pointer (#27, 0.7.0) and Flip-to-Mute for calls.
//! Persists 6 independent pointer tuning parameters (`air_speed`, `air_accel`, `pad_speed`,
//! `pad_accel`, `scroll_speed`, `glide`) in `~/.aibuddy/pointer-prefs.json`.
//! Accessibility permission is checked lazily and only requested when the user enables Pointer.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Condvar, Mutex};
use std::time::{Duration, Instant};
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
            flip_to_mute: false,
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
    pub rx_count: u64,
    pub last_mode: String,
    pub blocked_by_ax: bool,
}

struct RxStats {
    rx_count: u64,
    last_mode: String,
    blocked_by_ax: bool,
    last_emit: Instant,
}

struct SmoothBuf {
    pending_x: f64,
    pending_y: f64,
    rem_x: f64,
    rem_y: f64,
    glide: f64,
}

pub struct PointerHub {
    settings: Mutex<PointerSettings>,
    mic_muted: Mutex<bool>,
    prev_input_vol: Mutex<u8>,
    stats: Mutex<RxStats>,
    smooth: Arc<(Mutex<SmoothBuf>, Condvar)>,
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
    type FnAxTrustedOpts = unsafe extern "C" fn(*const c_void) -> bool;
    type FnCgBool = unsafe extern "C" fn() -> bool;
    type FnEventCreate = unsafe extern "C" fn(*const c_void) -> *mut c_void;
    type FnEventLoc = unsafe extern "C" fn(*const c_void) -> CGPoint;
    type FnMouseEvent = unsafe extern "C" fn(*const c_void, u32, CGPoint, u32) -> *mut c_void;
    type FnKeyEvent = unsafe extern "C" fn(*const c_void, u16, bool) -> *mut c_void;
    type FnSetIntField = unsafe extern "C" fn(*mut c_void, u32, i64);
    type FnScrollEvent = unsafe extern "C" fn(*const c_void, u32, u32, i32) -> *mut c_void;
    type FnEventPost = unsafe extern "C" fn(u32, *mut c_void);
    type FnCFRelease = unsafe extern "C" fn(*const c_void);
    type FnCFDictCreate = unsafe extern "C" fn(
        *const c_void,
        *const *const c_void,
        *const *const c_void,
        isize,
        *const c_void,
        *const c_void,
    ) -> *const c_void;

    struct CgApi {
        ax_trusted: Option<FnAxTrusted>,
        ax_trusted_opts: Option<FnAxTrustedOpts>,
        cg_preflight_post: Option<FnCgBool>,
        cg_request_post: Option<FnCgBool>,
        ax_prompt_key: *const c_void,
        cf_bool_true: *const c_void,
        cf_dict_create: Option<FnCFDictCreate>,
        create: FnEventCreate,
        get_loc: FnEventLoc,
        mouse: FnMouseEvent,
        key: Option<FnKeyEvent>,
        set_int_field: Option<FnSetIntField>,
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
                let f_key = sym(h_cg, "CGEventCreateKeyboardEvent");
                let f_set_int = sym(h_cg, "CGEventSetIntegerValueField");
                let f_scroll = sym(h_cg, "CGEventCreateScrollWheelEvent");
                let f_post = sym(h_cg, "CGEventPost");
                let f_rel = sym(h_cg, "CFRelease");
                let f_pre_post = sym(h_cg, "CGPreflightPostEventAccess");
                let f_req_post = sym(h_cg, "CGRequestPostEventAccess");
                if f_create.is_null() || f_loc.is_null() || f_mouse.is_null() || f_post.is_null() || f_rel.is_null() {
                    return None;
                }
                let h_as = CString::new("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
                    .ok()
                    .map(|p| dlopen(p.as_ptr(), RTLD_LAZY))
                    .unwrap_or(std::ptr::null_mut());
                let ax_trusted = if !h_as.is_null() {
                    let f = sym(h_as, "AXIsProcessTrusted");
                    if f.is_null() { None } else { Some(std::mem::transmute::<*mut c_void, FnAxTrusted>(f)) }
                } else { None };
                let ax_trusted_opts = if !h_as.is_null() {
                    let f = sym(h_as, "AXIsProcessTrustedWithOptions");
                    if f.is_null() { None } else { Some(std::mem::transmute::<*mut c_void, FnAxTrustedOpts>(f)) }
                } else { None };
                let ax_prompt_key = if !h_as.is_null() {
                    let p = sym(h_as, "kAXTrustedCheckOptionPrompt") as *const *const c_void;
                    if p.is_null() { std::ptr::null() } else { *p }
                } else { std::ptr::null() };
                let h_cf = CString::new("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
                    .ok()
                    .map(|p| dlopen(p.as_ptr(), RTLD_LAZY))
                    .unwrap_or(std::ptr::null_mut());
                let cf_bool_true = if !h_cf.is_null() {
                    let p = sym(h_cf, "kCFBooleanTrue") as *const *const c_void;
                    if p.is_null() { std::ptr::null() } else { *p }
                } else { std::ptr::null() };
                let cf_dict_create = if !h_cf.is_null() {
                    let f = sym(h_cf, "CFDictionaryCreate");
                    if f.is_null() { None } else { Some(std::mem::transmute::<*mut c_void, FnCFDictCreate>(f)) }
                } else { None };
                Some(CgApi {
                    ax_trusted,
                    ax_trusted_opts,
                    cg_preflight_post: if f_pre_post.is_null() { None } else { Some(std::mem::transmute(f_pre_post)) },
                    cg_request_post: if f_req_post.is_null() { None } else { Some(std::mem::transmute(f_req_post)) },
                    ax_prompt_key,
                    cf_bool_true,
                    cf_dict_create,
                    create: std::mem::transmute(f_create),
                    get_loc: std::mem::transmute(f_loc),
                    mouse: std::mem::transmute(f_mouse),
                    key: if f_key.is_null() { None } else { Some(std::mem::transmute(f_key)) },
                    set_int_field: if f_set_int.is_null() { None } else { Some(std::mem::transmute(f_set_int)) },
                    scroll: if f_scroll.is_null() { None } else { Some(std::mem::transmute(f_scroll)) },
                    post: std::mem::transmute(f_post),
                    release: std::mem::transmute(f_rel),
                })
            })
            .as_ref()
    }

    pub fn is_accessibility_trusted() -> bool {
        let Some(api) = load_api() else { return false };
        let ax = api.ax_trusted.map(|f| unsafe { f() }).unwrap_or(false);
        let post = api.cg_preflight_post.map(|f| unsafe { f() }).unwrap_or(ax);
        ax || post
    }

    pub fn open_accessibility_prefs() {
        if let Some(api) = load_api() {
            if let Some(req) = api.cg_request_post {
                unsafe { let _ = req(); }
            }
            if let (Some(check_opts), Some(dict_create)) = (api.ax_trusted_opts, api.cf_dict_create) {
                if !api.ax_prompt_key.is_null() && !api.cf_bool_true.is_null() {
                    unsafe {
                        let keys = [api.ax_prompt_key];
                        let vals = [api.cf_bool_true];
                        let dict = dict_create(
                            std::ptr::null(),
                            keys.as_ptr(),
                            vals.as_ptr(),
                            1,
                            std::ptr::null(),
                            std::ptr::null(),
                        );
                        if !dict.is_null() {
                            let _ = check_opts(dict);
                            (api.release)(dict);
                        }
                    }
                }
            }
        }
        let _ = Command::new("/usr/bin/open")
            .arg("x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Privacy_Accessibility")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn();
    }

    /// Moves cursor by `(dx, dy)` and optionally posts click (`1`=left, `2`=right) or vertical scroll (`scroll`).
    /// Returns `true` if Accessibility allowed posting the event, `false` if blocked.
    pub fn apply_mouse(dx: f64, dy: f64, click: u8, scroll: i32) -> bool {
        let Some(api) = load_api() else { return false };
        if !is_accessibility_trusted() {
            return false;
        }
        unsafe {
            let cur_ev = (api.create)(std::ptr::null());
            if cur_ev.is_null() { return false; }
            let mut pt = (api.get_loc)(cur_ev);
            (api.release)(cur_ev);

            if dx.abs() > 0.01 || dy.abs() > 0.01 {
                pt.x += dx;
                pt.y += dy;
                let mv = (api.mouse)(std::ptr::null(), 5 /* kCGEventMouseMoved */, pt, 0);
                if !mv.is_null() {
                    if let Some(set_i) = api.set_int_field {
                        set_i(mv, 4 /* kCGMouseEventDeltaX */, dx.round() as i64);
                        set_i(mv, 5 /* kCGMouseEventDeltaY */, dy.round() as i64);
                    }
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
        true
    }

    pub fn current_cursor_location() -> Option<(f64, f64)> {
        let api = load_api()?;
        unsafe {
            let ev = (api.create)(std::ptr::null());
            if ev.is_null() {
                return None;
            }
            let pt = (api.get_loc)(ev);
            (api.release)(ev);
            Some((pt.x, pt.y))
        }
    }

    /// Sends a macOS virtual key tap (down + up) via CoreGraphics for Presentation controls.
    pub fn send_key(keycode: u16) -> bool {
        let Some(api) = load_api() else { return false };
        let Some(key_fn) = api.key else { return false };
        if !is_accessibility_trusted() {
            return false;
        }
        unsafe {
            let d = key_fn(std::ptr::null(), keycode, true);
            let u = key_fn(std::ptr::null(), keycode, false);
            if !d.is_null() {
                (api.post)(0 /* kCGHIDEventTap */, d);
                (api.release)(d);
            }
            if !u.is_null() {
                (api.post)(0 /* kCGHIDEventTap */, u);
                (api.release)(u);
            }
        }
        true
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
    pub fn apply_mouse(_dx: f64, _dy: f64, _click: u8, _scroll: i32) -> bool { false }
    pub fn current_cursor_location() -> Option<(f64, f64)> { None }
    pub fn send_key(_keycode: u16) -> bool { false }
    pub fn set_input_volume(_vol: u8) {}
    pub fn get_input_volume() -> u8 { 60 }
}

pub fn current_cursor_location() -> Option<(f64, f64)> {
    macos_ptr::current_cursor_location()
}

pub fn new_state() -> PointerState {
    let settings = load_settings();
    let smooth = Arc::new((
        Mutex::new(SmoothBuf {
            pending_x: 0.0,
            pending_y: 0.0,
            rem_x: 0.0,
            rem_y: 0.0,
            glide: settings.glide as f64,
        }),
        Condvar::new(),
    ));
    let smooth_bg = Arc::clone(&smooth);
    // 120 Hz micro-interpolator worker: spreads 35-55 Hz BLE @ms deltas across smooth 8 ms steps
    // and sleeps on Condvar with 0 % CPU when the cursor is idle.
    std::thread::spawn(move || {
        let (mx, cv) = &*smooth_bg;
        loop {
            let (ix, iy) = {
                let mut g = mx.lock().unwrap();
                while g.pending_x.abs() < 0.15 && g.pending_y.abs() < 0.15 {
                    g.pending_x = 0.0;
                    g.pending_y = 0.0;
                    g = cv.wait(g).unwrap();
                }
                // Higher glide -> gentler exponential decay (more silky inertia); 0 -> snappy 3-frame settle.
                let alpha = (0.48 - g.glide.clamp(0.0, 1.0) * 0.24).clamp(0.20, 0.55);
                let step_x = g.pending_x * alpha;
                let step_y = g.pending_y * alpha;
                g.pending_x -= step_x;
                g.pending_y -= step_y;
                if g.pending_x.abs() < 0.12 { g.pending_x = 0.0; }
                if g.pending_y.abs() < 0.12 { g.pending_y = 0.0; }
                let fx = step_x + g.rem_x;
                let fy = step_y + g.rem_y;
                let ix = fx.trunc();
                let iy = fy.trunc();
                g.rem_x = fx - ix;
                g.rem_y = fy - iy;
                (ix, iy)
            };
            if ix != 0.0 || iy != 0.0 {
                let _ = macos_ptr::apply_mouse(ix, iy, 0, 0);
            }
            std::thread::sleep(Duration::from_millis(8));
        }
    });
    Arc::new(PointerHub {
        settings: Mutex::new(settings),
        mic_muted: Mutex::new(false),
        prev_input_vol: Mutex::new(60),
        stats: Mutex::new(RxStats {
            rx_count: 0,
            last_mode: String::new(),
            blocked_by_ax: false,
            last_emit: Instant::now() - Duration::from_secs(10),
        }),
        smooth,
    })
}

pub fn snapshot(hub: &PointerHub) -> PointerSnapshot {
    let trusted = macos_ptr::is_accessibility_trusted();
    let st = hub.stats.lock().unwrap();
    PointerSnapshot {
        settings: hub.settings.lock().unwrap().clone(),
        accessibility_trusted: trusted,
        mic_muted: *hub.mic_muted.lock().unwrap(),
        supported_os: cfg!(target_os = "macos"),
        rx_count: st.rx_count,
        last_mode: st.last_mode.clone(),
        blocked_by_ax: !trusted && st.rx_count > 0,
    }
}

/// Applies `@ms` / `@tilt` pointer packet from device with nonlinear acceleration curve.
pub fn handle_pointer_msg(app: &AppHandle, hub: &PointerHub, ty: &str, kv: &[(String, String)]) {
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
    // Ergonomic precision-to-flick curve: slow finger drags stay 1:1 crisp, fast swipes span the screen.
    let norm = (mag / 10.0).min(3.5);
    let gain = speed * (0.85 + accel * 1.45 * norm.powf(1.25));
    let dx = raw_dx * gain;
    let dy = raw_dy * gain;
    let click = kv.iter().find(|(a, _)| a == "c").and_then(|(_, v)| v.parse::<u8>().ok()).unwrap_or(0);
    let scroll = (get_f("sc") * (settings.scroll_speed as f64)).round() as i32;
    let trusted = macos_ptr::is_accessibility_trusted();
    let applied = if !trusted {
        false
    } else {
        if dx.abs() > 0.01 || dy.abs() > 0.01 {
            let (mx, cv) = &*hub.smooth;
            let mut g = mx.lock().unwrap();
            g.glide = settings.glide as f64;
            g.pending_x = (g.pending_x + dx).clamp(-420.0, 420.0);
            g.pending_y = (g.pending_y + dy).clamp(-420.0, 420.0);
            cv.notify_one();
        }
        if click != 0 || scroll != 0 {
            macos_ptr::apply_mouse(0.0, 0.0, click, scroll)
        } else {
            true
        }
    };
    let should_emit = {
        let mut st = hub.stats.lock().unwrap();
        let prev_blocked = st.blocked_by_ax;
        st.rx_count = st.rx_count.saturating_add(1);
        st.last_mode = ty.to_string();
        st.blocked_by_ax = !applied;
        let now = Instant::now();
        if st.rx_count == 1 || prev_blocked != st.blocked_by_ax || now.duration_since(st.last_emit) >= Duration::from_millis(500) {
            st.last_emit = now;
            true
        } else {
            false
        }
    };
    if should_emit {
        let _ = app.emit("pointer", snapshot(hub));
    }
}

/// Handles `@pres a=next|prev|black|esc` from the AI Buddy Presentation app (no gyro).
pub fn handle_presenter_msg(app: &AppHandle, hub: &PointerHub, kv: &[(String, String)]) {
    let act = kv
        .iter()
        .find(|(k, _)| k == "a")
        .map(|(_, v)| v.as_str())
        .unwrap_or("");
    let keycode = match act {
        "next" => 124u16,  // kVK_RightArrow
        "prev" => 123u16,  // kVK_LeftArrow
        "black" => 11u16,  // kVK_ANSI_B
        "esc" => 53u16,    // kVK_Escape
        _ => return,
    };
    let ok = macos_ptr::send_key(keycode);
    {
        let mut st = hub.stats.lock().unwrap();
        st.rx_count = st.rx_count.saturating_add(1);
        st.last_mode = "pres".into();
        st.blocked_by_ax = !ok;
    }
    let _ = app.emit("pointer", snapshot(hub));
}

/// Applies `@flip down=1|0` from device IMU on a background thread so BLE notifications never stall.
pub fn handle_flip(app: &AppHandle, hub: &PointerState, face_down: bool) {
    let enabled = hub.settings.lock().unwrap().flip_to_mute;
    if !enabled {
        return;
    }
    *hub.mic_muted.lock().unwrap() = face_down;
    let _ = app.emit("pointer", snapshot(hub));
    let hub_bg = Arc::clone(hub);
    std::thread::spawn(move || {
        if face_down {
            let cur = macos_ptr::get_input_volume();
            if cur > 0 {
                *hub_bg.prev_input_vol.lock().unwrap() = cur;
            }
            macos_ptr::set_input_volume(0);
        } else {
            let prev = *hub_bg.prev_input_vol.lock().unwrap();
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
    let restore_mic = !clean.flip_to_mute && *st.mic_muted.lock().unwrap();
    {
        let mut g = st.lock_settings();
        *g = clean;
        save_settings(&g);
    }
    if restore_mic {
        *st.mic_muted.lock().unwrap() = false;
        let prev = *st.prev_input_vol.lock().unwrap();
        std::thread::spawn(move || {
            macos_ptr::set_input_volume(prev.max(70));
        });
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
        assert!(!def.flip_to_mute);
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
