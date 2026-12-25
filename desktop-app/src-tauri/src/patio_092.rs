//! AI Buddy 0.9.2 / Desktop 1.4.6 extensions for Patio Mac Bridge (:7435):
//! 1. Universal Physical Approval queue (#22, fail-safe PermissionRequest).
//! 2. Bidirectional Voice TTS synthesis (16 kHz mono s16le WAV via /usr/bin/say + ffmpeg, bounded cache).
//! 3. Multi-interface LAN / phone hotspot IP detection for event readiness.

use serde::{Deserialize, Serialize};
use std::collections::{HashMap, VecDeque};
use std::fs;
use std::path::PathBuf;
use std::process::Command;
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};

pub const MAX_PENDING_APPROVALS: usize = 16;
pub const MAX_APPROVAL_HISTORY: usize = 30;
pub const DEFAULT_APPROVAL_TTL_SEC: u64 = 60;
pub const MIN_APPROVAL_TTL_SEC: u64 = 5;
pub const MAX_APPROVAL_TTL_SEC: u64 = 300;

/// 44-byte WAV header + 14.4 s @ 16 kHz mono 16-bit PCM (32,000 B/s) = 460,844 B.
/// Comfortably fits in ESP32-S3 PSRAM and transfers fast over Wi-Fi or phone hotspot.
pub const MAX_TTS_WAV_BYTES: usize = 44 + 16_000 * 2 * 14 + 12_800;
pub const MAX_TTS_TEXT_CHARS: usize = 280;
pub const MAX_TTS_CACHE_ENTRIES: usize = 16;

pub fn now_unix_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn sanitize_single_line(s: &str, max_chars: usize) -> String {
    let mut out = String::new();
    let mut prev_space = false;
    for ch in s.chars() {
        if out.chars().count() >= max_chars {
            break;
        }
        if ch.is_control() {
            if !prev_space && !out.is_empty() {
                out.push(' ');
                prev_space = true;
            }
            continue;
        }
        if ch.is_whitespace() {
            if !prev_space && !out.is_empty() {
                out.push(' ');
                prev_space = true;
            }
        } else {
            out.push(ch);
            prev_space = false;
        }
    }
    out.trim().to_string()
}

