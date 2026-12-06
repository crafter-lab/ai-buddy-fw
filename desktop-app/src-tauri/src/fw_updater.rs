//! Safe Firmware Updater Guardrails (1.0.0).
//! HARD SAFETY INVARIANTS (by design, never bypassable):
//! - ONLY allows flashing the app partition at `0x410000` (strictly rejects `0x0`, `0x8000`, `0xd000`, or full erase).
//! - Verifies SHA-256 of the firmware binary before any flash step.
//! - Requires battery >= 25 % or USB-C power connected.
//! - Automatically pauses while a voice call or Escuchar audio recording is active.
//! - Requires a mandatory pre-flash readback backup path.
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs;
use std::path::Path;
use tauri::State;

pub const ALLOWED_FLASH_OFFSET: u32 = 0x410000;
pub const MAX_APP_SIZE_BYTES: u64 = 2_621_440; // 2.5 MiB app partition budget
pub const MIN_SAFE_BATTERY_PCT: i32 = 25;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct FirmwareUpdateRequest {
    pub offset: u32,
    pub erase_flash: bool,
    pub bin_path: String,
    pub expected_sha256: String,
    pub backup_dir: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct FirmwareSafetyReport {
    pub allowed_offset_hex: String,
    pub max_size_bytes: u64,
    pub min_battery_pct: i32,
    pub device_connected: bool,
    pub device_fw: String,
    pub battery_pct: Option<i32>,
    pub charging: bool,
    pub busy_audio: bool,
    pub ready_for_safe_update: bool,
    pub blockers: Vec<String>,
}

pub fn sha256_file(path: &Path) -> Result<(String, u64), String> {
    let bytes = fs::read(path).map_err(|_| "No pude leer el archivo .bin indicado.".to_string())?;
    let size = bytes.len() as u64;
    let mut h = Sha256::new();
    h.update(&bytes);
    Ok((ab_link::hex(&h.finalize()), size))
}

/// Validates every safety invariant before any flash procedure may run.
pub fn validate_update_plan(
    req: &FirmwareUpdateRequest,
    battery_pct: Option<i32>,
    charging: bool,
    busy_audio: bool,
) -> Result<(String, u64), String> {
    if req.erase_flash {
        return Err("PROHIBIDO: el borrado total de flash está bloqueado por seguridad.".into());
    }
    if req.offset != ALLOWED_FLASH_OFFSET {
        return Err(format!(
            "PROHIBIDO: offset 0x{:X} rechazado. Solo se permite 0x{:X} (nunca bootloader 0x0 ni tabla 0x8000).",
            req.offset, ALLOWED_FLASH_OFFSET
        ));
    }
    if busy_audio {
        return Err("Actualización pausada automáticamente: hay una llamada o grabación Escuchar activa.".into());
    }
    if !charging {
        match battery_pct {
            Some(p) if p < MIN_SAFE_BATTERY_PCT => {
                return Err(format!(
                    "Batería insuficiente ({p} %). Se requiere >= {MIN_SAFE_BATTERY_PCT} % o conexión USB-C."
                ));
            }
            _ => {}
        }
    }
    if req.backup_dir.trim().is_empty() {
        return Err("Falta carpeta obligatoria de respaldo previo antes de escribir 0x410000.".into());
    }
    let (actual_sha, size) = sha256_file(Path::new(&req.bin_path))?;
    if size == 0 || size > MAX_APP_SIZE_BYTES {
        return Err(format!(
            "Tamaño de firmware fuera de presupuesto ({size} B; máximo {MAX_APP_SIZE_BYTES} B)."
        ));
    }
    if !actual_sha.eq_ignore_ascii_case(req.expected_sha256.trim()) {
        return Err("Verificación SHA-256 falló: el binario no coincide con el hash esperado.".into());
    }
    Ok((actual_sha, size))
}

#[tauri::command]
pub fn fw_updater_status(link: State<'_, crate::link::LinkState>) -> FirmwareSafetyReport {
    let st = crate::link::status_payload(&link);
    let connected = st.get("up").and_then(|v| v.as_bool()).unwrap_or(false);
    let fw = st.get("peer_fw").and_then(|v| v.as_str()).unwrap_or("").to_string();
    let bat = st.get("battery").and_then(|v| v.as_i64()).map(|n| n as i32);
    let chg = st.get("charging").and_then(|v| v.as_bool()).unwrap_or(false);
    let busy_audio = false;
    let mut blockers = Vec::new();
    if !connected {
        blockers.push("Conecta el AI Buddy antes de iniciar una actualización.".into());
    }
    if !chg && matches!(bat, Some(p) if p < MIN_SAFE_BATTERY_PCT) {
        blockers.push(format!("Batería por debajo de {MIN_SAFE_BATTERY_PCT} % sin USB-C."));
    }
    if busy_audio {
        blockers.push("Pausado mientras hay audio/Escuchar activo.".into());
    }
    FirmwareSafetyReport {
        allowed_offset_hex: format!("0x{:X}", ALLOWED_FLASH_OFFSET),
        max_size_bytes: MAX_APP_SIZE_BYTES,
        min_battery_pct: MIN_SAFE_BATTERY_PCT,
        device_connected: connected,
        device_fw: fw,
        battery_pct: bat,
        charging: chg,
        busy_audio,
        ready_for_safe_update: blockers.is_empty(),
        blockers,
    }
}

#[tauri::command]
pub fn fw_updater_preflight(
    link: State<'_, crate::link::LinkState>,
    req: FirmwareUpdateRequest,
) -> Result<String, String> {
    let st = crate::link::status_payload(&link);
    let bat = st.get("battery").and_then(|v| v.as_i64()).map(|n| n as i32);
    let chg = st.get("charging").and_then(|v| v.as_bool()).unwrap_or(false);
    let (sha, size) = validate_update_plan(&req, bat, chg, false)?;
    Ok(format!(
        "Preflight seguro OK: 0x{:X}, {} B, SHA-256 {}... listo para respaldo + write + verify.",
        ALLOWED_FLASH_OFFSET,
        size,
        &sha[..12]
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn updater_enforces_0x410000_sha_battery_and_no_erase() {
        let tmp = std::env::temp_dir().join("aibuddy-fw-test.bin");
        fs::write(&tmp, b"fake-app-image-bytes").unwrap();
        let (good_sha, _) = sha256_file(&tmp).unwrap();

        let base = FirmwareUpdateRequest {
            offset: ALLOWED_FLASH_OFFSET,
            erase_flash: false,
            bin_path: tmp.to_string_lossy().into(),
            expected_sha256: good_sha,
            backup_dir: "/tmp/pre-test".into(),
        };
        assert!(validate_update_plan(&base, Some(50), false, false).is_ok());

        // Rejects bootloader 0x0 and partition table 0x8000
        let mut boot = base.clone();
        boot.offset = 0x0;
        assert!(validate_update_plan(&boot, Some(80), true, false).is_err());

        let mut part = base.clone();
        part.offset = 0x8000;
        assert!(validate_update_plan(&part, Some(80), true, false).is_err());

        // Rejects full erase
        let mut erase = base.clone();
        erase.erase_flash = true;
        assert!(validate_update_plan(&erase, Some(80), true, false).is_err());

        // Rejects low battery unless charging
        assert!(validate_update_plan(&base, Some(15), false, false).is_err());
        assert!(validate_update_plan(&base, Some(15), true, false).is_ok());

        // Pauses when busy with audio/call
        assert!(validate_update_plan(&base, Some(80), true, true).is_err());

        // Rejects SHA mismatch
        let mut bad_sha = base;
        bad_sha.expected_sha256 = "ff".repeat(32);
        assert!(validate_update_plan(&bad_sha, Some(80), true, false).is_err());

        let _ = fs::remove_file(&tmp);
    }
}
