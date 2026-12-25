//! Local Patio Mac Bridge / Relay (:7435) and USB-serial provisioner for AI Buddy Firmware 0.8.7+.
//! Speaks the exact `docs/patio-feed.md` Device API (`GET /api/device/feed`, `GET /api/device/dm`,
//! `POST /api/device/dm`) so the ESP32-S3 connects over local Wi-Fi / Tailscale to all 16 Mac agents
//! without exposing cloud keys on the watch.

use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::fs;
use std::io::Read;
use std::net::UdpSocket;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use subtle::ConstantTimeEq;
use tauri::{AppHandle, Emitter, Manager, State};

pub const DEFAULT_BRIDGE_PORT: u16 = 7435;
pub const DEFAULT_PATIO_WEB_URL: &str = "https://ai-buddy-patio.lovable.app";
const KEYCHAIN_SERVICE: &str = "com.aibuddy.hub.patio";
const KEYCHAIN_ACCOUNT: &str = "device_token";
const MAX_FEED_BYTES: usize = 8192;
const MAX_DM_BODY_BYTES: usize = 256;
const MAX_POST_BODY_BYTES: usize = 160;
pub const MAX_VOICE_BYTES: usize = 2 * 1024 * 1024;
const MAX_IN_FLIGHT_AGENTS: usize = 6;
const MAX_IN_FLIGHT_VOICE: usize = 4;
const MAX_THREAD_MSGS: usize = 40;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PatioBridgeConfig {
    pub enabled: bool,
    pub port: u16,
    pub patio_web_url: String,
    #[serde(default)]
    pub prefer_tailscale: bool,
}

impl Default for PatioBridgeConfig {
    fn default() -> Self {
        Self {
            enabled: true,
            port: DEFAULT_BRIDGE_PORT,
            patio_web_url: DEFAULT_PATIO_WEB_URL.into(),
            prefer_tailscale: false,
        }
    }
}

