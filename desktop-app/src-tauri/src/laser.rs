//! Floating red laser dot overlay for Presentation mode (0.6.4-b).
//! Renders a click-through, non-activating, translucent red laser dot above fullscreen
//! Keynote / Google Slides / PowerPoint windows (`NSScreenSaverWindowLevel = 1000`).
//! Controlled purely by tactile finger movement on the AI Buddy (`@laser on=1|0 dx=.. dy=..`)
//! without moving the real mouse cursor or stealing focus.
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Manager};

pub const LASER_SIZE: f64 = 48.0;

#[derive(Clone, Copy, Debug)]
struct LaserPos {
    visible: bool,
    x: f64,
    y: f64,
}

pub struct LaserHub {
    pos: Mutex<LaserPos>,
}

pub type LaserState = Arc<LaserHub>;

pub fn new_state() -> LaserState {
    Arc::new(LaserHub {
        pos: Mutex::new(LaserPos {
            visible: false,
            x: 735.0,
            y: 478.0,
        }),
    })
}

#[cfg(target_os = "macos")]
mod macos_laser {
    use super::LASER_SIZE;
    use std::ffi::{c_char, c_void};

    #[repr(C)]
    #[derive(Clone, Copy)]
    struct NSPoint {
        x: f64,
        y: f64,
    }

    #[repr(C)]
    #[derive(Clone, Copy)]
    struct NSSize {
        width: f64,
        height: f64,
    }

    #[repr(C)]
    #[derive(Clone, Copy)]
    struct NSRect {
        origin: NSPoint,
        size: NSSize,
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

    unsafe fn msg0_usize(obj: *mut c_void, s: *mut c_void) -> usize {
        let f: extern "C" fn(*mut c_void, *mut c_void) -> usize = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s)
    }

    unsafe fn msg1_usize_ptr(obj: *mut c_void, s: *mut c_void, idx: usize) -> *mut c_void {
        let f: extern "C" fn(*mut c_void, *mut c_void, usize) -> *mut c_void = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s, idx)
    }

    unsafe fn msg0_rect(obj: *mut c_void, s: *mut c_void) -> NSRect {
        let f: extern "C" fn(*mut c_void, *mut c_void) -> NSRect = std::mem::transmute(objc_msgSend as *const c_void);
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

    unsafe fn msg1_ptr(obj: *mut c_void, s: *mut c_void, v: *mut c_void) {
        let f: extern "C" fn(*mut c_void, *mut c_void, *mut c_void) = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s, v);
    }

    unsafe fn msg0_void(obj: *mut c_void, s: *mut c_void) {
        let f: extern "C" fn(*mut c_void, *mut c_void) = std::mem::transmute(objc_msgSend as *const c_void);
        f(obj, s);
    }

    unsafe fn set_frame(win: *mut c_void, rect: NSRect) {
        let f: extern "C" fn(*mut c_void, *mut c_void, NSRect, i8, i8) = std::mem::transmute(objc_msgSend as *const c_void);
        f(win, sel(b"setFrame:display:animate:\0"), rect, 1, 0);
    }

    pub fn primary_screen_size() -> (f64, f64) {
        unsafe {
            let cls = objc_getClass(b"NSScreen\0".as_ptr() as *const c_char);
            if cls.is_null() {
                return (1470.0, 956.0);
            }
            let screens = msg0_ptr(cls, sel(b"screens\0"));
            let screen = if !screens.is_null() && msg0_usize(screens, sel(b"count\0")) > 0 {
                msg1_usize_ptr(screens, sel(b"objectAtIndex:\0"), 0)
            } else {
                msg0_ptr(cls, sel(b"mainScreen\0"))
            };
            if screen.is_null() {
                return (1470.0, 956.0);
            }
            let f = msg0_rect(screen, sel(b"frame\0"));
            (f.size.width.max(320.0), f.size.height.max(240.0))
        }
    }

    pub fn configure_window(window: &tauri::WebviewWindow) {
        if let Ok(raw) = window.ns_window() {
            unsafe {
                let win = raw as *mut c_void;
                // NSScreenSaverWindowLevel (1000) floats above fullscreen presentations.
                msg1_isize(win, sel(b"setLevel:\0"), 1000);
                // CanJoinAllSpaces | Stationary | IgnoresCycle | FullScreenAuxiliary
                msg1_usize(win, sel(b"setCollectionBehavior:\0"), (1 << 0) | (1 << 4) | (1 << 6) | (1 << 8));
                msg1_bool(win, sel(b"setIgnoresMouseEvents:\0"), 1);
                msg1_bool(win, sel(b"setHasShadow:\0"), 0);
                msg1_bool(win, sel(b"setOpaque:\0"), 0);
                let color_cls = objc_getClass(b"NSColor\0".as_ptr() as *const c_char);
                if !color_cls.is_null() {
                    let clear = msg0_ptr(color_cls, sel(b"clearColor\0"));
                    if !clear.is_null() {
                        msg1_ptr(win, sel(b"setBackgroundColor:\0"), clear);
                    }
                }
            }
        }
    }

    pub fn place_and_show(window: &tauri::WebviewWindow, cg_x: f64, cg_y: f64) {
        let (_sw, sh) = primary_screen_size();
        let rect = NSRect {
            origin: NSPoint {
                x: cg_x - LASER_SIZE / 2.0,
                y: sh - cg_y - LASER_SIZE / 2.0,
            },
            size: NSSize {
                width: LASER_SIZE,
                height: LASER_SIZE,
            },
        };
        if let Ok(raw) = window.ns_window() {
            unsafe {
                let win = raw as *mut c_void;
                set_frame(win, rect);
                // orderFrontRegardless shows the dot without activating AI Buddy or stealing Keynote focus.
                msg0_void(win, sel(b"orderFrontRegardless\0"));
            }
        }
    }

    pub fn hide_window(window: &tauri::WebviewWindow) {
        if let Ok(raw) = window.ns_window() {
            unsafe {
                let win = raw as *mut c_void;
                msg1_ptr(win, sel(b"orderOut:\0"), std::ptr::null_mut());
            }
        }
    }
}

