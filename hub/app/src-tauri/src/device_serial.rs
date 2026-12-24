use crate::local_env::{home, run};
use serde_json::{json, Value};
use std::{
    fs,
    io::{ErrorKind, Read, Write},
    os::unix::fs::OpenOptionsExt,
    process::Command,
    sync::Mutex,
    time::{Duration, Instant},
};

fn label(port: &str) -> Option<&'static str> {
    let name = port.strip_prefix("/dev/cu.")?;
    if name.contains("..")
        || !name
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
    {
        return None;
    }
    [
        ("usbmodem", "USB modem"),
        ("usbserial", "USB serial"),
        ("SLAB", "Silicon Labs"),
        ("wchusbserial", "WCH serial"),
    ]
    .into_iter()
    .find(|(p, _)| name.starts_with(p))
    .map(|(_, l)| l)
}
#[tauri::command]
pub async fn list_serial_ports() -> Result<Vec<Value>, String> {
    let mut paths: Vec<_> = fs::read_dir("/dev")
        .map_err(|_| "Cannot scan /dev.")?
        .flatten()
        .filter_map(|e| e.path().to_str().map(str::to_owned))
        .collect();
    paths.sort();
    Ok(paths
        .into_iter()
        .filter_map(|path| label(&path).map(|label| json!({"path":path,"label":label})))
        .collect())
}
#[tauri::command]
pub async fn get_firmware_info() -> Value {
    for repo in ["ai-buddy-private", "ai-buddy-fw-repo"] {
        let root = home().join("build").join(repo);
        for file in [
            "firmware/launcher/version.txt",
            "launcher/version.txt",
            "version.txt",
        ] {
            let p = root.join(file);
            if let Ok(s) = fs::read_to_string(&p) {
                if let Some(version) = s.lines().next() {
                    return json!({"version":version,"path":p});
                }
            }
        }
    }
    json!({"version":"Not detected locally"})
}
fn line(cmd: &str, arg: Option<&str>) -> Result<String, String> {
    let arg = arg.unwrap_or("");
    if arg.len() > 1024 || arg.chars().any(char::is_control) {
        return Err("Invalid command argument.".into());
    }
    let arg = arg.trim();
    match cmd {
        "patio status" | "patio poll" if arg.is_empty() => Ok(format!("{cmd}\n")),
        "patio token" if !arg.is_empty() && !arg.contains(char::is_whitespace) => {
            Ok(format!("{cmd} {arg}\n"))
        }
        "patio url"
            if tauri::Url::parse(arg)
                .is_ok_and(|u| matches!(u.scheme(), "http" | "https") && u.has_host())
                && !arg.contains(char::is_whitespace) =>
        {
            Ok(format!("{cmd} {arg}\n"))
        }
        "patio dm"
            if arg.split_once(' ').is_some_and(|(id, msg)| {
                id.bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b"_-".contains(&b))
                    && !msg.trim().is_empty()
            }) =>
        {
            Ok(format!("{cmd} {arg}\n"))
        }
        _ => Err("Invalid Patio command or argument.".into()),
    }
}
fn response(cmd: &str, bytes: &[u8]) -> String {
    if cmd == "patio token" {
        return "patio token [REDACTED] sent".into();
    }
    String::from_utf8_lossy(bytes)
        .lines()
        .map(|s| {
            if s.to_ascii_lowercase().contains("token") {
                "[REDACTED]"
            } else {
                s
            }
        })
        .collect::<Vec<_>>()
        .join("\n")
}
static SERIAL: Mutex<()> = Mutex::new(());
#[tauri::command]
pub async fn send_serial_command(
    port: String,
    command: String,
    secret_arg: Option<String>,
) -> Result<String, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let _guard = SERIAL.try_lock().map_err(|_| "Serial port busy.")?;
        label(&port).ok_or("Invalid USB serial port.")?;
        let payload = line(&command, secret_arg.as_deref())?;
        let mut file = fs::OpenOptions::new()
            .read(true)
            .write(true)
            .custom_flags(libc::O_NONBLOCK | libc::O_NOCTTY | libc::O_NOFOLLOW)
            .open(&port)
            .map_err(|_| "Cannot open serial port.")?;
        if !matches!(
            run(
                Command::new("/bin/stty")
                    .args(["-f", &port, "115200", "cs8", "-cstopb", "-parenb", "raw", "-echo"]),
                2,
                false
            ),
            Ok((0, _))
        ) {
            return Err("Cannot configure serial port.".to_string());
        }
        // Discard stale input before a new transaction.
        use std::os::fd::AsRawFd;
        unsafe {
            libc::tcflush(file.as_raw_fd(), libc::TCIFLUSH);
        }
        file.write_all(payload.as_bytes())
            .map_err(|_| "Serial write failed.")?;
        let until = Instant::now() + Duration::from_millis(1500);
        let mut data = Vec::new();
        let mut buf = [0; 1024];
        while Instant::now() < until && data.len() < 65536 {
            match file.read(&mut buf) {
                Ok(0) => (),
                Ok(n) => {
                    data.extend_from_slice(&buf[..n]);
                    continue;
                }
                Err(e) if e.kind() == ErrorKind::WouldBlock => (),
                Err(_) => return Err("Serial read failed.".into()),
            }
            std::thread::sleep(Duration::from_millis(20))
        }
        Ok(response(&command, &data))
    })
    .await
    .map_err(|_| "Serial operation failed.")?
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn validate_ports() {
        assert!(label("/dev/cu.usbmodem01").is_some());
        for path in [
            "/dev/cu.usbserial/../x",
            "/dev/cu.SLAB..",
            "/dev/tty.usbserial",
            "/dev/cu.usbmodem\n",
        ] {
            assert!(label(path).is_none())
        }
    }
    #[test]
    fn token_is_never_echoed() {
        assert_eq!(
            response("patio token", b"anything\nsecret"),
            "patio token [REDACTED] sent"
        );
        assert!(line("patio token secret", None).is_err());
        assert!(line("patio token", Some("abc\n")).is_err());
        assert_eq!(
            response("patio status", b"ok\ntoken: sensitive"),
            "ok\n[REDACTED]"
        );
        assert!(line("patio token", Some("abc\npatio poll")).is_err());
    }
}