pub fn normalize_risk(raw: Option<&str>) -> String {
    match raw.map(|s| s.trim().to_ascii_lowercase()).as_deref() {
        Some("low") => "low".into(),
        Some("high") => "high".into(),
        _ => "medium".into(),
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ApprovalCreateInput {
    pub id: Option<String>,
    pub agent_id: String,
    pub action: String,
    pub summary: String,
    pub risk: Option<String>,
    pub ttl_sec: Option<u64>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ApprovalItem {
    pub id: String,
    pub agent_id: String,
    pub action: String,
    pub summary: String,
    pub risk: String,
    pub ttl_sec: u64,
    pub created_at: String,
    pub created_at_unix: u64,
    pub expires_at_unix: u64,
}

#[derive(Clone, Debug, Serialize)]
pub struct ApprovalPendingView {
    pub id: String,
    pub agent_id: String,
    pub action: String,
    pub summary: String,
    pub risk: String,
    pub ttl_sec: u64,
    pub remaining_sec: u64,
    pub created_at: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ApprovalHistoryItem {
    pub id: String,
    pub agent_id: String,
    pub action: String,
    pub summary: String,
    pub risk: String,
    pub status: String, // "approved" | "denied" | "expired" | "cancelled"
    pub source: String, // "physical_touch" | "timeout" | "host_cancel"
    pub created_at: String,
    pub resolved_at: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct ApprovalSnapshot {
    pub pending: Vec<ApprovalPendingView>,
    pub history: Vec<ApprovalHistoryItem>,
    pub server_now_unix: u64,
}

#[derive(Debug, PartialEq, Eq)]
pub enum ResolveOutcome {
    Approved,
    Denied,
    VoiceCannotApprove,
    Expired,
    NotFound,
    InvalidDecision,
}

#[derive(Default)]
pub struct ApprovalQueue {
    pending: VecDeque<ApprovalItem>,
    history: VecDeque<ApprovalHistoryItem>,
}

impl ApprovalQueue {
    pub fn new() -> Self {
        Self::default()
    }

    fn push_history(&mut self, item: ApprovalHistoryItem) {
        self.history.push_front(item);
        while self.history.len() > MAX_APPROVAL_HISTORY {
            self.history.pop_back();
        }
    }

    /// Auto-expires any pending request past its TTL. NEVER auto-approves.
    pub fn expire_stale(&mut self, now_unix: u64, now_iso: &str) {
        let mut still_pending = VecDeque::with_capacity(self.pending.len());
        while let Some(item) = self.pending.pop_front() {
            if now_unix >= item.expires_at_unix {
                self.push_history(ApprovalHistoryItem {
                    id: item.id,
                    agent_id: item.agent_id,
                    action: item.action,
                    summary: item.summary,
                    risk: item.risk,
                    status: "expired".into(),
                    source: "timeout".into(),
                    created_at: item.created_at,
                    resolved_at: now_iso.to_string(),
                });
            } else {
                still_pending.push_back(item);
            }
        }
        self.pending = still_pending;
    }

    pub fn create(
        &mut self,
        input: ApprovalCreateInput,
        now_unix: u64,
        now_iso: &str,
        fallback_id: String,
    ) -> Result<ApprovalItem, &'static str> {
        self.expire_stale(now_unix, now_iso);
        let agent_id = sanitize_single_line(&input.agent_id, 44);
        let action = sanitize_single_line(&input.action, 60);
        let summary = sanitize_single_line(&input.summary, 120);
        if agent_id.is_empty() {
            return Err("invalid_agent_id");
        }
        if action.is_empty() && summary.is_empty() {
            return Err("invalid_summary");
        }
        let id = input
            .id
            .as_deref()
            .map(|s| sanitize_single_line(s, 44))
            .filter(|s| {
                !s.is_empty()
                    && s.bytes()
                        .all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
            })
            .unwrap_or(fallback_id);

        if self.pending.iter().any(|p| p.id == id) {
            return Err("duplicate_id");
        }
        let ttl_sec = input
            .ttl_sec
            .unwrap_or(DEFAULT_APPROVAL_TTL_SEC)
            .clamp(MIN_APPROVAL_TTL_SEC, MAX_APPROVAL_TTL_SEC);
        let item = ApprovalItem {
            id,
            agent_id,
            action: if action.is_empty() { "Permission request".into() } else { action },
            summary: if summary.is_empty() { "Confirm action on device".into() } else { summary },
            risk: normalize_risk(input.risk.as_deref()),
            ttl_sec,
            created_at: now_iso.to_string(),
            created_at_unix: now_unix,
            expires_at_unix: now_unix.saturating_add(ttl_sec),
        };
        if self.pending.len() >= MAX_PENDING_APPROVALS {
            if let Some(evicted) = self.pending.pop_front() {
                self.push_history(ApprovalHistoryItem {
                    id: evicted.id,
                    agent_id: evicted.agent_id,
                    action: evicted.action,
                    summary: evicted.summary,
                    risk: evicted.risk,
                    status: "expired".into(),
                    source: "queue_evict".into(),
                    created_at: evicted.created_at,
                    resolved_at: now_iso.to_string(),
                });
            }
        }
        self.pending.push_back(item.clone());
        Ok(item)
    }

    pub fn snapshot(&mut self, now_unix: u64, now_iso: &str) -> ApprovalSnapshot {
        self.expire_stale(now_unix, now_iso);
        let pending = self
            .pending
            .iter()
            .map(|p| ApprovalPendingView {
                id: p.id.clone(),
                agent_id: p.agent_id.clone(),
                action: p.action.clone(),
                summary: p.summary.clone(),
                risk: p.risk.clone(),
                ttl_sec: p.ttl_sec,
                remaining_sec: p.expires_at_unix.saturating_sub(now_unix),
                created_at: p.created_at.clone(),
            })
            .collect();
        ApprovalSnapshot {
            pending,
            history: self.history.iter().cloned().collect(),
            server_now_unix: now_unix,
        }
    }

    /// Fail-safe resolution:
    /// - Only "physical_touch" may approve. Any voice or non-physical approve is rejected.
    /// - Expired items can never be approved.
    pub fn resolve(
        &mut self,
        id: &str,
        decision: &str,
        source: &str,
        now_unix: u64,
        now_iso: &str,
    ) -> ResolveOutcome {
        let dec = decision.trim().to_ascii_lowercase();
        if dec != "approve" && dec != "deny" {
            return ResolveOutcome::InvalidDecision;
        }
        let src = source.trim().to_ascii_lowercase();
        if dec == "approve" && src != "physical_touch" {
            return ResolveOutcome::VoiceCannotApprove;
        }
        self.expire_stale(now_unix, now_iso);
        if let Some(pos) = self.pending.iter().position(|p| p.id == id) {
            let item = self.pending.remove(pos).unwrap();
            let status = if dec == "approve" { "approved" } else { "denied" };
            self.push_history(ApprovalHistoryItem {
                id: item.id,
                agent_id: item.agent_id,
                action: item.action,
                summary: item.summary,
                risk: item.risk,
                status: status.into(),
                source: if src.is_empty() { "unknown".into() } else { src },
                created_at: item.created_at,
                resolved_at: now_iso.to_string(),
            });
            return if dec == "approve" {
                ResolveOutcome::Approved
            } else {
                ResolveOutcome::Denied
            };
        }
        if self.history.iter().any(|h| h.id == id && h.status == "expired") {
            return ResolveOutcome::Expired;
        }
        ResolveOutcome::NotFound
    }

    pub fn cancel(&mut self, id: &str, now_unix: u64, now_iso: &str) -> bool {
        self.expire_stale(now_unix, now_iso);
        if let Some(pos) = self.pending.iter().position(|p| p.id == id) {
            let item = self.pending.remove(pos).unwrap();
            self.push_history(ApprovalHistoryItem {
                id: item.id,
                agent_id: item.agent_id,
                action: item.action,
                summary: item.summary,
                risk: item.risk,
                status: "cancelled".into(),
                source: "host_cancel".into(),
                created_at: item.created_at,
                resolved_at: now_iso.to_string(),
            });
            return true;
        }
        false
    }
}

/// Sanitize agent reply text before passing to /usr/bin/say (no shell is ever invoked).
pub fn sanitize_tts_text(raw: &str) -> String {
    let mut cleaned = String::with_capacity(raw.len().min(MAX_TTS_TEXT_CHARS + 16));
    let mut in_fence = false;
    for line in raw.lines() {
        let trimmed = line.trim();
        if trimmed.starts_with("```") {
            in_fence = !in_fence;
            continue;
        }
        if in_fence {
            continue;
        }
        if !cleaned.is_empty() {
            cleaned.push(' ');
        }
        for token in trimmed.split_whitespace() {
            if token.starts_with("http://") || token.starts_with("https://") {
                cleaned.push_str("link ");
                continue;
            }
            for ch in token.chars() {
                if matches!(ch, '`' | '*' | '_' | '#' | '~' | '<' | '>' | '[' | ']' | '|') {
                    continue;
                }
                if ch.is_control() {
                    continue;
                }
                cleaned.push(ch);
            }
            cleaned.push(' ');
            if cleaned.chars().count() >= MAX_TTS_TEXT_CHARS {
                break;
            }
        }
        if cleaned.chars().count() >= MAX_TTS_TEXT_CHARS {
            break;
        }
    }
    let trimmed = cleaned.trim().trim_start_matches('-').trim();
    trimmed.chars().take(MAX_TTS_TEXT_CHARS).collect()
}

struct TempFileGuard(PathBuf);
impl Drop for TempFileGuard {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.0);
    }
}

fn find_ffmpeg() -> &'static str {
    for p in ["/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "ffmpeg"] {
        if p == "ffmpeg" || std::path::Path::new(p).exists() {
            return p;
        }
    }
    "ffmpeg"
}

/// Synthesize text to 16 kHz mono 16-bit PCM WAV using macOS /usr/bin/say + ffmpeg.
/// Never invokes a shell; passes all arguments directly via Command::args.
pub fn synthesize_wav_16k_mono(raw_text: &str) -> Result<Vec<u8>, String> {
    let text = sanitize_tts_text(raw_text);
    if text.is_empty() {
        return Err("empty_tts_text".into());
    }
    let stamp = format!(
        "{}-{}",
        std::process::id(),
        SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0)
    );
    let tmp = std::env::temp_dir();
    let aiff_path = tmp.join(format!("aibuddy-tts-{}.aiff", stamp));
    let wav_path = tmp.join(format!("aibuddy-tts-{}.wav", stamp));
    let _g1 = TempFileGuard(aiff_path.clone());
    let _g2 = TempFileGuard(wav_path.clone());

    let aiff_str = aiff_path.to_string_lossy().to_string();
    let wav_str = wav_path.to_string_lossy().to_string();

    // Try a natural Spanish/bilingual macOS voice first, then fall back to default system voice.
    let mut say_ok = false;
    for voice in [Some("Monica"), Some("Paulina"), None] {
        let mut cmd = Command::new("/usr/bin/say");
        if let Some(v) = voice {
            cmd.args(["-v", v]);
        }
        cmd.args(["-r", "195", "-o", &aiff_str, "--", &text]);
        if let Ok(st) = cmd.status() {
            if st.success() && aiff_path.exists() {
                say_ok = true;
                break;
            }
        }
    }
    if !say_ok {
        return Err("tts_say_failed".into());
    }

    let ff = Command::new(find_ffmpeg())
        .args([
            "-y",
            "-v",
            "error",
            "-i",
            &aiff_str,
            "-ar",
            "16000",
            "-ac",
            "1",
            "-c:a",
            "pcm_s16le",
            "-t",
            "14",
            &wav_str,
        ])
        .status()
        .map_err(|e| format!("ffmpeg_spawn_failed: {}", e))?;

    if !ff.success() || !wav_path.exists() {
        return Err("tts_ffmpeg_failed".into());
    }
    let bytes = fs::read(&wav_path).map_err(|e| format!("tts_read_failed: {}", e))?;
    if bytes.len() < 44 || &bytes[0..4] != b"RIFF" || &bytes[8..12] != b"WAVE" {
        return Err("tts_invalid_wav".into());
    }
    if bytes.len() > MAX_TTS_WAV_BYTES {
        return Err("tts_wav_too_large".into());
    }
    Ok(bytes)
}

