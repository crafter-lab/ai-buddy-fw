//! Real per-agent router (0.8.1): binds each of the 16 AI Buddy agents to its real execution
//! channel on the host (Xiaozhi native, Claude Code CLI, Codex CLI, Omniroute local gateway,
//! Beeper Desktop MCP whitelisted agent chats like WhatsApp/Telegram, Maritime remote VMs, or
//! custom commands). Zero secrets are ever stored in config JSON or sent to the ESP32-S3.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tauri::{AppHandle, Emitter, State};

pub const OMNIROUTE_BASE_URL: &str = "http://127.0.0.1:20128";
const OMNIROUTE_KC_SERVICE: &str = "com.aibuddy.hub.omniroute";
const OMNIROUTE_KC_ACCOUNT: &str = "api_key";

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AgentRouteConfig {
    pub agent_id: String,
    /// `xiaozhi` | `claude_cli` | `codex_cli` | `omniroute` | `beeper_chat` | `maritime` | `custom_cmd`
    pub kind: String,
    #[serde(default)]
    pub beeper_chat_id: String,
    #[serde(default)]
    pub beeper_chat_label: String,
    #[serde(default)]
    pub maritime_agent: String,
    #[serde(default)]
    pub omniroute_model: String,
    #[serde(default)]
    pub custom_cmd: String,
    #[serde(default)]
    pub last_reply: String,
    #[serde(default)]
    pub last_status: String,
    #[serde(default)]
    pub history_turns: usize,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct PersistedRoutes {
    active_voice_agent: String,
    routes: HashMap<String, AgentRouteConfig>,
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentRouterSnapshot {
    pub active_voice_agent: String,
    pub omniroute_reachable: bool,
    pub omniroute_key_ready: bool,
    pub beeper_ready: bool,
    pub maritime_installed: bool,
    pub routes: HashMap<String, AgentRouteConfig>,
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentReplyResult {
    pub agent_id: String,
    pub kind: String,
    pub reply: String,
    pub emotion: String,
    pub latency_ms: u64,
}

pub struct AgentRouterHub {
    pub active_voice_agent: Mutex<String>,
    pub routes: Mutex<HashMap<String, AgentRouteConfig>>,
    pub history: Mutex<HashMap<String, Vec<(String, String)>>>,
    pub claude_sessions: Mutex<HashMap<String, String>>,
}

const MAX_HISTORY_MSGS: usize = 16;

pub type AgentRouterState = Arc<AgentRouterHub>;

fn routes_file_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("agent-routes.json")
}

/// Maps either firmware short pet IDs (`claude`, `hermes`, `grok`, `metamuse`, `mascota`) or
/// desktop roster IDs (`claude_code`, `hermes_pana`, `grok_bot`, `meta_muse`, `tu_mascota`)
/// into the canonical desktop roster ID.
pub fn normalize_agent_id(raw: &str) -> String {
    match raw.trim().to_ascii_lowercase().as_str() {
        "xiaozhi" => "xiaozhi".into(),
        "claude" | "claude_code" | "claudecode" => "claude_code".into(),
        "grok" | "grok_bot" | "grokbot" => "grok_bot".into(),
        "hermes" | "hermes_pana" | "pana" => "hermes_pana".into(),
        "cue" => "cue".into(),
        "instinct" => "instinct".into(),
        "openbot" => "openbot".into(),
        "orca" => "orca".into(),
        "t3" | "t3_code" => "t3_code".into(),
        "zeroclaw" => "zeroclaw".into(),
        "nullclaw" => "nullclaw".into(),
        "openclaw" | "klawz" => "openclaw".into(),
        "codex" => "codex".into(),
        "antigravity" | "agy" => "antigravity".into(),
        "metamuse" | "meta_muse" => "meta_muse".into(),
        "mascota" | "tu_mascota" => "tu_mascota".into(),
        other => other.to_string(),
    }
}

/// Maps canonical desktop roster ID to the short firmware pet ID (`ab_pets.c`).
pub fn to_fw_agent_id(id: &str) -> &'static str {
    match normalize_agent_id(id).as_str() {
        "xiaozhi" => "xiaozhi",
        "claude_code" => "claude",
        "grok_bot" => "grok",
        "hermes_pana" => "hermes",
        "cue" => "cue",
        "instinct" => "instinct",
        "openbot" => "openbot",
        "orca" => "orca",
        "t3_code" => "t3",
        "zeroclaw" => "zeroclaw",
        "nullclaw" => "nullclaw",
        "openclaw" => "openclaw",
        "codex" => "codex",
        "antigravity" => "antigravity",
        "meta_muse" => "metamuse",
        "tu_mascota" => "mascota",
        _ => "xiaozhi",
    }
}

pub fn display_name_for(id: &str) -> &'static str {
    match normalize_agent_id(id).as_str() {
        "xiaozhi" => "xiaozhi",
        "claude_code" => "Claude Code",
        "grok_bot" => "Grok Bot",
        "hermes_pana" => "Hermes",
        "cue" => "Cue",
        "instinct" => "Instinct",
        "openbot" => "OpenBot",
        "orca" => "Orca",
        "t3_code" => "T3 Code",
        "zeroclaw" => "ZeroClaw",
        "nullclaw" => "NullClaw",
        "openclaw" => "OpenClaw",
        "codex" => "Codex",
        "antigravity" => "Antigravity",
        "meta_muse" => "Meta Muse",
        "tu_mascota" => "Tu mascota",
        _ => "Agente",
    }
}

