//! 16-Agent Fleet, Patio, PokePET and Local Usage (#76, #77, #86 · 0.6.0).
//! Platform-free shared Rust core with 100% original MIT procedural sprite metadata
//! (never Pokemon, never external proprietary sprites) plus optional user overlay at `~/.aibuddy/sprites.json`.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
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
pub struct UsageSummary {
    pub live: bool,
    pub quota_pct: u8,
    pub total_tokens_label: String,
    pub est_cost_label: String,
    pub active_agents_count: usize,
    pub sessions_scanned: usize,
    pub source_note: String,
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
            source_note: "Listo para escanear procesos y uso local (~/.claude)".into(),
        }
    }
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentsSnapshot {
    pub agents: Vec<AgentEntry>,
    pub pet: PokePetState,
    pub selected_agent_id: String,
    pub custom_sprites_loaded: bool,
    pub custom_sprites: HashMap<String, Vec<String>>,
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
    custom_sprites: Mutex<HashMap<String, Vec<String>>>,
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

/// Loads optional local user sprite overlay (`~/.aibuddy/sprites.json`, map of agent_id -> 12 rows of 12-char pixel strings).
fn load_custom_sprites() -> HashMap<String, Vec<String>> {
    fs::read_to_string(custom_sprites_path())
        .ok()
        .and_then(|s| serde_json::from_str::<HashMap<String, Vec<String>>>(&s).ok())
        .unwrap_or_default()
}

pub fn new_state() -> AgentsState {
    let usage_map = load_usage_overrides();
    let agents: Vec<AgentEntry> = DEFAULT_ROSTER
        .iter()
        .map(|(id, name, role, accent, def_pct)| {
            let pct = usage_map.get(*id).copied().unwrap_or(*def_pct).min(100);
            AgentEntry {
                id: (*id).to_string(),
                name: (*name).to_string(),
                role: (*role).to_string(),
                status: if *id == "claude_code" || *id == "antigravity" {
                    "busy".into()
                } else {
                    "idle".into()
                },
                usage_pct: pct,
                usage_label: format!("{pct} % cuota local"),
                sprite_key: (*id).to_string(),
                accent: (*accent).to_string(),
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
        if low.contains("/claude") || low.starts_with("claude") || low.contains("claude-code") {
            found.insert("claude_code".into());
        }
        if low.contains("orca.app") || low.contains("/orca ") || low.starts_with("orca") {
            found.insert("orca".into());
        }
        if low.contains("antigravity") {
            found.insert("antigravity".into());
        }
        if low.contains("/codex") || low.starts_with("codex") {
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
        if low.contains("hermes") {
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

/// Refreshes live running agents + real local `~/.claude` usage and pushes compact summaries
/// (`@usage_tot`, `@usage_a`) to the AI Buddy (0 keys/tokens on device).
pub fn refresh_live_and_push(
    app: &AppHandle,
    hub: &AgentsHub,
    link: &crate::link::LinkState,
) -> AgentsSnapshot {
    let running = detect_live_agent_ids();
    let (tok, cost, sessions) = scan_local_claude_usage();
    let active_cnt = running.len();
    // Monthly quota reference: $50 est. or 25M tokens (clamped 0..100).
    let claude_pct = ((cost / 50.0) * 100.0).round().clamp(0.0, 100.0) as u8;
    let tok_label = format_tokens_compact(tok);
    let cost_label = format!("${:.2}", cost);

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
    let mut slot_rows: Vec<(usize, u8, String, String, u8, u8)> = Vec::new();
    {
        let mut list = hub.agents.lock().unwrap();
        for a in list.iter_mut() {
            if a.status != "wait" {
                a.status = if running.contains(&a.id) {
                    "busy".into()
                } else {
                    "idle".into()
                };
            }
            if a.id == "claude_code" && sessions > 0 {
                a.usage_pct = claude_pct;
                a.usage_label = format!("{tok_label} · {cost_label}");
            } else if running.contains(&a.id) {
                a.usage_label = "activo en este Mac".into();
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
                let (at, ac) = if *id == "claude_code" && sessions > 0 {
                    (tok_label.clone(), cost_label.clone())
                } else if st_code == 1 {
                    ("activo".into(), "Mac".into())
                } else {
                    ("-".into(), "local".into())
                };
                slot_rows.push((idx, a.usage_pct, at, ac, share, st_code));
            }
        }
    }
    {
        let mut u = hub.usage.lock().unwrap();
        u.live = true;
        u.quota_pct = claude_pct;
        u.total_tokens_label = tok_label.clone();
        u.est_cost_label = cost_label.clone();
        u.active_agents_count = active_cnt;
        u.sessions_scanned = sessions;
        u.source_note = format!(
            "{active_cnt} agentes activos · {sessions} sesiones Claude (30 d) · 0 llaves en aparato"
        );
    }

    if crate::link::session_is_up(link) {
        let pct_s = claude_pct.to_string();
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
        for (idx, pct, at, ac, sh, stc) in slot_rows.iter().take(5) {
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
    }
}