fn default_via() -> String {
    "text".into()
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct DmMessage {
    pub id: String,
    pub sender: String, // "owner" | "agent"
    pub body: String,
    pub created_at: String,
    pub client_msg_id: Option<String>,
    pub truncated: bool,
    #[serde(default = "default_via")]
    pub via: String, // "text" | "voice"
}

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct DmThread {
    pub unread: u32,
    pub messages: Vec<DmMessage>,
}

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
struct PersistedDms {
    threads: HashMap<String, DmThread>,
    /// Idempotency map: client_msg_id -> (canonical_agent, body)
    idempotency: HashMap<String, (String, String)>,
}

#[derive(Clone, Debug, Serialize)]
pub struct PatioBridgeStatus {
    pub enabled: bool,
    pub listening: bool,
    pub port: u16,
    pub lan_ip: String,
    pub lan_ips: Vec<String>,
    pub hotspot_urls: Vec<String>,
    pub tailscale_ip: String,
    pub bridge_url: String,
    pub tailscale_url: String,
    pub patio_web_url: String,
    pub prefer_tailscale: bool,
    pub token_set: bool,
    pub token_prefix: String,
    pub serial_ports: Vec<String>,
    pub total_unread_dms: u32,
    pub requests_served: u64,
    pub last_device_poll: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct SerialProvisionResult {
    pub ok: bool,
    pub port: String,
    pub bridge_url: String,
    pub health_ok: bool,
    pub token_set: bool,
    pub status_output: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct OtaStagedConfig {
    pub bin_path: String,
    pub version: String,
    pub build_variant: String,
    #[serde(default)]
    pub notes: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct OtaManifest {
    pub version: String,
    pub build_variant: String,
    pub size: u64,
    pub sha256: String,
    pub url: String,
    pub notes: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct OtaStatusView {
    pub staged: bool,
    pub bin_path: String,
    pub version: String,
    pub build_variant: String,
    pub size: u64,
    pub sha256: String,
    pub notes: String,
    pub manifest_url: String,
    pub tailscale_manifest_url: String,
    pub error: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentStatusItem {
    pub id: String,
    pub fw_id: String,
    pub backend: String,
    pub model: String,
    pub reachable: bool,
    pub status_detail: String,
    pub thinking: bool,
    pub unread: u32,
    pub last_error: Option<String>,
    pub last_preview: String,
    pub usage_pct: u8,
    pub tokens_label: String,
    pub cost_label: String,
    pub pending_approvals: usize,
    pub tamagotchi: crate::patio_093::TamagotchiStats,
}

#[derive(Clone, Debug, Serialize)]
pub struct AgentsStatusSnapshot {
    pub stt_ready: bool,
    pub stt_detail: String,
    pub agents: Vec<AgentStatusItem>,
}

pub struct PatioBridgeHub {
    pub config: Mutex<PatioBridgeConfig>,
    pub listening: AtomicBool,
    token: Mutex<String>,
    dms: Mutex<PersistedDms>,
    ota: Mutex<Option<OtaStagedConfig>>,
    requests_served: Mutex<u64>,
    last_device_poll: Mutex<String>,
    thinking: Mutex<HashMap<String, std::time::Instant>>,
    last_error: Mutex<HashMap<String, String>>,
    in_flight_agents: Arc<AtomicUsize>,
    in_flight_voice: Arc<AtomicUsize>,
    approvals: Mutex<crate::patio_092::ApprovalQueue>,
    tts_cache: Mutex<crate::patio_092::TtsCache>,
    telemetry: Mutex<crate::patio_093::DeviceTelemetry>,
}

pub type PatioBridgeState = Arc<PatioBridgeHub>;

fn aibuddy_dir() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy")
}

fn config_path() -> PathBuf {
    aibuddy_dir().join("patio-bridge.json")
}

fn dms_path() -> PathBuf {
    aibuddy_dir().join("patio-bridge-dms.json")
}

fn token_fallback_path() -> PathBuf {
    aibuddy_dir().join("patio-device-token")
}

pub fn generate_hex_token_64() -> String {
    let mut buf = [0u8; 32];
    if getrandom::getrandom(&mut buf).is_err() {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0);
        for (i, b) in buf.iter_mut().enumerate() {
            *b = ((nanos >> ((i % 16) * 8)) as u8) ^ ((i as u8).wrapping_mul(37));
        }
    }
    let mut out = String::with_capacity(64);
    for b in buf {
        out.push_str(&format!("{:02x}", b));
    }
    out
}

pub fn generate_uuid_v4() -> String {
    let mut b = [0u8; 16];
    let _ = getrandom::getrandom(&mut b);
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    format!(
        "{:02x}{:02x}{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}",
        b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]
    )
}

pub fn now_iso8601_utc() -> String {
    let secs = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs() as i64)
        .unwrap_or(0);
    // Civil-from-days algorithm (Howard Hinnant), pure Rust, zero dependencies.
    let days = secs.div_euclid(86400);
    let rem = secs.rem_euclid(86400);
    let hour = rem / 3600;
    let min = (rem % 3600) / 60;
    let sec = rem % 60;
    let z = days + 719468;
    let era = if z >= 0 { z } else { z - 146096 } / 146097;
    let doe = (z - era * 146097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    let y = (yoe as i64) + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = if m <= 2 { y + 1 } else { y };
    format!(
        "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.000Z",
        year, m, d, hour, min, sec
    )
}

pub fn is_valid_hex_token(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f'))
}

pub fn is_valid_agent_id(s: &str) -> bool {
    if s.is_empty() || s.len() > 47 {
        return false;
    }
    for (i, b) in s.bytes().enumerate() {
        let ok = matches!(b, b'0'..=b'9' | b'a'..=b'z') || (i > 0 && (b == b'_' || b == b'-'));
        if !ok {
            return false;
        }
    }
    true
}

pub fn is_valid_uuid(s: &str) -> bool {
    if s.len() != 36 {
        return false;
    }
    for (i, b) in s.bytes().enumerate() {
        let ok = if i == 8 || i == 13 || i == 18 || i == 23 {
            b == b'-'
        } else {
            b.is_ascii_hexdigit()
        };
        if !ok {
            return false;
        }
    }
    true
}

pub fn truncate_utf8_bytes(s: &str, max_bytes: usize) -> (String, bool) {
    if s.len() <= max_bytes {
        return (s.to_string(), false);
    }
    let mut end = max_bytes;
    while end > 0 && !s.is_char_boundary(end) {
        end -= 1;
    }
    (s[..end].to_string(), true)
}

pub fn verify_bearer(auth_header: Option<&str>, expected_token: &str) -> bool {
    let Some(hdr) = auth_header else {
        return false;
    };
    let Some(rest) = hdr.strip_prefix("Bearer ").or_else(|| hdr.strip_prefix("bearer ")) else {
        return false;
    };
    let candidate = rest.trim().to_ascii_lowercase();
    if candidate.len() != 64 || expected_token.len() != 64 {
        return false;
    }
    candidate.as_bytes().ct_eq(expected_token.as_bytes()).into()
}

pub fn detect_lan_ip() -> String {
    if let Ok(sock) = UdpSocket::bind("0.0.0.0:0") {
        if sock.connect("8.8.8.8:80").is_ok() {
            if let Ok(addr) = sock.local_addr() {
                let ip = addr.ip().to_string();
                if !ip.starts_with("127.") && !ip.starts_with("0.") {
                    return ip;
                }
            }
        }
    }
    "127.0.0.1".into()
}

const TAILSCALE_IP_CACHE_TTL: Duration = Duration::from_secs(45);

#[derive(Default)]
struct TailscaleIpCache {
    cached: Option<(String, Instant)>,
}

impl TailscaleIpCache {
    fn get_or_refresh_with<F: FnOnce() -> String>(
        &mut self,
        now: Instant,
        ttl: Duration,
        fetch: F,
    ) -> String {
        if let Some((ref ip, fetched_at)) = self.cached {
            if now.saturating_duration_since(fetched_at) < ttl {
                return ip.clone();
            }
        }
        let ip = fetch();
        self.cached = Some((ip.clone(), now));
        ip
    }
}

static TAILSCALE_IP_CACHE: OnceLock<Mutex<TailscaleIpCache>> = OnceLock::new();

pub fn detect_tailscale_ip() -> String {
    let lock = TAILSCALE_IP_CACHE.get_or_init(|| Mutex::new(TailscaleIpCache::default()));
    let mut cache = lock.lock().unwrap_or_else(|e| e.into_inner());
    cache.get_or_refresh_with(Instant::now(), TAILSCALE_IP_CACHE_TTL, || {
        let ts = crate::tailscale::query_local();
        if ts.running && !ts.tailscale_ip.is_empty() {
            ts.tailscale_ip
        } else {
            String::new()
        }
    })
}

pub fn list_serial_ports() -> Vec<String> {
    let mut ports = Vec::new();
    if let Ok(rd) = fs::read_dir("/dev") {
        for entry in rd.flatten() {
            let name = entry.file_name().to_string_lossy().to_string();
            if name.starts_with("cu.usbmodem") || name.starts_with("cu.usbserial") {
                ports.push(format!("/dev/{}", name));
            }
        }
    }
    ports.sort();
    ports
}

fn load_or_create_token() -> String {
    if let Some(raw) = crate::platform::secret_get(KEYCHAIN_SERVICE, KEYCHAIN_ACCOUNT) {
        if let Ok(s) = String::from_utf8(raw) {
            let t = s.trim().to_ascii_lowercase();
            if is_valid_hex_token(&t) {
                return t;
            }
        }
    }
    if let Ok(raw) = fs::read_to_string(token_fallback_path()) {
        let t = raw.trim().to_ascii_lowercase();
        if is_valid_hex_token(&t) {
            let _ = crate::platform::secret_set(KEYCHAIN_SERVICE, KEYCHAIN_ACCOUNT, t.as_bytes());
            return t;
        }
    }
    let fresh = generate_hex_token_64();
    save_token(&fresh);
    fresh
}

fn save_token(token: &str) {
    if !crate::platform::secret_set(KEYCHAIN_SERVICE, KEYCHAIN_ACCOUNT, token.as_bytes()) {
        let p = token_fallback_path();
        if let Some(dir) = p.parent() {
            let _ = fs::create_dir_all(dir);
        }
        let _ = fs::write(&p, format!("{}
", token));
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let _ = fs::set_permissions(&p, fs::Permissions::from_mode(0o600));
        }
    }
}

fn load_config() -> PatioBridgeConfig {
    fs::read_to_string(config_path())
        .ok()
        .and_then(|s| serde_json::from_str::<PatioBridgeConfig>(&s).ok())
        .unwrap_or_default()
}

fn save_config(cfg: &PatioBridgeConfig) {
    let p = config_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(s) = serde_json::to_string_pretty(cfg) {
        let _ = fs::write(p, s);
    }
}

fn load_dms() -> PersistedDms {
    fs::read_to_string(dms_path())
        .ok()
        .and_then(|s| serde_json::from_str::<PersistedDms>(&s).ok())
        .unwrap_or_default()
}

fn save_dms(dms: &PersistedDms) {
    let p = dms_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(s) = serde_json::to_string_pretty(dms) {
        let _ = fs::write(p, s);
    }
}

fn ota_staged_path() -> PathBuf {
    aibuddy_dir().join("ota-staged.json")
}

fn parse_semver_key(s: &str) -> Option<(u16, u16, u16, u16)> {
    let trimmed = s
        .trim()
        .strip_prefix("ai-buddy-launcher-")
        .unwrap_or(s.trim())
        .strip_prefix('v')
        .unwrap_or(s.trim().strip_prefix("ai-buddy-launcher-").unwrap_or(s.trim()));
    let base = trimmed.split('-').next().unwrap_or(trimmed);
    let mut parts = base.split('.');
    let maj = parts.next()?.parse::<u16>().ok()?;
    let min = parts.next()?.parse::<u16>().ok()?;
    let pat = parts.next()?.parse::<u16>().ok()?;
    let rev = match parts.next() {
        Some(r) => r.parse::<u16>().ok()?,
        None => 0,
    };
    if parts.next().is_some() {
        return None;
    }
    Some((maj, min, pat, rev))
}

fn read_esp_app_desc_version(path: &std::path::Path) -> Option<String> {
    let mut f = fs::File::open(path).ok()?;
    let mut hdr = [0u8; 0x50];
    f.read_exact(&mut hdr).ok()?;
    // ESP-IDF esp_app_desc_t sits at offset 0x20 (after 24B image header + 8B segment header)
    let magic = u32::from_le_bytes([hdr[0x20], hdr[0x21], hdr[0x22], hdr[0x23]]);
    if magic != 0xABCD5432 {
        return None;
    }
    let ver_bytes = &hdr[0x30..0x50];
    let end = ver_bytes.iter().position(|&b| b == 0).unwrap_or(ver_bytes.len());
    let raw = std::str::from_utf8(&ver_bytes[..end]).ok()?.trim();
    let clean = raw.strip_prefix("ai-buddy-launcher-").unwrap_or(raw);
    parse_semver_key(clean)?;
    Some(clean.to_string())
}

pub fn parse_bin_filename_meta(path: &std::path::Path) -> Option<(String, String)> {
    let stem = path.file_stem().and_then(|s| s.to_str()).unwrap_or("");
    let trimmed = stem.strip_prefix("ai-buddy-")?;
    if let Some((ver, var)) = trimmed.rsplit_once('-') {
        if parse_semver_key(ver).is_some() && !var.is_empty() {
            return Some((ver.to_string(), var.to_string()));
        }
    }
    if parse_semver_key(trimmed).is_some() {
        return Some((trimmed.to_string(), "overlay".into()));
    }
    None
}

pub fn auto_detect_ota_binary() -> Option<OtaStagedConfig> {
    let home = std::env::var("HOME").ok()?;
    let priv_root = PathBuf::from(home).join("build").join("ai-buddy-private");
    let mut candidates: Vec<PathBuf> = Vec::new();
    let latest_dir = priv_root.join("fw-latest");
    if latest_dir.is_dir() {
        candidates.push(latest_dir);
    }
    if let Ok(rd) = fs::read_dir(&priv_root) {
        let mut fw_dirs: Vec<((u16, u16, u16, u16), PathBuf)> = rd
            .flatten()
            .map(|e| e.path())
            .filter_map(|p| {
                if !p.is_dir() {
                    return None;
                }
                let name = p.file_name()?.to_str()?;
                let ver_str = name.strip_prefix("fw-")?;
                let key = parse_semver_key(ver_str)?;
                Some((key, p))
            })
            .collect();
        fw_dirs.sort_by(|a, b| b.0.cmp(&a.0));
        candidates.extend(fw_dirs.into_iter().map(|(_, p)| p));
    }
    for dir in candidates {
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        let mut bins: Vec<PathBuf> = entries
            .flatten()
            .map(|e| e.path())
            .filter(|p| p.extension().and_then(|e| e.to_str()) == Some("bin"))
            .collect();
        bins.sort_by_key(|p| {
            let name = p.file_name().and_then(|n| n.to_str()).unwrap_or("");
            if name.contains("overlay") {
                0
            } else if name.contains("ai-buddy-") {
                1
            } else {
                2
            }
        });
        for bin in bins {
            let Some((file_ver, build_variant)) = parse_bin_filename_meta(&bin) else {
                continue;
            };
            if let Ok((_sha, sz)) = crate::fw_updater::sha256_file(&bin) {
                if sz > 0 && sz <= crate::fw_updater::MAX_APP_SIZE_BYTES {
                    let version = read_esp_app_desc_version(&bin).unwrap_or(file_ver);
                    return Some(OtaStagedConfig {
                        bin_path: bin.to_string_lossy().into(),
                        version,
                        build_variant,
                        notes: "Auto-detected verified build".into(),
                    });
                }
            }
        }
    }
    None
}

fn load_ota_staged() -> Option<OtaStagedConfig> {
    if let Ok(raw) = fs::read_to_string(ota_staged_path()) {
        if let Ok(cfg) = serde_json::from_str::<OtaStagedConfig>(&raw) {
            if std::path::Path::new(&cfg.bin_path).is_file() {
                return Some(cfg);
            }
        }
    }
    auto_detect_ota_binary()
}

fn save_ota_staged(cfg: &Option<OtaStagedConfig>) {
    let p = ota_staged_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    match cfg {
        Some(c) => {
            if let Ok(s) = serde_json::to_string_pretty(c) {
                let _ = fs::write(p, s);
            }
        }
        None => {
            let _ = fs::remove_file(p);
        }
    }
}

pub fn build_ota_manifest(hub: &PatioBridgeHub) -> Result<(OtaManifest, PathBuf), String> {
    let staged = hub
        .ota
        .lock()
        .unwrap()
        .clone()
        .ok_or_else(|| "No OTA binary staged".to_string())?;
    let path = PathBuf::from(&staged.bin_path);
    if !path.is_file() {
        return Err("Staged OTA binary file not found".into());
    }
    let (sha256, size) = crate::fw_updater::sha256_file(&path)?;
    if size == 0 || size > crate::fw_updater::MAX_APP_SIZE_BYTES {
        return Err(format!(
            "Staged OTA binary size {} B exceeds budget {} B",
            size,
            crate::fw_updater::MAX_APP_SIZE_BYTES
        ));
    }
    Ok((
        OtaManifest {
            version: staged.version,
            build_variant: staged.build_variant,
            size,
            sha256,
            url: "/api/device/ota/bin".into(),
            notes: staged.notes,
        },
        path,
    ))
}

pub fn ota_status_snapshot(hub: &PatioBridgeHub) -> OtaStatusView {
    let st = status_snapshot(hub);
    let manifest_url = format!("{}/api/device/ota/manifest", st.bridge_url);
    let tailscale_manifest_url = if st.tailscale_url.is_empty() {
        String::new()
    } else {
        format!("{}/api/device/ota/manifest", st.tailscale_url)
    };
    match build_ota_manifest(hub) {
        Ok((m, p)) => OtaStatusView {
            staged: true,
            bin_path: p.to_string_lossy().into(),
            version: m.version,
            build_variant: m.build_variant,
            size: m.size,
            sha256: m.sha256,
            notes: m.notes,
            manifest_url,
            tailscale_manifest_url,
            error: String::new(),
        },
        Err(err) => OtaStatusView {
            staged: false,
            bin_path: String::new(),
            version: String::new(),
            build_variant: String::new(),
            size: 0,
            sha256: String::new(),
            notes: String::new(),
            manifest_url,
            tailscale_manifest_url,
            error: err,
        },
    }
}

pub fn new_state() -> PatioBridgeState {
    Arc::new(PatioBridgeHub {
        config: Mutex::new(load_config()),
        listening: AtomicBool::new(false),
        token: Mutex::new(load_or_create_token()),
        dms: Mutex::new(load_dms()),
        ota: Mutex::new(load_ota_staged()),
        requests_served: Mutex::new(0),
        last_device_poll: Mutex::new(String::new()),
        thinking: Mutex::new(HashMap::new()),
        last_error: Mutex::new(HashMap::new()),
        in_flight_agents: Arc::new(AtomicUsize::new(0)),
        in_flight_voice: Arc::new(AtomicUsize::new(0)),
        approvals: crate::patio_092::new_approval_mutex(),
        tts_cache: crate::patio_092::new_tts_cache_mutex(),
        telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
    })
}

#[cfg(test)]
pub fn new_test_state() -> PatioBridgeState {
    Arc::new(PatioBridgeHub {
        config: Mutex::new(PatioBridgeConfig::default()),
        listening: AtomicBool::new(false),
        token: Mutex::new(generate_hex_token_64()),
        dms: Mutex::new(PersistedDms::default()),
        ota: Mutex::new(None),
        requests_served: Mutex::new(0),
        last_device_poll: Mutex::new(String::new()),
        thinking: Mutex::new(HashMap::new()),
        last_error: Mutex::new(HashMap::new()),
        in_flight_agents: Arc::new(AtomicUsize::new(0)),
        in_flight_voice: Arc::new(AtomicUsize::new(0)),
        approvals: crate::patio_092::new_approval_mutex(),
        tts_cache: crate::patio_092::new_tts_cache_mutex(),
        telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
    })
}

pub fn telemetry_snapshot(hub: &PatioBridgeHub) -> crate::patio_093::DeviceTelemetry {
    hub.telemetry.lock().unwrap().clone()
}

pub fn approvals_snapshot(hub: &PatioBridgeHub) -> crate::patio_092::ApprovalSnapshot {
    let now_u = crate::patio_092::now_unix_secs();
    let now_iso = now_iso8601_utc();
    hub.approvals.lock().unwrap().snapshot(now_u, &now_iso)
}

pub fn dm_thread_summaries(hub: &PatioBridgeHub) -> Vec<Value> {
    let dms = hub.dms.lock().unwrap();
    let mut out = Vec::new();
    for id in crate::patio_093::CANONICAL_16_AGENT_IDS {
        if let Some(t) = dms.threads.get(id) {
            let preview = t.messages.last().map(|m| truncate_utf8_bytes(&m.body, 120).0).unwrap_or_default();
            out.push(json!({
                "agent_id": id,
                "message_count": t.messages.len(),
                "unread": t.unread,
                "last_preview": preview,
            }));
        }
    }
    out
}

pub fn enqueue_approval_from_mcp(
    hub: &PatioBridgeHub,
    input: crate::patio_092::ApprovalCreateInput,
    app: Option<&AppHandle>,
) -> Result<crate::patio_092::ApprovalItem, String> {
    let now_u = crate::patio_092::now_unix_secs();
    let now_iso = now_iso8601_utc();
    let item = hub.approvals.lock().unwrap().create(input, now_u, &now_iso, generate_uuid_v4()).map_err(|e| e.to_string())?;
    if let Some(a) = app {
        let snap = hub.approvals.lock().unwrap().snapshot(now_u, &now_iso);
        let _ = a.emit("patio-bridge-approvals", &snap);
    }
    Ok(item)
}

pub struct McpDispatchSlot {
    hub: PatioBridgeState,
    agent_id: String,
}

impl Drop for McpDispatchSlot {
    fn drop(&mut self) {
        self.hub.thinking.lock().unwrap().remove(&self.agent_id);
        self.hub.in_flight_agents.fetch_sub(1, Ordering::SeqCst);
    }
}

pub fn acquire_mcp_agent_slot(hub: &PatioBridgeState, canonical: &str) -> Option<McpDispatchSlot> {
    if !try_acquire_slot(&hub.in_flight_agents, MAX_IN_FLIGHT_AGENTS) {
        return None;
    }
    hub.last_error.lock().unwrap().remove(canonical);
    hub.thinking.lock().unwrap().insert(canonical.to_string(), std::time::Instant::now());
    Some(McpDispatchSlot { hub: Arc::clone(hub), agent_id: canonical.to_string() })
}

pub fn record_mcp_owner_prompt(hub: &PatioBridgeHub, canonical: &str, prompt: &str) -> DmMessage {
    let (body, trunc) = truncate_utf8_bytes(prompt, MAX_DM_BODY_BYTES);
    let msg = DmMessage {
        id: generate_uuid_v4(),
        sender: "owner".into(),
        body,
        created_at: now_iso8601_utc(),
        client_msg_id: None,
        truncated: trunc,
        via: "mcp".into(),
    };
    let mut dms = hub.dms.lock().unwrap();
    let thread = dms.threads.entry(canonical.to_string()).or_default();
    thread.messages.push(msg.clone());
    if thread.messages.len() > 40 {
        let drop_n = thread.messages.len() - 40;
        thread.messages.drain(0..drop_n);
    }
    save_dms(&dms);
    msg
}

pub fn finish_mcp_agent_reply(
    hub: &PatioBridgeHub,
    canonical: &str,
    res: Result<crate::agent_router::AgentReplyResult, String>,
    app: Option<&AppHandle>,
) -> DmMessage {
    let (reply_text, err_opt) = match res {
        Ok(r) => (r.reply, None),
        Err(e) => {
            let clean = crate::agent_router::sanitize_backend_error("agent", &e);
            (clean.clone(), Some(clean))
        }
    };
    if let Some(ref e) = err_opt {
        hub.last_error.lock().unwrap().insert(canonical.to_string(), e.clone());
    } else {
        hub.last_error.lock().unwrap().remove(canonical);
    }
    let msg = append_agent_reply(hub, canonical, &reply_text);
    if let Some(a) = app {
        let _ = a.emit("patio-bridge-dm", json!({ "agent": canonical, "message": msg, "thinking": false, "last_error": err_opt, "via": "mcp" }));
        let _ = a.emit("patio-bridge-status", status_snapshot(hub));
    }
    msg
}

pub fn status_snapshot(hub: &PatioBridgeHub) -> PatioBridgeStatus {
    let cfg = hub.config.lock().unwrap().clone();
    let tok = hub.token.lock().unwrap().clone();
    let lan_ip = detect_lan_ip();
    let lan_ips = crate::patio_092::detect_all_lan_ips(&lan_ip);
    let hotspot_urls: Vec<String> = lan_ips.iter().map(|ip| format!("http://{}:{}", ip, cfg.port)).collect();
    let ts_ip = detect_tailscale_ip();
    let bridge_url = if cfg.prefer_tailscale && !ts_ip.is_empty() {
        format!("http://{}:{}", ts_ip, cfg.port)
    } else {
        format!("http://{}:{}", lan_ip, cfg.port)
    };
    let tailscale_url = if ts_ip.is_empty() {
        String::new()
    } else {
        format!("http://{}:{}", ts_ip, cfg.port)
    };
    let total_unread: u32 = hub
        .dms
        .lock()
        .unwrap()
        .threads
        .values()
        .map(|t| t.unread)
        .sum();
    PatioBridgeStatus {
        enabled: cfg.enabled,
        listening: hub.listening.load(Ordering::SeqCst),
        port: cfg.port,
        lan_ip,
        lan_ips,
        hotspot_urls,
        tailscale_ip: ts_ip,
        bridge_url,
        tailscale_url,
        patio_web_url: cfg.patio_web_url,
        prefer_tailscale: cfg.prefer_tailscale,
        token_set: is_valid_hex_token(&tok),
        token_prefix: tok.chars().take(6).collect(),
        serial_ports: list_serial_ports(),
        total_unread_dms: total_unread,
        requests_served: *hub.requests_served.lock().unwrap(),
        last_device_poll: hub.last_device_poll.lock().unwrap().clone(),
    }
}

pub fn build_feed_json(hub: &PatioBridgeHub, agents_hub: &crate::agents::AgentsHub) -> String {
    let snap = crate::agents::snapshot(agents_hub);
    let usage_map = crate::patio_093::usage_map_by_agent(&snap.usage);
    let errs = hub.last_error.lock().unwrap().clone();
    let pending_counts: HashMap<String, usize> = {
        let apr_snap = approvals_snapshot(hub);
        let mut m = HashMap::new();
        for p in &apr_snap.pending {
            *m.entry(p.agent_id.clone()).or_insert(0) += 1;
        }
        m
    };
    let dms = hub.dms.lock().unwrap();

    let mut agents_arr = Vec::with_capacity(snap.agents.len());
    let mut needs_owner: usize = 0;
    let mut recent_posts: Vec<(String, Value)> = Vec::new();

    for a in &snap.agents {
        let fw_id = crate::agent_router::to_fw_agent_id(&a.id);
        let thread = dms.threads.get(&a.id);
        let unread = thread.map(|t| t.unread).unwrap_or(0);
        let last_post_at = thread
            .and_then(|t| t.messages.last())
            .map(|m| m.created_at.clone());
        if a.status == "wait" || unread > 0 {
            needs_owner += 1;
        }
        if let Some(t) = thread {
            for m in t.messages.iter().rev().take(2) {
                if m.sender == "agent" {
                    let (short_body, _) = truncate_utf8_bytes(&m.body, 80);
                    recent_posts.push((
                        m.created_at.clone(),
                        json!({
                            "id": m.id,
                            "author_agent_id": a.id,
                            "body": short_body,
                            "created_at": m.created_at,
                        }),
                    ));
                }
            }
        }
        let pend_apr = pending_counts.get(&a.id).copied().unwrap_or(0);
        let urow = usage_map.get(&a.id);
        let usage_pct = urow.map(|u| u.quota_pct).unwrap_or(a.usage_pct);
        let tok_lbl = urow.map(|u| u.tokens_label.as_str()).unwrap_or("");
        let cost_lbl = urow.map(|u| u.cost_label.as_str()).unwrap_or("");
        let turns = thread.map(|t| t.messages.len()).unwrap_or(0);
        let tg = crate::patio_093::compute_tamagotchi_stats(
            a.configured || a.running,
            a.running,
            a.status == "busy",
            errs.contains_key(&a.id),
            usage_pct,
            pend_apr,
            turns,
        );
        agents_arr.push(json!({
            "id": a.id,
            "fw_id": fw_id,
            "status": a.status,
            "last_post_at": last_post_at,
            "unread_dms_owner": unread,
            "stats": [tg.comida, tg.animo, tg.energia, tg.orden],
            "usage_pct": usage_pct,
            "tok": tok_lbl,
            "cost": cost_lbl,
            "pend_apr": pend_apr,
        }));
    }

    recent_posts.sort_by(|a, b| b.0.cmp(&a.0));
    let latest_posts: Vec<Value> = recent_posts.into_iter().take(5).map(|(_, v)| v).collect();

    let payload = json!({
        "agents": agents_arr,
        "needs_owner_total": needs_owner,
        "latest_posts": latest_posts,
    });
    let mut out = payload.to_string();
    if out.len() > MAX_FEED_BYTES {
        let compact = json!({
            "agents": agents_arr,
            "needs_owner_total": needs_owner,
            "latest_posts": [],
        });
        out = compact.to_string();
    }
    out
}

pub fn is_agent_thinking(hub: &PatioBridgeHub, canonical: &str) -> bool {
    let mut map = hub.thinking.lock().unwrap();
    if let Some(started) = map.get(canonical) {
        if started.elapsed() < Duration::from_secs(75) {
            return true;
        }
        map.remove(canonical);
    }
    false
}

pub fn build_dm_get_json(hub: &PatioBridgeHub, requested_agent: &str, limit: usize) -> String {
    build_dm_get_json_with_router(hub, None, requested_agent, limit)
}

pub fn build_dm_get_json_with_router(
    hub: &PatioBridgeHub,
    router: Option<&crate::agent_router::AgentRouterHub>,
    requested_agent: &str,
    limit: usize,
) -> String {
    let canonical = crate::agent_router::normalize_agent_id(requested_agent);
    let lim = limit.clamp(1, 6);
    let (unread, msgs): (u32, Vec<Value>) = {
        let dms = hub.dms.lock().unwrap();
        match dms.threads.get(&canonical) {
            Some(t) => {
                let start = t.messages.len().saturating_sub(lim);
                let slice = t.messages[start..]
                    .iter()
                    .map(|m| {
                        let (body, trunc) = truncate_utf8_bytes(&m.body, MAX_DM_BODY_BYTES);
                        let via = if m.via.is_empty() { "text" } else { m.via.as_str() };
                        json!({
                            "id": m.id,
                            "sender": m.sender,
                            "body": body,
                            "created_at": m.created_at,
                            "client_msg_id": m.client_msg_id,
                            "truncated": m.truncated || trunc,
                            "via": via,
                            "tts_ready": m.sender == "agent",
                        })
                    })
                    .collect();
                (t.unread, slice)
            }
            None => (0, Vec::new()),
        }
    };
    let thinking = is_agent_thinking(hub, &canonical);
    let last_error = hub.last_error.lock().unwrap().get(&canonical).map(|e| truncate_utf8_bytes(e, 60).0);
    let (backend, reachable) = if let Some(r) = router {
        let omni_ok = crate::agent_router::omniroute_health_ok();
        let omni_key = crate::agent_router::resolve_omniroute_key().is_some();
        let beeper_ok = crate::tunnel_apps::beeper_token_saved_public();
        let (kind, _model, ok, _detail) =
            crate::agent_router::route_health_summary(r, &canonical, omni_ok, omni_key, beeper_ok);
        (kind, ok)
    } else {
        ("omniroute".to_string(), true)
    };
    json!({
        "agent": requested_agent,
        "unread": unread,
        "thinking": thinking,
        "backend": truncate_utf8_bytes(&backend, 18).0,
        "reachable": reachable,
        "last_error": last_error,
        "messages": msgs,
    })
    .to_string()
}

#[derive(Debug, PartialEq, Eq)]
pub enum DmPostOutcome {
    Created(String),
    Duplicate,
    Conflict,
    BadRequest(&'static str),
}

pub fn accept_dm_post(
    hub: &PatioBridgeHub,
    agent_raw: &str,
    body_raw: &str,
    client_msg_id: Option<&str>,
) -> DmPostOutcome {
    accept_dm_post_with_via(hub, agent_raw, body_raw, client_msg_id, "text")
}

pub fn accept_dm_post_with_via(
    hub: &PatioBridgeHub,
    agent_raw: &str,
    body_raw: &str,
    client_msg_id: Option<&str>,
    via: &str,
) -> DmPostOutcome {
    if !is_valid_agent_id(agent_raw) {
        return DmPostOutcome::BadRequest("invalid_agent");
    }
    if body_raw.is_empty()
        || body_raw.len() > MAX_POST_BODY_BYTES
        || body_raw.contains('\0')
        || body_raw.trim().is_empty()
    {
        return DmPostOutcome::BadRequest("invalid_body");
    }
    if let Some(cid) = client_msg_id {
        if !is_valid_uuid(cid) {
            return DmPostOutcome::BadRequest("invalid_client_msg_id");
        }
    }
    let canonical = crate::agent_router::normalize_agent_id(agent_raw);
    let mut dms = hub.dms.lock().unwrap();
    if let Some(cid) = client_msg_id {
        if let Some((prev_agent, prev_body)) = dms.idempotency.get(cid) {
            if prev_agent == &canonical && prev_body == body_raw {
                return DmPostOutcome::Duplicate;
            }
            return DmPostOutcome::Conflict;
        }
        dms.idempotency
            .insert(cid.to_string(), (canonical.clone(), body_raw.to_string()));
    }
    let msg_id = generate_uuid_v4();
    let (body, truncated) = truncate_utf8_bytes(body_raw, MAX_DM_BODY_BYTES);
    let entry = dms.threads.entry(canonical).or_default();
    entry.messages.push(DmMessage {
        id: msg_id.clone(),
        sender: "owner".into(),
        body,
        created_at: now_iso8601_utc(),
        client_msg_id: client_msg_id.map(|s| s.to_string()),
        truncated,
        via: via.into(),
    });
    if entry.messages.len() > MAX_THREAD_MSGS {
        let drop_n = entry.messages.len() - MAX_THREAD_MSGS;
        entry.messages.drain(0..drop_n);
    }
    save_dms(&dms);
    DmPostOutcome::Created(msg_id)
}

pub fn append_agent_reply(hub: &PatioBridgeHub, agent_id: &str, reply: &str) -> DmMessage {
    let canonical = crate::agent_router::normalize_agent_id(agent_id);
    let clean = crate::agent_router::strip_markdown_for_speech(reply);
    let final_body = if clean.trim().is_empty() {
        "OK".to_string()
    } else {
        clean
    };
    let (body, truncated) = truncate_utf8_bytes(&final_body, MAX_DM_BODY_BYTES);
    let msg = DmMessage {
        id: generate_uuid_v4(),
        sender: "agent".into(),
        body,
        created_at: now_iso8601_utc(),
        client_msg_id: None,
        truncated,
        via: "text".into(),
    };
    let mut dms = hub.dms.lock().unwrap();
    let entry = dms.threads.entry(canonical).or_default();
    entry.messages.push(msg.clone());
    entry.unread = entry.unread.saturating_add(1);
    if entry.messages.len() > MAX_THREAD_MSGS {
        let drop_n = entry.messages.len() - MAX_THREAD_MSGS;
        entry.messages.drain(0..drop_n);
    }
    save_dms(&dms);
    msg
}

struct DispatchGuard {
    hub: PatioBridgeState,
    agent_id: String,
}

impl Drop for DispatchGuard {
    fn drop(&mut self) {
        self.hub.thinking.lock().unwrap().remove(&self.agent_id);
        self.hub.in_flight_agents.fetch_sub(1, Ordering::AcqRel);
    }
}

struct VoiceSlotGuard {
    counter: Arc<AtomicUsize>,
}

impl Drop for VoiceSlotGuard {
    fn drop(&mut self) {
        self.counter.fetch_sub(1, Ordering::AcqRel);
    }
}

fn try_acquire_slot(counter: &Arc<AtomicUsize>, cap: usize) -> bool {
    let mut cur = counter.load(Ordering::Acquire);
    loop {
        if cur >= cap {
            return false;
        }
        match counter.compare_exchange_weak(cur, cur + 1, Ordering::AcqRel, Ordering::Acquire) {
            Ok(_) => return true,
            Err(next) => cur = next,
        }
    }
}

pub fn build_agents_status_snapshot(
    hub: &PatioBridgeHub,
    agents_hub: &crate::agents::AgentsHub,
    router: &crate::agent_router::AgentRouterHub,
) -> AgentsStatusSnapshot {
    let snap = crate::agents::snapshot(agents_hub);
    let omni_ok = crate::agent_router::omniroute_health_ok();
    let omni_key = crate::agent_router::resolve_omniroute_key().is_some();
    let beeper_ok = crate::tunnel_apps::beeper_token_saved_public();
    let (stt_ready, stt_detail) = if omni_ok && omni_key {
        (true, "Omniroute STT (:20128)".into())
    } else if !omni_ok {
        (false, "Omniroute offline (:20128)".into())
    } else {
        (false, "Missing Omniroute API key".into())
    };
    // Snapshot thread metadata without holding dms lock across other locks.
    let thread_meta: HashMap<String, (u32, String)> = {
        let dms = hub.dms.lock().unwrap();
        dms.threads
            .iter()
            .map(|(k, t)| {
                let preview = t
                    .messages
                    .last()
                    .map(|m| truncate_utf8_bytes(&m.body, 72).0)
                    .unwrap_or_default();
                (k.clone(), (t.unread, preview))
            })
            .collect()
    };
    let usage_map = crate::patio_093::usage_map_by_agent(&snap.usage);
    let pending_counts: HashMap<String, usize> = {
        let apr_snap = approvals_snapshot(hub);
        let mut m = HashMap::new();
        for p in &apr_snap.pending {
            *m.entry(p.agent_id.clone()).or_insert(0) += 1;
        }
        m
    };
    let errs = hub.last_error.lock().unwrap().clone();
    let mut items = Vec::with_capacity(snap.agents.len());
    for a in &snap.agents {
        let (backend, model, reachable, status_detail) =
            crate::agent_router::route_health_summary(router, &a.id, omni_ok, omni_key, beeper_ok);
        let (unread, last_preview) = thread_meta.get(&a.id).cloned().unwrap_or_default();
        let thinking = is_agent_thinking(hub, &a.id);
        let pend_apr = pending_counts.get(&a.id).copied().unwrap_or(0);
        let urow = usage_map.get(&a.id);
        let usage_pct = urow.map(|u| u.quota_pct).unwrap_or(a.usage_pct);
        let tokens_label = urow.map(|u| u.tokens_label.clone()).unwrap_or_else(|| "0 tok".into());
        let cost_label = urow.map(|u| u.cost_label.clone()).unwrap_or_else(|| "$0.00".into());
        let has_err = errs.contains_key(&a.id);
        let tamagotchi = crate::patio_093::compute_tamagotchi_stats(
            reachable,
            a.running,
            thinking,
            has_err,
            usage_pct,
            pend_apr,
            if last_preview.is_empty() { 0 } else { 1 },
        );
        items.push(AgentStatusItem {
            id: a.id.clone(),
            fw_id: crate::agent_router::to_fw_agent_id(&a.id).into(),
            backend,
            model,
            reachable,
            status_detail,
            thinking,
            unread,
            last_error: errs.get(&a.id).cloned(),
            last_preview,
            usage_pct,
            tokens_label,
            cost_label,
            pending_approvals: pend_apr,
            tamagotchi,
        });
    }
    AgentsStatusSnapshot {
        stt_ready,
        stt_detail,
        agents: items,
    }
}

fn recent_turns_for_seed(hub: &PatioBridgeHub, canonical: &str) -> Vec<(String, String)> {
    let dms = hub.dms.lock().unwrap();
    let Some(t) = dms.threads.get(canonical) else {
        return Vec::new();
    };
    let end = t.messages.len().saturating_sub(1);
    let start = end.saturating_sub(8);
    t.messages[start..end]
        .iter()
        .map(|m| {
            let role = if m.sender == "owner" { "user" } else { "assistant" };
            (role.to_string(), m.body.clone())
        })
        .collect()
}

fn spawn_agent_dispatch(
    app: Option<AppHandle>,
    hub: PatioBridgeState,
    router: crate::agent_router::AgentRouterState,
    agent_id: String,
    prompt: String,
) {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    if !try_acquire_slot(&hub.in_flight_agents, MAX_IN_FLIGHT_AGENTS) {
        let err_msg = "Hub busy (too many concurrent agent requests); retry shortly".to_string();
        hub.last_error.lock().unwrap().insert(canonical.clone(), err_msg.clone());
        let msg = append_agent_reply(&hub, &canonical, &err_msg);
        if let Some(a) = app {
            let _ = a.emit("patio-bridge-dm", json!({ "agent": canonical, "message": msg, "thinking": false }));
        }
        return;
    }
    hub.last_error.lock().unwrap().remove(&canonical);
    hub.thinking.lock().unwrap().insert(canonical.clone(), std::time::Instant::now());
    if let Some(ref a) = app {
        let _ = a.emit("patio-bridge-dm", json!({ "agent": canonical, "thinking": true }));
    }
    let prior = recent_turns_for_seed(&hub, &canonical);
    std::thread::spawn(move || {
        let _guard = DispatchGuard {
            hub: Arc::clone(&hub),
            agent_id: canonical.clone(),
        };
        crate::agent_router::seed_history_if_empty(&router, &canonical, &prior);
        let (reply_text, err_opt) = match crate::agent_router::dispatch_to_agent(&router, &canonical, &prompt) {
            Ok(res) => (res.reply, None),
            Err(err) => {
                let clean = crate::agent_router::sanitize_backend_error("agent", &err);
                (clean.clone(), Some(clean))
            }
        };
        if let Some(ref e) = err_opt {
            hub.last_error.lock().unwrap().insert(canonical.clone(), e.clone());
        } else {
            hub.last_error.lock().unwrap().remove(&canonical);
        }
        let msg = append_agent_reply(&hub, &canonical, &reply_text);
        drop(_guard);
        if let Some(a) = app {
            let _ = a.emit(
                "patio-bridge-dm",
                json!({ "agent": canonical, "message": msg, "thinking": false, "last_error": err_opt }),
            );
            let _ = a.emit("patio-bridge-status", status_snapshot(&hub));
        }
    });
}

#[derive(Debug)]
pub enum VoiceDmOutcome {
    Created { message_id: String, transcript: String },
    BadRequest(&'static str),
    SttError(String),
}

/// Validates audio payload (WAV or raw 16 kHz mono PCM16 LE), runs STT, persists the owner voice
/// message, and returns Created so caller can respond 201 and trigger async agent dispatch.
pub fn process_voice_dm_audio<F>(
    hub: &PatioBridgeHub,
    agent_raw: &str,
    raw_audio: &[u8],
    stt_fn: F,
) -> VoiceDmOutcome
where
    F: FnOnce(&[u8]) -> Result<String, String>,
{
    if !is_valid_agent_id(agent_raw) {
        return VoiceDmOutcome::BadRequest("invalid_agent");
    }
    if raw_audio.is_empty() || raw_audio.len() > MAX_VOICE_BYTES {
        return VoiceDmOutcome::BadRequest("invalid_audio_size");
    }
    let wav_owned: Vec<u8>;
    let wav_slice: &[u8] = if raw_audio.len() >= 44 && &raw_audio[0..4] == b"RIFF" && &raw_audio[8..12] == b"WAVE" {
        raw_audio
    } else {
        if raw_audio.len() < 3200 || (raw_audio.len() % 2) != 0 {
            return VoiceDmOutcome::BadRequest("invalid_pcm_audio");
        }
        wav_owned = crate::voice_gw::pcm16_le_to_wav(raw_audio, 16000);
        &wav_owned
    };
    let transcript_raw = match stt_fn(wav_slice) {
        Ok(t) => t,
        Err(e) => {
            let canonical = crate::agent_router::normalize_agent_id(agent_raw);
            hub.last_error.lock().unwrap().insert(canonical, e.clone());
            return VoiceDmOutcome::SttError(e);
        }
    };
    let trimmed = transcript_raw.trim();
    if trimmed.is_empty() {
        return VoiceDmOutcome::SttError("No speech detected in audio".into());
    }
    let (short_body, _) = truncate_utf8_bytes(trimmed, MAX_POST_BODY_BYTES);
    let cid = generate_uuid_v4();
    match accept_dm_post_with_via(hub, agent_raw, &short_body, Some(&cid), "voice") {
        DmPostOutcome::Created(id) => VoiceDmOutcome::Created {
            message_id: id,
            transcript: short_body,
        },
        DmPostOutcome::BadRequest(code) => VoiceDmOutcome::BadRequest(code),
        _ => VoiceDmOutcome::BadRequest("voice_queue_failed"),
    }
}

fn parse_query_params(url: &str) -> (&str, HashMap<String, String>) {
    let mut map = HashMap::new();
    let Some((path, qs)) = url.split_once('?') else {
        return (url, map);
    };
    for pair in qs.split('&') {
        if let Some((k, v)) = pair.split_once('=') {
            map.insert(k.to_string(), v.to_string());
        }
    }
    (path, map)
}

fn json_response(status: u16, body: String, extra_auth_hdr: bool) -> tiny_http::Response<std::io::Cursor<Vec<u8>>> {
    let mut resp = tiny_http::Response::from_string(body).with_status_code(status);
    if let Ok(h) = tiny_http::Header::from_bytes(&b"Content-Type"[..], &b"application/json"[..]) {
        resp = resp.with_header(h);
    }
    if let Ok(h) = tiny_http::Header::from_bytes(&b"Cache-Control"[..], &b"no-store"[..]) {
        resp = resp.with_header(h);
    }
    if extra_auth_hdr {
        if let Ok(h) = tiny_http::Header::from_bytes(
            &b"WWW-Authenticate"[..],
            &b"Bearer realm=\"Patio device\""[..],
        ) {
            resp = resp.with_header(h);
        }
    }
    resp
}

pub fn start_server(
    app: AppHandle,
    hub: PatioBridgeState,
    agents: crate::agents::AgentsState,
    router: crate::agent_router::AgentRouterState,
    stopping: Arc<AtomicBool>,
) {
    std::thread::spawn(move || {
        while !stopping.load(Ordering::SeqCst) {
            let (enabled, port) = {
                let c = hub.config.lock().unwrap();
                (c.enabled, c.port)
            };
            if !enabled {
                hub.listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_millis(500));
                continue;
            }
            let bind_addr = format!("0.0.0.0:{}", port);
            let Ok(server) = tiny_http::Server::http(&bind_addr) else {
                hub.listening.store(false, Ordering::SeqCst);
                std::thread::sleep(Duration::from_secs(2));
                continue;
            };
            hub.listening.store(true, Ordering::SeqCst);
            let _ = app.emit("patio-bridge-status", status_snapshot(&hub));

            while !stopping.load(Ordering::SeqCst) {
                {
                    let c = hub.config.lock().unwrap();
                    if !c.enabled || c.port != port {
                        break;
                    }
                }
                let Ok(Some(mut req)) = server.recv_timeout(Duration::from_millis(250)) else {
                    continue;
                };
                let method = req.method().as_str().to_string();
                let url = req.url().to_string();
                let (path, params) = parse_query_params(&url);

                if method == "GET" && path == "/api/device/health" {
                    let body = json!({
                        "ok": true,
                        "service": "ai-buddy-patio-bridge",
                        "port": port,
                    })
                    .to_string();
                    let _ = req.respond(json_response(200, body, false));
                    continue;
                }

                if method == "POST" && path == "/api/mcp" {
                    let is_loopback = req.remote_addr().map(|addr| addr.ip().is_loopback()).unwrap_or(false);
                    let auth_hdr = req.headers().iter().find(|h| h.field.as_str().as_str().eq_ignore_ascii_case("authorization")).map(|h| h.value.as_str().to_string());
                    let origin_hdr = req.headers().iter().find(|h| h.field.as_str().as_str().eq_ignore_ascii_case("origin")).map(|h| h.value.as_str().to_string());
                    let expected = hub.token.lock().unwrap().clone();
                    match crate::patio_093::check_mcp_auth(is_loopback, auth_hdr.as_deref(), &expected, origin_hdr.as_deref()) {
                        crate::patio_093::McpAuthOutcome::Allowed => {}
                        crate::patio_093::McpAuthOutcome::ForbiddenOrigin => {
                            let body = json!({"jsonrpc":"2.0","id":null,"error":{"code":-32000,"message":"Forbidden origin"}}).to_string();
                            let _ = req.respond(json_response(403, body, false));
                            continue;
                        }
                        crate::patio_093::McpAuthOutcome::Unauthorized => {
                            let body = json!({"jsonrpc":"2.0","id":null,"error":{"code":-32000,"message":"Unauthorized: localhost or valid Bearer token required"}}).to_string();
                            let _ = req.respond(json_response(401, body, true));
                            continue;
                        }
                    }
                    let ct_ok = req.headers().iter().any(|h| {
                        h.field.as_str().as_str().eq_ignore_ascii_case("content-type")
                            && h.value.as_str().trim().to_ascii_lowercase().starts_with("application/json")
                    });
                    if !ct_ok {
                        let body = json!({"jsonrpc":"2.0","id":null,"error":{"code":-32600,"message":"Content-Type must be application/json"}}).to_string();
                        let _ = req.respond(json_response(415, body, false));
                        continue;
                    }
                    let mut raw_body = Vec::new();
                    let _ = req.as_reader().take((crate::patio_093::MAX_MCP_BODY_BYTES + 1) as u64).read_to_end(&mut raw_body);
                    if raw_body.len() > crate::patio_093::MAX_MCP_BODY_BYTES {
                        let body = json!({"jsonrpc":"2.0","id":null,"error":{"code":-32600,"message":"Payload too large"}}).to_string();
                        let _ = req.respond(json_response(413, body, false));
                        continue;
                    }
                    let resp_val = crate::patio_093::handle_mcp_jsonrpc(
                        &raw_body,
                        &hub,
                        &agents,
                        &router,
                        Some(app.clone()),
                        |r, aid, prompt| crate::agent_router::dispatch_to_agent(r, aid, prompt),
                    );
                    let _ = req.respond(json_response(200, resp_val.to_string(), false));
                    continue;
                }

                let auth_hdr = req
                    .headers()
                    .iter()
                    .find(|h| h.field.as_str().as_str().eq_ignore_ascii_case("authorization"))
                    .map(|h| h.value.as_str().to_string());
                let expected = hub.token.lock().unwrap().clone();
                if !verify_bearer(auth_hdr.as_deref(), &expected) {
                    let body = json!({ "error": "Invalid device token" }).to_string();
                    let _ = req.respond(json_response(401, body, true));
                    continue;
                }

                {
                    let now_iso = now_iso8601_utc();
                    let mut cnt = hub.requests_served.lock().unwrap();
                    *cnt = cnt.saturating_add(1);
                    *hub.last_device_poll.lock().unwrap() = now_iso.clone();
                    let hdr_pairs: Vec<(&str, &str)> = req.headers().iter().map(|h| (h.field.as_str().as_str(), h.value.as_str())).collect();
                    let mut tel = hub.telemetry.lock().unwrap();
                    let _ = crate::patio_093::apply_telemetry_headers(&mut tel, hdr_pairs, &now_iso);
                }

                if method == "GET" && path == "/api/device/feed" {
                    let body = build_feed_json(&hub, &agents);
                    let _ = req.respond(json_response(200, body, false));
                    let _ = app.emit("patio-bridge-status", status_snapshot(&hub));
                    continue;
                }

                if method == "GET" && path == "/api/device/dm" {
                    let agent = params.get("agent").cloned().unwrap_or_default();
                    if !is_valid_agent_id(&agent) {
                        let body = json!({"ok":false,"error":{"code":"invalid_agent","retryable":false}}).to_string();
                        let _ = req.respond(json_response(400, body, false));
                        continue;
                    }
                    let limit = params
                        .get("limit")
                        .and_then(|v| v.parse::<usize>().ok())
                        .unwrap_or(6);
                    let body = build_dm_get_json_with_router(&hub, Some(&router), &agent, limit);
                    let _ = req.respond(json_response(200, body, false));
                    continue;
                }

                if method == "POST" && path == "/api/device/dm" {
                    let mut raw_body = Vec::new();
                    let _ = req.as_reader().take(4096).read_to_end(&mut raw_body);
                    let Ok(v) = serde_json::from_slice::<Value>(&raw_body) else {
                        let body = json!({"ok":false,"error":{"code":"invalid_json","retryable":false}}).to_string();
                        let _ = req.respond(json_response(400, body, false));
                        continue;
                    };
                    let agent = v.get("agent").and_then(|x| x.as_str()).unwrap_or("");
                    let msg_body = v.get("body").and_then(|x| x.as_str()).unwrap_or("");
                    let client_msg_id = v.get("client_msg_id").and_then(|x| x.as_str());

                    match accept_dm_post(&hub, agent, msg_body, client_msg_id) {
                        DmPostOutcome::Created(id) => {
                            let canonical = crate::agent_router::normalize_agent_id(agent);
                            let resp = json!({ "ok": true, "id": id }).to_string();
                            let _ = req.respond(json_response(201, resp, false));
                            let _ = app.emit(
                                "patio-bridge-dm",
                                json!({ "agent": canonical, "owner_sent": msg_body }),
                            );
                            spawn_agent_dispatch(
                                Some(app.clone()),
                                Arc::clone(&hub),
                                Arc::clone(&router),
                                canonical,
                                msg_body.to_string(),
                            );
                        }
                        DmPostOutcome::Duplicate => {
                            let resp = json!({ "duplicate": true }).to_string();
                            let _ = req.respond(json_response(200, resp, false));
                        }
                        DmPostOutcome::Conflict => {
                            let resp = json!({"ok":false,"error":{"code":"conflict","retryable":false}}).to_string();
                            let _ = req.respond(json_response(409, resp, false));
                        }
                        DmPostOutcome::BadRequest(code) => {
                            let resp = json!({"ok":false,"error":{"code":code,"retryable":false}}).to_string();
                            let _ = req.respond(json_response(400, resp, false));
                        }
                    }
                    continue;
                }

                if method == "GET" && path == "/api/device/agents/status" {
                    let snap = build_agents_status_snapshot(&hub, &agents, &router);
                    let body = serde_json::to_string(&snap).unwrap_or_else(|_| "{}".into());
                    let _ = req.respond(json_response(200, body, false));
                    continue;
                }

                if method == "POST" && path == "/api/device/dm/voice" {
                    if !try_acquire_slot(&hub.in_flight_voice, MAX_IN_FLIGHT_VOICE) {
                        let body = json!({"ok":false,"error":{"code":"busy","retryable":true}}).to_string();
                        let mut resp = json_response(429, body, false);
                        if let Ok(h) = tiny_http::Header::from_bytes(&b"Connection"[..], &b"close"[..]) {
                            resp = resp.with_header(h);
                        }
                        let _ = req.respond(resp);
                        continue;
                    }
                    let voice_agent = params.get("agent").cloned().unwrap_or_default();
                    let hub_c = Arc::clone(&hub);
                    let router_c = Arc::clone(&router);
                    let app_c = app.clone();
                    let slot_counter = Arc::clone(&hub.in_flight_voice);
                    std::thread::spawn(move || {
                        let _slot = VoiceSlotGuard { counter: slot_counter };
                        let mut raw_audio = Vec::new();
                        let read_res = req
                            .as_reader()
                            .take((MAX_VOICE_BYTES as u64) + 1)
                            .read_to_end(&mut raw_audio);
                        if read_res.is_err() || raw_audio.len() > MAX_VOICE_BYTES {
                            let body = json!({"ok":false,"error":{"code":"invalid_audio_size","retryable":false}}).to_string();
                            let _ = req.respond(json_response(400, body, false));
                            return;
                        }
                        match process_voice_dm_audio(&hub_c, &voice_agent, &raw_audio, crate::voice_gw::stt_transcribe_wav_bytes) {
                            VoiceDmOutcome::Created { message_id, transcript } => {
                                let canonical = crate::agent_router::normalize_agent_id(&voice_agent);
                                let resp = json!({
                                    "ok": true,
                                    "message_id": message_id,
                                    "transcript": transcript,
                                    "thinking": true,
                                }).to_string();
                                let _ = req.respond(json_response(201, resp, false));
                                let _ = app_c.emit("patio-bridge-dm", json!({ "agent": canonical, "owner_sent": transcript, "via": "voice", "thinking": true }));
                                spawn_agent_dispatch(Some(app_c), hub_c, router_c, canonical, transcript);
                            }
                            VoiceDmOutcome::BadRequest(code) => {
                                let body = json!({"ok":false,"error":{"code":code,"retryable":false}}).to_string();
                                let _ = req.respond(json_response(400, body, false));
                            }
                            VoiceDmOutcome::SttError(msg) => {
                                let body = json!({"ok":false,"error":{"code":"stt_failed","message":msg,"retryable":true}}).to_string();
                                let _ = req.respond(json_response(503, body, false));
                            }
                        }
                    });
                    continue;
                }

                if method == "GET" && path == "/api/device/approvals" {
                    let now_u = crate::patio_092::now_unix_secs();
                    let now_iso = now_iso8601_utc();
                    let snap = hub.approvals.lock().unwrap().snapshot(now_u, &now_iso);
                    let body = serde_json::to_string(&snap).unwrap_or_else(|_| "{}".into());
                    let _ = req.respond(json_response(200, body, false));
                    continue;
                }

                if method == "POST" && path == "/api/device/approvals" {
                    let mut raw = String::new();
                    let mut limited = req.as_reader().take(8192);
                    if limited.read_to_string(&mut raw).is_err() {
                        let body = json!({"ok":false,"error":{"code":"bad_body","retryable":false}}).to_string();
                        let _ = req.respond(json_response(400, body, false));
                        continue;
                    }
                    let parsed: Result<crate::patio_092::ApprovalCreateInput, _> = serde_json::from_str(&raw);
                    match parsed {
                        Ok(input) => {
                            let now_u = crate::patio_092::now_unix_secs();
                            let now_iso = now_iso8601_utc();
                            let fallback_id = generate_uuid_v4();
                            let res = hub.approvals.lock().unwrap().create(input, now_u, &now_iso, fallback_id);
                            match res {
                                Ok(item) => {
                                    let snap = hub.approvals.lock().unwrap().snapshot(now_u, &now_iso);
                                    let _ = app.emit("patio-bridge-approvals", &snap);
                                    let body = json!({"ok":true,"approval":item}).to_string();
                                    let _ = req.respond(json_response(201, body, false));
                                }
                                Err(code) => {
                                    let body = json!({"ok":false,"error":{"code":code,"retryable":false}}).to_string();
                                    let _ = req.respond(json_response(400, body, false));
                                }
                            }
                        }
                        Err(_) => {
                            let body = json!({"ok":false,"error":{"code":"invalid_json","retryable":false}}).to_string();
                            let _ = req.respond(json_response(400, body, false));
                        }
                    }
                    continue;
                }

                if method == "POST" && path.starts_with("/api/device/approvals/") && path.ends_with("/resolve") {
                    let id_part = &path["/api/device/approvals/".len()..path.len() - "/resolve".len()];
                    let mut raw = String::new();
                    let mut limited = req.as_reader().take(4096);
                    if id_part.is_empty() || id_part.contains('/') || limited.read_to_string(&mut raw).is_err() {
                        let body = json!({"ok":false,"error":{"code":"bad_request","retryable":false}}).to_string();
                        let _ = req.respond(json_response(400, body, false));
                        continue;
                    }
                    let v: Value = serde_json::from_str(&raw).unwrap_or(Value::Null);
                    let decision = v.get("decision").and_then(|x| x.as_str()).unwrap_or("");
                    let source = v.get("source").and_then(|x| x.as_str()).unwrap_or("");
                    let now_u = crate::patio_092::now_unix_secs();
                    let now_iso = now_iso8601_utc();
                    let outcome = hub.approvals.lock().unwrap().resolve(id_part, decision, source, now_u, &now_iso);
                    let snap = hub.approvals.lock().unwrap().snapshot(now_u, &now_iso);
                    let _ = app.emit("patio-bridge-approvals", &snap);
                    match outcome {
                        crate::patio_092::ResolveOutcome::Approved => {
                            let body = json!({"ok":true,"status":"approved","id":id_part}).to_string();
                            let _ = req.respond(json_response(200, body, false));
                        }
                        crate::patio_092::ResolveOutcome::Denied => {
                            let body = json!({"ok":true,"status":"denied","id":id_part}).to_string();
                            let _ = req.respond(json_response(200, body, false));
                        }
                        crate::patio_092::ResolveOutcome::VoiceCannotApprove => {
                            let body = json!({"ok":false,"error":{"code":"voice_cannot_approve","retryable":false}}).to_string();
                            let _ = req.respond(json_response(403, body, false));
                        }
                        crate::patio_092::ResolveOutcome::Expired => {
                            let body = json!({"ok":false,"error":{"code":"expired","retryable":false}}).to_string();
                            let _ = req.respond(json_response(410, body, false));
                        }
                        crate::patio_092::ResolveOutcome::InvalidDecision => {
                            let body = json!({"ok":false,"error":{"code":"invalid_decision","retryable":false}}).to_string();
                            let _ = req.respond(json_response(400, body, false));
                        }
                        crate::patio_092::ResolveOutcome::NotFound => {
                            let body = json!({"ok":false,"error":{"code":"not_found","retryable":false}}).to_string();
                            let _ = req.respond(json_response(404, body, false));
                        }
                    }
                    continue;
                }

                if (method == "GET" || method == "POST") && path == "/api/device/dm/tts" {
                    let mut thread_id = params
                        .get("agent")
                        .or_else(|| params.get("thread_id"))
                        .cloned()
                        .unwrap_or_default();
                    let mut msg_id = params.get("msg_id").cloned().unwrap_or_default();
                    let mut direct_text = String::new();
                    if method == "POST" {
                        let mut raw = String::new();
                        let mut limited = req.as_reader().take(4096);
                        if limited.read_to_string(&mut raw).is_ok() {
                            if let Ok(v) = serde_json::from_str::<Value>(&raw) {
                                if thread_id.is_empty() {
                                    thread_id = v.get("agent").or_else(|| v.get("thread_id")).and_then(|x| x.as_str()).unwrap_or("").to_string();
                                }
                                if msg_id.is_empty() {
                                    msg_id = v.get("msg_id").and_then(|x| x.as_str()).unwrap_or("").to_string();
                                }
                                if let Some(t) = v.get("text").and_then(|x| x.as_str()) {
                                    direct_text = t.to_string();
                                }
                            }
                        }
                    }
                    let text_to_speak = if !direct_text.trim().is_empty() {
                        Some(direct_text)
                    } else if !thread_id.is_empty() {
                        let canonical = crate::agent_router::normalize_agent_id(&thread_id);
                        let dms = hub.dms.lock().unwrap();
                        dms.threads.get(&canonical).and_then(|t| {
                            if !msg_id.is_empty() {
                                t.messages.iter().find(|m| m.id == msg_id).map(|m| m.body.clone())
                            } else {
                                t.messages.iter().rev().find(|m| m.sender == "agent").map(|m| m.body.clone())
                            }
                        })
                    } else {
                        None
                    };
                    let Some(speak_text) = text_to_speak else {
                        let body = json!({"ok":false,"error":{"code":"tts_message_not_found","retryable":false}}).to_string();
                        let _ = req.respond(json_response(404, body, false));
                        continue;
                    };
                    let cache_key = if !msg_id.is_empty() {
                        format!("msg:{}", msg_id)
                    } else {
                        format!("txt:{}", crate::patio_092::sanitize_tts_text(&speak_text))
                    };
                    let cached = hub.tts_cache.lock().unwrap().get(&cache_key);
                    let wav_res = match cached {
                        Some(bytes) => Ok(bytes),
                        None => {
                            let res = crate::patio_092::synthesize_wav_16k_mono(&speak_text);
                            if let Ok(ref bytes) = res {
                                hub.tts_cache.lock().unwrap().insert(cache_key, bytes.clone());
                            }
                            res
                        }
                    };
                    match wav_res {
                        Ok(wav) => {
                            let mut resp = tiny_http::Response::from_data(wav);
                            if let Ok(h) = tiny_http::Header::from_bytes(&b"Content-Type"[..], &b"audio/wav"[..]) {
                                resp.add_header(h);
                            }
                            if let Ok(h) = tiny_http::Header::from_bytes(&b"Cache-Control"[..], &b"no-store"[..]) {
                                resp.add_header(h);
                            }
                            let _ = req.respond(resp);
                        }
                        Err(err) => {
                            let body = json!({"ok":false,"error":{"code":"tts_failed","message":err,"retryable":true}}).to_string();
                            let _ = req.respond(json_response(503, body, false));
                        }
                    }
                    continue;
                }

                if method == "GET" && path == "/api/device/ota/manifest" {
                    match build_ota_manifest(&hub) {
                        Ok((manifest, _)) => {
                            let body = serde_json::to_string(&manifest).unwrap_or_else(|_| "{}".into());
                            let _ = req.respond(json_response(200, body, false));
                        }
                        Err(_) => {
                            let body = json!({"ok":false,"error":{"code":"no_ota_staged","retryable":false}}).to_string();
                            let _ = req.respond(json_response(404, body, false));
                        }
                    }
                    continue;
                }

                if method == "GET" && path == "/api/device/ota/bin" {
                    match build_ota_manifest(&hub) {
                        Ok((manifest, bin_path)) => match fs::File::open(&bin_path) {
                            Ok(file) => {
                                let mut resp = tiny_http::Response::from_file(file);
                                if let Ok(h) = tiny_http::Header::from_bytes(
                                    &b"Content-Type"[..],
                                    &b"application/octet-stream"[..],
                                ) {
                                    resp.add_header(h);
                                }
                                if let Ok(h) = tiny_http::Header::from_bytes(
                                    &b"Cache-Control"[..],
                                    &b"no-store"[..],
                                ) {
                                    resp.add_header(h);
                                }
                                if let Ok(h) = tiny_http::Header::from_bytes(
                                    &b"X-Firmware-SHA256"[..],
                                    manifest.sha256.as_bytes(),
                                ) {
                                    resp.add_header(h);
                                }
                                let _ = req.respond(resp);
                            }
                            Err(_) => {
                                let body = json!({"ok":false,"error":{"code":"ota_read_error","retryable":false}}).to_string();
                                let _ = req.respond(json_response(404, body, false));
                            }
                        },
                        Err(_) => {
                            let body = json!({"ok":false,"error":{"code":"no_ota_staged","retryable":false}}).to_string();
                            let _ = req.respond(json_response(404, body, false));
                        }
                    }
                    continue;
                }

                let body = json!({"ok":false,"error":{"code":"not_found","retryable":false}}).to_string();
                let _ = req.respond(json_response(404, body, false));
            }
            hub.listening.store(false, Ordering::SeqCst);
        }
    });
}

#[cfg(unix)]
fn serial_exchange(port: &str, commands: &[String], wait_after_last_ms: u64) -> Result<String, String> {
    use std::ffi::CString;

    let c_port = CString::new(port).map_err(|_| "Invalid serial port path".to_string())?;
    let fd = unsafe { libc::open(c_port.as_ptr(), libc::O_RDWR | libc::O_NOCTTY | libc::O_NONBLOCK) };
    if fd < 0 {
        return Err(format!("Could not open serial port {}", port));
    }

    let result = (|| -> Result<String, String> {
        let mut tio: libc::termios = unsafe { std::mem::zeroed() };
        if unsafe { libc::tcgetattr(fd, &mut tio) } != 0 {
            return Err("tcgetattr failed on serial port".into());
        }
        tio.c_iflag = 0;
        tio.c_oflag = 0;
        tio.c_cflag = libc::CS8 | libc::CREAD | libc::CLOCAL;
        tio.c_lflag = 0;
        unsafe {
            libc::cfsetispeed(&mut tio, libc::B115200);
            libc::cfsetospeed(&mut tio, libc::B115200);
            if libc::tcsetattr(fd, libc::TCSANOW, &tio) != 0 {
                return Err("tcsetattr failed on serial port".into());
            }
        }
        std::thread::sleep(Duration::from_millis(120));

        // Drain stale bytes
        let mut drain = [0u8; 1024];
        loop {
            let n = unsafe { libc::read(fd, drain.as_mut_ptr() as *mut libc::c_void, drain.len()) };
            if n <= 0 {
                break;
            }
        }

        let mut captured = Vec::new();
        for (idx, cmd) in commands.iter().enumerate() {
            let line = format!("{}\r\n", cmd);
            let bytes = line.as_bytes();
            let mut written = 0;
            while written < bytes.len() {
                let n = unsafe {
                    libc::write(
                        fd,
                        bytes[written..].as_ptr() as *const libc::c_void,
                        bytes.len() - written,
                    )
                };
                if n < 0 {
                    std::thread::sleep(Duration::from_millis(15));
                    continue;
                }
                written += n as usize;
            }
            let wait_ms = if idx + 1 == commands.len() {
                wait_after_last_ms
            } else {
                260
            };
            let deadline = std::time::Instant::now() + Duration::from_millis(wait_ms);
            while std::time::Instant::now() < deadline {
                let mut buf = [0u8; 1024];
                let n = unsafe { libc::read(fd, buf.as_mut_ptr() as *mut libc::c_void, buf.len()) };
                if n > 0 {
                    captured.extend_from_slice(&buf[..n as usize]);
                } else {
                    std::thread::sleep(Duration::from_millis(25));
                }
            }
        }
        Ok(String::from_utf8_lossy(&captured).to_string())
    })();

    unsafe {
        libc::close(fd);
    }
    result
}

#[cfg(not(unix))]
fn serial_exchange(_port: &str, _commands: &[String], _wait_after_last_ms: u64) -> Result<String, String> {
    Err("USB serial provisioning is currently supported on macOS/Linux".into())
}

fn sanitize_serial_output(raw: &str, secret_token: &str) -> String {
    let mut s = raw.replace(secret_token, "[REDACTED]");
    // Keep only readable lines, trimming ANSI/CR noise
    let lines: Vec<String> = s
        .lines()
        .map(|l| l.trim_end_matches('\r').trim().to_string())
        .filter(|l| !l.is_empty())
        .collect();
    s = lines.join("\n");
    s
}

#[tauri::command]
pub fn patio_bridge_status(st: State<'_, PatioBridgeState>) -> PatioBridgeStatus {
    status_snapshot(&st)
}

#[tauri::command]
pub fn patio_bridge_set_config(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    enabled: Option<bool>,
    port: Option<u16>,
    patio_web_url: Option<String>,
    prefer_tailscale: Option<bool>,
) -> Result<PatioBridgeStatus, String> {
    {
        let mut cfg = st.config.lock().unwrap();
        if let Some(e) = enabled {
            cfg.enabled = e;
        }
        if let Some(p) = port {
            if p < 1024 {
                return Err("Port must be >= 1024".into());
            }
            cfg.port = p;
        }
        if let Some(u) = patio_web_url {
            let trimmed = u.trim().trim_end_matches('/').to_string();
            if !(trimmed.starts_with("https://") || trimmed.starts_with("http://")) {
                return Err("Patio URL must start with https:// or http://".into());
            }
            cfg.patio_web_url = trimmed;
        }
        if let Some(pt) = prefer_tailscale {
            cfg.prefer_tailscale = pt;
        }
        save_config(&cfg);
    }
    let snap = status_snapshot(&st);
    let _ = app.emit("patio-bridge-status", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn patio_bridge_rotate_token(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
) -> PatioBridgeStatus {
    let fresh = generate_hex_token_64();
    save_token(&fresh);
    *st.token.lock().unwrap() = fresh;
    let snap = status_snapshot(&st);
    let _ = app.emit("patio-bridge-status", &snap);
    snap
}

#[tauri::command]
pub fn patio_bridge_provision_serial(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    port: Option<String>,
) -> Result<SerialProvisionResult, String> {
    let target_port = match port.filter(|p| !p.trim().is_empty()) {
        Some(p) => p,
        None => list_serial_ports()
            .into_iter()
            .next()
            .ok_or_else(|| "No ESP32 USB serial port found (/dev/cu.usbmodem*)".to_string())?,
    };
    let snap = status_snapshot(&st);
    let tok = st.token.lock().unwrap().clone();
    if !is_valid_hex_token(&tok) {
        return Err("Bridge device token is not initialized".into());
    }
    let cmds = vec![
        format!("patio url {}", snap.bridge_url),
        format!("patio token {}", tok),
        "patio poll".to_string(),
        "patio status".to_string(),
    ];
    let raw = serial_exchange(&target_port, &cmds, 1800)?;
    let clean = sanitize_serial_output(&raw, &tok);
    let health_ok = clean.contains("health=OK") || clean.contains("http=200");
    let token_set = clean.contains("token=set") || !clean.contains("No token");
    let _ = app.emit("patio-bridge-status", status_snapshot(&st));
    Ok(SerialProvisionResult {
        ok: token_set,
        port: target_port,
        bridge_url: snap.bridge_url,
        health_ok,
        token_set,
        status_output: clean,
    })
}

#[tauri::command]
pub fn patio_bridge_serial_status(
    st: State<'_, PatioBridgeState>,
    port: Option<String>,
) -> Result<SerialProvisionResult, String> {
    let target_port = match port.filter(|p| !p.trim().is_empty()) {
        Some(p) => p,
        None => list_serial_ports()
            .into_iter()
            .next()
            .ok_or_else(|| "No ESP32 USB serial port found (/dev/cu.usbmodem*)".to_string())?,
    };
    let snap = status_snapshot(&st);
    let tok = st.token.lock().unwrap().clone();
    let raw = serial_exchange(&target_port, &["patio status".to_string()], 900)?;
    let clean = sanitize_serial_output(&raw, &tok);
    let health_ok = clean.contains("health=OK") || clean.contains("http=200");
    let token_set = clean.contains("token=set") && !clean.contains("No token");
    Ok(SerialProvisionResult {
        ok: true,
        port: target_port,
        bridge_url: snap.bridge_url,
        health_ok,
        token_set,
        status_output: clean,
    })
}

#[tauri::command]
pub fn patio_bridge_dms_get(st: State<'_, PatioBridgeState>, agent_id: String) -> DmThread {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    st.dms
        .lock()
        .unwrap()
        .threads
        .get(&canonical)
        .cloned()
        .unwrap_or_default()
}

#[tauri::command]
pub fn patio_bridge_dm_mark_read(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    agent_id: String,
) -> PatioBridgeStatus {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    {
        let mut dms = st.dms.lock().unwrap();
        if let Some(t) = dms.threads.get_mut(&canonical) {
            t.unread = 0;
            save_dms(&dms);
        }
    }
    let snap = status_snapshot(&st);
    let _ = app.emit("patio-bridge-status", &snap);
    snap
}

#[tauri::command]
pub fn patio_bridge_dm_send(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    router: State<'_, crate::agent_router::AgentRouterState>,
    agent_id: String,
    body: String,
) -> Result<DmThread, String> {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    let trimmed = body.trim();
    if trimmed.is_empty() {
        return Err("Message body cannot be empty".into());
    }
    let (short_body, _) = truncate_utf8_bytes(trimmed, MAX_POST_BODY_BYTES);
    match accept_dm_post(&st, &canonical, &short_body, Some(&generate_uuid_v4())) {
        DmPostOutcome::Created(_) => {
            spawn_agent_dispatch(
                Some(app),
                Arc::clone(&st),
                Arc::clone(&router),
                canonical.clone(),
                short_body,
            );
            Ok(st
                .dms
                .lock()
                .unwrap()
                .threads
                .get(&canonical)
                .cloned()
                .unwrap_or_default())
        }
        DmPostOutcome::BadRequest(c) => Err(format!("Invalid message: {}", c)),
        _ => Err("Could not queue DM".into()),
    }
}

#[tauri::command]
pub fn patio_open_window(app: AppHandle, st: State<'_, PatioBridgeState>) -> Result<(), String> {
    let url_str = st.config.lock().unwrap().patio_web_url.clone();
    if let Some(win) = app.get_webview_window("patio-microapp") {
        let _ = win.show();
        let _ = win.set_focus();
        return Ok(());
    }
    let parsed = tauri::Url::parse(&url_str).map_err(|e| format!("Invalid Patio URL: {}", e))?;
    tauri::WebviewWindowBuilder::new(&app, "patio-microapp", tauri::WebviewUrl::External(parsed))
        .title("AI Buddy · Patio")
        .inner_size(980.0, 720.0)
        .min_inner_size(480.0, 520.0)
        .resizable(true)
        .build()
        .map_err(|e| format!("Could not open Patio window: {}", e))?;
    Ok(())
}

#[tauri::command]
pub fn patio_bridge_ota_status(st: State<'_, PatioBridgeState>) -> OtaStatusView {
    ota_status_snapshot(&st)
}

#[tauri::command]
pub fn patio_bridge_ota_stage(
    st: State<'_, PatioBridgeState>,
    bin_path: String,
    version: Option<String>,
    build_variant: Option<String>,
    notes: Option<String>,
) -> Result<OtaStatusView, String> {
    let trimmed = bin_path.trim();
    if trimmed.is_empty() {
        return Err("Binary path cannot be empty".into());
    }
    let path = PathBuf::from(trimmed);
    if !path.is_file() {
        return Err("Firmware .bin file not found".into());
    }
    let (_sha, size) = crate::fw_updater::sha256_file(&path)?;
    if size == 0 || size > crate::fw_updater::MAX_APP_SIZE_BYTES {
        return Err(format!(
            "Binary size {} B out of budget (max {} B)",
            size,
            crate::fw_updater::MAX_APP_SIZE_BYTES
        ));
    }
    let embedded_ver = read_esp_app_desc_version(&path);
    let file_meta = parse_bin_filename_meta(&path);
    let resolved_ver = version
        .map(|v| v.trim().to_string())
        .filter(|v| parse_semver_key(v).is_some())
        .or(embedded_ver)
        .or_else(|| file_meta.as_ref().map(|(v, _)| v.clone()))
        .ok_or_else(|| "Could not determine valid semver version from .bin header or filename".to_string())?;
    let resolved_var = build_variant
        .map(|v| v.trim().to_string())
        .filter(|v| !v.is_empty())
        .or_else(|| file_meta.map(|(_, var)| var))
        .unwrap_or_else(|| "custom".into());
    let cfg = OtaStagedConfig {
        bin_path: path.to_string_lossy().into(),
        version: resolved_ver,
        build_variant: resolved_var,
        notes: notes.unwrap_or_default().trim().to_string(),
    };
    {
        let mut guard = st.ota.lock().unwrap();
        *guard = Some(cfg);
        save_ota_staged(&guard);
    }
    Ok(ota_status_snapshot(&st))
}

#[tauri::command]
pub fn patio_bridge_ota_auto_detect(st: State<'_, PatioBridgeState>) -> OtaStatusView {
    let detected = auto_detect_ota_binary();
    if detected.is_some() {
        let mut guard = st.ota.lock().unwrap();
        *guard = detected;
        save_ota_staged(&guard);
    }
    ota_status_snapshot(&st)
}

pub fn clear_ota_staged(hub: &PatioBridgeHub) -> OtaStatusView {
    {
        let mut guard = hub.ota.lock().unwrap();
        *guard = None;
        save_ota_staged(&guard);
    }
    ota_status_snapshot(hub)
}

#[tauri::command]
pub fn patio_bridge_ota_clear(st: State<'_, PatioBridgeState>) -> OtaStatusView {
    clear_ota_staged(&st)
}

#[tauri::command]
pub fn patio_bridge_agents_status(
    st: State<'_, PatioBridgeState>,
    agents: State<'_, crate::agents::AgentsState>,
    router: State<'_, crate::agent_router::AgentRouterState>,
) -> AgentsStatusSnapshot {
    build_agents_status_snapshot(&st, &agents, &router)
}

#[tauri::command]
pub fn patio_bridge_dm_retry(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    router: State<'_, crate::agent_router::AgentRouterState>,
    agent_id: String,
) -> Result<DmThread, String> {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    let last_owner_body = {
        let dms = st.dms.lock().unwrap();
        dms.threads
            .get(&canonical)
            .and_then(|t| t.messages.iter().rev().find(|m| m.sender == "owner"))
            .map(|m| m.body.clone())
    };
    let Some(prompt) = last_owner_body else {
        return Err("No previous user message to retry".into());
    };
    st.last_error.lock().unwrap().remove(&canonical);
    spawn_agent_dispatch(Some(app), Arc::clone(&st), Arc::clone(&router), canonical.clone(), prompt);
    Ok(st.dms.lock().unwrap().threads.get(&canonical).cloned().unwrap_or_default())
}

#[tauri::command]
pub fn patio_bridge_dm_clear(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    router: State<'_, crate::agent_router::AgentRouterState>,
    agent_id: String,
) -> DmThread {
    let canonical = crate::agent_router::normalize_agent_id(&agent_id);
    {
        let mut dms = st.dms.lock().unwrap();
        dms.threads.remove(&canonical);
        save_dms(&dms);
    }
    st.last_error.lock().unwrap().remove(&canonical);
    st.thinking.lock().unwrap().remove(&canonical);
    router.history.lock().unwrap().remove(&canonical);
    router.claude_sessions.lock().unwrap().remove(&canonical);
    let _ = app.emit("patio-bridge-dm", json!({ "agent": canonical, "cleared": true }));
    let _ = app.emit("patio-bridge-status", status_snapshot(&st));
    DmThread::default()
}


#[tauri::command]
pub fn patio_bridge_approvals_status(
    st: State<'_, PatioBridgeState>,
) -> crate::patio_092::ApprovalSnapshot {
    let now_u = crate::patio_092::now_unix_secs();
    let now_iso = now_iso8601_utc();
    st.approvals.lock().unwrap().snapshot(now_u, &now_iso)
}

#[tauri::command]
pub fn patio_bridge_approvals_create_test(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    agent_id: Option<String>,
    action: Option<String>,
    summary: Option<String>,
    risk: Option<String>,
    ttl_sec: Option<u64>,
) -> Result<crate::patio_092::ApprovalSnapshot, String> {
    let now_u = crate::patio_092::now_unix_secs();
    let now_iso = now_iso8601_utc();
    let fallback_id = generate_uuid_v4();
    let input = crate::patio_092::ApprovalCreateInput {
        id: None,
        agent_id: agent_id.unwrap_or_else(|| "codex".into()),
        action: action.unwrap_or_else(|| "Demo permission check".into()),
        summary: summary.unwrap_or_else(|| "Approve live demo action on AI Buddy watch".into()),
        risk: Some(risk.unwrap_or_else(|| "medium".into())),
        ttl_sec: Some(ttl_sec.unwrap_or(60)),
    };
    st.approvals
        .lock()
        .unwrap()
        .create(input, now_u, &now_iso, fallback_id)
        .map_err(|e| e.to_string())?;
    let snap = st.approvals.lock().unwrap().snapshot(now_u, &now_iso);
    let _ = app.emit("patio-bridge-approvals", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn patio_bridge_approvals_cancel(
    app: AppHandle,
    st: State<'_, PatioBridgeState>,
    id: String,
) -> crate::patio_092::ApprovalSnapshot {
    let now_u = crate::patio_092::now_unix_secs();
    let now_iso = now_iso8601_utc();
    st.approvals.lock().unwrap().cancel(&id, now_u, &now_iso);
    let snap = st.approvals.lock().unwrap().snapshot(now_u, &now_iso);
    let _ = app.emit("patio-bridge-approvals", &snap);
    snap
}

#[tauri::command]
pub fn patio_bridge_mcp_test(
    app: AppHandle,
    hub: State<'_, PatioBridgeState>,
    agents: State<'_, crate::agents::AgentsState>,
    router: State<'_, crate::agent_router::AgentRouterState>,
) -> Value {
    let body = json!({
        "jsonrpc": "2.0",
        "id": 1,
        "method": "tools/call",
        "params": { "name": "self.status", "arguments": {} }
    }).to_string();
    crate::patio_093::handle_mcp_jsonrpc(
        body.as_bytes(),
        &hub,
        &agents,
        &router,
        Some(app),
        |r, aid, prompt| crate::agent_router::dispatch_to_agent(r, aid, prompt),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn token_generation_and_constant_time_verify() {
        let t = generate_hex_token_64();
        assert!(is_valid_hex_token(&t));
        assert!(verify_bearer(Some(&format!("Bearer {}", t)), &t));
        assert!(verify_bearer(Some(&format!("Bearer {}", t.to_uppercase())), &t));
        assert!(!verify_bearer(Some("Bearer deadbeef"), &t));
        assert!(!verify_bearer(None, &t));
    }

    #[test]
    fn agent_id_and_uuid_validation() {
        assert!(is_valid_agent_id("claude_code"));
        assert!(is_valid_agent_id("hermes-pana"));
        assert!(!is_valid_agent_id(""));
        assert!(!is_valid_agent_id("_bad"));
        assert!(!is_valid_agent_id("Claude"));
        let u = generate_uuid_v4();
        assert!(is_valid_uuid(&u));
        assert!(!is_valid_uuid("not-a-uuid"));
    }

    #[test]
    fn utf8_truncation_is_char_boundary_safe() {
        let s = "hello 🚀 world";
        let (t, trunc) = truncate_utf8_bytes(s, 8);
        assert!(trunc);
        assert!(t.len() <= 8);
        assert_eq!(t, "hello ");
        let (full, trunc2) = truncate_utf8_bytes("short", 256);
        assert!(!trunc2);
        assert_eq!(full, "short");
    }

    #[test]
    fn dm_post_idempotency_and_conflict() {
        let hub = Arc::new(PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(generate_hex_token_64()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        });
        let cid = generate_uuid_v4();
        match accept_dm_post(&hub, "claude_code", "Status?", Some(&cid)) {
            DmPostOutcome::Created(id) => assert!(is_valid_uuid(&id)),
            other => panic!("expected Created, got {:?}", other),
        }
        assert_eq!(
            accept_dm_post(&hub, "claude_code", "Status?", Some(&cid)),
            DmPostOutcome::Duplicate
        );
        assert_eq!(
            accept_dm_post(&hub, "claude_code", "Different", Some(&cid)),
            DmPostOutcome::Conflict
        );
        let dm_json = build_dm_get_json(&hub, "claude_code", 6);
        let v: Value = serde_json::from_str(&dm_json).unwrap();
        assert_eq!(v["agent"], "claude_code");
        assert_eq!(v["messages"].as_array().unwrap().len(), 1);
        assert_eq!(v["messages"][0]["body"], "Status?");
    }

    #[test]
    fn feed_json_is_valid_and_bounded() {
        let hub = Arc::new(PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(generate_hex_token_64()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        });
        let agents = crate::agents::new_state();
        let feed = build_feed_json(&hub, &agents);
        assert!(feed.len() < MAX_FEED_BYTES);
        let v: Value = serde_json::from_str(&feed).unwrap();
        assert_eq!(v["agents"].as_array().unwrap().len(), 16);
    }

    #[test]
    fn tailscale_ip_cache_respects_ttl_and_caches_empty() {
        let mut cache = TailscaleIpCache::default();
        let ttl = Duration::from_secs(45);
        let t0 = Instant::now();
        let mut calls = 0usize;
        let ip1 = cache.get_or_refresh_with(t0, ttl, || { calls += 1; "100.64.0.10".to_string() });
        assert_eq!(ip1, "100.64.0.10");
        assert_eq!(calls, 1);
        let ip2 = cache.get_or_refresh_with(t0 + Duration::from_secs(30), ttl, || { calls += 1; "100.64.0.99".to_string() });
        assert_eq!(ip2, "100.64.0.10");
        assert_eq!(calls, 1);
        let ip3 = cache.get_or_refresh_with(t0 + Duration::from_secs(46), ttl, || { calls += 1; String::new() });
        assert_eq!(ip3, "");
        assert_eq!(calls, 2);
        let ip4 = cache.get_or_refresh_with(t0 + Duration::from_secs(60), ttl, || { calls += 1; "100.64.0.11".to_string() });
        assert_eq!(ip4, "");
        assert_eq!(calls, 2);
    }

    #[test]
    fn ota_manifest_unstaged_returns_err_and_staged_matches_sha256() {
        let hub = Arc::new(PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(generate_hex_token_64()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        });
        assert!(build_ota_manifest(&hub).is_err());

        let tmp = std::env::temp_dir().join("ai-buddy-0.9.0-overlay.bin");
        let payload = b"ESP32-S3-OTA-TEST-PAYLOAD-0.9.0";
        fs::write(&tmp, payload).unwrap();
        let (expected_sha, expected_sz) = crate::fw_updater::sha256_file(&tmp).unwrap();
        let (ver, var) = parse_bin_filename_meta(&tmp).unwrap();
        assert_eq!(ver, "0.9.0");
        assert_eq!(var, "overlay");
        assert!(parse_bin_filename_meta(std::path::Path::new("/tmp/random.bin")).is_none());
        assert!(parse_semver_key("0.10.0") > parse_semver_key("0.9.0"));

        *hub.ota.lock().unwrap() = Some(OtaStagedConfig {
            bin_path: tmp.to_string_lossy().into(),
            version: ver,
            build_variant: var,
            notes: "Online A/B OTA".into(),
        });

        let (manifest, path) = build_ota_manifest(&hub).unwrap();
        assert_eq!(path, tmp);
        assert_eq!(manifest.version, "0.9.0");
        assert_eq!(manifest.build_variant, "overlay");
        assert_eq!(manifest.size, expected_sz);
        assert_eq!(manifest.sha256, expected_sha);
        assert_eq!(manifest.url, "/api/device/ota/bin");

        // Ensure clearing does not deadlock and unstages cleanly
        let cleared = clear_ota_staged(&hub);
        assert!(!cleared.staged);

        let _ = fs::remove_file(&tmp);
    }

    #[test]
    fn ota_http_endpoints_enforce_auth_404_and_stream_verified_bin() {
        let token = generate_hex_token_64();
        let hub = Arc::new(PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(token.clone()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        });

        let server = tiny_http::Server::http("127.0.0.1:0").unwrap();
        let addr = server.server_addr().to_ip().unwrap();
        let hub_srv = Arc::clone(&hub);
        let srv_handle = std::thread::spawn(move || {
            for _ in 0..4 {
                let req = match server.recv_timeout(Duration::from_secs(3)) {
                    Ok(Some(r)) => r,
                    _ => break,
                };
                let url = req.url().to_string();
                let auth_hdr = req
                    .headers()
                    .iter()
                    .find(|h| h.field.as_str().as_str().eq_ignore_ascii_case("authorization"))
                    .map(|h| h.value.as_str().to_string());
                let expected = hub_srv.token.lock().unwrap().clone();
                if !verify_bearer(auth_hdr.as_deref(), &expected) {
                    let _ = req.respond(json_response(401, r#"{"error":"unauthorized"}"#.into(), true));
                    continue;
                }
                if url == "/api/device/ota/manifest" {
                    match build_ota_manifest(&hub_srv) {
                        Ok((m, _)) => {
                            let _ = req.respond(json_response(200, serde_json::to_string(&m).unwrap(), false));
                        }
                        Err(_) => {
                            let _ = req.respond(json_response(404, r#"{"ok":false}"#.into(), false));
                        }
                    }
                } else if url == "/api/device/ota/bin" {
                    match build_ota_manifest(&hub_srv) {
                        Ok((m, p)) => {
                            let f = fs::File::open(&p).unwrap();
                            let mut resp = tiny_http::Response::from_file(f);
                            resp.add_header(tiny_http::Header::from_bytes(&b"X-Firmware-SHA256"[..], m.sha256.as_bytes()).unwrap());
                            let _ = req.respond(resp);
                        }
                        Err(_) => {
                            let _ = req.respond(json_response(404, r#"{"ok":false}"#.into(), false));
                        }
                    }
                }
            }
        });

        let base = format!("http://{}", addr);
        let auth = format!("Bearer {}", token);

        // 1) Unauthorized -> 401
        let r1 = ureq::get(&format!("{}/api/device/ota/manifest", base)).call();
        assert!(matches!(r1, Err(ureq::Error::Status(401, _))));

        // 2) Authorized but no binary staged -> 404
        let r2 = ureq::get(&format!("{}/api/device/ota/manifest", base))
            .set("Authorization", &auth)
            .call();
        assert!(matches!(r2, Err(ureq::Error::Status(404, _))));

        // Stage a test binary
        let tmp = std::env::temp_dir().join("ai-buddy-0.9.1-overlay.bin");
        let payload = b"REAL-STREAM-VERIFY-BYTES-091-OTA";
        fs::write(&tmp, payload).unwrap();
        let (expected_sha, _) = crate::fw_updater::sha256_file(&tmp).unwrap();
        *hub.ota.lock().unwrap() = Some(OtaStagedConfig {
            bin_path: tmp.to_string_lossy().into(),
            version: "0.9.1".into(),
            build_variant: "overlay".into(),
            notes: "Test OTA".into(),
        });

        // 3) Manifest -> 200 JSON
        let r3 = ureq::get(&format!("{}/api/device/ota/manifest", base))
            .set("Authorization", &auth)
            .call()
            .unwrap();
        assert_eq!(r3.status(), 200);
        let m: OtaManifest = r3.into_json().unwrap();
        assert_eq!(m.version, "0.9.1");
        assert_eq!(m.size, payload.len() as u64);
        assert_eq!(m.sha256, expected_sha);

        // 4) Bin stream -> 200 bytes + matching SHA-256
        let r4 = ureq::get(&format!("{}/api/device/ota/bin", base))
            .set("Authorization", &auth)
            .call()
            .unwrap();
        assert_eq!(r4.status(), 200);
        assert_eq!(r4.header("X-Firmware-SHA256"), Some(expected_sha.as_str()));
        let mut streamed = Vec::new();
        r4.into_reader().read_to_end(&mut streamed).unwrap();
        assert_eq!(streamed, payload);

        let _ = srv_handle.join();
        let _ = fs::remove_file(&tmp);
    }

    #[test]
    fn voice_dm_validates_and_persists_wav_and_pcm() {
        let hub = PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(generate_hex_token_64()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        };
        // Invalid agent / empty / oversize
        assert!(matches!(process_voice_dm_audio(&hub, "_bad", &[0u8; 4000], |_| Ok("hi".into())), VoiceDmOutcome::BadRequest("invalid_agent")));
        assert!(matches!(process_voice_dm_audio(&hub, "hermes", &[], |_| Ok("hi".into())), VoiceDmOutcome::BadRequest("invalid_audio_size")));
        assert!(matches!(process_voice_dm_audio(&hub, "hermes", &vec![0u8; MAX_VOICE_BYTES + 1], |_| Ok("hi".into())), VoiceDmOutcome::BadRequest("invalid_audio_size")));
        assert!(matches!(process_voice_dm_audio(&hub, "hermes", &[0u8; 100], |_| Ok("hi".into())), VoiceDmOutcome::BadRequest("invalid_pcm_audio")));

        // Valid raw PCM16 LE -> wrapped to WAV -> transcribed -> persisted with via="voice"
        let pcm = vec![0u8; 3200];
        let out = process_voice_dm_audio(&hub, "hermes", &pcm, |wav| {
            assert_eq!(&wav[0..4], b"RIFF");
            assert_eq!(&wav[8..12], b"WAVE");
            Ok("Hola hermes desde voz".into())
        });
        match out {
            VoiceDmOutcome::Created { message_id, transcript } => {
                assert!(is_valid_uuid(&message_id));
                assert_eq!(transcript, "Hola hermes desde voz");
            }
            other => panic!("expected Created, got {:?}", other),
        }
        let dm_json = build_dm_get_json(&hub, "hermes", 6);
        let v: Value = serde_json::from_str(&dm_json).unwrap();
        assert_eq!(v["messages"][0]["via"], "voice");
        assert_eq!(v["messages"][0]["body"], "Hola hermes desde voz");
        assert_eq!(v["thinking"], false);

        // Valid WAV with STT error records last_error gracefully
        let wav = crate::voice_gw::pcm16_le_to_wav(&pcm, 16000);
        let err_out = process_voice_dm_audio(&hub, "hermes", &wav, |_| Err("STT offline".into()));
        assert!(matches!(err_out, VoiceDmOutcome::SttError(_)));
        let dm_json2 = build_dm_get_json(&hub, "hermes", 6);
        let v2: Value = serde_json::from_str(&dm_json2).unwrap();
        assert_eq!(v2["last_error"], "STT offline");
    }

    #[test]
    fn dispatch_guard_clears_thinking_and_slot_on_drop() {
        let hub = Arc::new(PatioBridgeHub {
            config: Mutex::new(PatioBridgeConfig::default()),
            listening: AtomicBool::new(false),
            token: Mutex::new(generate_hex_token_64()),
            dms: Mutex::new(PersistedDms::default()),
            ota: Mutex::new(None),
            requests_served: Mutex::new(0),
            last_device_poll: Mutex::new(String::new()),
            thinking: Mutex::new(HashMap::new()),
            last_error: Mutex::new(HashMap::new()),
            in_flight_agents: Arc::new(AtomicUsize::new(0)),
            in_flight_voice: Arc::new(AtomicUsize::new(0)),
            approvals: crate::patio_092::new_approval_mutex(),
            tts_cache: crate::patio_092::new_tts_cache_mutex(),
            telemetry: Mutex::new(crate::patio_093::DeviceTelemetry::default()),
        });
        assert!(try_acquire_slot(&hub.in_flight_agents, 1));
        assert!(!try_acquire_slot(&hub.in_flight_agents, 1));
        hub.thinking.lock().unwrap().insert("codex".into(), std::time::Instant::now());
        assert!(is_agent_thinking(&hub, "codex"));
        {
            let _g = DispatchGuard { hub: Arc::clone(&hub), agent_id: "codex".into() };
        }
        assert!(!is_agent_thinking(&hub, "codex"));
        assert_eq!(hub.in_flight_agents.load(Ordering::Acquire), 0);
    }
}