#[derive(Default)]
pub struct TtsCache {
    order: VecDeque<String>,
    entries: HashMap<String, Vec<u8>>,
}

impl TtsCache {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn get(&self, key: &str) -> Option<Vec<u8>> {
        self.entries.get(key).cloned()
    }

    pub fn insert(&mut self, key: String, wav: Vec<u8>) {
        if wav.len() > MAX_TTS_WAV_BYTES {
            return;
        }
        if !self.entries.contains_key(&key) {
            while self.order.len() >= MAX_TTS_CACHE_ENTRIES {
                if let Some(old) = self.order.pop_front() {
                    self.entries.remove(&old);
                }
            }
            self.order.push_back(key.clone());
        }
        self.entries.insert(key, wav);
    }
}

pub fn is_routable_lan_ipv4(ip: &str) -> bool {
    let parts: Vec<u8> = ip.split('.').filter_map(|p| p.parse::<u8>().ok()).collect();
    if parts.len() != 4 {
        return false;
    }
    // Exclude loopback (127.x), unspecified (0.x), link-local (169.254.x), and Tailscale CGNAT (100.64.0.0/10).
    if parts[0] == 127 || parts[0] == 0 {
        return false;
    }
    if parts[0] == 169 && parts[1] == 254 {
        return false;
    }
    if parts[0] == 100 && (64..=127).contains(&parts[1]) {
        return false;
    }
    true
}

