mod agent_router;
mod agents;
mod ai_envs;
mod approve;
mod context;
mod control;
mod device_cfg;
mod escuchar_rust;
mod fw_updater;
mod games_bridge;
mod hub;
mod island;
mod lan;
mod laser;
mod link;
mod mac_controls;
mod mcp_apps;
mod notify;
mod patio_092;
mod patio_093;
mod patio_bridge;
mod platform;
mod pointer;
mod qr_pair;
mod sim;
mod store;
mod tailscale;
mod tunnel_apps;
mod voice_gw;

use hub::{HubRegistry, ModuleStatus};
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use tauri::menu::{Menu, MenuItem, PredefinedMenuItem};
use tauri::tray::TrayIconBuilder;
use tauri::{AppHandle, Emitter, Manager, State};

#[cfg(desktop)]
use tauri_plugin_autostart::{MacosLauncher, ManagerExt};

struct HubState {
    bridge_root: PathBuf,
    logs_dir: PathBuf,
    sessions_dir: PathBuf,
    registry: HubRegistry,
    bridge_child: Arc<Mutex<Option<Child>>>,
    ble_child: Arc<Mutex<Option<Child>>>,
    ble_status: Arc<Mutex<String>>,
    vibrancy_enabled: Arc<AtomicBool>,
    stopping: Arc<AtomicBool>,
}

#[derive(Debug, Serialize)]
struct SessionView {
    session_id: String,
    title: String,
    started_at: String,
    duration_sec: f64,
    status: String,
    fw: String,
    puntos_clave: Vec<String>,
    decisiones: Vec<String>,
    tareas_count: usize,
    metodo: String,
    has_notion_payload: bool,
    dir: String,
}

#[derive(Debug, Serialize)]
struct HubSnapshot {
    app_version: String,
    platform_os: String,
    vibrancy_enabled: bool,
    bridge_ok: bool,
    bridge_version: String,
    endpoints: Vec<String>,
    last_seen_device: String,
    ble_running: bool,
    ble_status: String,
    autostart_enabled: bool,
    notion_approved: bool,
    modules: Vec<ModuleStatus>,
    sessions: Vec<SessionView>,
}

#[derive(Debug, Deserialize)]
struct HealthResp {
    ok: bool,
    version: Option<String>,
}

fn default_bridge_root() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join("build").join("escuchar-bridge")
}

fn python_bin(root: &Path) -> PathBuf {
    #[cfg(target_os = "windows")]
    let cand = root.join("venv").join("Scripts").join("python.exe");
    #[cfg(not(target_os = "windows"))]
    let cand = root.join("venv").join("bin").join("python");
    if cand.exists() {
        cand
    } else {
        PathBuf::from("python3")
    }
}

fn append_app_log(logs_dir: &Path, msg: &str) {
    let _ = fs::create_dir_all(logs_dir);
    let ts = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    if let Ok(mut f) = OpenOptions::new()
        .create(true)
        .append(true)
        .open(logs_dir.join("desktop-app.log"))
    {
        let _ = writeln!(f, "[{ts}] {msg}");
    }
}