pub fn default_route_for(agent_id: &str) -> AgentRouteConfig {
    let id = normalize_agent_id(agent_id);
    let (kind, maritime_agent, omniroute_model) = match id.as_str() {
        "xiaozhi" => ("xiaozhi", "", ""),
        "claude_code" => ("claude_cli", "", "auto/smart"),
        "codex" => ("codex_cli", "", "auto/smart"),
        "hermes_pana" => ("omniroute", "", "auto/smart"),
        "instinct" => ("beeper_chat", "", "auto/smart"),
        "cue" => ("beeper_chat", "", "auto/smart"),
        "grok_bot" => ("beeper_chat", "", "auto/smart"),
        "meta_muse" => ("beeper_chat", "", "auto/smart"),
        "openclaw" => ("maritime", "OpenClaw Agent", "auto/smart"),
        _ => ("omniroute", "", "auto/smart"),
    };
    AgentRouteConfig {
        agent_id: id,
        kind: kind.into(),
        beeper_chat_id: String::new(),
        beeper_chat_label: String::new(),
        maritime_agent: maritime_agent.into(),
        omniroute_model: omniroute_model.into(),
        custom_cmd: String::new(),
        last_reply: String::new(),
        last_status: String::new(),
        history_turns: 0,
    }
}

fn default_routes_map() -> HashMap<String, AgentRouteConfig> {
    let ids = [
        "xiaozhi",
        "grok_bot",
        "claude_code",
        "orca",
        "hermes_pana",
        "t3_code",
        "instinct",
        "cue",
        "openbot",
        "zeroclaw",
        "nullclaw",
        "openclaw",
        "codex",
        "antigravity",
        "meta_muse",
        "tu_mascota",
    ];
    let mut map = HashMap::new();
    for id in ids {
        map.insert(id.into(), default_route_for(id));
    }
    map
}

fn load_persisted() -> (String, HashMap<String, AgentRouteConfig>) {
    let mut map = default_routes_map();
    let mut active = "xiaozhi".to_string();
    if let Ok(raw) = fs::read_to_string(routes_file_path()) {
        if let Ok(p) = serde_json::from_str::<PersistedRoutes>(&raw) {
            if !p.active_voice_agent.trim().is_empty() {
                active = normalize_agent_id(&p.active_voice_agent);
            }
            for (k, v) in p.routes {
                let nk = normalize_agent_id(&k);
                map.insert(nk, v);
            }
        }
    }
    (active, map)
}

fn save_persisted(hub: &AgentRouterHub) {
    let active = hub.active_voice_agent.lock().unwrap().clone();
    let routes = hub.routes.lock().unwrap().clone();
    let p = PersistedRoutes {
        active_voice_agent: active,
        routes,
    };
    let path = routes_file_path();
    if let Some(dir) = path.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(json) = serde_json::to_string_pretty(&p) {
        let _ = fs::write(path, json);
    }
}

pub fn new_state() -> AgentRouterState {
    let (active, routes) = load_persisted();
    Arc::new(AgentRouterHub {
        active_voice_agent: Mutex::new(active),
        routes: Mutex::new(routes),
        history: Mutex::new(HashMap::new()),
        claude_sessions: Mutex::new(HashMap::new()),
    })
}

