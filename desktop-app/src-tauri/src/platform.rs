//! Platform adapters (0.4.0). Everything OS-specific the shared core needs lives here, behind small functions:
//! secrets (macOS Keychain today; Windows Credential Manager / Android Keystore later), the Claude Code hook token,
//! and native window chrome (macOS sidebar vibrancy, with a solid-surface fallback on every other OS and mobile).
//! The hub link, pairing, approval state machine, reconnect policy and notification policy stay platform-free.

/// Returns the current operating system identifier (e.g. "macos", "windows", "linux", "android", "ios").
pub fn os_name() -> &'static str {
    std::env::consts::OS
}

/// Applies native OS window chrome to the main window.
/// On macOS, enables `NSVisualEffectMaterial::Sidebar` following window active state so the sidebar shows real
/// system vibrancy while the content pane renders an opaque surface over it.
/// On non-macOS and mobile targets, returns `false` so the UI uses its solid-surface fallback cleanly.
#[cfg(target_os = "macos")]
pub fn apply_window_style(window: &tauri::WebviewWindow) -> bool {
    use tauri::window::{Effect, EffectState, EffectsBuilder};
    let effects = EffectsBuilder::new()
        .effect(Effect::Sidebar)
        .state(EffectState::FollowsWindowActiveState)
        .build();
    window.set_effects(effects).is_ok()
}

#[cfg(not(target_os = "macos"))]
pub fn apply_window_style(_window: &tauri::WebviewWindow) -> bool {
    false
}

/// Generic secret store used for the pairing (service `com.aibuddy.hub.link`).
#[cfg(target_os = "macos")]
pub fn secret_get(service: &str, account: &str) -> Option<Vec<u8>> {
    security_framework::passwords::get_generic_password(service, account).ok()
}
#[cfg(target_os = "macos")]
pub fn secret_set(service: &str, account: &str, v: &[u8]) -> bool {
    security_framework::passwords::set_generic_password(service, account, v).is_ok()
}
#[cfg(target_os = "macos")]
pub fn secret_del(service: &str, account: &str) {
    let _ = security_framework::passwords::delete_generic_password(service, account);
}
#[cfg(not(target_os = "macos"))]
pub fn secret_get(_service: &str, _account: &str) -> Option<Vec<u8>> {
    None // TODO(port): Windows Credential Manager, Android Keystore, iOS Keychain
}
#[cfg(not(target_os = "macos"))]
pub fn secret_set(_service: &str, _account: &str, _v: &[u8]) -> bool {
    false
}
#[cfg(not(target_os = "macos"))]
pub fn secret_del(_service: &str, _account: &str) {}

/// Token shared by the approval bridge and the Claude Code hook script. On macOS it is a Keychain item created through
/// `/usr/bin/security` with that tool in its access list, so the hook script can read it without a dialog and without the
/// token ever being written to a file, an argument list or a log.
pub const BRIDGE_SERVICE: &str = "com.aibuddy.hub.bridge";
pub const BRIDGE_ACCOUNT: &str = "hook-token";

#[cfg(target_os = "macos")]
pub fn bridge_token() -> Option<String> {
    use std::io::Write;
    use std::process::{Command, Stdio};
    let read = || -> Option<String> {
        let out = Command::new("/usr/bin/security")
            .args(["find-generic-password", "-s", BRIDGE_SERVICE, "-a", BRIDGE_ACCOUNT, "-w"])
            .stderr(Stdio::null())
            .output()
            .ok()?;
        let t = String::from_utf8(out.stdout).ok()?.trim().to_string();
        if out.status.success() && t.len() >= 32 { Some(t) } else { None }
    };
    if let Some(t) = read() {
        return Some(t);
    }
    let mut b = [0u8; 32];
    getrandom::getrandom(&mut b).ok()?;
    let t = ab_link::hex(&b);
    let mut child = Command::new("/usr/bin/security")
        .arg("-i")
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    {
        let mut si = child.stdin.take()?;
        // Interactive mode reads the command from stdin, so the token never appears in argv or ps.
        let _ = writeln!(
            si,
            "add-generic-password -s {BRIDGE_SERVICE} -a {BRIDGE_ACCOUNT} -T /usr/bin/security -U -w {t}"
        );
    }
    let _ = child.wait();
    read()
}
#[cfg(not(target_os = "macos"))]
pub fn bridge_token() -> Option<String> {
    None // TODO(port): per-OS secret store; without a token the bridge stays off
}
