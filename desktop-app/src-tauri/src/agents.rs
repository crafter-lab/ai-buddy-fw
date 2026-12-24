//! 16-Agent Fleet, Patio, PokePET and Local Usage (#76, #77, #86 · 0.6.0).
//! Platform-free shared Rust core with 100% original MIT procedural sprite metadata
//! (never Pokemon, never external proprietary sprites) plus optional user overlay at `~/.aibuddy/sprites.json`.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::{HashMap, HashSet};
use std::fs;
use std::io::{BufRead, BufReader, Seek, SeekFrom};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, SystemTime};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AgentEntry {
    pub id: String,
    pub name: String,
    pub role: String,
    pub status: String, // "idle" | "busy" | "wait"
    pub usage_pct: u8,
    pub usage_label: String,
    pub sprite_key: String,
    pub accent: String,
    #[serde(default)]
    pub running: bool,
    #[serde(default)]
    pub configured: bool,
    #[serde(default)]
    pub connection_label: String,
    #[serde(default)]
    pub mcp_servers: Vec<String>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PokePetState {
    pub comida: u8,
    pub animo: u8,
    pub energia: u8,
    pub orden: u8,
    pub mood_note: String,
}

impl Default for PokePetState {
    fn default() -> Self {
        Self {
            comida: 82,
            animo: 88,
            energia: 76,
            orden: 84,
            mood_note: "Listo en el escritorio".into(),
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AgentUsageRow {
    pub agent_id: String,
    pub name: String,
    pub source: String,
    pub tokens: u64,
    pub tokens_label: String,
    pub requests: u64,
    pub cost_label: String,
    pub quota_pct: u8,
    pub quota_note: String,
    pub running: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct UsageSummary {
    pub live: bool,
    pub quota_pct: u8,
    pub total_tokens_label: String,
    pub est_cost_label: String,
    pub active_agents_count: usize,
    pub sessions_scanned: usize,
    pub source_note: String,
    #[serde(default)]
    pub per_agent: Vec<AgentUsageRow>,
}

impl Default for UsageSummary {
    fn default() -> Self {
        Self {
            live: false,
            quota_pct: 0,
            total_tokens_label: "0 tok".into(),
            est_cost_label: "$0.00".into(),
            active_agents_count: 0,
            sessions_scanned: 0,
            source_note: "Ready to scan local processes and usage (~/.claude, ~/.codex, Omniroute, Hermes)".into(),
            per_agent: Vec::new(),
        }
    }
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentsSnapshot {
    pub agents: Vec<AgentEntry>,
    pub pet: PokePetState,
    pub selected_agent_id: String,
    pub custom_sprites_loaded: bool,
    pub custom_sprites: HashMap<String, Value>,
    pub usage: UsageSummary,
}

/// Exact approved v5 16-agent roster (including Meta Muse, never "Musa").
const DEFAULT_ROSTER: &[(&str, &str, &str, &str, u8)] = &[
    ("xiaozhi", "Xiaozhi", "Voz y asistente en aparato", "#38BDF8", 22),
    ("grok_bot", "Grok Bot", "Análisis rápido y tendencias", "#94A3B8", 18),
    ("claude_code", "Claude Code", "Código y aprobaciones físicas", "#F5A524", 64),
    ("orca", "Orca", "Coordinación de sesiones y tareas", "#34D399", 41),
    ("hermes_pana", "Hermes/Pana", "Mensajería y seguimiento", "#60A5FA", 15),
    ("t3_code", "T3 Code", "Arquitectura full-stack", "#A78BFA", 28),
    ("instinct", "Instinct", "Revisión rápida y respaldo", "#F472B6", 19),
    ("cue", "Cue", "Recordatorios y contexto", "#2DD4BF", 12),
    ("openbot", "OpenBot", "Automatización abierta", "#FBBF24", 10),
    ("zeroclaw", "ZeroClaw", "Agente liviano local", "#FB7185", 8),
    ("nullclaw", "NullClaw", "Pruebas aisladas", "#CBD5E1", 6),
    ("openclaw", "OpenClaw", "Flujos y herramientas MCP", "#4ADE80", 33),
    ("codex", "Codex", "Generación y refactorización", "#38BDF8", 47),
    ("antigravity", "Antigravity", "Ingeniería autónoma y diseño", "#818CF8", 58),
    ("meta_muse", "Meta Muse", "Dirección creativa y concepto", "#E879F9", 25),
    ("tu_mascota", "Tu mascota", "Compañero PokePET personal", "#F59E0B", 90),
];

pub struct AgentsHub {
    agents: Mutex<Vec<AgentEntry>>,
    pet: Mutex<PokePetState>,
    selected_id: Mutex<String>,
    custom_sprites: Mutex<HashMap<String, Value>>,
    usage: Mutex<UsageSummary>,
}

pub type AgentsState = Arc<AgentsHub>;

fn aibuddy_dir() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy")
}

fn pet_path() -> PathBuf {
    aibuddy_dir().join("pokepet-state.json")
}

fn usage_path() -> PathBuf {
    aibuddy_dir().join("usage-local.json")
}

fn custom_sprites_path() -> PathBuf {
    aibuddy_dir().join("sprites.json")
}

fn load_pet() -> PokePetState {
    fs::read_to_string(pet_path())
        .ok()
        .and_then(|s| serde_json::from_str::<PokePetState>(&s).ok())
        .unwrap_or_default()
}

fn save_pet(pet: &PokePetState) {
    let p = pet_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(pet) {
        let _ = fs::write(p, raw);
    }
}

fn load_usage_overrides() -> HashMap<String, u8> {
    fs::read_to_string(usage_path())
        .ok()
        .and_then(|s| serde_json::from_str::<HashMap<String, u8>>(&s).ok())
        .unwrap_or_default()
}

fn save_usage_overrides(agents: &[AgentEntry]) {
    let p = usage_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    let map: HashMap<String, u8> = agents.iter().map(|a| (a.id.clone(), a.usage_pct)).collect();
    if let Ok(raw) = serde_json::to_string_pretty(&map) {
        let _ = fs::write(p, raw);
    }
}

/// Loads optional local user sprite overlay (`~/.aibuddy/sprites.json`: supports 12x12 arrays or 24x24 `{size, palette, rows}` objects).
fn load_custom_sprites() -> HashMap<String, Value> {
    fs::read_to_string(custom_sprites_path())
        .ok()
        .and_then(|s| serde_json::from_str::<HashMap<String, Value>>(&s).ok())
        .unwrap_or_default()
}

/// Reads ONLY MCP server names (never env vars, headers, or tokens) from a JSON config file with `mcpServers`.
pub fn parse_mcp_names_from_json(raw: &str) -> Vec<String> {
    let Ok(v) = serde_json::from_str::<Value>(raw) else {
        return Vec::new();
    };
    let Some(obj) = v.get("mcpServers").and_then(|x| x.as_object()) else {
        return Vec::new();
    };
    let mut names: Vec<String> = obj.keys().cloned().collect();
    names.sort();
    names
}

/// Reads ONLY `[mcp_servers.<name>]` section names from Codex TOML (never tokens/env).
pub fn parse_mcp_names_from_codex_toml(raw: &str) -> Vec<String> {
    let mut set = HashSet::new();
    for line in raw.lines() {
        let t = line.trim();
        if let Some(rest) = t.strip_prefix("[mcp_servers.") {
            if let Some(name) = rest.strip_suffix(']') {
                let first = name.split('.').next().unwrap_or("").trim().trim_matches('"');
                if !first.is_empty() {
                    set.insert(first.to_string());
                }
            }
        }
    }
    let mut names: Vec<String> = set.into_iter().collect();
    names.sort();
    names
}

fn discover_agent_mcps_and_configs() -> (HashSet<String>, HashMap<String, Vec<String>>) {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let hb = PathBuf::from(&home);
    let mut configured = HashSet::new();
    let mut mcps: HashMap<String, Vec<String>> = HashMap::new();

    if let Ok(raw) = fs::read_to_string(hb.join(".claude.json")) {
        configured.insert("claude_code".into());
        mcps.insert("claude_code".into(), parse_mcp_names_from_json(&raw));
    } else if hb.join(".claude").exists() {
        configured.insert("claude_code".into());
    }
    if let Ok(raw) = fs::read_to_string(hb.join(".gemini/antigravity/mcp_config.json")) {
        configured.insert("antigravity".into());
        mcps.insert("antigravity".into(), parse_mcp_names_from_json(&raw));
    }
    if let Ok(raw) = fs::read_to_string(hb.join(".codex/config.toml")) {
        configured.insert("codex".into());
        mcps.insert("codex".into(), parse_mcp_names_from_codex_toml(&raw));
    } else if hb.join(".codex").exists() {
        configured.insert("codex".into());
    }
    if hb.join(".hermes").exists() {
        configured.insert("hermes_pana".into());
    }
    if hb.join(".orca-bots").exists() || PathBuf::from("/Applications/Orca.app").exists() {
        configured.insert("orca".into());
        if let Ok(raw) = fs::read_to_string(hb.join(".gemini/antigravity/mcp_config.json")) {
            mcps.insert("orca".into(), parse_mcp_names_from_json(&raw));
        }
    }
    if hb.join("OpenBot").exists() {
        configured.insert("openbot".into());
    }
    // Always note on-device xiaozhi as configured on AI Buddy.
    configured.insert("xiaozhi".into());
    (configured, mcps)
}

pub fn new_state() -> AgentsState {
    let usage_map = load_usage_overrides();
    let (configured_set, mcp_map) = discover_agent_mcps_and_configs();
    let agents: Vec<AgentEntry> = DEFAULT_ROSTER
        .iter()
        .map(|(id, name, role, accent, def_pct)| {
            let pct = usage_map.get(*id).copied().unwrap_or(*def_pct).min(100);
            let cfg = configured_set.contains(*id);
            let mcps = mcp_map.get(*id).cloned().unwrap_or_default();
            AgentEntry {
                id: (*id).to_string(),
                name: (*name).to_string(),
                role: (*role).to_string(),
                status: "idle".into(),
                usage_pct: pct,
                usage_label: if cfg { "Configurado en Mac".into() } else { "Sin detectar".into() },
                sprite_key: (*id).to_string(),
                accent: (*accent).to_string(),
                running: false,
                configured: cfg,
                connection_label: if *id == "xiaozhi" {
                    "En aparato".into()
                } else if cfg {
                    format!("Configurado · {} MCPs", mcps.len())
                } else {
                    "No detectado".into()
                },
                mcp_servers: mcps,
            }
        })
        .collect();
    Arc::new(AgentsHub {
        agents: Mutex::new(agents),
        pet: Mutex::new(load_pet()),
        selected_id: Mutex::new("claude_code".into()),
        custom_sprites: Mutex::new(load_custom_sprites()),
        usage: Mutex::new(UsageSummary::default()),
    })
}

pub fn snapshot(hub: &AgentsHub) -> AgentsSnapshot {
    let agents = hub.agents.lock().unwrap().clone();
    let pet = hub.pet.lock().unwrap().clone();
    let selected_agent_id = hub.selected_id.lock().unwrap().clone();
    let custom_sprites = hub.custom_sprites.lock().unwrap().clone();
    let usage = hub.usage.lock().unwrap().clone();
    AgentsSnapshot {
        custom_sprites_loaded: !custom_sprites.is_empty(),
        agents,
        pet,
        selected_agent_id,
        custom_sprites,
        usage,
    }
}

/// Parses `ps -axo comm,args` output to detect running local AI agents without reading secrets.
pub fn parse_running_agents_from_ps(ps_out: &str) -> HashSet<String> {
    let mut found = HashSet::new();
    for line in ps_out.lines() {
        let low = line.to_ascii_lowercase();
        if low.contains("ai-buddy-hub") {
            continue;
        }
        if low.contains("/claude") || low.starts_with("claude") || low.contains("claude-code") || low.contains(".claude") {
            found.insert("claude_code".into());
        }
        if low.contains("orca.app") || low.contains("/orca") || low.starts_with("orca") || low.contains("agy-sessions") {
            found.insert("orca".into());
        }
        if low.contains("antigravity") || low.contains("agy-sessions") {
            found.insert("antigravity".into());
        }
        if low.contains("/codex") || low.starts_with("codex") || low.contains(".codex") {
            found.insert("codex".into());
        }
        if low.contains("openbot") {
            found.insert("openbot".into());
        }
        if low.contains("openclaw") {
            found.insert("openclaw".into());
        }
        if low.contains("zeroclaw") {
            found.insert("zeroclaw".into());
        }
        if low.contains("nullclaw") {
            found.insert("nullclaw".into());
        }
        if low.contains("hermes") || low.contains("omniroute") {
            found.insert("hermes_pana".into());
        }
        if low.contains("ollama") || low.contains("xiaozhi") {
            found.insert("xiaozhi".into());
        }
    }
    found
}

fn detect_live_agent_ids() -> HashSet<String> {
    let out = Command::new("/bin/ps")
        .args(["-axo", "comm,args"])
        .stderr(Stdio::null())
        .output();
    match out {
        Ok(o) if o.status.success() => parse_running_agents_from_ps(&String::from_utf8_lossy(&o.stdout)),
        _ => HashSet::new(),
    }
}

/// Formats token counts cleanly (e.g. `14.2 M`, `420 K`, `850`).
pub fn format_tokens_compact(tokens: u64) -> String {
    if tokens >= 1_000_000 {
        format!("{:.1} M", tokens as f64 / 1_000_000.0)
    } else if tokens >= 1_000 {
        format!("{} K", tokens / 1_000)
    } else {
        format!("{tokens}")
    }
}

/// Parses numeric token usage from a single JSONL line (NEVER reads prompt or message text).
pub fn parse_jsonl_usage_line(line: &str) -> Option<(u64, u64, u64, u64)> {
    if !line.contains("\"usage\"") {
        return None;
    }
    let v: Value = serde_json::from_str(line).ok()?;
    let u = v
        .get("message")
        .and_then(|m| m.get("usage"))
        .or_else(|| v.get("usage"))?;
    let inp = u.get("input_tokens").and_then(|x| x.as_u64()).unwrap_or(0);
    let out = u.get("output_tokens").and_then(|x| x.as_u64()).unwrap_or(0);
    let c_write = u.get("cache_creation_input_tokens").and_then(|x| x.as_u64()).unwrap_or(0);
    let c_read = u.get("cache_read_input_tokens").and_then(|x| x.as_u64()).unwrap_or(0);
    if inp == 0 && out == 0 && c_write == 0 && c_read == 0 {
        None
    } else {
        Some((inp, out, c_write, c_read))
    }
}

fn scan_local_claude_usage() -> (u64, f64, usize) {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let root = PathBuf::from(home).join(".claude").join("projects");
    let Ok(dirs) = fs::read_dir(&root) else {
        return (0, 0.0, 0);
    };
    let cutoff = SystemTime::now()
        .checked_sub(Duration::from_secs(30 * 24 * 3600))
        .unwrap_or(SystemTime::UNIX_EPOCH);
    let mut files: Vec<(SystemTime, PathBuf)> = Vec::new();
    for entry in dirs.flatten() {
        let p = entry.path();
        if !p.is_dir() {
            continue;
        }
        if let Ok(sub) = fs::read_dir(p) {
            for f in sub.flatten() {
                let fp = f.path();
                if fp.extension().and_then(|e| e.to_str()) != Some("jsonl") {
                    continue;
                }
                if let Ok(md) = f.metadata() {
                    let mt = md.modified().unwrap_or(SystemTime::UNIX_EPOCH);
                    if mt >= cutoff && md.len() < 8 * 1024 * 1024 {
                        files.push((mt, fp));
                    }
                }
            }
        }
    }
    files.sort_by(|a, b| b.0.cmp(&a.0));
    files.truncate(45);
    let mut total_tok: u64 = 0;
    let mut est_cost: f64 = 0.0;
    let sessions = files.len();
    for (_, fp) in files {
        if let Ok(raw) = fs::read_to_string(&fp) {
            for line in raw.lines() {
                if let Some((inp, out, cw, cr)) = parse_jsonl_usage_line(line) {
                    total_tok = total_tok.saturating_add(inp + out + cw + cr);
                    // Conservative public API rate estimate ($3/M in, $15/M out, $3.75/M cache write, $0.30/M cache read)
                    est_cost += (inp as f64) * 3.0e-6
                        + (out as f64) * 15.0e-6
                        + (cw as f64) * 3.75e-6
                        + (cr as f64) * 0.30e-6;
                }
            }
        }
    }
    (total_tok, est_cost, sessions)
}

#[derive(Default, Clone, Debug)]
struct MultiSourceUsage {
    by_agent_tokens: HashMap<String, u64>,
    by_agent_cost: HashMap<String, f64>,
    by_agent_reqs: HashMap<String, u64>,
    total_tokens: u64,
    total_cost: f64,
    claude_sessions: usize,
    codex_sessions: usize,
    codex_primary_pct: Option<u8>,
    codex_secondary_pct: Option<u8>,
    sources_found: Vec<&'static str>,
}

/// Runs a read-only sqlite3 query (`sqlite3 -readonly`) against a local DB without opening write locks.
fn sqlite_readonly_query(db_path: &PathBuf, sql: &str) -> Option<String> {
    if !db_path.exists() {
        return None;
    }
    let out = Command::new("/usr/bin/sqlite3")
        .args(["-readonly", "-separator", "|"])
        .arg(db_path)
        .arg(sql)
        .stderr(Stdio::null())
        .output()
        .ok()?;
    if out.status.success() {
        Some(String::from_utf8_lossy(&out.stdout).to_string())
    } else {
        None
    }
}

/// Parses `provider|reqs|in_tok|out_tok` rows from Omniroute `usage_history`.
pub fn parse_omniroute_usage_rows(raw: &str) -> HashMap<String, (u64, u64)> {
    let mut map: HashMap<String, (u64, u64)> = HashMap::new();
    for line in raw.lines() {
        let parts: Vec<&str> = line.trim().split('|').collect();
        if parts.len() < 4 {
            continue;
        }
        let prov = parts[0].trim().to_ascii_lowercase();
        let reqs = parts[1].trim().parse::<u64>().unwrap_or(0);
        let inp = parts[2].trim().parse::<u64>().unwrap_or(0);
        let out = parts[3].trim().parse::<u64>().unwrap_or(0);
        let tok = inp.saturating_add(out);
        let agent_id = if prov.contains("codex") || prov.contains("openai") {
            "codex"
        } else if prov.contains("claude") || prov.contains("anthropic") {
            "claude_code"
        } else if prov.contains("antigravity") || prov.contains("gemini") {
            "antigravity"
        } else if prov.contains("grok") || prov.contains("xai") {
            "grok_bot"
        } else if prov.contains("cursor") || prov.contains("kilocode") || prov.contains("auto") {
            "hermes_pana"
        } else {
            continue;
        };
        let entry = map.entry(agent_id.to_string()).or_insert((0, 0));
        entry.0 = entry.0.saturating_add(tok);
        entry.1 = entry.1.saturating_add(reqs);
    }
    map
}


/// Parses a Codex rollout JSONL line for event_msg / token_count, returning
/// (total_tokens, primary_pct, secondary_pct).
pub fn parse_codex_token_count_line(line: &str) -> Option<(u64, Option<u8>, Option<u8>)> {
    if !line.contains("token_count") {
        return None;
    }
    let v: Value = serde_json::from_str(line).ok()?;
    let payload = v.get("payload")?;
    if payload.get("type").and_then(|x| x.as_str()) != Some("token_count") {
        return None;
    }
    let total = payload
        .get("info")
        .and_then(|i| i.get("total_token_usage"))
        .and_then(|u| u.get("total_tokens"))
        .and_then(|x| x.as_u64())
        .unwrap_or(0);
    let rl = payload.get("rate_limits");
    let prim = rl
        .and_then(|r| r.get("primary"))
        .and_then(|p| p.get("used_percent"))
        .and_then(|x| x.as_f64())
        .map(|f| f.round().clamp(0.0, 100.0) as u8);
    let sec = rl
        .and_then(|r| r.get("secondary"))
        .and_then(|p| p.get("used_percent"))
        .and_then(|x| x.as_f64())
        .map(|f| f.round().clamp(0.0, 100.0) as u8);
    Some((total, prim, sec))
}

#[derive(Clone, Debug)]
struct CodexFileCacheEntry {
    mtime: SystemTime,
    len: u64,
    offset: u64,
    session_max: u64,
    prim: Option<u8>,
    sec: Option<u8>,
}

#[derive(Default)]
struct CodexUsageCache {
    entries: HashMap<PathBuf, CodexFileCacheEntry>,
}

static CODEX_USAGE_CACHE: OnceLock<Mutex<CodexUsageCache>> = OnceLock::new();

/// Stream complete lines from path starting at start_offset (0 for full scan),
/// updating session_max, prim, sec, and returning (new_offset, bytes_read).
fn scan_codex_file_incremental(
    path: &Path,
    start_offset: u64,
    session_max: &mut u64,
    prim: &mut Option<u8>,
    sec: &mut Option<u8>,
) -> std::io::Result<(u64, u64)> {
    let mut file = fs::File::open(path)?;
    if start_offset > 0 {
        file.seek(SeekFrom::Start(start_offset))?;
    }
    let mut reader = BufReader::new(file);
    let mut offset = start_offset;
    let mut bytes_read: u64 = 0;
    let mut line = String::new();
    loop {
        line.clear();
        let n = reader.read_line(&mut line)?;
        if n == 0 {
            break;
        }
        bytes_read = bytes_read.saturating_add(n as u64);
        let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
        if let Some((tok, pr, sc)) = parse_codex_token_count_line(trimmed) {
            if tok > *session_max {
                *session_max = tok;
            }
            if pr.is_some() {
                *prim = pr;
            }
            if sc.is_some() {
                *sec = sc;
            }
        }
        if line.ends_with('\n') {
            offset = offset.saturating_add(n as u64);
        }
    }
    Ok((offset, bytes_read))
}

fn scan_codex_dir_with_cache(
    cache: &mut CodexUsageCache,
    root: &Path,
    cutoff: SystemTime,
) -> (u64, f64, usize, Option<u8>, Option<u8>, u64) {
    if !root.exists() {
        cache.entries.clear();
        return (0, 0.0, 0, None, None, 0);
    }
    let mut stack = vec![root.to_path_buf()];
    let mut seen: HashSet<PathBuf> = HashSet::new();
    let mut total_tokens: u64 = 0;
    let mut sessions: usize = 0;
    let mut latest_mtime = SystemTime::UNIX_EPOCH;
    let mut latest_prim: Option<u8> = None;
    let mut latest_sec: Option<u8> = None;
    let mut total_bytes_read: u64 = 0;

    while let Some(dir) = stack.pop() {
        let Ok(rd) = fs::read_dir(&dir) else { continue };
        for entry in rd.flatten() {
            let p = entry.path();
            if p.is_dir() {
                stack.push(p);
                continue;
            }
            if p.extension().and_then(|e| e.to_str()) != Some("jsonl") {
                continue;
            }
            let Ok(meta) = entry.metadata() else { continue };
            let mtime = meta.modified().unwrap_or(SystemTime::UNIX_EPOCH);
            if mtime < cutoff {
                continue;
            }
            let len = meta.len();
            seen.insert(p.clone());

            let cached = cache.entries.get(&p).cloned();
            let entry_val = if let Some(prev) = cached {
                if prev.mtime == mtime && prev.len == len {
                    prev
                } else if len >= prev.offset && prev.offset > 0 && mtime >= prev.mtime {
                    let mut sm = prev.session_max;
                    let mut pr = prev.prim;
                    let mut sc = prev.sec;
                    match scan_codex_file_incremental(&p, prev.offset, &mut sm, &mut pr, &mut sc) {
                        Ok((new_off, bread)) => {
                            total_bytes_read = total_bytes_read.saturating_add(bread);
                            CodexFileCacheEntry { mtime, len, offset: new_off, session_max: sm, prim: pr, sec: sc }
                        }
                        Err(_) => continue,
                    }
                } else {
                    let mut sm = 0;
                    let mut pr = None;
                    let mut sc = None;
                    match scan_codex_file_incremental(&p, 0, &mut sm, &mut pr, &mut sc) {
                        Ok((new_off, bread)) => {
                            total_bytes_read = total_bytes_read.saturating_add(bread);
                            CodexFileCacheEntry { mtime, len, offset: new_off, session_max: sm, prim: pr, sec: sc }
                        }
                        Err(_) => continue,
                    }
                }
            } else {
                let mut sm = 0;
                let mut pr = None;
                let mut sc = None;
                match scan_codex_file_incremental(&p, 0, &mut sm, &mut pr, &mut sc) {
                    Ok((new_off, bread)) => {
                        total_bytes_read = total_bytes_read.saturating_add(bread);
                        CodexFileCacheEntry { mtime, len, offset: new_off, session_max: sm, prim: pr, sec: sc }
                    }
                    Err(_) => continue,
                }
            };

            if entry_val.session_max > 0 {
                sessions += 1;
                total_tokens = total_tokens.saturating_add(entry_val.session_max);
            }
            if mtime >= latest_mtime && (entry_val.prim.is_some() || entry_val.sec.is_some()) {
                latest_mtime = mtime;
                latest_prim = entry_val.prim;
                latest_sec = entry_val.sec;
            }
            cache.entries.insert(p, entry_val);
        }
    }
    cache.entries.retain(|k, _| seen.contains(k));
    let est_cost = (total_tokens as f64) * 1.5e-6;
    (total_tokens, est_cost, sessions, latest_prim, latest_sec, total_bytes_read)
}

fn scan_local_codex_usage() -> (u64, f64, usize, Option<u8>, Option<u8>) {
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
    let root = PathBuf::from(home).join(".codex").join("sessions");
    let cutoff = SystemTime::now()
        .checked_sub(Duration::from_secs(30 * 86400))
        .unwrap_or(SystemTime::UNIX_EPOCH);
    let lock = CODEX_USAGE_CACHE.get_or_init(|| Mutex::new(CodexUsageCache::default()));
    let mut cache = lock.lock().unwrap_or_else(|e| e.into_inner());
    let (tok, cost, sess, prim, sec, _bytes) = scan_codex_dir_with_cache(&mut cache, &root, cutoff);
    (tok, cost, sess, prim, sec)
}

fn scan_multi_source_usage() -> MultiSourceUsage {
    let mut res = MultiSourceUsage::default();
    let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());

    // 1) Local Claude Code JSONL sessions (last 30d)
    let (c_tok, c_cost, c_sess) = scan_local_claude_usage();
    res.claude_sessions = c_sess;
    if c_tok > 0 || c_sess > 0 {
        res.sources_found.push("Claude");
        *res.by_agent_tokens.entry("claude_code".into()).or_insert(0) += c_tok;
        *res.by_agent_cost.entry("claude_code".into()).or_insert(0.0) += c_cost;
        *res.by_agent_reqs.entry("claude_code".into()).or_insert(0) += c_sess as u64;
    }

    // 2) Omniroute local usage_history SQLite (read-only)
    let omni_db = PathBuf::from(&home).join(".omniroute").join("storage.sqlite");
    if let Some(raw) = sqlite_readonly_query(
        &omni_db,
        "SELECT provider, COUNT(*), COALESCE(SUM(tokens_input),0), COALESCE(SUM(tokens_output),0) FROM usage_history GROUP BY provider;",
    ) {
        let parsed = parse_omniroute_usage_rows(&raw);
        if !parsed.is_empty() {
            res.sources_found.push("Omniroute");
            for (aid, (tok, reqs)) in parsed {
                // Avoid double-counting claude_code if Omniroute has a larger counter, take max
                let cur_t = res.by_agent_tokens.entry(aid.clone()).or_insert(0);
                *cur_t = (*cur_t).max(tok);
                let cur_r = res.by_agent_reqs.entry(aid.clone()).or_insert(0);
                *cur_r = cur_r.saturating_add(reqs);
                // Conservative blended estimate ($1.50/M) when provider cost is not stored separately
                let est = (tok as f64) * 1.5e-6;
                let cur_c = res.by_agent_cost.entry(aid).or_insert(0.0);
                if *cur_c < est {
                    *cur_c = est;
                }
            }
        }
    }

    // 3) Hermes local state.db (session_model_usage, read-only)
    let hermes_db = PathBuf::from(&home).join(".hermes").join("state.db");
    if let Some(raw) = sqlite_readonly_query(
        &hermes_db,
        "SELECT COALESCE(SUM(api_call_count),0), COALESCE(SUM(input_tokens + output_tokens),0), COALESCE(SUM(CASE WHEN actual_cost_usd > 0 THEN actual_cost_usd ELSE estimated_cost_usd END),0) FROM session_model_usage;",
    ) {
        let parts: Vec<&str> = raw.trim().split('|').collect();
        if parts.len() >= 3 {
            let calls = parts[0].trim().parse::<u64>().unwrap_or(0);
            let h_tok = parts[1].trim().parse::<u64>().unwrap_or(0);
            let h_cost = parts[2].trim().parse::<f64>().unwrap_or(0.0);
            if calls > 0 || h_tok > 0 {
                res.sources_found.push("Hermes");
                let cur_t = res.by_agent_tokens.entry("hermes_pana".into()).or_insert(0);
                *cur_t = (*cur_t).max(h_tok);
                let cur_r = res.by_agent_reqs.entry("hermes_pana".into()).or_insert(0);
                *cur_r = (*cur_r).max(calls);
                let cur_c = res.by_agent_cost.entry("hermes_pana".into()).or_insert(0.0);
                *cur_c = if h_cost > 0.0 { h_cost } else { (*cur_c).max((h_tok as f64) * 1.2e-6) };
            }
        }
    }


    // 4) Local Codex CLI JSONL sessions (last 30d + real rate limit percentages)
    let (x_tok, x_cost, x_sess, x_prim, x_sec) = scan_local_codex_usage();
    res.codex_sessions = x_sess;
    res.codex_primary_pct = x_prim;
    res.codex_secondary_pct = x_sec;
    if x_tok > 0 || x_sess > 0 || x_sec.is_some() {
        res.sources_found.push("Codex");
        let cur_t = res.by_agent_tokens.entry("codex".into()).or_insert(0);
        *cur_t = (*cur_t).max(x_tok);
        let cur_r = res.by_agent_reqs.entry("codex".into()).or_insert(0);
        *cur_r = cur_r.saturating_add(x_sess as u64);
        let cur_c = res.by_agent_cost.entry("codex".into()).or_insert(0.0);
        if *cur_c < x_cost {
            *cur_c = x_cost;
        }
    }

    for &t in res.by_agent_tokens.values() {
        res.total_tokens = res.total_tokens.saturating_add(t);
    }
    for &c in res.by_agent_cost.values() {
        res.total_cost += c;
    }
    res
}

/// Refreshes live running agents + real local usage (Omniroute + Hermes + Claude Code) and pushes
/// compact summaries (`@ag_mask`, `@usage_tot`, `@usage_a`) to the AI Buddy (0 keys/tokens on device).
pub fn refresh_live_and_push(
    app: &AppHandle,
    hub: &AgentsHub,
    link: &crate::link::LinkState,
) -> AgentsSnapshot {
    let mut running = detect_live_agent_ids();
    let (configured_set, mcp_map) = discover_agent_mcps_and_configs();
    if crate::link::session_is_up(link) {
        running.insert("xiaozhi".into());
    }
    // Reload local custom sprites dynamically if user updated ~/.aibuddy/sprites.json.
    let fresh_sprites = load_custom_sprites();
    if !fresh_sprites.is_empty() {
        *hub.custom_sprites.lock().unwrap() = fresh_sprites;
    }
    let multi = scan_multi_source_usage();
    let active_cnt = running.len();
    let total_tok = multi.total_tokens;
    let total_cost = multi.total_cost;
    let sessions = multi.claude_sessions;
    // Reference bar: $100 est. across all combined local engines (clamped 0..100).
    let total_pct = ((total_cost / 100.0) * 100.0).round().clamp(0.0, 100.0) as u8;
    let tok_label = format_tokens_compact(total_tok);
    let cost_label = format!("${:.2}", total_cost);

    let uso_order = [
        "claude_code",
        "grok_bot",
        "orca",
        "meta_muse",
        "codex",
        "antigravity",
        "hermes_pana",
        "xiaozhi",
    ];
    // Firmware ab_pets_private.c pet index order for @ag_mask bitmask:
    let fw_pet_order = [
        "xiaozhi", "claude_code", "grok_bot", "hermes_pana", "cue", "instinct", "openbot", "orca",
        "t3_code", "zeroclaw", "nullclaw", "openclaw", "codex", "antigravity", "meta_muse", "tu_mascota",
    ];
    let mut ag_mask: u16 = 0;
    for (bit, fid) in fw_pet_order.iter().enumerate() {
        if running.contains(*fid) {
            ag_mask |= 1u16 << bit;
        }
    }
    let max_agent_tok = multi.by_agent_tokens.values().copied().max().unwrap_or(1).max(1);
    let mut slot_rows: Vec<(usize, u8, String, String, u8, u8)> = Vec::new();
    {
        let mut list = hub.agents.lock().unwrap();
        for a in list.iter_mut() {
            let is_run = running.contains(&a.id);
            let is_cfg = configured_set.contains(&a.id);
            a.running = is_run;
            a.configured = is_cfg;
            if let Some(m) = mcp_map.get(&a.id) {
                a.mcp_servers = m.clone();
            }
            if a.status != "wait" {
                a.status = if is_run { "busy".into() } else { "idle".into() };
            }
            a.connection_label = if is_run {
                if !a.mcp_servers.is_empty() {
                    format!("Activo ahora · {} MCPs", a.mcp_servers.len())
                } else {
                    "Activo ahora en Mac".into()
                }
            } else if is_cfg {
                if !a.mcp_servers.is_empty() {
                    format!("Configurado · {} MCPs", a.mcp_servers.len())
                } else {
                    "Configurado en Mac".into()
                }
            } else {
                "No detectado".into()
            };
            let a_tok = multi.by_agent_tokens.get(&a.id).copied().unwrap_or(0);
            let a_reqs = multi.by_agent_reqs.get(&a.id).copied().unwrap_or(0);
            let a_cost = multi.by_agent_cost.get(&a.id).copied().unwrap_or(0.0);
            if a_tok > 0 {
                a.usage_pct = ((a_tok as f64 / max_agent_tok as f64) * 100.0).round().clamp(1.0, 100.0) as u8;
                a.usage_label = format!("{} · ${:.2}", format_tokens_compact(a_tok), a_cost);
            } else if a_reqs > 0 {
                a.usage_pct = ((a_reqs as f64 / 500.0) * 100.0).round().clamp(1.0, 100.0) as u8;
                a.usage_label = format!("{a_reqs} reqs");
            } else if is_run {
                a.usage_label = "activo ahora".into();
            } else if is_cfg {
                a.usage_label = "listo en Mac".into();
            } else {
                a.usage_label = "sin detectar".into();
            }
        }
        let mut sum_pct: u32 = 0;
        for id in uso_order {
            if let Some(a) = list.iter().find(|x| x.id == id) {
                sum_pct += a.usage_pct as u32;
            }
        }
        let denom = sum_pct.max(1);
        for (idx, id) in uso_order.iter().enumerate() {
            if let Some(a) = list.iter().find(|x| x.id == *id) {
                let st_code: u8 = match a.status.as_str() {
                    "busy" => 1,
                    "wait" => 2,
                    _ => 0,
                };
                let share = ((a.usage_pct as u32 * 100) / denom).min(100) as u8;
                let a_tok = multi.by_agent_tokens.get(*id).copied().unwrap_or(0);
                let a_reqs = multi.by_agent_reqs.get(*id).copied().unwrap_or(0);
                let a_cost = multi.by_agent_cost.get(*id).copied().unwrap_or(0.0);
                let (at, ac) = if a_tok > 0 {
                    (format_tokens_compact(a_tok), format!("${:.2}", a_cost))
                } else if a_reqs > 0 {
                    (format!("{a_reqs} req"), "Omni".into())
                } else if st_code == 1 {
                    ("activo".into(), "Mac".into())
                } else {
                    ("-".into(), "local".into())
                };
                slot_rows.push((idx, a.usage_pct, at, ac, share, st_code));
            }
        }
    }
    let mut per_agent_rows: Vec<AgentUsageRow> = Vec::new();
    {
        let list = hub.agents.lock().unwrap();
        for a in list.iter() {
            let a_tok = multi.by_agent_tokens.get(&a.id).copied().unwrap_or(0);
            let a_reqs = multi.by_agent_reqs.get(&a.id).copied().unwrap_or(0);
            let a_cost = multi.by_agent_cost.get(&a.id).copied().unwrap_or(0.0);
            if a_tok == 0 && a_reqs == 0 && !a.running && !a.configured {
                continue;
            }
            let (source, q_pct, q_note) = if a.id == "claude_code" {
                (
                    "~/.claude".to_string(),
                    a.usage_pct,
                    format!("{} sessions (30d)", multi.claude_sessions),
                )
            } else if a.id == "codex" {
                let qp = multi.codex_secondary_pct.or(multi.codex_primary_pct).unwrap_or(a.usage_pct);
                let note = match (multi.codex_primary_pct, multi.codex_secondary_pct) {
                    (Some(p), Some(s)) => format!("5h: {}% · 7d: {}% · {} sessions", p, s, multi.codex_sessions),
                    (None, Some(s)) => format!("7d: {}% · {} sessions", s, multi.codex_sessions),
                    _ => format!("{} sessions (30d)", multi.codex_sessions),
                };
                ("~/.codex".to_string(), qp, note)
            } else if a.id == "hermes_pana" {
                ("Hermes / Omniroute".to_string(), a.usage_pct, format!("{} calls", a_reqs))
            } else if a_tok > 0 || a_reqs > 0 {
                ("Omniroute".to_string(), a.usage_pct, format!("{} req", a_reqs))
            } else {
                (
                    "Local Mac".to_string(),
                    a.usage_pct,
                    if a.running { "Running now".into() } else { "Configured".into() },
                )
            };
            per_agent_rows.push(AgentUsageRow {
                agent_id: a.id.clone(),
                name: a.name.clone(),
                source,
                tokens: a_tok,
                tokens_label: if a_tok > 0 { format_tokens_compact(a_tok) } else { "0 tok".into() },
                requests: a_reqs,
                cost_label: format!("${:.2}", a_cost),
                quota_pct: q_pct,
                quota_note: q_note,
                running: a.running,
            });
        }
    }
    per_agent_rows.sort_by(|a, b| b.tokens.cmp(&a.tokens).then_with(|| b.running.cmp(&a.running)));

    let src_str = if multi.sources_found.is_empty() {
        "local".to_string()
    } else {
        multi.sources_found.join(" + ")
    };
    {
        let mut u = hub.usage.lock().unwrap();
        u.live = true;
        u.quota_pct = total_pct;
        u.total_tokens_label = tok_label.clone();
        u.est_cost_label = cost_label.clone();
        u.active_agents_count = active_cnt;
        u.sessions_scanned = sessions + multi.codex_sessions;
        u.per_agent = per_agent_rows;
        u.source_note = format!(
            "{active_cnt} activos · fuentes reales: {src_str} · 0 llaves en aparato"
        );
    }

    if crate::link::session_is_up(link) {
        let mask_hex = format!("{ag_mask:04x}");
        let _ = crate::link::send_msg(app, link, "ag_mask", &[("m", &mask_hex)]);
        let pct_s = total_pct.to_string();
        let act_s = active_cnt.to_string();
        let _ = crate::link::send_msg(
            app,
            link,
            "usage_tot",
            &[
                ("p", &pct_s),
                ("tok", &tok_label),
                ("cost", &cost_label),
                ("act", &act_s),
            ],
        );
        for (idx, pct, at, ac, sh, stc) in slot_rows.iter().take(8) {
            let is = idx.to_string();
            let ps = pct.to_string();
            let shs = sh.to_string();
            let sts = stc.to_string();
            let _ = crate::link::send_msg(
                app,
                link,
                "usage_a",
                &[("i", &is), ("p", &ps), ("tok", at), ("cost", ac), ("sh", &shs), ("st", &sts)],
            );
        }
    }

    let snap = snapshot(hub);
    let _ = app.emit("agents", &snap);
    snap
}

pub fn start_watcher(
    app: AppHandle,
    hub: AgentsState,
    link: crate::link::LinkState,
    stopping: Arc<AtomicBool>,
) {
    std::thread::spawn(move || {
        // Initial scan shortly after startup.
        std::thread::sleep(Duration::from_secs(3));
        while !stopping.load(Ordering::SeqCst) {
            let _ = refresh_live_and_push(&app, &hub, &link);
            for _ in 0..30 {
                if stopping.load(Ordering::SeqCst) {
                    return;
                }
                std::thread::sleep(Duration::from_secs(1));
            }
        }
    });
}

/// Applies `@agent a=<id> s=<idle|busy|wait>` received from device or approval bridge.
pub fn update_agent_status(app: &AppHandle, hub: &AgentsHub, id_or_name: &str, status: &str) {
    let clean_status = match status {
        "busy" | "wait" | "idle" => status,
        _ => "idle",
    };
    let needle = id_or_name.to_lowercase();
    {
        let mut list = hub.agents.lock().unwrap();
        if let Some(a) = list
            .iter_mut()
            .find(|a| a.id == needle || a.name.to_lowercase() == needle)
        {
            a.status = clean_status.to_string();
        }
    }
    let _ = app.emit("agents", snapshot(hub));
}

/// Applies `@pet_state c=<0..100> a=<0..100> e=<0..100> o=<0..100>` from device.
pub fn apply_device_pet_state(app: &AppHandle, hub: &AgentsHub, c: u8, a: u8, e: u8, o: u8) {
    {
        let mut p = hub.pet.lock().unwrap();
        p.comida = c.min(100);
        p.animo = a.min(100);
        p.energia = e.min(100);
        p.orden = o.min(100);
        p.mood_note = "Sincronizado con el aparato".into();
        save_pet(&p);
    }
    let _ = app.emit("agents", snapshot(hub));
}

pub fn apply_pet_action_inner(pet: &mut PokePetState, action: &str) -> Result<(), String> {
    match action {
        "feed" => {
            pet.comida = pet.comida.saturating_add(15).min(100);
            pet.animo = pet.animo.saturating_add(4).min(100);
            pet.mood_note = "Comió bien · energía estable".into();
        }
        "pet" => {
            pet.animo = pet.animo.saturating_add(15).min(100);
            pet.mood_note = "Contento en el patio".into();
        }
        "ball" => {
            pet.animo = pet.animo.saturating_add(12).min(100);
            pet.energia = pet.energia.saturating_sub(6);
            pet.orden = pet.orden.saturating_sub(3);
            pet.mood_note = "Jugando en el patio".into();
        }
        "nap" => {
            pet.energia = pet.energia.saturating_add(20).min(100);
            pet.orden = pet.orden.saturating_add(8).min(100);
            pet.mood_note = "Descansó y recuperó energía".into();
        }
        _ => return Err("Acción PokePET desconocida.".into()),
    }
    Ok(())
}

#[tauri::command]
pub fn agents_get(st: State<'_, AgentsState>) -> AgentsSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn agents_refresh_live(
    app: AppHandle,
    st: State<'_, AgentsState>,
    link: State<'_, crate::link::LinkState>,
) -> AgentsSnapshot {
    refresh_live_and_push(&app, &st, &link)
}

#[tauri::command]
pub fn agents_select(
    app: AppHandle,
    st: State<'_, AgentsState>,
    agent_id: String,
) -> Result<AgentsSnapshot, String> {
    let exists = st.agents.lock().unwrap().iter().any(|a| a.id == agent_id);
    if !exists {
        return Err("Agente desconocido.".into());
    }
    *st.selected_id.lock().unwrap() = agent_id;
    let snap = snapshot(&st);
    let _ = app.emit("agents", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn agents_set_status(
    app: AppHandle,
    st: State<'_, AgentsState>,
    link: State<'_, crate::link::LinkState>,
    agent_id: String,
    status: String,
) -> Result<AgentsSnapshot, String> {
    if !matches!(status.as_str(), "idle" | "busy" | "wait") {
        return Err("Estado de agente inválido.".into());
    }
    {
        let mut list = st.agents.lock().unwrap();
        let Some(a) = list.iter_mut().find(|a| a.id == agent_id) else {
            return Err("Agente desconocido.".into());
        };
        a.status = status.clone();
    }
    if crate::link::session_is_up(&link) {
        let _ = crate::link::send_msg(&app, &link, "agent", &[("a", &agent_id), ("s", &status)]);
    }
    let snap = snapshot(&st);
    let _ = app.emit("agents", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn agents_set_usage(
    app: AppHandle,
    st: State<'_, AgentsState>,
    link: State<'_, crate::link::LinkState>,
    agent_id: String,
    pct: u8,
) -> Result<AgentsSnapshot, String> {
    let clamped = pct.min(100);
    {
        let mut list = st.agents.lock().unwrap();
        let Some(a) = list.iter_mut().find(|a| a.id == agent_id) else {
            return Err("Agente desconocido.".into());
        };
        a.usage_pct = clamped;
        a.usage_label = format!("{clamped} % cuota local");
        save_usage_overrides(&list);
    }
    if crate::link::session_is_up(&link) {
        let ps = clamped.to_string();
        let _ = crate::link::send_msg(&app, &link, "usage", &[("a", &agent_id), ("p", &ps)]);
    }
    let snap = snapshot(&st);
    let _ = app.emit("agents", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn pokepet_action(
    app: AppHandle,
    st: State<'_, AgentsState>,
    link: State<'_, crate::link::LinkState>,
    action: String,
) -> Result<AgentsSnapshot, String> {
    let (c, a, e, o) = {
        let mut pet = st.pet.lock().unwrap();
        apply_pet_action_inner(&mut pet, &action)?;
        save_pet(&pet);
        (pet.comida, pet.animo, pet.energia, pet.orden)
    };
    if crate::link::session_is_up(&link) {
        let (cs, as_, es, os) = (c.to_string(), a.to_string(), e.to_string(), o.to_string());
        let _ = crate::link::send_msg(
            &app,
            &link,
            "pet_state",
            &[("c", &cs), ("a", &as_), ("e", &es), ("o", &os)],
        );
    }
    let snap = snapshot(&st);
    let _ = app.emit("agents", &snap);
    Ok(snap)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roster_has_16_approved_agents_including_meta_muse() {
        let st = new_state();
        let snap = snapshot(&st);
        assert_eq!(snap.agents.len(), 16);
        assert_eq!(snap.agents[0].name, "Xiaozhi");
        assert_eq!(snap.agents[2].name, "Claude Code");
        assert_eq!(snap.agents[14].name, "Meta Muse");
        assert_eq!(snap.agents[15].name, "Tu mascota");
        assert!(!snap.agents.iter().any(|a| a.name.contains("Musa")));
    }

    #[test]
    fn pokepet_actions_clamp_bars_safely() {
        let mut pet = PokePetState {
            comida: 95,
            animo: 90,
            energia: 10,
            orden: 80,
            mood_note: String::new(),
        };
        apply_pet_action_inner(&mut pet, "feed").unwrap();
        assert_eq!(pet.comida, 100);
        apply_pet_action_inner(&mut pet, "ball").unwrap();
        assert_eq!(pet.energia, 4);
        apply_pet_action_inner(&mut pet, "nap").unwrap();
        assert_eq!(pet.energia, 24);
        assert!(apply_pet_action_inner(&mut pet, "invalid").is_err());
    }

    #[test]
    fn parses_live_agents_and_jsonl_usage_without_prompt_text() {
        let ps = "claude /usr/local/bin/claude\nOrca /Applications/Orca.app/Contents/MacOS/Orca\nai-buddy-hub /Applications/AI Buddy.app\n";
        let live = parse_running_agents_from_ps(ps);
        assert!(live.contains("claude_code"));
        assert!(live.contains("orca"));
        assert!(!live.contains("codex"));

        let line = r#"{"message":{"model":"claude-sonnet","usage":{"input_tokens":1200,"output_tokens":300,"cache_read_input_tokens":5000}}}"#;
        let (inp, out, cw, cr) = parse_jsonl_usage_line(line).unwrap();
        assert_eq!((inp, out, cw, cr), (1200, 300, 0, 5000));
        assert_eq!(format_tokens_compact(1_500_000), "1.5 M");

        let omni = "codex|100|500000|20000\nclaude|50|100000|5000\ngrok-cli|12|0|0\n";
        let parsed = parse_omniroute_usage_rows(omni);
        assert_eq!(parsed.get("codex"), Some(&(520_000, 100)));
        assert_eq!(parsed.get("claude_code"), Some(&(105_000, 50)));
        assert_eq!(parsed.get("grok_bot"), Some(&(0, 12)));
    }

    #[test]
    fn parses_codex_token_count_and_rate_limits() {
        let line = r#"{"type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"total_tokens":24237}},"rate_limits":{"primary":{"used_percent":4.0},"secondary":{"used_percent":32.0}}}}"#;
        let parsed = parse_codex_token_count_line(line).expect("should parse codex token_count");
        assert_eq!(parsed, (24237, Some(4), Some(32)));
        assert!(parse_codex_token_count_line(r#"{"type":"other"}"#).is_none());
    }

    #[test]
    fn codex_usage_cache_skips_unchanged_and_reads_only_appended_bytes() {
        use std::io::Write;
        let uniq = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).unwrap().as_nanos();
        let dir = std::env::temp_dir().join(format!("ab_codex_cache_test_{}", uniq));
        fs::create_dir_all(&dir).unwrap();
        let file = dir.join("session1.jsonl");
        let line1 = r#"{"type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"total_tokens":1000}},"rate_limits":{"primary":{"used_percent":5.0},"secondary":{"used_percent":10.0}}}}"#.to_string() + "\n";
        fs::write(&file, &line1).unwrap();
        let mut cache = CodexUsageCache::default();
        let cutoff = SystemTime::UNIX_EPOCH;
        let (tok, _cost, sess, prim, sec, bread1) = scan_codex_dir_with_cache(&mut cache, &dir, cutoff);
        assert_eq!((tok, sess, prim, sec), (1000, 1, Some(5), Some(10)));
        assert_eq!(bread1, line1.len() as u64);
        let (tok2, _cost2, sess2, prim2, sec2, bread2) = scan_codex_dir_with_cache(&mut cache, &dir, cutoff);
        assert_eq!((tok2, sess2, prim2, sec2), (1000, 1, Some(5), Some(10)));
        assert_eq!(bread2, 0);
        let line2 = r#"{"type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"total_tokens":2500}},"rate_limits":{"primary":{"used_percent":12.0},"secondary":{"used_percent":20.0}}}}"#.to_string() + "\n";
        {
            let mut f = fs::OpenOptions::new().append(true).open(&file).unwrap();
            f.write_all(line2.as_bytes()).unwrap();
            f.flush().unwrap();
        }
        let (tok3, _cost3, sess3, prim3, sec3, bread3) = scan_codex_dir_with_cache(&mut cache, &dir, cutoff);
        assert_eq!((tok3, sess3, prim3, sec3), (2500, 1, Some(12), Some(20)));
        assert_eq!(bread3, line2.len() as u64);
        let line3 = r#"{"type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"total_tokens":500}},"rate_limits":{"primary":{"used_percent":1.0},"secondary":{"used_percent":2.0}}}}"#.to_string() + "\n";
        fs::write(&file, &line3).unwrap();
        let (tok4, _cost4, sess4, prim4, sec4, bread4) = scan_codex_dir_with_cache(&mut cache, &dir, cutoff);
        assert_eq!((tok4, sess4, prim4, sec4), (500, 1, Some(1), Some(2)));
        assert_eq!(bread4, line3.len() as u64);
        let _ = fs::remove_dir_all(&dir);
    }
}