/// Cleans markdown markers and formatting so TTS reads natural spoken prose.
pub fn strip_markdown_for_speech(raw: &str) -> String {
    let mut s = raw
        .replace('\r', " ")
        .replace('\n', " ")
        .replace("**", "")
        .replace("__", "")
        .replace("```", " ")
        .replace('`', "");
    // Remove leading markdown bullets/headers cleanly
    let tokens: Vec<&str> = s
        .split_whitespace()
        .filter(|w| !matches!(*w, "-" | "*" | "•" | "#" | "##" | "###"))
        .collect();
    s = tokens.join(" ");
    s.trim().to_string()
}

/// Resolves the local Omniroute API key purely in memory (Keychain -> local SQLite -> env -> local `.env`).
/// NEVER logs, persists, or transmits this key off-host.
pub fn resolve_omniroute_key() -> Option<String> {
    if let Some(raw) = crate::platform::secret_get(OMNIROUTE_KC_SERVICE, OMNIROUTE_KC_ACCOUNT) {
        if let Ok(s) = String::from_utf8(raw) {
            let t = s.trim().to_string();
            if !t.is_empty() {
                return Some(t);
            }
        }
    }
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let omni_db = PathBuf::from(&home).join(".omniroute").join("storage.sqlite");
    if omni_db.exists() {
        if let Ok(out) = Command::new("/usr/bin/sqlite3")
            .args(["-readonly"])
            .arg(&omni_db)
            .arg("SELECT key FROM api_keys WHERE key IS NOT NULL AND length(key) > 8 ORDER BY rowid ASC LIMIT 1;")
            .stderr(Stdio::null())
            .output()
        {
            if out.status.success() {
                let s = String::from_utf8_lossy(&out.stdout).trim().to_string();
                if !s.is_empty() {
                    return Some(s);
                }
            }
        }
    }
    for var in ["OMNIROUTE_API_KEY", "HERMES_CUSTOM_OMNIROUTE_LOCAL_API_KEY", "HERMES_CUSTOM_OMNIROUTE_API_KEY"] {
        if let Ok(val) = std::env::var(var) {
            let t = val.trim().to_string();
            if !t.is_empty() {
                return Some(t);
            }
        }
    }
    let hermes_env = PathBuf::from(&home).join(".hermes").join(".env");
    if let Ok(raw) = fs::read_to_string(&hermes_env) {
        for key_name in ["HERMES_CUSTOM_OMNIROUTE_LOCAL_API_KEY=", "HERMES_CUSTOM_OMNIROUTE_API_KEY="] {
            for line in raw.lines() {
                let l = line.trim();
                if let Some(val) = l.strip_prefix(key_name) {
                    let clean = val.trim().trim_matches(['"', '\'']).to_string();
                    if !clean.is_empty() {
                        return Some(clean);
                    }
                }
            }
        }
    }
    None
}

pub fn omniroute_health_ok() -> bool {
    ureq::get(&format!("{OMNIROUTE_BASE_URL}/api/health"))
        .timeout(Duration::from_millis(600))
        .call()
        .map(|r| r.status() == 200)
        .unwrap_or(false)
}

fn find_bin(candidates: &[&str]) -> Option<String> {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    for c in candidates {
        let expanded = c.replace("$HOME", &home);
        if PathBuf::from(&expanded).exists() {
            return Some(expanded);
        }
    }
    None
}

pub fn maritime_bin() -> Option<String> {
    find_bin(&[
        "$HOME/.npm-global/bin/maritime",
        "/opt/homebrew/bin/maritime",
        "/usr/local/bin/maritime",
    ])
}

pub fn snapshot(hub: &AgentRouterHub) -> AgentRouterSnapshot {
    AgentRouterSnapshot {
        active_voice_agent: hub.active_voice_agent.lock().unwrap().clone(),
        omniroute_reachable: omniroute_health_ok(),
        omniroute_key_ready: resolve_omniroute_key().is_some(),
        beeper_ready: crate::tunnel_apps::beeper_token_saved_public(),
        maritime_installed: maritime_bin().is_some(),
        routes: hub.routes.lock().unwrap().clone(),
    }
}