fn spawn_bridge_supervisor(
    root: PathBuf,
    logs_dir: PathBuf,
    slot: Arc<Mutex<Option<Child>>>,
    stopping: Arc<AtomicBool>,
) {
    std::thread::spawn(move || {
        let _ = fs::create_dir_all(&logs_dir);
        let py = python_bin(&root);
        let script = root.join("bridge.py");
        while !stopping.load(Ordering::SeqCst) {
            if !script.exists() {
                append_app_log(&logs_dir, "bridge.py no encontrado; reintentando en 5 s");
                std::thread::sleep(Duration::from_secs(5));
                continue;
            }
            let out_f = OpenOptions::new()
                .create(true)
                .append(true)
                .open(logs_dir.join("hub-bridge.out.log"));
            let err_f = OpenOptions::new()
                .create(true)
                .append(true)
                .open(logs_dir.join("hub-bridge.err.log"));

            let mut cmd = Command::new(&py);
            cmd.arg("-u")
                .arg(&script)
                .current_dir(&root)
                .env("PYTHONUNBUFFERED", "1")
                .env("PATH", "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin");
            if let Ok(f) = out_f {
                cmd.stdout(Stdio::from(f));
            }
            if let Ok(f) = err_f {
                cmd.stderr(Stdio::from(f));
            }

            match cmd.spawn() {
                Ok(child) => {
                    let pid = child.id();
                    append_app_log(&logs_dir, &format!("sidecar bridge.py iniciado pid={pid}"));
                    if let Ok(mut guard) = slot.lock() {
                        *guard = Some(child);
                    }
                    loop {
                        if stopping.load(Ordering::SeqCst) {
                            if let Ok(mut guard) = slot.lock() {
                                if let Some(ref mut c) = *guard {
                                    let _ = c.kill();
                                    let _ = c.wait();
                                }
                                *guard = None;
                            }
                            return;
                        }
                        let exited = {
                            if let Ok(mut guard) = slot.lock() {
                                if let Some(ref mut c) = *guard {
                                    match c.try_wait() {
                                        Ok(Some(st)) => {
                                            append_app_log(
                                                &logs_dir,
                                                &format!("sidecar bridge.py salió ({st}); reiniciando en 2 s"),
                                            );
                                            *guard = None;
                                            true
                                        }
                                        Ok(None) => false,
                                        Err(_) => {
                                            *guard = None;
                                            true
                                        }
                                    }
                                } else {
                                    true
                                }
                            } else {
                                false
                            }
                        };
                        if exited {
                            break;
                        }
                        std::thread::sleep(Duration::from_millis(700));
                    }
                }
                Err(e) => {
                    append_app_log(&logs_dir, &format!("error lanzando bridge.py: {e}"));
                }
            }
            if !stopping.load(Ordering::SeqCst) {
                std::thread::sleep(Duration::from_secs(2));
            }
        }
    });
}

fn check_health() -> (bool, String) {
    let agent = ureq::AgentBuilder::new()
        .timeout(Duration::from_secs(2))
        .build();
    match agent.get("http://127.0.0.1:7420/v1/health").call() {
        Ok(resp) if resp.status() == 200 => match resp.into_json::<HealthResp>() {
            Ok(h) => (h.ok, h.version.unwrap_or_else(|| "-".into())),
            Err(_) => (false, "-".into()),
        },
        _ => (false, "-".into()),
    }
}

fn read_endpoints(logs_dir: &Path) -> Vec<String> {
    if let Ok(raw) = fs::read_to_string(logs_dir.join("listen.json")) {
        if let Ok(v) = serde_json::from_str::<Value>(&raw) {
            if let Some(arr) = v.get("bind").and_then(|x| x.as_array()) {
                let out: Vec<String> = arr
                    .iter()
                    .filter_map(|x| x.as_str().map(|s| s.to_string()))
                    .collect();
                if !out.is_empty() {
                    return out;
                }
            }
        }
    }
    vec!["127.0.0.1:7420".into()]
}

fn read_last_seen_device(logs_dir: &Path) -> String {
    if let Ok(raw) = fs::read_to_string(logs_dir.join("bridge.log")) {
        for line in raw.lines().rev() {
            if line.contains("ok ip=") && !line.contains("ip=127.0.0.1") {
                if let Some(tok) = line.split_whitespace().find(|t| t.starts_with("ip=")) {
                    let ip = tok.trim_start_matches("ip=");
                    return format!("LAN {ip}");
                }
            }
        }
    }
    "Sin actividad LAN reciente".into()
}

