//! Platform adapters (0.4.1). Everything OS-specific the shared core needs lives here, behind small functions:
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

/// Formats a safe single-line `security -i` command to store a Keychain generic password with `-T /usr/bin/security`.
/// Rejects control characters or quotes so the stdin script can never inject extra commands.
fn format_security_add_cmd(service: &str, account: &str, value: &str) -> Option<String> {
    let valid_token = |s: &str| {
        !s.is_empty()
            && !s
                .chars()
                .any(|c| c.is_control() || c == '"' || c == '\\' || c == '\'' || c.is_whitespace())
    };
    let valid_val = |s: &str| {
        !s.is_empty() && !s.chars().any(|c| c.is_control() || c == '"' || c == '\\')
    };
    if !valid_token(service) || !valid_token(account) || !valid_val(value) {
        return None;
    }
    Some(format!(
        "add-generic-password -s \"{service}\" -a \"{account}\" -T /usr/bin/security -U -w \"{value}\""
    ))
}

#[cfg(target_os = "macos")]
fn acl_marker_path() -> std::path::PathBuf {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    std::path::PathBuf::from(home)
        .join(".aibuddy")
        .join("keychain-acl-v1")
}

#[cfg(target_os = "macos")]
fn security_find_secret(service: &str, account: &str) -> Option<Vec<u8>> {
    use std::process::{Command, Stdio};
    let out = Command::new("/usr/bin/security")
        .args(["find-generic-password", "-s", service, "-a", account, "-w"])
        .stderr(Stdio::null())
        .output()
        .ok()?;
    if !out.status.success() {
        return None;
    }
    let s = String::from_utf8(out.stdout).ok()?;
    let trimmed = s.trim_end_matches(&['\r', '\n'][..]);
    if trimmed.is_empty() {
        None
    } else {
        Some(trimmed.as_bytes().to_vec())
    }
}

#[cfg(target_os = "macos")]
fn security_delete_secret(service: &str, account: &str) {
    use std::process::{Command, Stdio};
    let _ = Command::new("/usr/bin/security")
        .args(["delete-generic-password", "-s", service, "-a", account])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status();
}

#[cfg(target_os = "macos")]
fn security_write_secret(service: &str, account: &str, v: &[u8]) -> bool {
    use std::io::Write;
    use std::process::{Command, Stdio};
    let Ok(val) = std::str::from_utf8(v) else {
        return false;
    };
    let Some(cmd) = format_security_add_cmd(service, account, val) else {
        return false;
    };
    // Delete first so any legacy CDHash-only ACL from an earlier ad-hoc build is replaced cleanly
    // with an ACL trusting Apple-signed `/usr/bin/security` (avoids re-prompting on every local rebuild).
    security_delete_secret(service, account);
    let Ok(mut child) = Command::new("/usr/bin/security")
        .arg("-i")
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
    else {
        return false;
    };
    if let Some(mut si) = child.stdin.take() {
        let _ = writeln!(si, "{cmd}");
    }
    let ok = child.wait().map(|s| s.success()).unwrap_or(false);
    if ok {
        security_find_secret(service, account).is_some()
    } else {
        false
    }
}

#[cfg(target_os = "macos")]
fn maybe_upgrade_acl(service: &str, account: &str, v: &[u8]) {
    let marker = acl_marker_path();
    if marker.exists() {
        return;
    }
    if security_write_secret(service, account, v) {
        if let Some(dir) = marker.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let _ = std::fs::write(&marker, "v1\n");
    }
}

/// Generic secret store used for the pairing (service `com.aibuddy.hub.link`).
/// On macOS, delegates Keychain I/O to Apple-signed `/usr/bin/security` via stdin (`-i`, never argv) with
/// `-T /usr/bin/security` so local ad-hoc rebuilds do not trigger a Keychain permission dialog on every build.
/// Transparently migrates legacy `security_framework` items on first read.
#[cfg(target_os = "macos")]
pub fn secret_get(service: &str, account: &str) -> Option<Vec<u8>> {
    if let Some(v) = security_find_secret(service, account) {
        maybe_upgrade_acl(service, account, &v);
        return Some(v);
    }
    // One-time fallback for items created before 0.4.1 by `security_framework`.
    if let Ok(v) = security_framework::passwords::get_generic_password(service, account) {
        let _ = security_write_secret(service, account, &v);
        return Some(v);
    }
    None
}
#[cfg(target_os = "macos")]
pub fn secret_set(service: &str, account: &str, v: &[u8]) -> bool {
    if security_write_secret(service, account, v) {
        let marker = acl_marker_path();
        if let Some(dir) = marker.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let _ = std::fs::write(&marker, "v1\n");
        return true;
    }
    // Fallback for binary/non-UTF-8 secrets if ever needed.
    security_framework::passwords::set_generic_password(service, account, v).is_ok()
}
#[cfg(target_os = "macos")]
pub fn secret_del(service: &str, account: &str) {
    security_delete_secret(service, account);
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
    let read = || -> Option<String> {
        let raw = security_find_secret(BRIDGE_SERVICE, BRIDGE_ACCOUNT)?;
        let t = String::from_utf8(raw).ok()?.trim().to_string();
        if t.len() >= 32 { Some(t) } else { None }
    };
    if let Some(t) = read() {
        return Some(t);
    }
    let mut b = [0u8; 32];
    getrandom::getrandom(&mut b).ok()?;
    let t = ab_link::hex(&b);
    let _ = security_write_secret(BRIDGE_SERVICE, BRIDGE_ACCOUNT, t.as_bytes());
    read()
}
#[cfg(not(target_os = "macos"))]
pub fn bridge_token() -> Option<String> {
    None // TODO(port): per-OS secret store; without a token the bridge stays off
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn security_cmd_accepts_pairing_payload_and_rejects_injection() {
        let cmd = format_security_add_cmd(
            "com.aibuddy.hub.link",
            "device-pairing",
            "ab010203040506 00112233445566778899aabbccddeeff",
        );
        assert!(cmd.is_some());
        let line = cmd.unwrap();
        assert!(line.contains("-T /usr/bin/security"));
        assert!(line.contains("-s \"com.aibuddy.hub.link\""));
        assert!(format_security_add_cmd("svc", "acc", "bad\"quote").is_none());
        assert!(format_security_add_cmd("svc", "acc", "line1\nline2").is_none());
        assert!(format_security_add_cmd("bad svc", "acc", "ok").is_none());
    }
}