/// Calls Omniroute OpenAI-compatible `/v1/chat/completions` with multi-turn memory for natural voice chats.
pub fn call_omniroute_chat(
    agent_name: &str,
    model: &str,
    history: &[(String, String)],
    prompt: &str,
) -> Result<String, String> {
    let key = resolve_omniroute_key()
        .ok_or_else(|| "No se encontró clave local de Omniroute.".to_string())?;
    let m = if model.trim().is_empty() { "auto/smart" } else { model.trim() };
    let sys_prompt = format!(
        "Eres {agent_name}, el agente de voz de AI Buddy. Sostienes una conversación hablada continua en español. Responde natural, claro y sin markdown ni asteriscos, en 1 a 4 frases pensadas para escucharse por altavoz."
    );
    let mut msgs = Vec::with_capacity(history.len() + 2);
    msgs.push(serde_json::json!({ "role": "system", "content": sys_prompt }));
    for (role, content) in history {
        msgs.push(serde_json::json!({ "role": role, "content": content }));
    }
    msgs.push(serde_json::json!({ "role": "user", "content": prompt }));
    let body = serde_json::json!({
        "model": m,
        "messages": msgs,
        "max_tokens": 360,
        "temperature": 0.65
    });
    let resp = ureq::post(&format!("{OMNIROUTE_BASE_URL}/v1/chat/completions"))
        .set("Authorization", &format!("Bearer {key}"))
        .set("Content-Type", "application/json")
        .timeout(Duration::from_secs(30))
        .send_json(body)
        .map_err(|e| format!("Omniroute chat error: {e}"))?;
    let v: Value = resp
        .into_json()
        .map_err(|e| format!("Omniroute JSON inválido: {e}"))?;
    let text = v
        .get("choices")
        .and_then(|c| c.get(0))
        .and_then(|c| c.get("message"))
        .and_then(|m| m.get("content"))
        .and_then(|s| s.as_str())
        .unwrap_or("")
        .trim()
        .to_string();
    if text.is_empty() {
        Err("Omniroute devolvió una respuesta vacía.".into())
    } else {
        Ok(text)
    }
}

fn enriched_path() -> String {
    let home = std::env::var("HOME").unwrap_or_else(|_| "/Users/nuevousuario".into());
    let cur = std::env::var("PATH").unwrap_or_default();
    let extra = format!(
        "{home}/.local/bin:{home}/.npm-global/bin:{home}/.hermes/node/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin"
    );
    if cur.is_empty() {
        extra
    } else {
        format!("{extra}:{cur}")
    }
}

fn call_agy_cli(history: &[(String, String)], prompt: &str) -> Result<String, String> {
    let bin = find_bin(&[
        "$HOME/.local/bin/agy",
        "/opt/homebrew/bin/agy",
        "/usr/local/bin/agy",
    ])
    .ok_or_else(|| "CLI de Antigravity (agy) no encontrado en el Mac.".to_string())?;
    let framed = format!(
        "[AI Buddy voz: responde natural en español sin markdown, en 1 a 4 frases para escuchar por altavoz] {prompt}"
    );
    let out = Command::new(bin)
        .env("PATH", enriched_path())
        .args([
            "-p",
            &framed,
            "--effort",
            "low",
            "--disable-slash-commands",
            "--output-format",
            "text",
            "--print-timeout",
            "30s",
        ])
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Error ejecutando agy: {e}"))?;
    let txt = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if out.status.success() && !txt.is_empty() {
        Ok(txt)
    } else {
        call_omniroute_chat("Antigravity", "auto/smart", history, prompt)
    }
}

fn call_claude_cli(hub: &AgentRouterHub, agent_id: &str, prompt: &str) -> Result<String, String> {
    let bin = find_bin(&[
        "$HOME/.local/bin/claude",
        "/opt/homebrew/bin/claude",
        "/usr/local/bin/claude",
    ])
    .ok_or_else(|| "CLI de Claude Code no encontrado en el Mac.".to_string())?;
    let framed = format!(
        "[AI Buddy voz: conversación continua en español sin markdown, responde en 1 a 4 frases claras para altavoz] {prompt}"
    );
    let existing_sid = hub.claude_sessions.lock().unwrap().get(agent_id).cloned();
    let (flag, sid) = if let Some(s) = existing_sid {
        ("--resume", s)
    } else {
        ("--session-id", uuid::Uuid::new_v4().to_string())
    };
    let out = Command::new(&bin)
        .env("PATH", enriched_path())
        .args([flag, &sid, "-p", &framed, "--output-format", "text"])
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Error ejecutando Claude Code: {e}"))?;
    let txt = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if out.status.success() && !txt.is_empty() {
        hub.claude_sessions
            .lock()
            .unwrap()
            .insert(agent_id.to_string(), sid);
        Ok(txt)
    } else {
        // If resume failed (e.g. expired session), drop stale session id and retry fresh once.
        if flag == "--resume" {
            hub.claude_sessions.lock().unwrap().remove(agent_id);
        }
        let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
        Err(format!("Claude Code no respondió: {}", err.chars().take(120).collect::<String>()))
    }
}