fn read_sessions(sessions_dir: &Path) -> Vec<SessionView> {
    let mut out = Vec::new();
    let Ok(entries) = fs::read_dir(sessions_dir) else {
        return out;
    };
    for ent in entries.flatten() {
        let dir = ent.path();
        if !dir.is_dir() {
            continue;
        }
        let Ok(mraw) = fs::read_to_string(dir.join("meta.json")) else {
            continue;
        };
        let Ok(meta) = serde_json::from_str::<Value>(&mraw) else {
            continue;
        };
        let sid = meta
            .get("session_id")
            .and_then(|v| v.as_str())
            .unwrap_or_default()
            .to_string();
        if sid.is_empty() {
            continue;
        }
        let sum: Option<Value> = fs::read_to_string(dir.join("resumen.json"))
            .ok()
            .and_then(|s| serde_json::from_str(&s).ok());
        let title = sum
            .as_ref()
            .and_then(|s| s.get("title").and_then(|v| v.as_str()))
            .or_else(|| meta.get("title").and_then(|v| v.as_str()))
            .unwrap_or(&sid)
            .to_string();
        let puntos_clave = sum
            .as_ref()
            .and_then(|s| s.get("puntos_clave").and_then(|v| v.as_array()))
            .map(|a| {
                a.iter()
                    .filter_map(|x| x.as_str().map(|s| s.to_string()))
                    .take(4)
                    .collect()
            })
            .unwrap_or_default();
        let decisiones = sum
            .as_ref()
            .and_then(|s| s.get("decisiones").and_then(|v| v.as_array()))
            .map(|a| {
                a.iter()
                    .filter_map(|x| x.as_str().map(|s| s.to_string()))
                    .take(3)
                    .collect()
            })
            .unwrap_or_default();
        let tareas_count = sum
            .as_ref()
            .and_then(|s| s.get("tareas").and_then(|v| v.as_array()))
            .map(|a| a.len())
            .unwrap_or(0);
        let metodo = sum
            .as_ref()
            .and_then(|s| s.get("metodo").and_then(|v| v.as_str()))
            .unwrap_or("-")
            .to_string();

        out.push(SessionView {
            session_id: sid,
            title,
            started_at: meta
                .get("started_at")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .into(),
            duration_sec: meta
                .get("duration_sec")
                .and_then(|v| v.as_f64())
                .unwrap_or(0.0),
            status: meta
                .get("status")
                .and_then(|v| v.as_str())
                .unwrap_or("ingesting")
                .into(),
            fw: meta.get("fw").and_then(|v| v.as_str()).unwrap_or("").into(),
            puntos_clave,
            decisiones,
            tareas_count,
            metodo,
            has_notion_payload: dir.join("notion-payload.json").exists(),
            dir: dir.to_string_lossy().to_string(),
        });
    }
    out.sort_by(|a, b| b.session_id.cmp(&a.session_id));
    out.truncate(6);
    out
}

#[tauri::command]
fn hub_snapshot(app: AppHandle, state: State<'_, HubState>) -> HubSnapshot {
    let (bridge_ok, bridge_version) = check_health();
    let endpoints = read_endpoints(&state.logs_dir);
    let last_seen_device = read_last_seen_device(&state.logs_dir);
    let sessions = read_sessions(&state.sessions_dir);
    let ble_running = state
        .ble_child
        .lock()
        .ok()
        .map(|mut g| {
            if let Some(ref mut c) = *g {
                match c.try_wait() {
                    Ok(None) => true,
                    _ => {
                        *g = None;
                        false
                    }
                }
            } else {
                false
            }
        })
        .unwrap_or(false);
    let ble_status = state
        .ble_status
        .lock()
        .map(|s| s.clone())
        .unwrap_or_default();

    #[cfg(desktop)]
    let autostart_enabled = app.autolaunch().is_enabled().unwrap_or(false);
    #[cfg(not(desktop))]
    let autostart_enabled = false;

    HubSnapshot {
        app_version: env!("CARGO_PKG_VERSION").into(),
        platform_os: platform::os_name().into(),
        vibrancy_enabled: state.vibrancy_enabled.load(Ordering::SeqCst),
        bridge_ok,
        bridge_version,
        endpoints,
        last_seen_device,
        ble_running,
        ble_status,
        autostart_enabled,
        notion_approved: false, // Siempre deshabilitado (dry-run) hasta el sí explícito de Ignacio
        modules: {
            // 1.4.8: the Beeper module reports its real state (live / reachable / offline) instead of a static entry.
            let mut mods = state.registry.statuses();
            if let Some(tun) = app.try_state::<tunnel_apps::TunnelAppsState>() {
                let token_saved = tunnel_apps::beeper_token_saved_public();
                let listening = tunnel_apps::beeper_port_listening_public();
                let live = tunnel_apps::beeper_live_now(&tun);
                let (st, summary) = tunnel_apps::beeper_hub_state(token_saved, listening, live);
                for m in mods.iter_mut().filter(|m| m.id == "beeper") {
                    m.state = st.into();
                    m.summary = summary.clone();
                    m.metrics = serde_json::json!({ "token_saved": token_saved, "port_listening": listening, "live": live });
                }
            }
            mods
        },
        sessions,
    }
}

#[tauri::command]
fn restart_bridge(state: State<'_, HubState>) -> Result<String, String> {
    if let Ok(mut g) = state.bridge_child.lock() {
        if let Some(ref mut c) = *g {
            let _ = c.kill();
        }
    }
    Ok("Reiniciando puente…".into())
}

