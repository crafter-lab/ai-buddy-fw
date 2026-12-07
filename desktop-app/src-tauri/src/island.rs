//! macOS Dynamic Island / Notch ambient overlay (0.7.0 / refined 2026-12-06).
//! Sits truly flush at the physical MacBook camera notch (`y_top = 0`, `NSStatusWindowLevel = 25`),
//! hugging the left and right ears of the camera at `32 pt` height when idle so it NEVER hangs over
//! the workspace or blocks clicks. Expands cleanly downwards (`104 pt`) ONLY on hover or when a
//! sticky `¿Permitir?` alert arrives (still strictly ZERO Allow buttons on Mac).
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use tauri::{AppHandle, Emitter, Manager, State};

pub const ISLAND_COMPACT_HEIGHT: f64 = 32.0;
pub const ISLAND_EXPANDED_WIDTH: f64 = 336.0;
pub const ISLAND_EXPANDED_HEIGHT: f64 = 104.0;
pub const EAR_WING_WIDTH: f64 = 52.0;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct IslandPrefs {
    pub enabled: bool,
    #[serde(default)]
    pub notch_width: f64,
    #[serde(default)]
    pub notch_height: f64,
}

impl Default for IslandPrefs {
    fn default() -> Self {
        Self {
            enabled: cfg!(target_os = "macos"),
            notch_width: 180.0,
            notch_height: ISLAND_COMPACT_HEIGHT,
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

#[cfg(target_os = "macos")]
mod macos_notch {
    use super::*;
    use std::ffi::{c_char, c_void};

    #[repr(C)]
    #[derive(Clone, Copy, Debug)]
    pub struct NSPoint {
        pub x: f64,
        pub y: f64,
    }

    #[repr(C)]
    #[derive(Clone, Copy, Debug)]
    pub struct NSSize {
        pub width: f64,
        pub height: f64,
    }

    #[repr(C)]
    #[derive(Clone, Copy, Debug)]
    pub struct NSRect {
        pub origin: NSPoint,
        pub size: NSSize,
    }

    #[repr(C)]
    #[derive(Clone, Copy, Debug)]
    pub struct NSEdgeInsets {
        pub top: f64,
        pub left: f64,
        pub bottom: f64,
        pub right: f64,
    }

    #[derive(Clone, Copy, Debug)]
    pub struct NotchGeometry {
        pub screen_x: f64,
        pub screen_y: f64,
        pub screen_w: f64,
        pub screen_h: f64,
        pub notch_w: f64,
        pub notch_h: f64,
    }

    extern "C" {
        fn objc_getClass(name: *const c_char) -> *mut c_void;
        fn sel_registerName(name: *const c_char) -> *mut c_void;
        fn objc_msgSend();
    }

    unsafe fn sel(name: &[u8]) -> *mut c_void {
        sel_registerName(name.as_ptr() as *const c_char)
    }

    unsafe fn msg0_ptr(obj: *mut c_void, s: *mut c_void) -> *mut c_void {
        let f: extern "C" fn(*mut c_void, *mut c_void) -> *mut c_void = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s)
    }

    unsafe fn msg0_rect(obj: *mut c_void, s: *mut c_void) -> NSRect {
        let f: extern "C" fn(*mut c_void, *mut c_void) -> NSRect = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s)
    }

    unsafe fn msg0_insets(obj: *mut c_void, s: *mut c_void) -> NSEdgeInsets {
        let f: extern "C" fn(*mut c_void, *mut c_void) -> NSEdgeInsets = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s)
    }