fn call_codex_cli(history: &[(String, String)], prompt: &str) -> Result<String, String> {
    let bin = find_bin(&[
        "$HOME/.npm-global/bin/codex",
        "/opt/homebrew/bin/codex",
        "/usr/local/bin/codex",
    ])
    .ok_or_else(|| "CLI de Codex no encontrado en el Mac.".to_string())?;
    let ctx: String = history
        .iter()
        .rev()
        .take(6)
        .rev()
        .map(|(r, c)| format!("{r}: {c}"))
        .collect::<Vec<_>>()
        .join("\n");
    let framed = if ctx.is_empty() {
        format!("Responde en español sin markdown en 1 a 4 frases para voz: {prompt}")
    } else {
        format!("Contexto reciente:\n{ctx}\n\nResponde en español sin markdown en 1 a 4 frases para voz: {prompt}")
    };
    let out = Command::new(bin)
        .env("PATH", enriched_path())
        .args(["exec", &framed])
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Error ejecutando Codex: {e}"))?;
    let txt = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if out.status.success() && !txt.is_empty() {
        Ok(txt)
    } else {
        call_omniroute_chat("Codex", "auto/smart", history, prompt)
    }
}

fn call_beeper_agent_chat(chat_id: &str, prompt: &str) -> Result<String, String> {
    let cid = chat_id.trim();
    if cid.is_empty() {
        return Err("Vincula primero un chat de Beeper en el inspector de este agente.".into());
    }
    let before = crate::tunnel_apps::beeper_list_messages_public(cid).unwrap_or_default();
    let prev_ts = before.first().map(|m| m.timestamp.clone()).unwrap_or_default();
    let prev_txt = before.first().map(|m| m.text.clone()).unwrap_or_default();

    crate::tunnel_apps::beeper_send_message_public(cid, prompt)?;

    // Poll Beeper MCP for the bot/agent's reply up to 35 seconds (ignoring our own outgoing message).
    let deadline = Instant::now() + Duration::from_secs(35);
    while Instant::now() < deadline {
        std::thread::sleep(Duration::from_millis(1600));
        if let Ok(msgs) = crate::tunnel_apps::beeper_list_messages_public(cid) {
            if let Some(latest) = msgs.iter().find(|m| !m.is_sender) {
                let is_different = latest.timestamp != prev_ts || latest.text != prev_txt;
                let is_not_echo = latest.text.trim() != prompt.trim();
                if is_different && is_not_echo && !latest.text.trim().is_empty() {
                    return Ok(latest.text.clone());
                }
            }
        }
    }
    Err("Mensaje enviado por Beeper, pero el agente tardó más de 35 s en responder.".into())
}

fn call_maritime_agent(agent_name: &str, prompt: &str) -> Result<String, String> {
    let bin = maritime_bin().ok_or_else(|| "CLI de Maritime no encontrado en el Mac.".to_string())?;
    let target = if agent_name.trim().is_empty() { "OpenClaw Agent" } else { agent_name.trim() };
    // Wake remote VM if sleeping (cheap status check first).
    if let Ok(st) = Command::new(&bin)
        .env("PATH", enriched_path())
        .args(["status", target, "--json"])
        .stderr(Stdio::null())
        .output()
    {
        let s = String::from_utf8_lossy(&st.stdout).to_ascii_lowercase();
        if s.contains("sleeping") || s.contains("stopped") {
            let _ = Command::new(&bin)
                .env("PATH", enriched_path())
                .args(["start", target, "--json"])
                .stderr(Stdio::null())
                .output();
        }
    }
    let out = Command::new(&bin)
        .env("PATH", enriched_path())
        .args(["chat", target, prompt])
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Error llamando a Maritime: {e}"))?;
    let txt = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if out.status.success() && !txt.is_empty() {
        Ok(txt)
    } else {
        let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
        Err(format!("Maritime ({target}) no respondió: {}", err.chars().take(120).collect::<String>()))
    }
}

