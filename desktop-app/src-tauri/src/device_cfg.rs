//! Remote Device Settings, Local Alarm (#71), LittleFS Storage (#67) and Focus (#66) · 0.6.0.
//! Synchronizes over `@cfg_set`, `@alarm_set`, and `@focus` with graceful degradation on firmware < 0.6.4.
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct DeviceConfig {
    pub brightness: u8,
    pub volume: u8,
    pub sfx_clicks: bool,
    pub lang: String, // "ES" | "EN"
    pub gyro_on: bool,
    pub gyro_nav: bool,
    pub aod: bool,
    pub storage_used_kb: u32,
    pub storage_total_kb: u32,
    pub alarm_hm: String,
    pub alarm_on: bool,
    pub alarm_days: String,
    pub focus_min: u8,
    pub focus_active: bool,
    pub focus_dnd_mac: bool,
    pub synced_with_device: bool,
}

impl Default for DeviceConfig {
    fn default() -> Self {
        Self {
            brightness: 80,
            volume: 65,
            sfx_clicks: true,
            lang: "ES".into(),
            gyro_on: true,
            gyro_nav: false,
            aod: false,
            storage_used_kb: 412,
            storage_total_kb: 2048,
            alarm_hm: "07:30".into(),
            alarm_on: false,
            alarm_days: "L,M,X,J,V".into(),
            focus_min: 25,
            focus_active: false,
            focus_dnd_mac: false,
            synced_with_device: false,
        }
    }
}

pub type DeviceCfgState = Arc<Mutex<DeviceConfig>>;

fn cfg_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("device-cfg.json")
}

fn load_cfg() -> DeviceConfig {
    fs::read_to_string(cfg_path())
        .ok()
        .and_then(|s| serde_json::from_str::<DeviceConfig>(&s).ok())
        .unwrap_or_default()
}

fn save_cfg(cfg: &DeviceConfig) {
    let p = cfg_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(cfg) {
        let _ = fs::write(p, raw);
    }
}

pub fn new_state() -> DeviceCfgState {
    Arc::new(Mutex::new(load_cfg()))
}

pub fn validate_hm(hm: &str) -> bool {
    let parts: Vec<&str> = hm.split(':').collect();
    if parts.len() != 2 || parts[0].len() != 2 || parts[1].len() != 2 {
        return false;
    }
    match (parts[0].parse::<u8>(), parts[1].parse::<u8>()) {
        (Ok(h), Ok(m)) => h < 24 && m < 60,
        _ => false,
    }
}

/// Applies `@cfg_state` or `@focus` update received from the device.
pub fn apply_device_msg(app: &AppHandle, st: &DeviceCfgState, ty: &str, kv: &[(String, String)]) {
    let get = |k: &str| kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str());
    let mut cfg = st.lock().unwrap();
    match ty {
        "cfg_state" => {
            if let Some(b) = get("b").and_then(|v| v.parse::<u8>().ok()) {
                cfg.brightness = b.clamp(10, 100);
            }
            if let Some(v) = get("v").and_then(|v| v.parse::<u8>().ok()) {
                cfg.volume = v.min(100);
            }
            if let Some(s) = get("sfx") {
                cfg.sfx_clicks = s == "1";
            }
            if let Some(l) = get("lang") {
                if l == "ES" || l == "EN" {
                    cfg.lang = l.to_string();
                }
            }
            if let Some(g) = get("gyro") {
                cfg.gyro_on = g == "1";
            }
            if let Some(gn) = get("gnav") {
                cfg.gyro_nav = gn == "1";
            }
            if let Some(a) = get("aod") {
                cfg.aod = a == "1";
            }
            if let Some(su) = get("su").and_then(|v| v.parse::<u32>().ok()) {
                cfg.storage_used_kb = su;
            }
            if let Some(st_kb) = get("st").and_then(|v| v.parse::<u32>().ok()) {
                cfg.storage_total_kb = st_kb.max(1);
            }
            cfg.synced_with_device = true;
            save_cfg(&cfg);
        }
        "alarm_state" => {
            if let Some(hm) = get("hm") {
                if validate_hm(hm) {
                    cfg.alarm_hm = hm.to_string();
                }
            }
            if let Some(on) = get("on") {
                cfg.alarm_on = on == "1";
            }
            if let Some(days) = get("days") {
                cfg.alarm_days = days.to_string();
            }
            cfg.synced_with_device = true;
            save_cfg(&cfg);
        }
        "focus" => {
            if let Some(m) = get("m").and_then(|v| v.parse::<u8>().ok()) {
                cfg.focus_min = m.clamp(5, 120);
            }
            if let Some(on) = get("on") {
                cfg.focus_active = on == "1";
            }
            cfg.synced_with_device = true;
            save_cfg(&cfg);
        }
        _ => return,
    }
    let _ = app.emit("device_cfg", cfg.clone());
}