#[cfg(not(target_os = "macos"))]
mod macos_laser {
    pub fn primary_screen_size() -> (f64, f64) { (1440.0, 900.0) }
    pub fn configure_window(_window: &tauri::WebviewWindow) {}
    pub fn place_and_show(_window: &tauri::WebviewWindow, _cg_x: f64, _cg_y: f64) {}
    pub fn hide_window(_window: &tauri::WebviewWindow) {}
}

pub fn ensure_window(app: &AppHandle) {
    #[cfg(not(target_os = "macos"))]
    {
        let _ = app;
        return;
    }
    #[cfg(target_os = "macos")]
    {
        if app.get_webview_window("laser").is_some() {
            return;
        }
        let app_c = app.clone();
        let _ = app.run_on_main_thread(move || {
            if app_c.get_webview_window("laser").is_some() {
                return;
            }
            if let Ok(w) = tauri::WebviewWindowBuilder::new(
                &app_c,
                "laser",
                tauri::WebviewUrl::App("laser.html".into()),
            )
            .title("AI Buddy Laser")
            .inner_size(LASER_SIZE, LASER_SIZE)
            .resizable(false)
            .decorations(false)
            .transparent(true)
            .shadow(false)
            .always_on_top(true)
            .skip_taskbar(true)
            .focused(false)
            .visible(false)
            .build()
            {
                let _ = w.set_ignore_cursor_events(true);
                macos_laser::configure_window(&w);
            }
        });
    }
}

pub fn hide(app: &AppHandle, st: &LaserState) {
    {
        let mut p = st.pos.lock().unwrap();
        if !p.visible {
            return;
        }
        p.visible = false;
    }
    let app_c = app.clone();
    let _ = app.run_on_main_thread(move || {
        if let Some(w) = app_c.get_webview_window("laser") {
            macos_laser::hide_window(&w);
        }
    });
}

/// Handles `@laser on=1|0 [dx=..] [dy=..]` from the AI Buddy Presentation laser pad.
pub fn handle_laser_msg(app: &AppHandle, st: &LaserState, kv: &[(String, String)]) {
    let on = kv
        .iter()
        .find(|(k, _)| k == "on")
        .map(|(_, v)| v == "1")
        .unwrap_or(false);
    if !on {
        hide(app, st);
        return;
    }
    let get_f = |k: &str| -> f64 {
        kv.iter()
            .find(|(a, _)| a == k)
            .and_then(|(_, v)| v.parse::<f64>().ok())
            .unwrap_or(0.0)
    };
    let raw_dx = get_f("dx");
    let raw_dy = get_f("dy");
    let mag = (raw_dx * raw_dx + raw_dy * raw_dy).sqrt();
    let gain = 1.45 * (1.0 + 0.55 * (mag / 14.0).min(1.6));
    let dx = raw_dx * gain;
    let dy = raw_dy * gain;

    let (x, y) = {
        let mut p = st.pos.lock().unwrap();
        let (sw, sh) = macos_laser::primary_screen_size();
        if !p.visible {
            // Start from current cursor location if available, else screen center.
            if let Some((cx, cy)) = crate::pointer::current_cursor_location() {
                p.x = cx;
                p.y = cy;
            } else {
                p.x = sw / 2.0;
                p.y = sh / 2.0;
            }
            p.visible = true;
        }
        p.x = (p.x + dx).clamp(0.0, sw);
        p.y = (p.y + dy).clamp(0.0, sh);
        (p.x, p.y)
    };

    ensure_window(app);
    let app_c = app.clone();
    let _ = app.run_on_main_thread(move || {
        if let Some(w) = app_c.get_webview_window("laser") {
            macos_laser::configure_window(&w);
            macos_laser::place_and_show(&w, x, y);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn laser_state_starts_hidden_with_valid_size() {
        let st = new_state();
        let p = st.pos.lock().unwrap();
        assert!(!p.visible);
        assert_eq!(LASER_SIZE, 48.0);
    }
}