fn call_custom_cmd(agent_id: &str, cmd_tpl: &str, prompt: &str) -> Result<String, String> {
    let cmd = cmd_tpl.trim();
    if cmd.is_empty() {
        return Err("Configura el comando custom de este agente en Agentes y Patio.".into());
    }
    // Pass prompt via env var AI_BUDDY_PROMPT (never interpolated into shell syntax).
    let out = Command::new("/bin/zsh")
        .env("PATH", enriched_path())
        .args(["-lc", cmd])
        .env("AI_BUDDY_PROMPT", prompt)
        .env("AI_BUDDY_AGENT", agent_id)
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("Error ejecutando comando custom: {e}"))?;
    let txt = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if out.status.success() && !txt.is_empty() {
        Ok(txt)
    } else {
        let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
        Err(format!("Comando custom falló: {}", err.chars().take(120).collect::<String>()))
    }
}

/// Core router entry point used both by the Mac UI ("Probar mensaje") and the LAN Voice Gateway.
pub fn dispatch_to_agent(
    hub: &AgentRouterHub,
    raw_agent_id: &str,
    prompt: &str,
) -> Result<AgentReplyResult, String> {
    let id = normalize_agent_id(raw_agent_id);
    let route = hub
        .routes
        .lock()
        .unwrap()
        .get(&id)
        .cloned()
        .unwrap_or_else(|| default_route_for(&id));
    let t0 = Instant::now();
    let name = display_name_for(&id);

    let history_snapshot: Vec<(String, String)> = hub
        .history
        .lock()
        .unwrap()
        .get(&id)
        .cloned()
        .unwrap_or_default();

    let reply = match route.kind.as_str() {
        "claude_cli" => call_claude_cli(hub, &id, prompt)
            .or_else(|_| call_omniroute_chat(name, "auto/smart", &history_snapshot, prompt)),
        "codex_cli" => call_codex_cli(&history_snapshot, prompt),
        "agy_cli" => call_agy_cli(&history_snapshot, prompt),
        "beeper_chat" => call_beeper_agent_chat(&route.beeper_chat_id, prompt),
        "maritime" => call_maritime_agent(&route.maritime_agent, prompt),
        "custom_cmd" => call_custom_cmd(&id, &route.custom_cmd, prompt),
        "xiaozhi" => call_omniroute_chat("xiaozhi", "auto/smart", &history_snapshot, prompt),
        _ => call_omniroute_chat(name, &route.omniroute_model, &history_snapshot, prompt),
    }?;

    let clean_reply = strip_markdown_for_speech(&reply);
    let latency_ms = t0.elapsed().as_millis() as u64;
    let turns = {
        let mut hmap = hub.history.lock().unwrap();
        let entry = hmap.entry(id.clone()).or_default();
        entry.push(("user".into(), prompt.trim().to_string()));
        entry.push(("assistant".into(), clean_reply.clone()));
        if entry.len() > MAX_HISTORY_MSGS {
            let drain = entry.len() - MAX_HISTORY_MSGS;
            entry.drain(0..drain);
        }
        entry.len() / 2
    };
    {
        let mut map = hub.routes.lock().unwrap();
        if let Some(entry) = map.get_mut(&id) {
            entry.last_reply = clean_reply.chars().take(180).collect();
            entry.last_status = format!("OK · {latency_ms} ms · {turns} turnos");
            entry.history_turns = turns;
        }
    }
    save_persisted(hub);
    Ok(AgentReplyResult {
        agent_id: id,
        kind: route.kind,
        reply: clean_reply,
        emotion: "happy".into(),
        latency_ms,
    })
}

pub fn push_active_voice_agent_to_device(
    app: &AppHandle,
    hub: &AgentRouterHub,
    link: &crate::link::LinkState,
) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let active = hub.active_voice_agent.lock().unwrap().clone();
    let fw_id = to_fw_agent_id(&active);
    let label = display_name_for(&active);
    let _ = crate::link::send_msg(app, link, "voice_ag", &[("id", fw_id), ("n", label)]);
}