#[tauri::command]
pub fn device_cfg_get(st: State<'_, DeviceCfgState>) -> DeviceConfig {
    st.lock().unwrap().clone()
}

#[tauri::command]
pub fn device_cfg_update(
    app: AppHandle,
    st: State<'_, DeviceCfgState>,
    link: State<'_, crate::link::LinkState>,
    patch: DeviceConfig,
) -> Result<DeviceConfig, String> {
    if !validate_hm(&patch.alarm_hm) {
        return Err("Hora de alarma inválida (usa formato HH:MM).".into());
    }
    let clean = DeviceConfig {
        brightness: patch.brightness.clamp(10, 100),
        volume: patch.volume.min(100),
        sfx_clicks: patch.sfx_clicks,
        lang: if patch.lang == "EN" { "EN".into() } else { "ES".into() },
        gyro_on: patch.gyro_on,
        gyro_nav: patch.gyro_nav,
        aod: patch.aod,
        storage_used_kb: patch.storage_used_kb,
        storage_total_kb: patch.storage_total_kb.max(1),
        alarm_hm: patch.alarm_hm,
        alarm_on: patch.alarm_on,
        alarm_days: patch.alarm_days.chars().take(16).collect(),
        focus_min: patch.focus_min.clamp(5, 120),
        focus_active: patch.focus_active,
        focus_dnd_mac: patch.focus_dnd_mac,
        synced_with_device: crate::link::session_is_up(&link),
    };
    {
        let mut g = st.lock().unwrap();
        *g = clean.clone();
        save_cfg(&g);
    }
    if crate::link::session_is_up(&link) {
        let bs = clean.brightness.to_string();
        let vs = clean.volume.to_string();
        let sfx = if clean.sfx_clicks { "1" } else { "0" };
        let gyro = if clean.gyro_on { "1" } else { "0" };
        let gnav = if clean.gyro_nav { "1" } else { "0" };
        let aod = if clean.aod { "1" } else { "0" };
        let _ = crate::link::send_msg(
            &app,
            &link,
            "cfg_set",
            &[
                ("b", &bs),
                ("v", &vs),
                ("sfx", sfx),
                ("lang", &clean.lang),
                ("gyro", gyro),
                ("gnav", gnav),
                ("aod", aod),
            ],
        );
        let aon = if clean.alarm_on { "1" } else { "0" };
        let _ = crate::link::send_msg(
            &app,
            &link,
            "alarm_set",
            &[("hm", &clean.alarm_hm), ("on", aon), ("days", &clean.alarm_days)],
        );
        let fm = clean.focus_min.to_string();
        let fon = if clean.focus_active { "1" } else { "0" };
        let _ = crate::link::send_msg(&app, &link, "focus", &[("m", &fm), ("on", fon)]);
    }
    let _ = app.emit("device_cfg", &clean);
    Ok(clean)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn alarm_time_validation_works() {
        assert!(validate_hm("07:30"));
        assert!(validate_hm("23:59"));
        assert!(validate_hm("00:00"));
        assert!(!validate_hm("24:00"));
        assert!(!validate_hm("7:30"));
        assert!(!validate_hm("12:60"));
        assert!(!validate_hm("bad"));
    }
}
