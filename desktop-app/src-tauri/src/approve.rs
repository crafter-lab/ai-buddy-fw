//! Claude Code approval bridge (0.6.2-a, shared core).
//! Listens ONLY on 127.0.0.1:7431 (no other interfaces, no tunnels) with Bearer token auth
//! (constant-time compare). Routes one PermissionRequest at a time to the paired AI Buddy device
//! (`ask` / `answer` / `cancel`); allowing is ONLY possible from an authenticated device tap.
use crate::link::{llog, LinkState};
use serde::Serialize;
use serde_json::{json, Value};
use std::collections::VecDeque;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{mpsc, Arc, Mutex};
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use subtle::ConstantTimeEq;
use tauri::{AppHandle, Emitter, Manager, State};
use tiny_http::{Header, Method, Response, Server, StatusCode};

pub const LISTEN_ADDR: &str = "127.0.0.1:7431";
pub const LISTEN_PORT: u16 = 7431;
const ASK_WAIT_SECS: u64 = 50;
const MAX_BODY_BYTES: usize = 64 * 1024;
const MAX_HISTORY: usize = 15;
const MAX_QUEUE: usize = 4;
const HOOK_SCRIPT_NAME: &str = "claude-permission-hook.sh";

#[derive(Clone, Debug, Serialize)]
pub struct PendingView {
    pub id: String,
    pub agent: String,
    pub title: String,
    pub body: String,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
pub struct HistoryItem {
    pub ts_unix: u64,
    pub tool: String,
    pub decision: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Outcome {
    Allow,
    Deny,
    Fallback,
}

struct PendingAsk {
    view: PendingView,
    tool: String,
    tx: mpsc::Sender<Outcome>,
}

pub struct ApproveHub {
    pending: Mutex<Option<PendingAsk>>,
    queue: Mutex<VecDeque<PendingAsk>>,
    history: Mutex<VecDeque<HistoryItem>>,
    listening: AtomicBool,
}

pub type ApproveState = Arc<ApproveHub>;

pub fn new_state() -> ApproveState {
    Arc::new(ApproveHub {
        pending: Mutex::new(None),
        queue: Mutex::new(VecDeque::with_capacity(MAX_QUEUE)),
        history: Mutex::new(VecDeque::with_capacity(MAX_HISTORY)),
        listening: AtomicBool::new(false),
    })
}

fn now_unix() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn push_history(state: &ApproveHub, tool: &str, decision: &str) {
    let clean_tool = truncate_chars(&clean_one_line(tool), 28);
    let item = HistoryItem {
        ts_unix: now_unix(),
        tool: if clean_tool.is_empty() { "Permiso".into() } else { clean_tool },
        decision: decision.to_string(),
    };
    let mut h = state.history.lock().unwrap();
    h.push_front(item);
    while h.len() > MAX_HISTORY {
        h.pop_back();
    }
}

fn snapshot_history(state: &ApproveHub) -> Vec<HistoryItem> {
    state.history.lock().unwrap().iter().cloned().collect()
}

fn snapshot_queue(state: &ApproveHub) -> Vec<PendingView> {
    state
        .queue
        .lock()
        .unwrap()
        .iter()
        .map(|p| p.view.clone())
        .collect()
}

fn emit_approve(app: &AppHandle, state: &ApproveHub) {
    let pending = state.pending.lock().unwrap().as_ref().map(|p| p.view.clone());
    let queue = snapshot_queue(state);
    let history = snapshot_history(state);
    let _ = app.emit(
        "approve",
        json!({ "pending": pending, "queue": queue, "history": history }),
    );
}

/// Dispatches the next queued approval request to the device if nothing is active right now.
fn promote_next(app: &AppHandle, link: &LinkState, state: &ApproveHub) {
    loop {
        let next = {
            let mut pend = state.pending.lock().unwrap();
            if pend.is_some() {
                return;
            }
            let mut q = state.queue.lock().unwrap();
            let Some(item) = q.pop_front() else {
                return;
            };
            if !crate::link::session_is_up(link) {
                let tool = item.tool.clone();
                let _ = item.tx.send(Outcome::Fallback);
                drop(q);
                drop(pend);
                push_history(state, &tool, "fallback");
                emit_approve(app, state);
                continue;
            }
            let view = item.view.clone();
            let tool = item.tool.clone();
            *pend = Some(item);
            (view, tool)
        };

        let (view, tool) = next;
        llog(&format!("approve: promoting queued ask id={} tool={tool}", view.id));
        if let Err(e) = crate::link::send_msg(
            app,
            link,
            "ask",
            &[
                ("id", &view.id),
                ("kind", "approve"),
                ("a", &view.agent),
                ("title", &view.title),
                ("body", &view.body),
            ],
        ) {
            llog(&format!("approve: failed to send queued ask id={}: {e}", view.id));
            let failed = {
                let mut pend = state.pending.lock().unwrap();
                if pend.as_ref().map(|p| p.view.id.as_str()) == Some(view.id.as_str()) {
                    pend.take()
                } else {
                    None
                }
            };
            if let Some(p) = failed {
                push_history(state, &p.tool, "fallback");
                let _ = p.tx.send(Outcome::Fallback);
            }
            emit_approve(app, state);
            continue;
        }
        emit_approve(app, state);
        crate::notify::approval_pending(app, &view.title);
        return;
    }
}

/// Enqueues an approval request: immediately becomes active if idle, or waits in the bounded queue (MAX_QUEUE).
/// Returns `Ok(true)` if activated immediately, `Ok(false)` if queued, or `Err(())` if the queue is full.
fn enqueue_ask(state: &ApproveHub, ask: PendingAsk) -> Result<bool, PendingAsk> {
    let mut pend = state.pending.lock().unwrap();
    if pend.is_none() {
        *pend = Some(ask);
        return Ok(true);
    }
    let mut q = state.queue.lock().unwrap();
    if q.len() >= MAX_QUEUE {
        return Err(ask);
    }
    q.push_back(ask);
    Ok(false)
}

/// Removes an ask by id from either the active slot or the waiting queue (used on timeout).
fn take_by_id(state: &ApproveHub, id: &str) -> (Option<PendingAsk>, bool) {
    {
        let mut pend = state.pending.lock().unwrap();
        if pend.as_ref().map(|p| p.view.id.as_str()) == Some(id) {
            return (pend.take(), true);
        }
    }
    let mut q = state.queue.lock().unwrap();
    if let Some(pos) = q.iter().position(|p| p.view.id == id) {
        return (q.remove(pos), false);
    }
    (None, false)
}

fn ct_eq_bearer(header_val: &str, expected_token: &str) -> bool {
    let Some(presented) = header_val.strip_prefix("Bearer ") else {
        return false;
    };
    let a = presented.trim().as_bytes();
    let b = expected_token.as_bytes();
    a.len() == b.len() && bool::from(a.ct_eq(b))
}

fn clean_one_line(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    let mut prev_space = false;
    for ch in s.chars() {
        if ch.is_control() || ch.is_whitespace() {
            if !prev_space && !out.is_empty() {
                out.push(' ');
                prev_space = true;
            }
        } else {
            out.push(ch);
            prev_space = false;
        }
    }
    out.trim_end().to_string()
}

fn truncate_chars(s: &str, max_chars: usize) -> String {
    let count = s.chars().count();
    if count <= max_chars {
        return s.to_string();
    }
    if max_chars <= 1 {
        return s.chars().take(max_chars).collect();
    }
    let mut out: String = s.chars().take(max_chars - 1).collect();
    out.push('…');
    out
}

fn cwd_tail(cwd: &str) -> String {
    let parts: Vec<&str> = cwd.split('/').filter(|p| !p.is_empty()).collect();
    match parts.len() {
        0 => String::new(),
        1 => parts[0].to_string(),
        n => format!("{}/{}", parts[n - 2], parts[n - 1]),
    }
}

/// Extracts concise `(title, body)` from a Claude Code PermissionRequest hook payload.
fn format_request(v: &Value) -> (String, String) {
    let tool = v.get("tool_name").and_then(|x| x.as_str()).unwrap_or("Permiso");
    let detail = v.get("tool_input").and_then(|ti| {
        ti.get("command")
            .and_then(|x| x.as_str())
            .or_else(|| ti.get("file_path").and_then(|x| x.as_str()).map(|p| p.rsplit('/').next().unwrap_or(p)))
            .or_else(|| ti.get("path").and_then(|x| x.as_str()).map(|p| p.rsplit('/').next().unwrap_or(p)))
            .or_else(|| ti.get("url").and_then(|x| x.as_str()))
            .or_else(|| ti.get("pattern").and_then(|x| x.as_str()))
            .or_else(|| ti.as_object().and_then(|m| m.values().find_map(|val| val.as_str())))
    });
    let title_raw = match detail.map(clean_one_line).filter(|s| !s.is_empty()) {
        Some(d) => format!("{tool}: {d}"),
        None => clean_one_line(tool),
    };
    let body_raw = v
        .get("cwd")
        .and_then(|x| x.as_str())
        .map(cwd_tail)
        .map(|s| clean_one_line(&s))
        .unwrap_or_default();
    (title_raw, body_raw)
}

/// Fits `(title, body)` so the full authenticated `@ask ... q=999999 t=...` wire line stays strictly < 255 bytes.
fn fit_ask(id: &str, agent: &str, title: &str, body: &str) -> (String, String) {
    let mut t = truncate_chars(title, 64);
    let mut b = truncate_chars(body, 40);
    let fits = |t: &str, b: &str| {
        ab_link::build(
            "ask",
            &[("id", id), ("kind", "approve"), ("a", agent), ("title", t), ("body", b), ("q", "999999")],
            ab_link::LINE_MAX - 20,
        )
        .is_some()
    };
    while !fits(&t, &b) && !b.is_empty() {
        let next = b.chars().count().saturating_sub(4);
        b = if next <= 2 { String::new() } else { truncate_chars(&b, next) };
    }
    while !fits(&t, &b) && t.chars().count() > 6 {
        let next = t.chars().count().saturating_sub(4);
        t = truncate_chars(&t, next.max(6));
    }
    (t, b)
}

fn new_ask_id() -> String {
    let mut b = [0u8; 4];
    let _ = getrandom::getrandom(&mut b);
    format!("a{}", ab_link::hex(&b))
}

fn json_response(status: u16, body: &str) -> Response<std::io::Cursor<Vec<u8>>> {
    let mut resp = Response::from_string(body).with_status_code(StatusCode(status));
    if let Ok(h) = Header::from_bytes(&b"Content-Type"[..], &b"application/json"[..]) {
        resp.add_header(h);
    }
    resp
}

fn decision_json(allow: bool) -> String {
    if allow {
        json!({
            "hookSpecificOutput": {
                "hookEventName": "PermissionRequest",
                "decision": { "behavior": "allow" }
            }
        })
        .to_string()
    } else {
        json!({
            "hookSpecificOutput": {
                "hookEventName": "PermissionRequest",
                "decision": {
                    "behavior": "deny",
                    "message": "Denegado en el AI Buddy"
                }
            }
        })
        .to_string()
    }
}

/// Called from `link.rs` when an authenticated `answer id=... ok=0/1` arrives from the device.
pub fn on_answer(app: &AppHandle, state: &ApproveHub, id: &str, allow: bool) {
    let taken = {
        let mut g = state.pending.lock().unwrap();
        if g.as_ref().map(|p| p.view.id.as_str()) == Some(id) {
            g.take()
        } else {
            None
        }
    };
    if let Some(p) = taken {
        llog(&format!("approve: device answered id={id} allow={allow}"));
        push_history(state, &p.tool, if allow { "allow" } else { "deny" });
        emit_approve(app, state);
        let _ = p.tx.send(if allow { Outcome::Allow } else { Outcome::Deny });
        if let Some(link) = app.try_state::<LinkState>() {
            promote_next(app, &link, state);
        }
    }
}

/// Called from `link.rs` when the device link drops: immediately falls back active and queued asks
/// so Claude Code asks in the terminal without hanging.
pub fn on_link_lost(app: &AppHandle, state: &ApproveHub) {
    let mut dropped = Vec::new();
    if let Some(p) = state.pending.lock().unwrap().take() {
        dropped.push(p);
    }
    {
        let mut q = state.queue.lock().unwrap();
        while let Some(p) = q.pop_front() {
            dropped.push(p);
        }
    }
    if !dropped.is_empty() {
        for p in dropped {
            llog(&format!("approve: link lost while id={} pending/queued; falling back", p.view.id));
            push_history(state, &p.tool, "fallback");
            let _ = p.tx.send(Outcome::Fallback);
        }
        emit_approve(app, state);
    }
}

fn handle_http_request(
    mut req: tiny_http::Request,
    token: &str,
    app: &AppHandle,
    link: &LinkState,
    approve: &ApproveState,
) {
    if *req.method() != Method::Post || req.url() != "/v1/claude/permission" {
        let _ = req.respond(json_response(404, "{}"));
        return;
    }
    let auth_ok = req
        .headers()
        .iter()
        .find(|h| h.field.equiv("Authorization"))
        .map(|h| ct_eq_bearer(h.value.as_str(), token))
        .unwrap_or(false);
    if !auth_ok {
        llog("approve: rejected unauthorized request on 127.0.0.1:7431");
        let _ = req.respond(json_response(401, "{}"));
        return;
    }

    let mut raw = Vec::new();
    let _ = req.as_reader().take((MAX_BODY_BYTES + 1) as u64).read_to_end(&mut raw);
    if raw.len() > MAX_BODY_BYTES {
        let _ = req.respond(json_response(413, "{}"));
        return;
    }
    let payload: Value = serde_json::from_slice(&raw).unwrap_or_else(|_| json!({}));

    if !crate::link::session_is_up(link) {
        llog("approve: no device session; fallback {}");
        let _ = req.respond(json_response(200, "{}"));
        return;
    }

    let id = new_ask_id();
    let agent = "Claude Code";
    let (raw_title, raw_body) = format_request(&payload);
    let (title, body) = fit_ask(&id, agent, &raw_title, &raw_body);
    let view = PendingView {
        id: id.clone(),
        agent: agent.to_string(),
        title: title.clone(),
        body: body.clone(),
    };

    let tool_name = payload
        .get("tool_name")
        .and_then(|x| x.as_str())
        .unwrap_or("Permiso")
        .to_string();

    let (tx, rx) = mpsc::channel();
    let ask = PendingAsk {
        view: view.clone(),
        tool: tool_name.clone(),
        tx,
    };
    let activated_now = match enqueue_ask(approve, ask) {
        Ok(active) => active,
        Err(_) => {
            llog("approve: queue full; fallback {}");
            let _ = req.respond(json_response(200, "{}"));
            return;
        }
    };

    if activated_now {
        llog(&format!("approve: sending ask id={id} tool={tool_name}"));
        if let Err(e) = crate::link::send_msg(
            app,
            link,
            "ask",
            &[("id", &id), ("kind", "approve"), ("a", agent), ("title", &title), ("body", &body)],
        ) {
            llog(&format!("approve: failed to send ask id={id}: {e}"));
            let _ = take_by_id(approve, &id);
            push_history(approve, &tool_name, "fallback");
            emit_approve(app, approve);
            promote_next(app, link, approve);
            let _ = req.respond(json_response(200, "{}"));
            return;
        }
        emit_approve(app, approve);
        crate::notify::approval_pending(app, &title);
    } else {
        llog(&format!("approve: queued ask id={id} tool={tool_name}"));
        emit_approve(app, approve);
    }

    let reply = match rx.recv_timeout(Duration::from_secs(ASK_WAIT_SECS)) {
        Ok(Outcome::Allow) => decision_json(true),
        Ok(Outcome::Deny) => decision_json(false),
        Ok(Outcome::Fallback) => "{}".to_string(),
        Err(_) => {
            let (timed_out, was_active) = take_by_id(approve, &id);
            if let Some(p) = timed_out {
                llog(&format!("approve: timeout ({ASK_WAIT_SECS}s) id={id}; cancelling and falling back"));
                if was_active {
                    let _ = crate::link::send_msg(app, link, "cancel", &[("id", &id)]);
                }
                push_history(approve, &p.tool, "fallback");
                emit_approve(app, approve);
                if was_active {
                    promote_next(app, link, approve);
                }
            }
            "{}".to_string()
        }
    };
    let _ = req.respond(json_response(200, &reply));
}

/// Starts the loopback-only HTTP server on 127.0.0.1:7431.
pub fn start_server(app: AppHandle, link: LinkState, approve: ApproveState, stopping: Arc<AtomicBool>) {
    std::thread::spawn(move || {
        let Some(token) = crate::platform::bridge_token() else {
            llog("approve: bridge token unavailable; server not started");
            return;
        };
        let server = match Server::http(LISTEN_ADDR) {
            Ok(s) => s,
            Err(e) => {
                llog(&format!("approve: could not bind {LISTEN_ADDR}: {e}"));
                return;
            }
        };
        approve.listening.store(true, Ordering::SeqCst);
        llog(&format!("approve: listening on http://{LISTEN_ADDR}/v1/claude/permission"));
        while !stopping.load(Ordering::SeqCst) {
            match server.recv_timeout(Duration::from_millis(500)) {
                Ok(Some(req)) => {
                    let token = token.clone();
                    let app = app.clone();
                    let link = Arc::clone(&link);
                    let approve = Arc::clone(&approve);
                    std::thread::spawn(move || handle_http_request(req, &token, &app, &link, &approve));
                }
                Ok(None) => {}
                Err(e) => {
                    llog(&format!("approve: accept error: {e}"));
                    std::thread::sleep(Duration::from_millis(200));
                }
            }
        }
        approve.listening.store(false, Ordering::SeqCst);
    });
}

// ---- Claude Code hook script & settings.json installer/uninstaller ----

fn home_dir() -> PathBuf {
    let h = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(h)
}

pub fn hook_script_path() -> PathBuf {
    home_dir().join(".aibuddy").join(HOOK_SCRIPT_NAME)
}

fn claude_settings_path() -> PathBuf {
    home_dir().join(".claude").join("settings.json")
}

fn hook_script_contents() -> String {
    format!(
        r#"#!/usr/bin/env bash
# AI Buddy Claude Code PermissionRequest hook.
# Reads the bearer token from macOS Keychain at runtime and passes it to curl via stdin (--config -),
# never via argv or environment variables. Always exits 0 so any failure falls back to the terminal prompt.
set -u
umask 077
TMP=$(mktemp "${{TMPDIR:-/tmp}}/aibuddy-hook.XXXXXX") || exit 0
trap 'rm -f "$TMP"' EXIT
chmod 600 "$TMP" 2>/dev/null || true
cat > "$TMP" || exit 0
TOKEN=$(/usr/bin/security find-generic-password -s "{svc}" -a "{acc}" -w 2>/dev/null | tr -d '\r\n') || exit 0
[ -n "$TOKEN" ] || exit 0
RESP=$(curl -sS --max-time 60 --data-binary "@$TMP" --config - 2>/dev/null <<EOF
url = "http://{addr}/v1/claude/permission"
request = "POST"
header = "Content-Type: application/json"
header = "Authorization: Bearer $TOKEN"
EOF
) || exit 0
if [ -n "$RESP" ]; then
  printf '%s\n' "$RESP"
fi
exit 0
"#,
        svc = crate::platform::BRIDGE_SERVICE,
        acc = crate::platform::BRIDGE_ACCOUNT,
        addr = LISTEN_ADDR
    )
}

fn entry_matches_aibuddy(entry: &Value) -> bool {
    let check_cmd = |v: &Value| {
        v.get("command")
            .and_then(|c| c.as_str())
            .map(|c| c.contains(HOOK_SCRIPT_NAME))
            .unwrap_or(false)
    };
    if check_cmd(entry) {
        return true;
    }
    entry
        .get("hooks")
        .and_then(|h| h.as_array())
        .map(|arr| arr.iter().any(check_cmd))
        .unwrap_or(false)
}

fn add_hook_to_settings(root: &mut Value, script_abs: &str) -> bool {
    if !root.is_object() {
        *root = json!({});
    }
    let obj = root.as_object_mut().unwrap();
    let hooks = obj.entry("hooks").or_insert_with(|| json!({}));
    if !hooks.is_object() {
        *hooks = json!({});
    }
    let pr = hooks
        .as_object_mut()
        .unwrap()
        .entry("PermissionRequest")
        .or_insert_with(|| json!([]));
    if !pr.is_array() {
        *pr = json!([]);
    }
    let arr = pr.as_array_mut().unwrap();
    if arr.iter().any(entry_matches_aibuddy) {
        return false; // already installed
    }
    arr.push(json!({
        "hooks": [{
            "type": "command",
            "command": script_abs,
            "timeout": 70
        }]
    }));
    true
}

fn remove_hook_from_settings(root: &mut Value) -> usize {
    let Some(arr) = root
        .get_mut("hooks")
        .and_then(|h| h.get_mut("PermissionRequest"))
        .and_then(|p| p.as_array_mut())
    else {
        return 0;
    };
    let before = arr.len();
    arr.retain(|e| !entry_matches_aibuddy(e));
    before - arr.len()
}

fn is_hook_installed_in(settings_path: &Path, script_path: &Path) -> bool {
    if !script_path.exists() {
        return false;
    }
    let Ok(raw) = fs::read_to_string(settings_path) else {
        return false;
    };
    let Ok(v) = serde_json::from_str::<Value>(&raw) else {
        return false;
    };
    v.get("hooks")
        .and_then(|h| h.get("PermissionRequest"))
        .and_then(|p| p.as_array())
        .map(|arr| arr.iter().any(entry_matches_aibuddy))
        .unwrap_or(false)
}

fn backup_settings(settings_path: &Path) -> Result<Option<PathBuf>, String> {
    if !settings_path.exists() {
        return Ok(None);
    }
    let ts = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let backup = settings_path.with_file_name(format!("settings.json.aibuddy-backup-{ts}"));
    fs::copy(settings_path, &backup).map_err(|e| format!("No pude respaldar settings.json: {e}"))?;
    Ok(Some(backup))
}

#[tauri::command]
pub fn approve_status(approve: State<'_, ApproveState>) -> Value {
    let pending = approve.pending.lock().unwrap().as_ref().map(|p| p.view.clone());
    let queue = snapshot_queue(&approve);
    let history = snapshot_history(&approve);
    let script = hook_script_path();
    let installed = is_hook_installed_in(&claude_settings_path(), &script);
    json!({
        "listening": approve.listening.load(Ordering::SeqCst),
        "port": LISTEN_PORT,
        "hook_installed": installed,
        "script_path": script.to_string_lossy(),
        "pending": pending,
        "queue": queue,
        "history": history,
    })
}

/// Sends a harmless test permission card to the connected device (or simulator) so the user can verify
/// the physical ¿Permitir? card end to end without running any command on the Mac.
#[tauri::command]
pub fn approve_send_test(
    app: AppHandle,
    link: State<'_, LinkState>,
    approve: State<'_, ApproveState>,
) -> Result<PendingView, String> {
    if !crate::link::session_is_up(&link) {
        return Err("Conecta el AI Buddy (real o simulador) antes de enviar una tarjeta de prueba.".into());
    }
    let mut b = [0u8; 4];
    let _ = getrandom::getrandom(&mut b);
    let id = format!("t{}", ab_link::hex(&b));
    let agent = "AI Buddy";
    let (title, body) = fit_ask(&id, agent, "Prueba de tarjeta", "Sin comandos en el Mac");
    let view = PendingView {
        id: id.clone(),
        agent: agent.to_string(),
        title: title.clone(),
        body: body.clone(),
    };
    let (tx, rx) = mpsc::channel();
    let ask = PendingAsk {
        view: view.clone(),
        tool: "Prueba".to_string(),
        tx,
    };
    let activated_now = match enqueue_ask(&approve, ask) {
        Ok(active) => active,
        Err(_) => return Err("La cola de aprobaciones está llena. Responde las pendientes primero.".into()),
    };

    if activated_now {
        if let Err(e) = crate::link::send_msg(
            &app,
            &link,
            "ask",
            &[("id", &id), ("kind", "approve"), ("a", agent), ("title", &title), ("body", &body)],
        ) {
            let _ = take_by_id(&approve, &id);
            emit_approve(&app, &approve);
            return Err(format!("No pude enviar la prueba al aparato: {e}"));
        }
        emit_approve(&app, &approve);
        crate::notify::approval_pending(&app, &title);
    } else {
        emit_approve(&app, &approve);
    }

    let app_bg = app.clone();
    let link_bg = Arc::clone(&link);
    let approve_bg = Arc::clone(&approve);
    let id_bg = id.clone();
    std::thread::spawn(move || {
        if rx.recv_timeout(Duration::from_secs(ASK_WAIT_SECS)).is_err() {
            let (timed_out, was_active) = take_by_id(&approve_bg, &id_bg);
            if let Some(p) = timed_out {
                if was_active {
                    let _ = crate::link::send_msg(&app_bg, &link_bg, "cancel", &[("id", &id_bg)]);
                }
                push_history(&approve_bg, &p.tool, "fallback");
                emit_approve(&app_bg, &approve_bg);
                if was_active {
                    promote_next(&app_bg, &link_bg, &approve_bg);
                }
            }
        }
    });

    Ok(view)
}

/// Cancels the active device card and immediately falls back to Claude Code's terminal prompt.
/// There is intentionally NO command to approve from the Mac UI; allowing comes only from the device tap.
#[tauri::command]
pub fn approve_cancel(app: AppHandle, link: State<'_, LinkState>, approve: State<'_, ApproveState>) -> Result<(), String> {
    let taken = approve.pending.lock().unwrap().take();
    if let Some(p) = taken {
        llog(&format!("approve: user clicked Responder en la terminal (id={})", p.view.id));
        let _ = crate::link::send_msg(&app, &link, "cancel", &[("id", &p.view.id)]);
        push_history(&approve, &p.tool, "fallback");
        emit_approve(&app, &approve);
        let _ = p.tx.send(Outcome::Fallback);
        promote_next(&app, &link, &approve);
    }
    Ok(())
}

#[tauri::command]
pub fn approve_install_hook() -> Result<Value, String> {
    // Ensure the Keychain bridge token exists before installing the hook.
    if crate::platform::bridge_token().is_none() {
        return Err("No pude crear o leer el token del puente en el Llavero.".into());
    }
    let script = hook_script_path();
    if let Some(dir) = script.parent() {
        fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    }
    fs::write(&script, hook_script_contents()).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(&script, fs::Permissions::from_mode(0o700)).map_err(|e| e.to_string())?;
    }