    unsafe fn msg1_bool(obj: *mut c_void, s: *mut c_void, v: i8) {
        let f: extern "C" fn(*mut c_void, *mut c_void, i8) = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s, v);
    }

    unsafe fn msg1_isize(obj: *mut c_void, s: *mut c_void, v: isize) {
        let f: extern "C" fn(*mut c_void, *mut c_void, isize) = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s, v);
    }

    unsafe fn msg1_usize(obj: *mut c_void, s: *mut c_void, v: usize) {
        let f: extern "C" fn(*mut c_void, *mut c_void, usize) = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s, v);
    }

    unsafe fn msg_responds(obj: *mut c_void, target: *mut c_void) -> bool {
        let f: extern "C" fn(*mut c_void, *mut c_void, *mut c_void) -> i8 = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, sel(b"respondsToSelector:\0"), target) != 0
    }

    unsafe fn set_frame(win: *mut c_void, rect: NSRect) {
        let f: extern "C" fn(*mut c_void, *mut c_void, NSRect, i8, i8) = std::mem::transmute(objc_msgSend as *const c_void);
        f(win, sel(b"setFrame:display:animate:\0"), rect, 1, 0);
    }

    pub fn measure_notch() -> NotchGeometry {
        unsafe {
            let cls = objc_getClass(b"NSScreen\0".as_ptr() as *const c_char);
            if cls.is_null() {
                return NotchGeometry { screen_x: 0.0, screen_y: 0.0, screen_w: 1470.0, screen_h: 956.0, notch_w: 180.0, notch_h: 32.0 };
            }
            let screen = msg0_ptr(cls, sel(b"mainScreen\0"));
            if screen.is_null() {
                return NotchGeometry { screen_x: 0.0, screen_y: 0.0, screen_w: 1470.0, screen_h: 956.0, notch_w: 180.0, notch_h: 32.0 };
            }
            let frame = msg0_rect(screen, sel(b"frame\0"));
            let mut notch_h = ISLAND_COMPACT_HEIGHT;
            let mut notch_w = 180.0;
            let sel_safe = sel(b"safeAreaInsets\0");
            if msg_responds(screen, sel_safe) {
                let ins = msg0_insets(screen, sel_safe);
                if ins.top >= 20.0 && ins.top <= 64.0 {
                    notch_h = ins.top;
                }
            }
            let sel_l = sel(b"auxiliaryTopLeftArea\0");
            let sel_r = sel(b"auxiliaryTopRightArea\0");
            if msg_responds(screen, sel_l) && msg_responds(screen, sel_r) {
                let l = msg0_rect(screen, sel_l);
                let r = msg0_rect(screen, sel_r);
                let gap = r.origin.x - (l.origin.x + l.size.width);
                if gap >= 120.0 && gap <= 320.0 {
                    notch_w = gap;
                }
            }
            NotchGeometry {
                screen_x: frame.origin.x,
                screen_y: frame.origin.y,
                screen_w: frame.size.width,
                screen_h: frame.size.height,
                notch_w,
                notch_h,
            }
        }
    }

    /// Configures the NSWindow to sit directly in the camera notch (above menu bar, across Spaces)
    /// and positions it at the exact top edge (`y_top = 0`) without menu-bar clamping.
    pub fn apply_notch_frame(window: &tauri::WebviewWindow, expanded: bool) {
        let g = measure_notch();
        let w = if expanded {
            ISLAND_EXPANDED_WIDTH.max(g.notch_w + EAR_WING_WIDTH * 2.0)
        } else {
            g.notch_w + EAR_WING_WIDTH * 2.0
        };
        let h = if expanded { ISLAND_EXPANDED_HEIGHT } else { g.notch_h };
        let rect = NSRect {
            origin: NSPoint {
                x: g.screen_x + (g.screen_w - w) / 2.0,
                y: g.screen_y + g.screen_h - h,
            },
            size: NSSize { width: w, height: h },
        };
        if let Ok(raw) = window.ns_window() {
            unsafe {
                let win = raw as *mut c_void;
                // NSStatusWindowLevel (25) places the pill right at the menu bar / camera notch.
                msg1_isize(win, sel(b"setLevel:\0"), 25);
                // CanJoinAllSpaces (1<<0) | Stationary (1<<4) | IgnoresCycle (1<<6) | FullScreenAuxiliary (1<<8)
                msg1_usize(win, sel(b"setCollectionBehavior:\0"), (1 << 0) | (1 << 4) | (1 << 6) | (1 << 8));
                msg1_bool(win, sel(b"setHasShadow:\0"), 0);
                msg1_bool(win, sel(b"setOpaque:\0"), 0);
                set_frame(win, rect);
            }
        }
    }
}

#[cfg(not(target_os = "macos"))]
mod macos_notch {
    #[derive(Clone, Copy, Debug)]
    pub struct NotchGeometry {
        pub notch_w: f64,
        pub notch_h: f64,
    }
    pub fn measure_notch() -> NotchGeometry {
        NotchGeometry { notch_w: 180.0, notch_h: 32.0 }
    }
    pub fn apply_notch_frame(_window: &tauri::WebviewWindow, _expanded: bool) {}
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
                let win_c = win.clone();
                let _ = app.run_on_main_thread(move || {
                    macos_notch::apply_notch_frame(&win_c, false);
                    let _ = win_c.show();
                });
            } else {
                let _ = win.hide();
            }
            return;
        }
        if !show {
            return;
        }
        let g = macos_notch::measure_notch();
        let w = g.notch_w + EAR_WING_WIDTH * 2.0;
        let h = g.notch_h;
        if let Ok(win) = tauri::WebviewWindowBuilder::new(
            app,
            "island",
            tauri::WebviewUrl::App("island.html".into()),
        )
        .title("AI Buddy Island")
        .inner_size(w, h)
        .decorations(false)
        .transparent(true)
        .shadow(false)
        .resizable(false)
        .always_on_top(true)
        .skip_taskbar(true)
        .focused(false)
        .visible(true)
        .build()
        {
            let win_c = win.clone();
            let _ = app.run_on_main_thread(move || {
                macos_notch::apply_notch_frame(&win_c, false);
            });
        }
    }
}

#[tauri::command]
pub fn island_get(st: State<'_, IslandState>) -> IslandPrefs {
    let g = macos_notch::measure_notch();
    IslandPrefs {
        enabled: st.enabled.load(Ordering::SeqCst),
        notch_width: g.notch_w,
        notch_height: g.notch_h,
    }
}

#[tauri::command]
pub fn island_set_enabled(app: AppHandle, st: State<'_, IslandState>, enabled: bool) -> IslandPrefs {
    let g = macos_notch::measure_notch();
    let eff = cfg!(target_os = "macos") && enabled;
    st.enabled.store(eff, Ordering::SeqCst);
    let prefs = IslandPrefs {
        enabled: eff,
        notch_width: g.notch_w,
        notch_height: g.notch_h,
    };
    save_prefs(&prefs);
    ensure_window(&app, eff);
    let _ = app.emit("island_prefs", &prefs);
    prefs
}

#[tauri::command]
pub fn island_set_expanded(app: AppHandle, expanded: bool) {
    #[cfg(target_os = "macos")]
    if let Some(win) = app.get_webview_window("island") {
        let win_c = win.clone();
        let _ = app.run_on_main_thread(move || {
            macos_notch::apply_notch_frame(&win_c, expanded);
        });
    }
    #[cfg(not(target_os = "macos"))]
    let _ = (app, expanded);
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
        assert_eq!(ISLAND_COMPACT_HEIGHT, 32.0);
        assert!(ISLAND_EXPANDED_WIDTH >= 300.0 && ISLAND_EXPANDED_HEIGHT >= 96.0);
        let d = IslandPrefs::default();
        assert_eq!(d.enabled, cfg!(target_os = "macos"));
    }
}