#[tauri::command]
pub fn agent_router_snapshot(st: State<'_, AgentRouterState>) -> AgentRouterSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn agent_router_set_route(
    app: AppHandle,
    st: State<'_, AgentRouterState>,
    config: AgentRouteConfig,
) -> Result<AgentRouterSnapshot, String> {
    let allowed = [
        "xiaozhi",
        "claude_cli",
        "codex_cli",
        "agy_cli",
        "omniroute",
        "beeper_chat",
        "maritime",
        "custom_cmd",
    ];
    if !allowed.contains(&config.kind.as_str()) {
        return Err("Tipo de canal de agente no soportado.".into());
    }
    let id = normalize_agent_id(&config.agent_id);
    {
        let mut map = st.routes.lock().unwrap();
        let mut next = config;
        next.agent_id = id.clone();
        map.insert(id, next);
    }
    save_persisted(&st);
    let snap = snapshot(&st);
    let _ = app.emit("agent_router", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn agent_router_set_active_voice(
    app: AppHandle,
    st: State<'_, AgentRouterState>,
    link: State<'_, crate::link::LinkState>,
    agent_id: String,
) -> AgentRouterSnapshot {
    let id = normalize_agent_id(&agent_id);
    *st.active_voice_agent.lock().unwrap() = id;
    save_persisted(&st);
    push_active_voice_agent_to_device(&app, &st, &link);
    let snap = snapshot(&st);
    let _ = app.emit("agent_router", &snap);
    snap
}

#[tauri::command]
pub fn agent_router_search_beeper(query: String) -> Result<Vec<crate::tunnel_apps::BeeperChatItem>, String> {
    crate::tunnel_apps::beeper_search_chats_public(&query, 24)
}

#[tauri::command]
pub fn agent_router_clear_history(
    app: AppHandle,
    st: State<'_, AgentRouterState>,
    agent_id: String,
) -> AgentRouterSnapshot {
    let id = normalize_agent_id(&agent_id);
    st.history.lock().unwrap().remove(&id);
    st.claude_sessions.lock().unwrap().remove(&id);
    if let Some(entry) = st.routes.lock().unwrap().get_mut(&id) {
        entry.history_turns = 0;
        entry.last_status = "Nueva conversación".into();
        entry.last_reply.clear();
    }
    save_persisted(&st);
    let snap = snapshot(&st);
    let _ = app.emit("agent_router", &snap);
    snap
}

#[tauri::command]
pub fn agent_router_send_message(
    app: AppHandle,
    st: State<'_, AgentRouterState>,
    agent_id: String,
    prompt: String,
) -> Result<AgentReplyResult, String> {
    let p = prompt.trim();
    if p.is_empty() {
        return Err("Escribe un mensaje para enviar al agente.".into());
    }
    let res = dispatch_to_agent(&st, &agent_id, p)?;
    let _ = app.emit("agent_router", snapshot(&st));
    Ok(res)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normalizes_firmware_and_desktop_agent_ids_bidirectionally() {
        assert_eq!(normalize_agent_id("claude"), "claude_code");
        assert_eq!(normalize_agent_id("metamuse"), "meta_muse");
        assert_eq!(normalize_agent_id("hermes"), "hermes_pana");
        assert_eq!(to_fw_agent_id("claude_code"), "claude");
        assert_eq!(to_fw_agent_id("meta_muse"), "metamuse");
        assert_eq!(to_fw_agent_id("instinct"), "instinct");
        assert_eq!(to_fw_agent_id("cue"), "cue");
        assert_eq!(display_name_for("meta_muse"), "Meta Muse");
    }

    #[test]
    fn default_routes_cover_all_16_agents_with_clean_public_defaults() {
        let map = default_routes_map();
        assert_eq!(map.len(), 16);
        assert_eq!(map["instinct"].kind, "beeper_chat");
        assert!(map["instinct"].beeper_chat_id.is_empty());
        assert_eq!(map["cue"].kind, "beeper_chat");
        assert_eq!(map["openclaw"].kind, "maritime");
        assert_eq!(map["claude_code"].kind, "claude_cli");
        assert_eq!(map["hermes_pana"].kind, "omniroute");
        assert_eq!(
            strip_markdown_for_speech("## Hola **Ignacio**\n- todo `listo`"),
            "Hola Ignacio todo listo"
        );
    }
}
