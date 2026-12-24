use crate::local_env::{home, run};
use serde_json::{json, Value};
use std::{
    fs,
    io::{Read, Seek, SeekFrom},
    os::unix::fs::PermissionsExt,
    path::PathBuf,
    process::Command,
};

const JOB: &str = "com.ignacio.patio-autoreply";
pub(crate) fn root() -> PathBuf {
    home().join(".config/patio/autoreply")
}
fn cli(name: &str) -> Value {
    let dirs = [
        home().join(".local/bin"),
        home().join(".npm-global/bin"),
        home().join(".bun/bin"),
        "/opt/homebrew/bin".into(),
        "/usr/local/bin".into(),
        "/usr/bin".into(),
    ];
    let mut names = vec![name];
    if name == "cursor-agent" {
        names.push("agent")
    }
    let path = names
        .iter()
        .flat_map(|n| dirs.iter().map(move |dir| dir.join(n)))
        .find(|p| {
            p.metadata()
                .is_ok_and(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
        });
    let version = path.as_ref().and_then(|p| {
        let (0, out) = run(
            Command::new(p)
                .env("PATH", std::env::join_paths(&dirs).ok()?)
                .arg("--version"),
            2,
            true,
        )
        .ok()?
        else {
            return None;
        };
        String::from_utf8_lossy(&out)
            .lines()
            .next()
            .map(|s| s.chars().take(120).collect::<String>())
    });
    json!({"name":name,"installed":path.is_some(),"version":version})
}
fn scrub(line: &str) -> bool {
    let lower = line.to_lowercase();
    ![
        "token",
        "secret",
        "bearer",
        "key=",
        "apikey",
        "api_key",
        "authorization",
        "password",
        "api-key",
    ]
    .iter()
    .any(|s| lower.contains(s))
}
fn logs() -> Vec<String> {
    for file in [
        "logs/mac-poll.log",
        "logs/launchd.out.log",
        "launchd.out.log",
    ] {
        let Ok(mut f) = fs::File::open(root().join(file)) else {
            continue;
        };
        let start = f
            .metadata()
            .map(|m| m.len().saturating_sub(65536))
            .unwrap_or(0);
        let mut bytes = Vec::new();
        if f.seek(SeekFrom::Start(start)).is_err() || f.take(65536).read_to_end(&mut bytes).is_err()
        {
            continue;
        }
        let text = String::from_utf8_lossy(&bytes);
        let mut tail = text.lines();
        if start > 0 {
            tail.next();
        }
        let mut lines: Vec<_> = tail
            .rev()
            .take(20)
            .filter(|s| scrub(s))
            .map(|s| s.chars().take(500).collect())
            .collect();
        lines.reverse();
        return lines;
    }
    Vec::new()
}
fn plist() -> bool {
    home()
        .join(format!("Library/LaunchAgents/{JOB}.plist"))
        .is_file()
}
#[tauri::command]
pub async fn get_local_agents() -> Value {
    let jobs: Vec<_> = ["codex", "claude", "cursor-agent", "agy", "orca", "hermes"]
        .into_iter()
        .map(|name| tauri::async_runtime::spawn_blocking(move || cli(name)))
        .collect();
    let launch = run(Command::new("/bin/launchctl").args(["list", JOB]), 2, true);
    let loaded = matches!(launch, Ok((0, _)));
    let output = launch
        .map(|(_, b)| String::from_utf8_lossy(&b).into_owned())
        .unwrap_or_default();
    let number = |k: &str| {
        output.lines().find_map(|line| {
            let (key, v) = line.split_once('=')?;
            (key.trim().trim_matches('"') == k)
                .then(|| v.trim().trim_end_matches(';').parse::<i32>().ok())
                .flatten()
        })
    };
    let mut agents = Vec::new();
    for job in jobs {
        if let Ok(agent) = job.await {
            agents.push(agent)
        }
    }
    json!({
        "agents": agents,
        "watcher": {
            "exists": root().is_dir(),
            "loaded": loaded,
            "pid": number("PID"),
            "last_exit_status": number("LastExitStatus"),
            "can_restart": plist(),
            "can_poll": root().join("mac-poll.sh").is_file(),
            "logs": logs()
        }
    })
}
fn action(command: &mut Command) -> Value {
    match run(command, 12, false) {
        Ok((code, _)) => json!({"exit_code":code,"status":if code==0{"Completed"}else{"Failed"}}),
        Err(e) => {
            json!({"exit_code":null,"status":if e.kind()==std::io::ErrorKind::TimedOut{"Timed out"}else{"Unable to start"}})
        }
    }
}
#[tauri::command]
pub async fn run_patio_poll_now() -> Result<Value, String> {
    let path = root().join("mac-poll.sh");
    if !path.is_file() {
        return Err("Poll script unavailable.".into());
    }
    tauri::async_runtime::spawn_blocking(move || {
        action(Command::new("/bin/bash").arg(path).current_dir(root()))
    })
    .await
    .map_err(|_| "Poll failed.".into())
}
#[tauri::command]
pub async fn restart_patio_watcher() -> Result<Value, String> {
    if !plist() {
        return Err("Watcher plist unavailable.".into());
    }
    tauri::async_runtime::spawn_blocking(|| {
        action(Command::new("/bin/launchctl").args(["kickstart", "-k", &format!("gui/501/{JOB}")]))
    })
    .await
    .map_err(|_| "Restart failed.".into())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn sensitive_lines() {
        for s in ["TOKEN abc", "secret", "Bearer abc", "key=x", "apikey"] {
            assert!(!scrub(s))
        }
        assert!(scrub("Poll complete"))
    }
}