    let settings = claude_settings_path();
    if let Some(dir) = settings.parent() {
        fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    }
    let backup = backup_settings(&settings)?;
    let mut root: Value = if settings.exists() {
        let raw = fs::read_to_string(&settings).map_err(|e| e.to_string())?;
        serde_json::from_str(&raw).map_err(|e| format!("settings.json inválido: {e}"))?
    } else {
        json!({})
    };
    let added = add_hook_to_settings(&mut root, &script.to_string_lossy());
    let pretty = serde_json::to_string_pretty(&root).map_err(|e| e.to_string())?;
    fs::write(&settings, format!("{pretty}\n")).map_err(|e| e.to_string())?;
    llog(&format!("approve: hook installed (added={added})"));
    Ok(json!({
        "installed": true,
        "added": added,
        "script_path": script.to_string_lossy(),
        "backup": backup.map(|p| p.to_string_lossy().to_string()),
    }))
}

#[tauri::command]
pub fn approve_uninstall_hook() -> Result<Value, String> {
    let settings = claude_settings_path();
    let mut removed = 0usize;
    let backup = if settings.exists() {
        let b = backup_settings(&settings)?;
        let raw = fs::read_to_string(&settings).map_err(|e| e.to_string())?;
        let mut root: Value = serde_json::from_str(&raw).map_err(|e| format!("settings.json inválido: {e}"))?;
        removed = remove_hook_from_settings(&mut root);
        let pretty = serde_json::to_string_pretty(&root).map_err(|e| e.to_string())?;
        fs::write(&settings, format!("{pretty}\n")).map_err(|e| e.to_string())?;
        b
    } else {
        None
    };
    let script = hook_script_path();
    if script.exists() {
        let _ = fs::remove_file(&script);
    }
    llog(&format!("approve: hook uninstalled (removed={removed})"));
    Ok(json!({
        "installed": false,
        "removed": removed,
        "backup": backup.map(|p| p.to_string_lossy().to_string()),
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bearer_constant_time_check() {
        let tok = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        assert!(ct_eq_bearer(&format!("Bearer {tok}"), tok));
        assert!(!ct_eq_bearer(&format!("Bearer {tok}x"), tok));
        assert!(!ct_eq_bearer("Basic abc", tok));
        assert!(!ct_eq_bearer("", tok));
    }

    #[test]
    fn fit_ask_always_under_protocol_limit() {
        let long_title = "Bash: ".to_string() + &"echo hello world && ".repeat(20);
        let long_body = "very/deep/folder/name with spaces and % = chars".repeat(4);
        let (t, b) = fit_ask("a12345678", "Claude Code", &long_title, &long_body);
        let line = ab_link::build(
            "ask",
            &[("id", "a12345678"), ("kind", "approve"), ("a", "Claude Code"), ("title", &t), ("body", &b), ("q", "999999")],
            ab_link::LINE_MAX - 20,
        );
        assert!(line.is_some(), "ask line exceeded protocol limit");
        assert!(line.unwrap().len() + 19 < ab_link::LINE_MAX);
    }

    #[test]
    fn settings_install_is_idempotent_and_uninstall_preserves_other_hooks() {
        let mut root = json!({
            "theme": "dark",
            "hooks": {
                "PermissionRequest": [
                    { "hooks": [{ "type": "command", "command": "/usr/local/bin/other-hook.sh" }] }
                ]
            }
        });
        assert!(add_hook_to_settings(&mut root, "/Users/test/.aibuddy/claude-permission-hook.sh"));
        assert!(!add_hook_to_settings(&mut root, "/Users/test/.aibuddy/claude-permission-hook.sh"));
        assert_eq!(root["hooks"]["PermissionRequest"].as_array().unwrap().len(), 2);
        assert_eq!(remove_hook_from_settings(&mut root), 1);
        let left = root["hooks"]["PermissionRequest"].as_array().unwrap();
        assert_eq!(left.len(), 1);
        assert_eq!(left[0]["hooks"][0]["command"], "/usr/local/bin/other-hook.sh");
        assert_eq!(root["theme"], "dark");
    }

    #[test]
    fn format_request_extracts_bash_and_cwd() {
        let v = json!({
            "tool_name": "Bash",
            "tool_input": { "command": "git status\n--short" },
            "cwd": "/Users/ignacio/build/ai-buddy-fw"
        });
        let (title, body) = format_request(&v);
        assert_eq!(title, "Bash: git status --short");
        assert_eq!(body, "build/ai-buddy-fw");
    }

    #[test]
    fn history_ring_caps_at_max_and_stores_tool_name_only() {
        let st = new_state();
        for i in 0..20 {
            push_history(&st, &format!("Tool{i}"), if i % 2 == 0 { "allow" } else { "deny" });
        }
        let items = snapshot_history(&st);
        assert_eq!(items.len(), MAX_HISTORY);
        assert_eq!(items[0].tool, "Tool19");
        assert_eq!(items[0].decision, "deny");
        assert_eq!(items[MAX_HISTORY - 1].tool, "Tool5");
    }

    #[test]
    fn queue_accepts_up_to_cap_and_removes_by_id() {
        let st = new_state();
        let make = |id: &str| {
            let (tx, _rx) = mpsc::channel();
            PendingAsk {
                view: PendingView {
                    id: id.into(),
                    agent: "Claude Code".into(),
                    title: format!("Bash: {id}"),
                    body: String::new(),
                },
                tool: "Bash".into(),
                tx,
            }
        };
        assert_eq!(enqueue_ask(&st, make("a1")).ok(), Some(true));
        assert_eq!(enqueue_ask(&st, make("a2")).ok(), Some(false));
        assert_eq!(enqueue_ask(&st, make("a3")).ok(), Some(false));
        assert_eq!(enqueue_ask(&st, make("a4")).ok(), Some(false));
        assert_eq!(enqueue_ask(&st, make("a5")).ok(), Some(false));
        assert!(enqueue_ask(&st, make("a6")).is_err());
        assert_eq!(snapshot_queue(&st).len(), MAX_QUEUE);
        let (removed, was_active) = take_by_id(&st, "a3");
        assert!(removed.is_some());
        assert!(!was_active);
        assert_eq!(snapshot_queue(&st).len(), MAX_QUEUE - 1);
    }
}