pub fn parse_ifconfig_ipv4s(output: &str, primary_ip: &str) -> Vec<String> {
    let mut ips: Vec<String> = Vec::new();
    if is_routable_lan_ipv4(primary_ip) {
        ips.push(primary_ip.to_string());
    }
    for line in output.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("inet ") {
            if let Some(addr) = rest.split_whitespace().next() {
                if is_routable_lan_ipv4(addr) && !ips.iter().any(|x| x == addr) {
                    ips.push(addr.to_string());
                }
            }
        }
    }
    ips
}

pub fn detect_all_lan_ips(primary_ip: &str) -> Vec<String> {
    if let Ok(out) = Command::new("/sbin/ifconfig").output() {
        if out.status.success() {
            let txt = String::from_utf8_lossy(&out.stdout);
            let ips = parse_ifconfig_ipv4s(&txt, primary_ip);
            if !ips.is_empty() {
                return ips;
            }
        }
    }
    if is_routable_lan_ipv4(primary_ip) {
        vec![primary_ip.to_string()]
    } else {
        Vec::new()
    }
}

pub fn new_approval_mutex() -> Mutex<ApprovalQueue> {
    Mutex::new(ApprovalQueue::new())
}

pub fn new_tts_cache_mutex() -> Mutex<TtsCache> {
    Mutex::new(TtsCache::new())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn approval_voice_cannot_approve_and_touch_works() {
        let mut q = ApprovalQueue::new();
        let created = q
            .create(
                ApprovalCreateInput {
                    id: Some("apr-1".into()),
                    agent_id: "codex".into(),
                    action: "Run deploy script".into(),
                    summary: "Deploy web patio to Vercel".into(),
                    risk: Some("high".into()),
                    ttl_sec: Some(45),
                },
                1000,
                "2026-12-25T18:00:00Z",
                "fallback".into(),
            )
            .unwrap();
        assert_eq!(created.id, "apr-1");
        assert_eq!(created.risk, "high");
        assert_eq!(created.ttl_sec, 45);

        // Voice source MUST be rejected when approving.
        assert_eq!(
            q.resolve("apr-1", "approve", "voice", 1010, "2026-12-25T18:00:10Z"),
            ResolveOutcome::VoiceCannotApprove
        );
        // Item must still be pending after rejected voice attempt.
        let snap = q.snapshot(1010, "2026-12-25T18:00:10Z");
        assert_eq!(snap.pending.len(), 1);
        assert_eq!(snap.pending[0].remaining_sec, 35);

        // Physical touch approves cleanly.
        assert_eq!(
            q.resolve("apr-1", "approve", "physical_touch", 1015, "2026-12-25T18:00:15Z"),
            ResolveOutcome::Approved
        );
        let snap2 = q.snapshot(1016, "2026-12-25T18:00:16Z");
        assert!(snap2.pending.is_empty());
        assert_eq!(snap2.history.len(), 1);
        assert_eq!(snap2.history[0].status, "approved");
        assert_eq!(snap2.history[0].source, "physical_touch");
    }

    #[test]
    fn approval_expires_fail_safe_never_approves() {
        let mut q = ApprovalQueue::new();
        q.create(
            ApprovalCreateInput {
                id: Some("apr-exp".into()),
                agent_id: "grokbot".into(),
                action: "Send email".into(),
                summary: "Send pitch deck".into(),
                risk: Some("medium".into()),
                ttl_sec: Some(10),
            },
            2000,
            "2026-12-25T18:10:00Z",
            "fb".into(),
        )
        .unwrap();

        // Attempting to approve after TTL must fail with Expired and record expired in history.
        assert_eq!(
            q.resolve("apr-exp", "approve", "physical_touch", 2015, "2026-12-25T18:10:15Z"),
            ResolveOutcome::Expired
        );
        let snap = q.snapshot(2015, "2026-12-25T18:10:15Z");
        assert!(snap.pending.is_empty());
        assert_eq!(snap.history[0].status, "expired");
    }

    #[test]
    fn tts_sanitize_strips_markdown_urls_and_leading_dashes() {
        let raw = "--hello **world** `code` https://example.com/a
```
rm -rf /
```
Listo!";
        let clean = sanitize_tts_text(raw);
        assert!(!clean.starts_with('-'));
        assert!(!clean.contains("rm -rf"));
        assert!(clean.contains("hello"));
        assert!(clean.contains("Listo!"));
    }

    #[test]
    fn ifconfig_parser_filters_loopback_and_tailscale() {
        let sample = "lo0:
	inet 127.0.0.1 netmask 0xff000000
en0:
	inet 192.168.1.42 netmask 0xffffff00
utun3:
	inet 100.101.20.5 --> 100.101.20.5
en5:
	inet 172.20.10.4 netmask 0xfffffff0
";
        let ips = parse_ifconfig_ipv4s(sample, "172.20.10.4");
        assert_eq!(ips, vec!["172.20.10.4", "192.168.1.42"]);
    }
}
