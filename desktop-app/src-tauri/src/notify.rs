//! Notification policy (shared core, 0.6.2-a). Decides when to tell the user something; the delivery goes through
//! tauri-plugin-notification, which also exists on Android and iOS, so the policy ports unchanged.
use std::sync::atomic::{AtomicBool, Ordering};
use tauri::AppHandle;
use tauri_plugin_notification::NotificationExt;

static LOW_SENT: AtomicBool = AtomicBool::new(false);
pub const LOW_BATTERY: i32 = 20;

pub fn send(app: &AppHandle, title: &str, body: &str) {
    crate::link::llog(&format!("notify: {title}"));
    let _ = app.notification().builder().title(title).body(body).show();
}
pub fn approval_pending(app: &AppHandle, what: &str) {
    send(app, "Claude Code pide permiso", &format!("{what} · toca el AI Buddy para permitir, o gira atrás para denegar"));
}
pub fn link_lost(app: &AppHandle) {
    send(app, "AI Buddy desconectado", "Se perdió el enlace con el aparato. Reconectando sola en cuanto vuelva a estar cerca.");
}
pub fn needs_repair(app: &AppHandle) {
    send(app, "AI Buddy: vuelve a emparejar", "macOS ya no tiene el enlace Bluetooth con el aparato. Abre AI Buddy y pulsa Conectar BLE.");
}
/// Battery report from the device: notifies once when it drops to LOW_BATTERY or less (not charging), re-arms above +5.
pub fn battery(app: &AppHandle, pct: i32, charging: bool) {
    if pct < 0 {
        return;
    }
    if charging || pct > LOW_BATTERY + 5 {
        LOW_SENT.store(false, Ordering::SeqCst);
    } else if pct <= LOW_BATTERY && !LOW_SENT.swap(true, Ordering::SeqCst) {
        send(app, "AI Buddy con batería baja", &format!("Queda {pct} %. Conéctalo a USB-C."));
    }
}