#[tauri::command]
fn start_ble_client(state: State<'_, HubState>) -> Result<String, String> {
    if let Ok(mut g) = state.ble_child.lock() {
        if let Some(ref mut c) = *g {
            if matches!(c.try_wait(), Ok(None)) {
                return Ok("Cliente BLE ya está corriendo".into());
            }
            *g = None;
        }
        let py = python_bin(&state.bridge_root);
        let script = state.bridge_root.join("ble_client.py");
        if !script.exists() {
            return Err("ble_client.py no encontrado en ~/build/escuchar-bridge".into());
        }
        let log_f = OpenOptions::new()
            .create(true)
            .append(true)
            .open(state.logs_dir.join("hub-ble.log"))
            .map_err(|e| e.to_string())?;
        let log_e = log_f.try_clone().map_err(|e| e.to_string())?;
        let child = Command::new(&py)
            .args([
                "-u",
                &script.to_string_lossy(),
                "--bridge-url",
                "http://127.0.0.1:7420",
                "--timeout",
                "15",
            ])
            .current_dir(&state.bridge_root)
            .env("PYTHONUNBUFFERED", "1")
            .stdout(Stdio::from(log_f))
            .stderr(Stdio::from(log_e))
            .spawn()
            .map_err(|e| format!("no se pudo iniciar ble_client.py: {e}"))?;
        append_app_log(&state.logs_dir, &format!("ble_client.py iniciado pid={}", child.id()));
        *g = Some(child);
    }
    if let Ok(mut st) = state.ble_status.lock() {
        *st = "Escaneando AI Buddy por BLE… escribe el PIN de 6 dígitos en el diálogo del sistema.".into();
    }
    Ok("BLE iniciado".into())
}

#[tauri::command]
fn stop_ble_client(state: State<'_, HubState>) -> Result<String, String> {
    if let Ok(mut g) = state.ble_child.lock() {
        if let Some(ref mut c) = *g {
            let _ = c.kill();
            let _ = c.wait();
        }
        *g = None;
    }
    if let Ok(mut st) = state.ble_status.lock() {
        *st = "BLE detenido".into();
    }
    Ok("BLE detenido".into())
}

#[tauri::command]
fn set_autostart(app: AppHandle, enable: bool) -> Result<bool, String> {
    #[cfg(desktop)]
    {
        let mgr = app.autolaunch();
        if enable {
            mgr.enable().map_err(|e| e.to_string())?;
        } else {
            mgr.disable().map_err(|e| e.to_string())?;
        }
        return mgr.is_enabled().map_err(|e| e.to_string());
    }
    #[cfg(not(desktop))]
    {
        let _ = (app, enable);
        Ok(false)
    }
}

#[tauri::command]
fn notion_dry_run_preview(state: State<'_, HubState>, session_id: String) -> Result<Value, String> {
    if !session_id.starts_with("esc-") || session_id.contains('/') || session_id.contains("..") {
        return Err("session_id inválido".into());
    }
    let p = state.sessions_dir.join(&session_id).join("notion-payload.json");
    let raw = fs::read_to_string(&p).map_err(|_| "Aún no existe notion-payload.json (dry-run)".to_string())?;
    serde_json::from_str(&raw).map_err(|e| e.to_string())
}

