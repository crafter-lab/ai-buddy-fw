//! 16-Agent Fleet, Patio, PokePET and Local Usage (#76, #77, #86 · 0.6.0).
//! Platform-free shared Rust core with 100% original MIT procedural sprite metadata
//! (never Pokemon, never external proprietary sprites) plus optional user overlay at `~/.aibuddy/sprites.json`.
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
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

#[derive(Clone, Debug, Serialize)]
pub struct AgentsSnapshot {
    pub agents: Vec<AgentEntry>,
    pub pet: PokePetState,
    pub selected_agent_id: String,
    pub custom_sprites_loaded: bool,
    pub custom_sprites: HashMap<String, Vec<String>>,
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
    })
}

pub fn snapshot(hub: &AgentsHub) -> AgentsSnapshot {
    let agents = hub.agents.lock().unwrap().clone();
    let pet = hub.pet.lock().unwrap().clone();
    let selected_agent_id = hub.selected_id.lock().unwrap().clone();
    let custom_sprites = hub.custom_sprites.lock().unwrap().clone();
    AgentsSnapshot {
        custom_sprites_loaded: !custom_sprites.is_empty(),
        agents,
        pet,
        selected_agent_id,
        custom_sprites,
    }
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
}