#[tauri::command]
fn open_logs_dir(state: State<'_, HubState>) -> Result<(), String> {
    #[cfg(target_os = "macos")]
    {
        Command::new("open").arg(&state.logs_dir).spawn().map_err(|e| e.to_string())?;
    }
    #[cfg(target_os = "windows")]
    {
        Command::new("explorer").arg(&state.logs_dir).spawn().map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    let bridge_root = default_bridge_root();
    let logs_dir = bridge_root.join("logs");
    let sessions_dir = bridge_root.join("data").join("sessions");
    let bridge_child = Arc::new(Mutex::new(None));
    let ble_child = Arc::new(Mutex::new(None));
    let vibrancy_enabled = Arc::new(AtomicBool::new(false));
    let vibrancy_for_setup = Arc::clone(&vibrancy_enabled);
    let stopping = Arc::new(AtomicBool::new(false));

    spawn_bridge_supervisor(
        bridge_root.clone(),
        logs_dir.clone(),
        Arc::clone(&bridge_child),
        Arc::clone(&stopping),
    );

    let sessions_for_rust = sessions_dir.clone();
    let state = HubState {
        bridge_root,
        logs_dir,
        sessions_dir,
        registry: HubRegistry::default_hub(),
        bridge_child: Arc::clone(&bridge_child),
        ble_child: Arc::clone(&ble_child),
        ble_status: Arc::new(Mutex::new("Listo para emparejar".into())),
        vibrancy_enabled,
        stopping: Arc::clone(&stopping),
    };

    let link_state = link::new_state(Arc::clone(&stopping));
    let link_for_setup = Arc::clone(&link_state);
    let approve_state = approve::new_state();
    let approve_for_setup = Arc::clone(&approve_state);
    let control_state = control::new_state();
    let mac_controls_state = mac_controls::new_state();
    let agents_state = agents::new_state();
    let agent_router_state = agent_router::new_state();
    let agent_router_for_setup = Arc::clone(&agent_router_state);
    let device_cfg_state = device_cfg::new_state();
    let pointer_state = pointer::new_state();
    let context_state = context::new_state();
    let context_for_setup = Arc::clone(&context_state);
    let agents_for_setup = Arc::clone(&agents_state);
    let island_state = island::new_state();
    let island_for_setup = Arc::clone(&island_state);
    let laser_state = laser::new_state();
    let ai_envs_state = ai_envs::new_state();
    let escuchar_rust_state = escuchar_rust::new_state(sessions_for_rust);
    let escuchar_rust_for_setup = Arc::clone(&escuchar_rust_state);
    let tunnel_apps_state = tunnel_apps::new_state();
    let mcp_apps_state = mcp_apps::new_state();
    let store_state = store::new_state();
    let games_bridge_state = games_bridge::new_state();
    let games_for_setup = Arc::clone(&games_bridge_state);
    let notify_state = notify::new_state();
    let patio_bridge_state = patio_bridge::new_state();
    let patio_bridge_for_setup = Arc::clone(&patio_bridge_state);
    let agents_for_patio = Arc::clone(&agents_state);
    let router_for_patio = Arc::clone(&agent_router_state);
    let stopping_for_setup = Arc::clone(&stopping);

    let mut builder = tauri::Builder::default()
        .plugin(tauri_plugin_blec::init())
        .plugin(tauri_plugin_notification::init())
        .manage(state)
        .manage(link_state)
        .manage(approve_state)
        .manage(control_state)
        .manage(mac_controls_state)
        .manage(agents_state)
        .manage(agent_router_state)
        .manage(device_cfg_state)
        .manage(pointer_state)
        .manage(context_state)
        .manage(island_state)
        .manage(laser_state)
        .manage(ai_envs_state)
        .manage(escuchar_rust_state)
        .manage(tunnel_apps_state)
        .manage(mcp_apps_state)
        .manage(store_state)
        .manage(games_bridge_state)
        .manage(notify_state)
        .manage(patio_bridge_state)
        .invoke_handler(tauri::generate_handler![
            hub_snapshot,
            restart_bridge,
            start_ble_client,
            stop_ble_client,
            set_autostart,
            notion_dry_run_preview,
            open_logs_dir,
            link::link_status,
            link::link_set_mode,
            link::sim_answer,
            link::sim_set_battery,
            link::sim_toggle_drop,
            link::sim_dial,
            link::sim_set_mute,
            link::lan_status,
            link::lan_set_enabled,
            link::link_connect_sim,
            link::link_connect_ble,
            link::link_reconnect_now,
            link::link_disconnect,
            link::link_pair,
            link::link_hello,
            link::link_unpair,
            link::link_send_remote,
            approve::approve_status,
            approve::approve_send_test,
            approve::approve_cancel,
            approve::approve_install_hook,
            approve::approve_uninstall_hook,
            control::control_targets,
            control::control_select_target,
            mac_controls::mac_controls_get,
            mac_controls::mac_controls_set_brightness,
            mac_controls::mac_controls_set_volume,
            mac_controls::mac_controls_set_muted,
            mac_controls::mac_controls_media,
            mac_controls::mac_controls_set_prefs,
            mac_controls::mac_controls_activate_app,
            agents::agents_get,
            agents::agents_refresh_live,
            agents::agents_select,
            agents::agents_set_status,
            agents::agents_set_usage,
            agents::pokepet_action,
            device_cfg::device_cfg_get,
            device_cfg::device_cfg_update,
            pointer::pointer_get,
            pointer::pointer_set,
            pointer::pointer_reset,
            pointer::pointer_open_accessibility,
            context::context_get,
            context::context_set_enabled,
            context::context_save_rules,
            island::island_get,
            island::island_set_enabled,
            island::island_set_expanded,
            island::island_open_main,
            tailscale::tailscale_status,
            tailscale::tailscale_push_device,
            ai_envs::ai_envs_get,
            ai_envs::ai_envs_check,
            escuchar_rust::escuchar_rust_status,
            tunnel_apps::tunnel_apps_get,
            tunnel_apps::tunnel_terminal_run,
            tunnel_apps::tunnel_reader_load,
            tunnel_apps::tunnel_chat_queue_draft,
            tunnel_apps::tunnel_beeper_configure,
            tunnel_apps::tunnel_beeper_set_readonly,
            tunnel_apps::tunnel_beeper_sync,
            tunnel_apps::tunnel_beeper_open_chat,
            tunnel_apps::tunnel_ha_configure,
            tunnel_apps::tunnel_home_add_action,
            tunnel_apps::tunnel_home_remove_action,
            tunnel_apps::tunnel_home_list_shortcuts,
            tunnel_apps::tunnel_home_toggle,
            agent_router::agent_router_snapshot,
            agent_router::agent_router_set_route,
            agent_router::agent_router_set_active_voice,
            agent_router::agent_router_search_beeper,
            agent_router::agent_router_send_message,
            agent_router::agent_router_clear_history,
            agent_router::agent_router_probe_backend,
            mcp_apps::mcp_apps_get,
            mcp_apps::mcp_sync_live,
            mcp_apps::mcp_connector_toggle,
            mcp_apps::escuchar_dict_add,
            mcp_apps::escuchar_dict_remove,
            store::store_list,
            store::store_toggle_install,
            fw_updater::fw_updater_status,
            fw_updater::fw_updater_preflight,
            patio_bridge::patio_bridge_ota_status,
            patio_bridge::patio_bridge_ota_stage,
            patio_bridge::patio_bridge_ota_auto_detect,
            patio_bridge::patio_bridge_ota_clear,
            games_bridge::games_bridge_status,
            games_bridge::games_bridge_set_enabled,
            qr_pair::qr_validate_payload,
            notify::notify_prefs_get,
            notify::notify_prefs_set,
            notify::notify_test,
            patio_bridge::patio_bridge_status,
            patio_bridge::patio_bridge_set_config,
            patio_bridge::patio_bridge_rotate_token,
            patio_bridge::patio_bridge_provision_serial,
            patio_bridge::patio_bridge_serial_status,
            patio_bridge::patio_bridge_dms_get,
            patio_bridge::patio_bridge_dm_send,
            patio_bridge::patio_bridge_dm_mark_read,
            patio_bridge::patio_bridge_agents_status,
            patio_bridge::patio_bridge_dm_retry,
            patio_bridge::patio_bridge_dm_clear,
            patio_bridge::patio_bridge_approvals_status,
            patio_bridge::patio_bridge_approvals_create_test,
            patio_bridge::patio_bridge_approvals_cancel,
            patio_bridge::patio_bridge_mcp_test,
            patio_bridge::patio_open_window
        ]);

    #[cfg(desktop)]
    {
        builder = builder.plugin(tauri_plugin_autostart::init(
            MacosLauncher::LaunchAgent,
            None,
        ));
    }

    let app = builder
        .setup(move |app| {
            if let Some(w) = app.get_webview_window("main") {
                let vib = platform::apply_window_style(&w);
                vibrancy_for_setup.store(vib, Ordering::SeqCst);
            }
            link::start_supervisor(app.handle().clone(), Arc::clone(&link_for_setup), Arc::clone(&stopping_for_setup));
            context::start_observer(
                app.handle().clone(),
                Arc::clone(&context_for_setup),
                Arc::clone(&link_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            approve::start_server(
                app.handle().clone(),
                Arc::clone(&link_for_setup),
                Arc::clone(&approve_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            escuchar_rust::start_server(
                Arc::clone(&escuchar_rust_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            games_bridge::start_listener(
                Arc::clone(&games_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            agents::start_watcher(
                app.handle().clone(),
                Arc::clone(&agents_for_setup),
                Arc::clone(&link_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            patio_bridge::start_server(
                app.handle().clone(),
                Arc::clone(&patio_bridge_for_setup),
                Arc::clone(&agents_for_patio),
                Arc::clone(&router_for_patio),
                Arc::clone(&stopping_for_setup),
            );
            voice_gw::start_server(
                app.handle().clone(),
                Arc::clone(&agent_router_for_setup),
                Arc::clone(&link_for_setup),
                Arc::clone(&stopping_for_setup),
            );
            if island_for_setup.enabled.load(Ordering::SeqCst) {
                island::ensure_window(app.handle(), true);
            }
            laser::ensure_window(app.handle());
            // 1.4.8: read-only Beeper auto-sync (never sends messages).
            tunnel_apps::start_beeper_autosync(
                app.handle().clone(),
                app.state::<tunnel_apps::TunnelAppsState>().inner().clone(),
                Arc::clone(&link_for_setup),
            );
            #[cfg(desktop)]
            {
                // Activa Login Item de forma segura al iniciar (si falla en dev, no bloquea la app).
                let _ = app.autolaunch().enable();

                let status_i = MenuItem::with_id(app, "status_hdr", "AI Buddy · En espera", false, None::<&str>)?;
                let sep1 = PredefinedMenuItem::separator(app)?;
                let show_i = MenuItem::with_id(app, "show", "Abrir AI Buddy", true, None::<&str>)?;
                let remote_i = MenuItem::with_id(app, "remote", "Control remoto", true, None::<&str>)?;
                let agents_i = MenuItem::with_id(app, "agents", "Agentes y Patio", true, None::<&str>)?;
                let approvals_i = MenuItem::with_id(app, "approvals", "Aprobaciones (solo físico)", true, None::<&str>)?;
                let island_i = MenuItem::with_id(app, "toggle_island", "Mostrar / Ocultar Isla superior", true, None::<&str>)?;
                let sep2 = PredefinedMenuItem::separator(app)?;
                let quit_i = MenuItem::with_id(app, "quit", "Salir", true, None::<&str>)?;
                let menu = Menu::with_items(
                    app,
                    &[&status_i, &sep1, &show_i, &remote_i, &agents_i, &approvals_i, &island_i, &sep2, &quit_i],
                )?;
                let _tray = TrayIconBuilder::with_id("main-tray")
                    .icon(app.default_window_icon().cloned().unwrap())
                    .menu(&menu)
                    .tooltip("AI Buddy")
                    .on_menu_event(|app, event| match event.id.as_ref() {
                        "show" | "remote" | "agents" | "approvals" => {
                            if let Some(w) = app.get_webview_window("main") {
                                let _ = w.show();
                                let _ = w.set_focus();
                            }
                            let target_view = match event.id.as_ref() {
                                "remote" => "remote_control",
                                "agents" => "agents",
                                "approvals" => "approvals",
                                _ => "device",
                            };
                            let _ = app.emit("navigate_view", target_view);
                        }
                        "toggle_island" => {
                            if let Some(ist) = app.try_state::<island::IslandState>() {
                                let next = !ist.enabled.load(Ordering::SeqCst);
                                let _ = island::island_set_enabled(app.clone(), ist, next);
                            }
                        }
                        "quit" => {
                            let st = app.state::<HubState>();
                            st.stopping.store(true, Ordering::SeqCst);
                            if let Ok(mut g) = st.ble_child.lock() {
                                if let Some(ref mut c) = *g { let _ = c.kill(); }
                            }
                            if let Ok(mut g) = st.bridge_child.lock() {
                                if let Some(ref mut c) = *g { let _ = c.kill(); }
                            }
                            app.exit(0);
                        }
                        _ => {}
                    })
                    .build(app)?;
            }
            Ok(())
        })
        .build(tauri::generate_context!())
        .expect("error building AI Buddy Hub");

    app.run(move |_app_handle, event| {
        if matches!(event, tauri::RunEvent::ExitRequested { .. } | tauri::RunEvent::Exit) {
            stopping.store(true, Ordering::SeqCst);
        }
        if let tauri::RunEvent::Exit = event {
            stopping.store(true, Ordering::SeqCst);
            if let Ok(mut g) = ble_child.lock() {
                if let Some(ref mut c) = *g { let _ = c.kill(); }
            }
            if let Ok(mut g) = bridge_child.lock() {
                if let Some(ref mut c) = *g { let _ = c.kill(); }
            }
        }
    });
}
