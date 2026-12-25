//! Tunnel Apps Engine (Phase 5 · #30, #53, #84, #33, #32, #54, #85 · 0.9.0).
//! Host-side engines for Terminal (32x16 grid), Reader (clean pagination), Chat/Beeper drafts,
//! and Home Automation.
//! PHYSICAL SAFETY RULE: External side-effect actions (sending a Beeper/Chat message, unlocking
//! a Home Automation lock, or publishing to Notion) MUST wait for an authenticated `answer ok=1`
//! physically tapped on the AI Buddy; Mac UI can only queue/cancel them.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::HashMap;
use std::fs;
use std::io::Write;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

const HA_KC_SERVICE: &str = "com.aibuddy.hub.ha";
const HA_KC_ACCOUNT: &str = "token";
const BEEPER_KC_SERVICE: &str = "com.aibuddy.hub.beeper";
const BEEPER_KC_ACCOUNT: &str = "token";
const BEEPER_MCP_URL: &str = "http://127.0.0.1:23373/v0/mcp";

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PendingPhysicalAction {
    pub ask_id: String,
    pub kind: String,   // "chat_send" | "home_sensitive" | "notion_publish"
    pub target: String,
    pub summary: String,
    pub status: String, // "waiting_device" | "approved" | "denied" | "cancelled"
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct HomeDevice {
    pub id: String,
    pub name: String,
    pub sensitive: bool,
    pub on: bool,
    #[serde(default)]
    pub provider: String, // "alexa_webhook" | "shortcut" | "ha"
    #[serde(default)]
    pub target: String,   // webhook URL, macOS Shortcut name, or HA entity_id
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ReaderLink {
    pub label: String,
    pub url: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct BeeperChatItem {
    pub chat_id: String,
    pub title: String,
    pub network: String,
    pub preview: String,
    pub unread: u32,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct BeeperMsgItem {
    pub sender: String,
    pub text: String,
    pub timestamp: String,
    #[serde(default)]
    pub is_sender: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ChatState {
    pub from: String,
    pub preview: String,
    pub draft: String,
    pub status: String, // "idle" | "waiting_device" | "sent"
    pub source: String,
    pub read_only: bool,
    pub beeper_token_saved: bool,
    pub beeper_live: bool,
    pub beeper_note: String,
    pub selected_chat_id: String,
    pub chat_idx: usize,
    pub chats: Vec<BeeperChatItem>,
    pub messages: Vec<BeeperMsgItem>,
}

#[derive(Clone, Debug, Serialize, Deserialize, Default)]
struct HaConfigDisk {
    url: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct TunnelAppsSnapshot {
    pub terminal_cmd: String,
    pub terminal_lines: Vec<String>,
    pub reader_title: String,
    pub reader_url: String,
    pub reader_pages: Vec<String>,
    pub reader_page_idx: usize,
    pub reader_links: Vec<ReaderLink>,
    pub chat: ChatState,
    pub ha_url: String,
    pub ha_token_saved: bool,
    pub ha_live: bool,
    pub ha_note: String,
    pub home_devices: Vec<HomeDevice>,
    pub actions: Vec<PendingPhysicalAction>,
}

pub struct TunnelAppsHub {
    seq: AtomicU64,
    terminal_cmd: Mutex<String>,
    terminal_lines: Mutex<Vec<String>>,
    reader_title: Mutex<String>,
    reader_url: Mutex<String>,
    reader_pages: Mutex<Vec<String>>,
    reader_page_idx: Mutex<usize>,
    reader_links: Mutex<Vec<ReaderLink>>,
    chat: Mutex<ChatState>,
    ha_url: Mutex<String>,
    ha_live: Mutex<bool>,
    ha_note: Mutex<String>,
    home_devices: Mutex<Vec<HomeDevice>>,
    actions: Mutex<Vec<PendingPhysicalAction>>,
    pending_home_toggle: Mutex<HashMap<String, String>>, // ask_id -> home_device_id
}

pub type TunnelAppsState = Arc<TunnelAppsHub>;

fn ha_config_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("home-assistant.json")
}

fn home_actions_path() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".into());
    PathBuf::from(home).join(".aibuddy").join("home-actions.json")
}

fn load_saved_home_devices() -> Vec<HomeDevice> {
    fs::read_to_string(home_actions_path())
        .ok()
        .and_then(|s| serde_json::from_str::<Vec<HomeDevice>>(&s).ok())
        .unwrap_or_default()
}

fn save_home_devices(devs: &[HomeDevice]) {
    let p = home_actions_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(raw) = serde_json::to_string_pretty(devs) {
        let _ = fs::write(p, raw);
    }
}

fn load_ha_url() -> String {
    fs::read_to_string(ha_config_path())
        .ok()
        .and_then(|s| serde_json::from_str::<HaConfigDisk>(&s).ok())
        .map(|c| c.url.trim().trim_end_matches('/').to_string())
        .unwrap_or_default()
}

fn save_ha_url(url: &str) {
    let p = ha_config_path();
    if let Some(dir) = p.parent() {
        let _ = fs::create_dir_all(dir);
    }
    let disk = HaConfigDisk {
        url: url.trim().trim_end_matches('/').to_string(),
    };
    if let Ok(raw) = serde_json::to_string_pretty(&disk) {
        let _ = fs::write(p, raw);
    }
}

fn ha_token() -> Option<String> {
    crate::platform::secret_get(HA_KC_SERVICE, HA_KC_ACCOUNT)
        .and_then(|v| String::from_utf8(v).ok())
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
}

fn beeper_token() -> Option<String> {
    crate::platform::secret_get(BEEPER_KC_SERVICE, BEEPER_KC_ACCOUNT)
        .and_then(|v| String::from_utf8(v).ok())
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
}

fn beeper_port_listening() -> bool {
    std::net::TcpStream::connect_timeout(
        &std::net::SocketAddr::from(([127, 0, 0, 1], 23373)),
        std::time::Duration::from_millis(120),
    )
    .is_ok()
}

pub fn new_state() -> TunnelAppsState {
    let saved_ha_url = load_ha_url();
    let has_tok = ha_token().is_some();
    let saved_devs = load_saved_home_devices();
    let ha_note = if !saved_devs.is_empty() {
        format!("{} acciones reales configuradas (Alexa / Atajos / HA)", saved_devs.len())
    } else if !saved_ha_url.is_empty() && has_tok {
        "Home Assistant guardado en Llavero · pulsa Conectar HA".into()
    } else {
        "Sin hub conectado todavía · añade una Rutina Alexa (webhook), un Atajo de macOS o Home Assistant.".into()
    };
    Arc::new(TunnelAppsHub {
        seq: AtomicU64::new(1),
        terminal_cmd: Mutex::new("git status -sb".into()),
        terminal_lines: Mutex::new(vec![
            "AI Buddy Terminal 32x16 listo".into(),
            "Ejecuta un comando o toca en".into(),
            "Desktop > Terminal del aparato.".into(),
        ]),
        reader_title: Mutex::new("Lector AI Buddy".into()),
        reader_url: Mutex::new(String::new()),
        reader_pages: Mutex::new(paginate_reader(
            "Pega una URL (https://...) o texto para leerlo paginado en tu AI Buddy, o elige HN, Wiki o Repo desde el aparato.",
            135,
        )),
        reader_page_idx: Mutex::new(0),
        reader_links: Mutex::new(Vec::new()),
        chat: Mutex::new(ChatState {
            from: "Beeper MCP".into(),
            preview: if beeper_token().is_some() {
                "Pulsa Sincronizar Beeper para leer tus chats reales.".into()
            } else {
                "Pega tu token de Beeper Desktop (Settings > Integrations > +) para Modo Lectura real.".into()
            },
            draft: "Ok, lo reviso ahora".into(),
            status: "idle".into(),
            source: "Beeper Desktop MCP".into(),
            read_only: true,
            beeper_token_saved: beeper_token().is_some(),
            beeper_live: false,
            beeper_note: if beeper_port_listening() {
                if beeper_token().is_some() {
                    "Beeper :23373 activo · token guardado en Llavero · Modo Lectura".into()
                } else {
                    "Beeper :23373 detectado en tu Mac · pega tu Access Token (solo Llavero)".into()
                }
            } else {
                "Abre Beeper Desktop y activa Beeper Desktop API (:23373)".into()
            },
            selected_chat_id: String::new(),
            chat_idx: 0,
            chats: Vec::new(),
            messages: Vec::new(),
        }),
        ha_url: Mutex::new(saved_ha_url),
        ha_live: Mutex::new(!saved_devs.is_empty()),
        ha_note: Mutex::new(ha_note),
        home_devices: Mutex::new(saved_devs),
        actions: Mutex::new(Vec::new()),
        pending_home_toggle: Mutex::new(HashMap::new()),
    })
}

/// Strips ANSI CSI/OSC escape sequences so PTY/shell output paints cleanly in 32x16.
pub fn strip_ansi(raw: &str) -> String {
    let mut out = String::with_capacity(raw.len());
    let mut it = raw.chars().peekable();
    while let Some(c) = it.next() {
        if c == '\x1b' {
            if matches!(it.peek(), Some('[')) {
                it.next();
                while let Some(&nc) = it.peek() {
                    it.next();
                    if ('@'..='~').contains(&nc) {
                        break;
                    }
                }
            } else if matches!(it.peek(), Some(']')) {
                it.next();
                while let Some(nc) = it.next() {
                    if nc == '\x07' {
                        break;
                    }
                }
            }
            continue;
        }
        out.push(c);
    }
    out
}

/// Formats arbitrary command output into a bounded 32-column x 16-row screen grid.
pub fn format_terminal_grid(raw: &str) -> Vec<String> {
    let clean = strip_ansi(raw);
    let mut lines = Vec::new();
    for line in clean.lines() {
        let mut cur = String::new();
        for ch in line.chars() {
            if ch == '\t' {
                cur.push_str("  ");
            } else if ch.is_control() {
                continue;
            } else {
                cur.push(ch);
            }
            if cur.chars().count() >= 32 {
                lines.push(cur.chars().take(32).collect());
                cur.clear();
                if lines.len() >= 16 {
                    return lines;
                }
            }
        }
        if !cur.is_empty() || lines.is_empty() {
            lines.push(cur);
            if lines.len() >= 16 {
                return lines;
            }
        }
    }
    if lines.is_empty() {
        lines.push("(sin salida)".into());
    }
    lines
}

fn decode_entities(s: &str) -> String {
    s.replace("&amp;", "&")
        .replace("&lt;", "<")
        .replace("&gt;", ">")
        .replace("&quot;", "\"")
        .replace("&#39;", "'")
        .replace("&#x27;", "'")
        .replace("&nbsp;", " ")
        .replace("&mdash;", " - ")
        .replace("&ndash;", "-")
}

fn resolve_url(base: &str, href: &str) -> Option<String> {
    let h = href.trim();
    if h.is_empty()
        || h.starts_with('#')
        || h.starts_with("javascript:")
        || h.starts_with("mailto:")
        || h.starts_with("data:")
    {
        return None;
    }
    if h.starts_with("http://") || h.starts_with("https://") {
        return Some(h.to_string());
    }
    let scheme_end = base.find("://")?;
    let rest = &base[scheme_end + 3..];
    let origin = match rest.find('/') {
        Some(idx) => &base[..scheme_end + 3 + idx],
        None => base,
    };
    if h.starts_with("//") {
        return Some(format!("{}{}", &base[..scheme_end + 1], h));
    }
    if h.starts_with('/') {
        return Some(format!("{origin}{h}"));
    }
    let dir = match base.rfind('/') {
        Some(i) if i > scheme_end + 2 => &base[..=i],
        _ => origin,
    };
    if dir.ends_with('/') {
        Some(format!("{dir}{h}"))
    } else {
        Some(format!("{dir}/{h}"))
    }
}

fn strip_tag_block(html: &str, tag: &str) -> String {
    let lower = html.to_ascii_lowercase();
    let open = format!("<{tag}");
    let close = format!("</{tag}>");
    let mut out = String::with_capacity(html.len());
    let mut i = 0usize;
    while i < html.len() {
        if let Some(pos) = lower[i..].find(&open) {
            out.push_str(&html[i..i + pos]);
            let after = i + pos + open.len();
            if let Some(end) = lower[after..].find(&close) {
                i = after + end + close.len();
            } else {
                break;
            }
        } else {
            out.push_str(&html[i..]);
            break;
        }
    }
    out
}

/// Pure-Rust HTML-to-readable-text and numbered-links extractor (no browser engine, no JS).
pub fn extract_html_readable(base_url: &str, html: &str) -> (String, String, Vec<ReaderLink>) {
    let lower = html.to_ascii_lowercase();
    let title = if let Some(s) = lower.find("<title") {
        if let Some(gt) = lower[s..].find('>') {
            let start = s + gt + 1;
            if let Some(e) = lower[start..].find("</title>") {
                decode_entities(html[start..start + e].trim())
                    .split_whitespace()
                    .collect::<Vec<_>>()
                    .join(" ")
            } else {
                String::new()
            }
        } else {
            String::new()
        }
    } else {
        String::new()
    };

    let mut cleaned = strip_tag_block(html, "script");
    cleaned = strip_tag_block(&cleaned, "style");
    cleaned = strip_tag_block(&cleaned, "svg");
    cleaned = strip_tag_block(&cleaned, "noscript");

    // Extract top 6 readable <a href="...">label</a> links
    let mut links: Vec<ReaderLink> = Vec::new();
    let lc = cleaned.to_ascii_lowercase();
    let mut scan = 0usize;
    while links.len() < 6 && scan < cleaned.len() {
        let Some(rel_a) = lc[scan..].find("<a ") else { break };
        let a_start = scan + rel_a;
        let Some(gt_rel) = lc[a_start..].find('>') else { break };
        let tag_str = &cleaned[a_start..a_start + gt_rel];
        let tag_lc = &lc[a_start..a_start + gt_rel];
        let text_start = a_start + gt_rel + 1;
        let Some(end_rel) = lc[text_start..].find("</a>") else { break };
        let inner = &cleaned[text_start..text_start + end_rel];
        scan = text_start + end_rel + 4;

        if let Some(hp) = tag_lc.find("href=") {
            let v = &tag_str[hp + 5..];
            let href = if let Some(q) = v.strip_prefix('"') {
                q.split('"').next().unwrap_or("")
            } else if let Some(q) = v.strip_prefix('\'') {
                q.split('\'').next().unwrap_or("")
            } else {
                v.split_whitespace().next().unwrap_or("")
            };
            if let Some(abs) = resolve_url(base_url, href) {
                let mut lbl_raw = String::new();
                let mut in_t = false;
                for ch in inner.chars() {
                    if ch == '<' { in_t = true; continue; }
                    if ch == '>' { in_t = false; continue; }
                    if !in_t { lbl_raw.push(ch); }
                }
                let lbl = decode_entities(&lbl_raw)
                    .split_whitespace()
                    .collect::<Vec<_>>()
                    .join(" ");
                if lbl.chars().count() >= 3 && !links.iter().any(|x| x.url == abs) {
                    links.push(ReaderLink {
                        label: lbl.chars().take(26).collect(),
                        url: abs,
                    });
                }
            }
        }
    }

    // Strip all remaining HTML tags into clean text
    let mut text = String::with_capacity(cleaned.len() / 2);
    let mut in_tag = false;
    for ch in cleaned.chars() {
        if ch == '<' {
            in_tag = true;
            text.push(' ');
            continue;
        }
        if ch == '>' {
            in_tag = false;
            continue;
        }
        if !in_tag {
            text.push(ch);
        }
    }
    let readable = decode_entities(&text)
        .split_whitespace()
        .collect::<Vec<_>>()
        .join(" ");
    let final_title = if title.is_empty() {
        base_url.chars().take(36).collect()
    } else {
        title.chars().take(48).collect()
    };
    (final_title, readable, links)
}

pub fn fetch_url_readable(url: &str) -> Result<(String, String, Vec<ReaderLink>), String> {
    let trimmed = url.trim();
    if !(trimmed.starts_with("http://") || trimmed.starts_with("https://")) {
        return Err("URL inválida (debe iniciar con http:// o https://)".into());
    }
    let out = Command::new("/usr/bin/curl")
        .args([
            "-sSL",
            "--max-time",
            "10",
            "--max-filesize",
            "524288",
            "-A",
            "AI-Buddy-Reader/1.0",
            trimmed,
        ])
        .stderr(Stdio::null())
        .output()
        .map_err(|e| format!("curl error: {e}"))?;
    if !out.status.success() || out.stdout.is_empty() {
        return Err("No se pudo descargar la página.".into());
    }
    let html = String::from_utf8_lossy(&out.stdout);
    Ok(extract_html_readable(trimmed, &html))
}

fn push_terminal_to_device(app: &AppHandle, hub: &TunnelAppsHub, link: &crate::link::LinkState) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let (cmd, lines) = {
        let c = hub.terminal_cmd.lock().unwrap().clone();
        let l = hub.terminal_lines.lock().unwrap().clone();
        (c, l)
    };
    let h: String = cmd.chars().take(28).collect();
    let _ = crate::link::send_msg(app, link, "term_c", &[("h", &h)]);
    for (idx, line) in lines.iter().take(14).enumerate() {
        let is = idx.to_string();
        let t: String = line.chars().take(32).collect();
        let _ = crate::link::send_msg(app, link, "term_l", &[("i", &is), ("t", &t)]);
    }
}

fn push_reader_page_to_device(
    app: &AppHandle,
    hub: &TunnelAppsHub,
    link: &crate::link::LinkState,
    page_idx: usize,
    send_links: bool,
) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let (title, pages, links) = {
        let t = hub.reader_title.lock().unwrap().clone();
        let p = hub.reader_pages.lock().unwrap().clone();
        let l = hub.reader_links.lock().unwrap().clone();
        (t, p, l)
    };
    let total = pages.len().max(1);
    let idx = page_idx.min(total - 1);
    *hub.reader_page_idx.lock().unwrap() = idx;
    let body = pages.get(idx).cloned().unwrap_or_else(|| "(vacío)".into());
    let p_str = (idx + 1).to_string();
    let n_str = total.to_string();
    let l_str = links.len().min(3).to_string();
    let t_short: String = title.chars().take(32).collect();
    let b_short: String = body.chars().take(148).collect();
    let _ = crate::link::send_msg(
        app,
        link,
        "read_h",
        &[("p", &p_str), ("n", &n_str), ("t", &t_short), ("l", &l_str)],
    );
    let _ = crate::link::send_msg(app, link, "read_b", &[("b", &b_short)]);
    if send_links {
        for (i, lk) in links.iter().take(3).enumerate() {
            let is = (i + 1).to_string();
            let lt: String = lk.label.chars().take(20).collect();
            let _ = crate::link::send_msg(app, link, "read_k", &[("i", &is), ("t", &lt)]);
        }
    }
}

fn run_shell_grid(cmd_or_preset: &str) -> Result<(String, Vec<String>), String> {
    let trimmed = cmd_or_preset.trim();
    if trimmed.is_empty() {
        return Err("Comando vacío.".into());
    }
    let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    let (label, shell_cmd) = match trimmed {
        "git" => ("git status -sb".to_string(), format!("git -C \"{home}/build/ai-buddy-061-wt\" status -sb")),
        "ls" => ("ls -la".to_string(), format!("ls -la \"{home}/build/ai-buddy-061-wt\" | head -n 14")),
        "ts" => ("tailscale status".to_string(), "(/usr/local/bin/tailscale status || /opt/homebrew/bin/tailscale status || echo 'Tailscale no disponible') | head -n 12".to_string()),
        "sys" => ("uptime + disco".to_string(), "uptime && df -h / | tail -n 1".to_string()),
        "date" => ("date".to_string(), "/bin/date".to_string()),
        "uptime" => ("uptime".to_string(), "/usr/bin/uptime".to_string()),
        "uname" => ("uname -smr".to_string(), "/usr/bin/uname -smr".to_string()),
        custom => (custom.chars().take(28).collect(), custom.to_string()),
    };
    let out = Command::new("/bin/zsh")
        .args(["-lc", &shell_cmd])
        .stdin(Stdio::null())
        .output()
        .map_err(|e| e.to_string())?;
    let mut combined = String::from_utf8_lossy(&out.stdout).to_string();
    let err = String::from_utf8_lossy(&out.stderr);
    if combined.trim().is_empty() && !err.trim().is_empty() {
        combined = err.to_string();
    }
    Ok((label, format_terminal_grid(&combined)))
}

/// Handles `@tcmd id=...` sent from Desktop > Terminal on the AI Buddy.
pub fn handle_device_term_cmd(
    app: &AppHandle,
    st: &TunnelAppsState,
    link: &crate::link::LinkState,
    cmd_id: String,
) {
    let app_c = app.clone();
    let st_c = Arc::clone(st);
    let link_c = Arc::clone(link);
    std::thread::spawn(move || {
        let safe_id = match cmd_id.as_str() {
            "git" | "ls" | "ts" | "sys" | "date" | "uptime" | "uname" => cmd_id.as_str(),
            _ => "git",
        };
        if let Ok((label, lines)) = run_shell_grid(safe_id) {
            *st_c.terminal_cmd.lock().unwrap() = label;
            *st_c.terminal_lines.lock().unwrap() = lines;
            let snap = snapshot(&st_c);
            let _ = app_c.emit("tunnel_apps", &snap);
            push_terminal_to_device(&app_c, &st_c, &link_c);
        }
    });
}

/// Handles `@rreq`, `@rpage`, and `@rlink` sent from Desktop > Lector on the AI Buddy.
pub fn handle_device_reader_msg(
    app: &AppHandle,
    st: &TunnelAppsState,
    link: &crate::link::LinkState,
    ty: &str,
    kv: &[(String, String)],
) {
    let app_c = app.clone();
    let st_c = Arc::clone(st);
    let link_c = Arc::clone(link);
    let ty_s = ty.to_string();
    let kv_c = kv.to_vec();
    std::thread::spawn(move || {
        let get = |k: &str| kv_c.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str());
        match ty_s.as_str() {
            "rpage" => {
                let p = get("p").and_then(|v| v.parse::<usize>().ok()).unwrap_or(0);
                push_reader_page_to_device(&app_c, &st_c, &link_c, p, false);
                let _ = app_c.emit("tunnel_apps", snapshot(&st_c));
            }
            "rreq" => {
                let u = get("u").unwrap_or("cur");
                if u == "cur" {
                    let cur = *st_c.reader_page_idx.lock().unwrap();
                    push_reader_page_to_device(&app_c, &st_c, &link_c, cur, true);
                    return;
                }
                let target_url = match u {
                    "hn" => "https://news.ycombinator.com",
                    "wiki" => "https://es.wikipedia.org/wiki/ESP32",
                    "docs" => "https://github.com/crafter-lab/ai-buddy-fw",
                    other if other.starts_with("http://") || other.starts_with("https://") => other,
                    _ => "https://news.ycombinator.com",
                };
                if let Ok((title, readable, links)) = fetch_url_readable(target_url) {
                    *st_c.reader_title.lock().unwrap() = title;
                    *st_c.reader_url.lock().unwrap() = target_url.to_string();
                    *st_c.reader_pages.lock().unwrap() = paginate_reader(&readable, 135);
                    *st_c.reader_page_idx.lock().unwrap() = 0;
                    *st_c.reader_links.lock().unwrap() = links;
                    let _ = app_c.emit("tunnel_apps", snapshot(&st_c));
                    push_reader_page_to_device(&app_c, &st_c, &link_c, 0, true);
                }
            }
            "rlink" => {
                let n = get("n").and_then(|v| v.parse::<usize>().ok()).unwrap_or(0);
                let url_opt = if n >= 1 {
                    st_c.reader_links.lock().unwrap().get(n - 1).map(|l| l.url.clone())
                } else {
                    None
                };
                if let Some(url) = url_opt {
                    if let Ok((title, readable, links)) = fetch_url_readable(&url) {
                        *st_c.reader_title.lock().unwrap() = title;
                        *st_c.reader_url.lock().unwrap() = url;
                        *st_c.reader_pages.lock().unwrap() = paginate_reader(&readable, 135);
                        *st_c.reader_page_idx.lock().unwrap() = 0;
                        *st_c.reader_links.lock().unwrap() = links;
                        let _ = app_c.emit("tunnel_apps", snapshot(&st_c));
                        push_reader_page_to_device(&app_c, &st_c, &link_c, 0, true);
                    }
                }
            }
            _ => {}
        }
    });
}

/// Cleanly paginates text for the round display without splitting words unnecessarily.
pub fn paginate_reader(text: &str, max_chars: usize) -> Vec<String> {
    let cap = max_chars.max(40);
    let mut pages = Vec::new();
    let mut cur = String::new();
    for word in text.split_whitespace() {
        let extra = if cur.is_empty() { word.len() } else { word.len() + 1 };
        if !cur.is_empty() && cur.len() + extra > cap {
            pages.push(std::mem::take(&mut cur));
        }
        if !cur.is_empty() {
            cur.push(' ');
        }
        cur.push_str(word);
    }
    if !cur.is_empty() {
        pages.push(cur);
    }
    if pages.is_empty() {
        pages.push("(texto vacío)".into());
    }
    pages
}

pub fn snapshot(hub: &TunnelAppsHub) -> TunnelAppsSnapshot {
    TunnelAppsSnapshot {
        terminal_cmd: hub.terminal_cmd.lock().unwrap().clone(),
        terminal_lines: hub.terminal_lines.lock().unwrap().clone(),
        reader_title: hub.reader_title.lock().unwrap().clone(),
        reader_url: hub.reader_url.lock().unwrap().clone(),
        reader_pages: hub.reader_pages.lock().unwrap().clone(),
        reader_page_idx: *hub.reader_page_idx.lock().unwrap(),
        reader_links: hub.reader_links.lock().unwrap().clone(),
        chat: hub.chat.lock().unwrap().clone(),
        ha_url: hub.ha_url.lock().unwrap().clone(),
        ha_token_saved: ha_token().is_some(),
        ha_live: *hub.ha_live.lock().unwrap(),
        ha_note: hub.ha_note.lock().unwrap().clone(),
        home_devices: hub.home_devices.lock().unwrap().clone(),
        actions: hub.actions.lock().unwrap().clone(),
    }
}

/// Parses Home Assistant `/api/states` JSON into controllable entities, automatically marking
/// locks, alarms and covers as sensitive (physical tap required).
pub fn parse_ha_states_json(raw: &str) -> Result<Vec<HomeDevice>, String> {
    let val: Value = serde_json::from_str(raw).map_err(|e| format!("JSON inválido de Home Assistant: {e}"))?;
    let arr = val.as_array().ok_or_else(|| "Home Assistant no devolvió una lista de estados.".to_string())?;
    let mut out = Vec::new();
    for item in arr {
        let Some(eid) = item.get("entity_id").and_then(|v| v.as_str()) else {
            continue;
        };
        let domain = eid.split('.').next().unwrap_or("");
        if !matches!(domain, "light" | "switch" | "climate" | "scene" | "lock" | "cover" | "fan") {
            continue;
        }
        let state = item.get("state").and_then(|v| v.as_str()).unwrap_or("off");
        let friendly = item
            .get("attributes")
            .and_then(|a| a.get("friendly_name"))
            .and_then(|v| v.as_str())
            .unwrap_or(eid);
        let lower_name = friendly.to_ascii_lowercase();
        let sensitive = matches!(domain, "lock" | "cover")
            || lower_name.contains("lock")
            || lower_name.contains("cerradura")
            || lower_name.contains("puerta")
            || lower_name.contains("alarm");
        let on = matches!(state, "on" | "open" | "unlocked" | "heat" | "cool" | "auto");
        out.push(HomeDevice {
            id: eid.to_string(),
            name: friendly.chars().take(24).collect(),
            sensitive,
            on,
            provider: "ha".into(),
            target: eid.to_string(),
        });
        if out.len() >= 6 {
            break;
        }
    }
    Ok(out)
}

fn ha_curl_request(url: &str, token: &str, post_body: Option<&str>) -> Result<String, String> {
    if !(url.starts_with("http://") || url.starts_with("https://")) {
        return Err("URL de Home Assistant inválida (usa http:// o https://).".into());
    }
    let mut cmd = Command::new("/usr/bin/curl");
    cmd.args(["-sS", "--max-time", "6", "-K", "-"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    if post_body.is_some() {
        cmd.args(["-X", "POST", "-H", "Content-Type: application/json", "--data-binary", "@-"]);
        // Pass token via separate header file or stdin; here we avoid argv token by using -K - only for GET and env/header for POST.
    }
    let mut cfg = format!(
        "url = \"{}\"\nheader = \"Authorization: Bearer {}\"\n",
        url.replace('"', ""),
        token.replace(['"', '\r', '\n'], "")
    );
    if let Some(body) = post_body {
        // Use curl config file via stdin so neither token nor body ever appears in argv.
        cmd = Command::new("/usr/bin/curl");
        cmd.args(["-sS", "--max-time", "6", "-X", "POST", "-K", "-"])
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped());
        cfg.push_str("header = \"Content-Type: application/json\"\n");
        cfg.push_str(&format!("data-raw = \"{}\"\n", body.replace('\\', "\\\\").replace('"', "\\\"")));
    }
    let mut child = cmd.spawn().map_err(|e| format!("No se pudo lanzar curl: {e}"))?;
    if let Some(mut si) = child.stdin.take() {
        let _ = si.write_all(cfg.as_bytes());
    }
    let out = child.wait_with_output().map_err(|e| format!("Error leyendo respuesta HA: {e}"))?;
    if !out.status.success() {
        let err = String::from_utf8_lossy(&out.stderr);
        return Err(format!("Home Assistant no respondió: {}", err.trim()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).to_string())
}

fn call_ha_toggle_if_configured(hub: &TunnelAppsHub, entity_id: &str, currently_on: bool) -> Option<String> {
    let base = hub.ha_url.lock().unwrap().clone();
    if base.is_empty() {
        return None;
    }
    let tok = ha_token()?;
    let domain = entity_id.split('.').next().unwrap_or("");
    if domain.is_empty() || !entity_id.contains('.') {
        return None;
    }
    let service = match domain {
        "lock" => if currently_on { "lock" } else { "unlock" },
        "scene" => "turn_on",
        "cover" => if currently_on { "close_cover" } else { "open_cover" },
        _ => "toggle",
    };
    let endpoint = format!("{base}/api/services/{domain}/{service}");
    let body = format!("{{\"entity_id\":\"{entity_id}\"}}");
    match ha_curl_request(&endpoint, &tok, Some(&body)) {
        Ok(_) => Some(format!("HA ejecutó {domain}.{service}")),
        Err(e) => Some(e),
    }
}

fn execute_home_device_real(hub: &TunnelAppsHub, dev: &HomeDevice) -> Option<String> {
    match dev.provider.as_str() {
        "alexa_webhook" => {
            let url = dev.target.trim();
            if !(url.starts_with("http://") || url.starts_with("https://")) {
                return Some("Webhook Alexa inválido (usa http:// o https://)".into());
            }
            let out = Command::new("/usr/bin/curl")
                .args(["-sS", "--max-time", "8", "-L", url])
                .stdout(Stdio::null())
                .stderr(Stdio::piped())
                .output();
            match out {
                Ok(o) if o.status.success() => Some(format!("Rutina Alexa disparada: {}", dev.name)),
                Ok(o) => Some(format!("Error webhook Alexa: {}", String::from_utf8_lossy(&o.stderr).trim())),
                Err(e) => Some(format!("No se pudo lanzar curl: {e}")),
            }
        }
        "shortcut" => {
            let name = dev.target.trim();
            if name.is_empty() {
                return Some("Nombre de Atajo macOS vacío".into());
            }
            let out = Command::new("/usr/bin/shortcuts")
                .args(["run", name])
                .stdout(Stdio::null())
                .stderr(Stdio::piped())
                .output();
            match out {
                Ok(o) if o.status.success() => Some(format!("Atajo ejecutado: {name}")),
                Ok(o) => Some(format!("Error en Atajo: {}", String::from_utf8_lossy(&o.stderr).trim())),
                Err(e) => Some(format!("No se pudo ejecutar shortcuts: {e}")),
            }
        }
        _ => call_ha_toggle_if_configured(hub, &dev.id, dev.on),
    }
}

pub fn push_home_to_device(app: &AppHandle, hub: &TunnelAppsHub, link: &crate::link::LinkState) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let devs = hub.home_devices.lock().unwrap().clone();
    if devs.is_empty() {
        let _ = crate::link::send_msg(
            app,
            link,
            "home_e",
            &[("i", "0"), ("n", ""), ("on", "0"), ("s", "0"), ("cnt", "0")],
        );
        return;
    }
    let cnt_s = devs.len().min(3).to_string();
    for (idx, d) in devs.iter().take(3).enumerate() {
        let is = idx.to_string();
        let nm: String = d.name.chars().take(22).collect();
        let on = if d.on { "1" } else { "0" };
        let sens = if d.sensitive { "1" } else { "0" };
        let _ = crate::link::send_msg(
            app,
            link,
            "home_e",
            &[("i", &is), ("n", &nm), ("on", on), ("s", sens), ("cnt", &cnt_s)],
        );
    }
}

/// Parses Streamable HTTP MCP response (either plain JSON or `data: {...}` SSE lines).
pub fn parse_mcp_http_body(raw: &str) -> Result<Value, String> {
    let trimmed = raw.trim();
    if trimmed.starts_with('{') {
        return serde_json::from_str::<Value>(trimmed).map_err(|e| format!("JSON MCP inválido: {e}"));
    }
    let mut last_json: Option<Value> = None;
    for line in trimmed.lines() {
        let l = line.trim();
        if let Some(data) = l.strip_prefix("data:") {
            let d = data.trim();
            if d.starts_with('{') {
                if let Ok(v) = serde_json::from_str::<Value>(d) {
                    last_json = Some(v);
                }
            }
        }
    }
    last_json.ok_or_else(|| "Beeper MCP no devolvió una respuesta JSON-RPC válida.".into())
}

fn extract_mcp_tool_text(resp: &Value) -> Result<String, String> {
    if let Some(err) = resp.get("error") {
        let msg = err.get("message").and_then(|v| v.as_str()).unwrap_or("Error MCP");
        return Err(format!("Beeper MCP error: {msg}"));
    }
    let result = resp.get("result").unwrap_or(resp);
    if let Some(arr) = result.get("content").and_then(|v| v.as_array()) {
        let mut out = String::new();
        for item in arr {
            if let Some(t) = item.get("text").and_then(|v| v.as_str()) {
                if !out.is_empty() {
                    out.push('\n');
                }
                out.push_str(t);
            }
        }
        if !out.is_empty() {
            return Ok(out);
        }
    }
    if let Some(sc) = result.get("structuredContent") {
        return Ok(sc.to_string());
    }
    Ok(result.to_string())
}

fn beeper_mcp_post(token: &str, session_id: Option<&str>, body: &str) -> Result<(Option<String>, String), String> {
    let mut cfg = format!(
        "url = \"{BEEPER_MCP_URL}\"\nheader = \"Authorization: Bearer {}\"\nheader = \"Content-Type: application/json\"\nheader = \"Accept: application/json, text/event-stream\"\n",
        token.replace(['"', '\r', '\n'], "")
    );
    if let Some(sid) = session_id {
        if !sid.is_empty() {
            cfg.push_str(&format!("header = \"Mcp-Session-Id: {}\"\n", sid.replace(['"', '\r', '\n'], "")));
        }
    }
    cfg.push_str(&format!(
        "data-raw = \"{}\"\n",
        body.replace('\\', "\\\\").replace('"', "\\\"")
    ));
    let mut child = Command::new("/usr/bin/curl")
        .args(["-sS", "-i", "--max-time", "8", "-X", "POST", "-K", "-"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("No se pudo lanzar curl para Beeper MCP: {e}"))?;
    if let Some(mut si) = child.stdin.take() {
        let _ = si.write_all(cfg.as_bytes());
    }
    let out = child.wait_with_output().map_err(|e| format!("Error leyendo Beeper MCP: {e}"))?;
    if !out.status.success() {
        return Err(format!("Beeper MCP (:23373) no respondió: {}", String::from_utf8_lossy(&out.stderr).trim()));
    }
    let raw = String::from_utf8_lossy(&out.stdout).to_string();
    let (headers_str, resp_body) = raw
        .split_once("\r\n\r\n")
        .or_else(|| raw.split_once("\n\n"))
        .unwrap_or(("", &raw));
    if let Some(status_line) = headers_str.lines().next() {
        if status_line.contains(" 401 ") || status_line.contains(" 403 ") {
            return Err("Token de Beeper rechazado (401/403). Genera uno nuevo en Beeper > Settings > Integrations.".into());
        }
    }
    let mut new_sid: Option<String> = None;
    for line in headers_str.lines() {
        let low = line.to_ascii_lowercase();
        if low.starts_with("mcp-session-id:") {
            if let Some((_, v)) = line.split_once(':') {
                new_sid = Some(v.trim().to_string());
            }
        }
    }
    Ok((new_sid, resp_body.to_string()))
}

fn beeper_mcp_call_tool(token: &str, tool_name: &str, args: Value) -> Result<String, String> {
    let init_req = serde_json::json!({
        "jsonrpc": "2.0",
        "id": 1,
        "method": "initialize",
        "params": {
            "protocolVersion": "2025-03-26",
            "capabilities": {},
            "clientInfo": { "name": "ai-buddy-hub", "version": "1.2.0" }
        }
    })
    .to_string();
    let (sid, _) = beeper_mcp_post(token, None, &init_req)?;
    let call_req = serde_json::json!({
        "jsonrpc": "2.0",
        "id": 2,
        "method": "tools/call",
        "params": {
            "name": tool_name,
            "arguments": args
        }
    })
    .to_string();
    let (_, body) = beeper_mcp_post(token, sid.as_deref(), &call_req)?;
    let parsed = parse_mcp_http_body(&body)?;
    extract_mcp_tool_text(&parsed)
}

/// Parses Beeper `search_chats` tool output (supports JSON array/items and Beeper Desktop MCP Markdown).
pub fn parse_beeper_chats_text(raw: &str) -> Vec<BeeperChatItem> {
    let mut out = Vec::new();
    if let Ok(v) = serde_json::from_str::<Value>(raw.trim()) {
        let arr = v
            .as_array()
            .or_else(|| v.get("items").and_then(|x| x.as_array()))
            .or_else(|| v.get("chats").and_then(|x| x.as_array()));
        if let Some(items) = arr {
            for c in items.iter().take(24) {
                let id = c
                    .get("id")
                    .or_else(|| c.get("chatID"))
                    .and_then(|x| x.as_str())
                    .unwrap_or("")
                    .to_string();
                let title = c
                    .get("title")
                    .or_else(|| c.get("name"))
                    .and_then(|x| x.as_str())
                    .unwrap_or("Chat")
                    .chars()
                    .take(36)
                    .collect();
                let network = c
                    .get("network")
                    .or_else(|| c.get("accountID"))
                    .and_then(|x| x.as_str())
                    .unwrap_or("Beeper")
                    .chars()
                    .take(18)
                    .collect();
                let preview = c
                    .get("preview")
                    .and_then(|p| p.get("text").or(Some(p)))
                    .or_else(|| c.get("lastMessage").and_then(|m| m.get("text")))
                    .and_then(|x| x.as_str())
                    .unwrap_or("")
                    .chars()
                    .take(90)
                    .collect();
                let unread = c.get("unreadCount").and_then(|x| x.as_u64()).unwrap_or(0) as u32;
                if !id.is_empty() {
                    out.push(BeeperChatItem { chat_id: id, title, network, preview, unread });
                }
            }
            return out;
        }
    }
    // Beeper Desktop MCP Markdown format:
    //   ## <Title> (chatID: <id>)
    //   Chat on <Network> (<account>) with ... It has <N> unread messages.
    //   **Type**: single|group
    //   **Last Activity**: 2026-...
    if raw.contains("\n## ") || raw.starts_with("## ") {
        let mut cur: Option<BeeperChatItem> = None;
        for line in raw.lines() {
            let t = line.trim();
            if let Some(rest) = t.strip_prefix("## ") {
                if let Some(prev) = cur.take() {
                    out.push(prev);
                    if out.len() >= 30 {
                        break;
                    }
                }
                let (title_raw, cid) = if let Some((left, right)) = rest.rsplit_once("(chatID:") {
                    (
                        left.trim(),
                        right.trim().trim_end_matches(')').trim().to_string(),
                    )
                } else {
                    (rest.trim(), String::new())
                };
                if !cid.is_empty() {
                    cur = Some(BeeperChatItem {
                        chat_id: cid,
                        title: title_raw.chars().take(36).collect(),
                        network: "Beeper".into(),
                        preview: String::new(),
                        unread: 0,
                    });
                }
            } else if let Some(ref mut item) = cur {
                if let Some(after) = t.strip_prefix("Chat on ") {
                    let net = after
                        .split('(')
                        .next()
                        .unwrap_or("Beeper")
                        .trim();
                    if !net.is_empty() {
                        item.network = net.chars().take(18).collect();
                    }
                    if let Some(u_part) = t.split("It has ").nth(1) {
                        if let Some(num_s) = u_part.split_whitespace().next() {
                            item.unread = num_s.parse::<u32>().unwrap_or(0);
                        }
                    }
                    if item.preview.is_empty() {
                        item.preview = if item.unread > 0 {
                            format!("{} · {} sin leer", item.network, item.unread)
                        } else {
                            format!("Chat en {}", item.network)
                        };
                    }
                } else if let Some(act) = t.strip_prefix("**Last Activity**:") {
                    let date = act.trim().chars().take(16).collect::<String>();
                    if !date.is_empty() && item.unread == 0 {
                        item.preview = format!("{} · {}", item.network, date.replace('T', " "));
                    }
                }
            }
        }
        if let Some(last) = cur {
            if out.len() < 30 {
                out.push(last);
            }
        }
        if !out.is_empty() {
            return out;
        }
    }
    // Generic text fallback if a custom MCP bridge returns plain bullets
    for (idx, line) in raw.lines().filter(|l| !l.trim().is_empty()).take(10).enumerate() {
        let clean = line.trim().trim_start_matches(['-', '*', ' ']).replace("**", "");
        if clean.len() < 3 || clean.starts_with('#') || clean.starts_with("Found ") || clean.starts_with("Next page") || clean.starts_with("Previous page") {
            continue;
        }
        let cid = clean
            .split("chatID:")
            .nth(1)
            .or_else(|| clean.split("id:").nth(1))
            .map(|s| s.trim().trim_end_matches([')', ']', ',']).split_whitespace().next().unwrap_or("").to_string())
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| format!("chat-{idx}"));
        out.push(BeeperChatItem {
            chat_id: cid,
            title: clean.chars().take(32).collect(),
            network: "Beeper".into(),
            preview: clean.chars().take(84).collect(),
            unread: 0,
        });
    }
    out
}

/// Parses Beeper `list_messages` tool output into clean read-only messages.
pub fn parse_beeper_messages_text(raw: &str) -> Vec<BeeperMsgItem> {
    let mut out = Vec::new();
    if let Ok(v) = serde_json::from_str::<Value>(raw.trim()) {
        let arr = v
            .as_array()
            .or_else(|| v.get("items").and_then(|x| x.as_array()))
            .or_else(|| v.get("messages").and_then(|x| x.as_array()));
        if let Some(items) = arr {
            for m in items.iter().take(12) {
                let sender = m
                    .get("senderName")
                    .or_else(|| m.get("sender"))
                    .and_then(|x| x.as_str())
                    .unwrap_or("Contacto")
                    .chars()
                    .take(24)
                    .collect();
                let text = m
                    .get("text")
                    .or_else(|| m.get("body"))
                    .and_then(|x| x.as_str())
                    .unwrap_or("(adjunto)")
                    .chars()
                    .take(140)
                    .collect();
                let ts = m
                    .get("timestamp")
                    .and_then(|x| x.as_str())
                    .unwrap_or("")
                    .chars()
                    .take(19)
                    .collect();
                let is_sender = m.get("isSender").and_then(|x| x.as_bool()).unwrap_or(false);
                out.push(BeeperMsgItem { sender, text, timestamp: ts, is_sender });
            }
            return out;
        }
    }
    for line in raw.lines().filter(|l| !l.trim().is_empty()).take(10) {
        let clean = line.trim().trim_start_matches(['-', '*', ' ']).replace("**", "");
        if let Some((who, body)) = clean.split_once(':') {
            out.push(BeeperMsgItem {
                sender: who.trim().chars().take(24).collect(),
                text: body.trim().chars().take(140).collect(),
                timestamp: String::new(),
                is_sender: false,
            });
        } else {
            out.push(BeeperMsgItem {
                sender: "Mensaje".into(),
                text: clean.chars().take(140).collect(),
                timestamp: String::new(),
                is_sender: false,
            });
        }
    }
    out
}

pub fn push_chat_to_device(app: &AppHandle, hub: &TunnelAppsHub, link: &crate::link::LinkState) {
    if !crate::link::session_is_up(link) {
        return;
    }
    let c = hub.chat.lock().unwrap().clone();
    let f: String = c.from.chars().take(26).collect();
    let m: String = c.preview.chars().take(64).collect();
    let d: String = c.draft.chars().take(64).collect();
    let ro = if c.read_only { "1" } else { "0" };
    let idx = if c.chats.is_empty() { 0 } else { c.chat_idx + 1 }.to_string();
    let tot = c.chats.len().to_string();
    let _ = crate::link::send_msg(
        app,
        link,
        "chat_m",
        &[("f", &f), ("m", &m), ("d", &d), ("st", &c.status), ("ro", ro), ("i", &idx), ("n", &tot)],
    );
}

pub fn handle_device_chat_msg(
    app: &AppHandle,
    hub: &TunnelAppsState,
    link: &crate::link::LinkState,
    ty: &str,
    kv: &[(String, String)],
) {
    match ty {
        "creq" => push_chat_to_device(app, hub, link),
        "cnav" => {
            let dir = kv
                .iter()
                .find(|(k, _)| k == "d")
                .and_then(|(_, v)| v.parse::<i32>().ok())
                .unwrap_or(1);
            let next_chat_id = {
                let mut c = hub.chat.lock().unwrap();
                if c.chats.is_empty() {
                    None
                } else {
                    let len = c.chats.len() as i32;
                    let ni = ((c.chat_idx as i32 + dir).rem_euclid(len)) as usize;
                    c.chat_idx = ni;
                    let item = c.chats[ni].clone();
                    c.selected_chat_id = item.chat_id.clone();
                    c.from = format!("{} · {}", item.title, item.network).chars().take(26).collect();
                    c.preview = if item.preview.is_empty() { "Cargando mensajes...".into() } else { item.preview };
                    c.status = "idle".into();
                    Some(item.chat_id)
                }
            };
            let _ = app.emit("tunnel_apps", snapshot(hub));
            push_chat_to_device(app, hub, link);
            if let (Some(cid), Some(tok)) = (next_chat_id, beeper_token()) {
                let st_c = Arc::clone(hub);
                let app_c = app.clone();
                let link_c = Arc::clone(link);
                std::thread::spawn(move || {
                    if let Ok(raw) = beeper_mcp_call_tool(&tok, "list_messages", serde_json::json!({ "chatID": cid })) {
                        let msgs = parse_beeper_messages_text(&raw);
                        if let Some(latest) = msgs.first() {
                            let mut c = st_c.chat.lock().unwrap();
                            c.preview = format!("{}: {}", latest.sender, latest.text).chars().take(90).collect();
                            c.messages = msgs;
                        }
                        let _ = app_c.emit("tunnel_apps", snapshot(&st_c));
                        push_chat_to_device(&app_c, &st_c, &link_c);
                    }
                });
            }
        }
        "csend" => {
            // Physically confirmed on the device's S_CHATOK screen over HMAC-authenticated BLE.
            let is_ro = hub.chat.lock().unwrap().read_only;
            if is_ro {
                return;
            }
            let draft = kv
                .iter()
                .find(|(k, _)| k == "d")
                .map(|(_, v)| v.trim().to_string())
                .filter(|s| !s.is_empty());
            let (chat_id, target, body) = {
                let mut c = hub.chat.lock().unwrap();
                if let Some(d) = draft {
                    c.draft = d;
                }
                c.status = "sent".into();
                (c.selected_chat_id.clone(), c.from.clone(), c.draft.clone())
            };
            let mut note_suffix = String::new();
            if !chat_id.is_empty() {
                if let Some(tok) = beeper_token() {
                    match beeper_mcp_call_tool(
                        &tok,
                        "send_message",
                        serde_json::json!({ "chatID": chat_id, "text": body }),
                    ) {
                        Ok(_) => note_suffix = " (Beeper MCP OK)".into(),
                        Err(e) => note_suffix = format!(" (err: {e})"),
                    }
                }
            }
            let ask_id = next_ask_id(hub);
            {
                let mut list = hub.actions.lock().unwrap();
                list.insert(
                    0,
                    PendingPhysicalAction {
                        ask_id,
                        kind: "chat_send".into(),
                        target: target.clone(),
                        summary: format!("{target}: {body}{note_suffix}").chars().take(64).collect(),
                        status: "approved".into(),
                    },
                );
                list.truncate(12);
            }
            let _ = app.emit("tunnel_apps", snapshot(hub));
            push_chat_to_device(app, hub, link);
        }
        _ => {}
    }
}

/// Public helpers so the Agent Router and Voice Gateway can reuse the Keychain-backed Beeper MCP client.
pub fn beeper_token_saved_public() -> bool {
    beeper_token().is_some()
}

pub fn beeper_search_chats_public(query: &str, limit: u32) -> Result<Vec<BeeperChatItem>, String> {
    let Some(tok) = beeper_token() else {
        return Err("Falta el token de Beeper Desktop MCP en el Llavero.".into());
    };
    let mut args = serde_json::json!({ "limit": limit.clamp(1, 50) });
    if !query.trim().is_empty() {
        args["query"] = Value::String(query.trim().to_string());
    }
    let raw = beeper_mcp_call_tool(&tok, "search_chats", args)?;
    Ok(parse_beeper_chats_text(&raw))
}

pub fn beeper_list_messages_public(chat_id: &str) -> Result<Vec<BeeperMsgItem>, String> {
    let Some(tok) = beeper_token() else {
        return Err("Falta el token de Beeper Desktop MCP en el Llavero.".into());
    };
    let raw = beeper_mcp_call_tool(&tok, "list_messages", serde_json::json!({ "chatID": chat_id }))?;
    Ok(parse_beeper_messages_text(&raw))
}

pub fn beeper_send_message_public(chat_id: &str, text: &str) -> Result<String, String> {
    let Some(tok) = beeper_token() else {
        return Err("Falta el token de Beeper Desktop MCP en el Llavero.".into());
    };
    beeper_mcp_call_tool(
        &tok,
        "send_message",
        serde_json::json!({ "chatID": chat_id, "text": text }),
    )
}

#[tauri::command]
pub fn tunnel_beeper_configure(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    token: String,
    read_only: bool,
) -> Result<TunnelAppsSnapshot, String> {
    if !token.trim().is_empty() {
        if !crate::platform::secret_set(BEEPER_KC_SERVICE, BEEPER_KC_ACCOUNT, token.trim().as_bytes()) {
            return Err("No se pudo guardar el token de Beeper MCP en el Llavero.".into());
        }
    }
    {
        let mut c = st.chat.lock().unwrap();
        c.read_only = read_only;
        c.beeper_token_saved = beeper_token().is_some();
    }
    tunnel_beeper_sync(app, st, link)
}

#[tauri::command]
pub fn tunnel_beeper_set_readonly(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    read_only: bool,
) -> TunnelAppsSnapshot {
    {
        let mut c = st.chat.lock().unwrap();
        c.read_only = read_only;
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_chat_to_device(&app, &st, &link);
    snap
}

#[tauri::command]
pub fn tunnel_beeper_sync(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
) -> Result<TunnelAppsSnapshot, String> {
    beeper_sync_readonly(&app, &st, &link)
}

/// 1.4.8: read-only Beeper sync shared by the manual "Leer chats" button and the startup auto-sync.
/// Only calls the read tools search_chats and list_messages; it never calls send_message.
fn beeper_sync_readonly(
    app: &AppHandle,
    st: &TunnelAppsState,
    link: &crate::link::LinkState,
) -> Result<TunnelAppsSnapshot, String> {
    let Some(tok) = beeper_token() else {
        let mut c = st.chat.lock().unwrap();
        c.beeper_live = false;
        c.beeper_token_saved = false;
        c.beeper_note = "Pega tu Access Token de Beeper Desktop (Settings > Integrations > +).".into();
        let snap = snapshot(&st);
        let _ = app.emit("tunnel_apps", &snap);
        return Err("Falta el Access Token de Beeper MCP.".into());
    };
    let raw = beeper_mcp_call_tool(
        &tok,
        "search_chats",
        serde_json::json!({ "inbox": "primary", "limit": 15 }),
    );
    match raw {
        Ok(txt) => {
            let chats = parse_beeper_chats_text(&txt);
            let first_cid = chats.first().map(|x| x.chat_id.clone());
            let mut first_msgs = Vec::new();
            if let Some(ref cid) = first_cid {
                if let Ok(mraw) = beeper_mcp_call_tool(&tok, "list_messages", serde_json::json!({ "chatID": cid })) {
                    first_msgs = parse_beeper_messages_text(&mraw);
                }
            }
            {
                let mut c = st.chat.lock().unwrap();
                c.beeper_live = true;
                c.beeper_token_saved = true;
                c.beeper_note = format!(
                    "Beeper MCP conectado (:23373) · {} chats reales · {}",
                    chats.len(),
                    if c.read_only { "Modo solo lectura" } else { "Lectura + envío con toque físico" }
                );
                if let Some(first) = chats.first() {
                    c.selected_chat_id = first.chat_id.clone();
                    c.chat_idx = 0;
                    c.from = format!("{} · {}", first.title, first.network).chars().take(26).collect();
                    c.preview = first_msgs
                        .first()
                        .map(|m| format!("{}: {}", m.sender, m.text))
                        .unwrap_or_else(|| first.preview.clone())
                        .chars()
                        .take(90)
                        .collect();
                }
                c.chats = chats;
                c.messages = first_msgs;
            }
            let snap = snapshot(&st);
            let _ = app.emit("tunnel_apps", &snap);
            push_chat_to_device(&app, &st, &link);
            Ok(snap)
        }
        Err(e) => {
            {
                let mut c = st.chat.lock().unwrap();
                c.beeper_live = false;
                c.beeper_note = e.clone();
            }
            let _ = app.emit("tunnel_apps", snapshot(&st));
            Err(e)
        }
    }
}

/// 1.4.8: pure decision for the startup auto-sync (host-testable, no I/O).
pub fn beeper_autosync_should_run(token_saved: bool, port_listening: bool, already_live: bool) -> bool {
    token_saved && port_listening && !already_live
}

/// 1.4.8: Hub module state for Beeper. "ready" only when the MCP port answers and the Keychain token exists.
pub fn beeper_hub_state(token_saved: bool, port_listening: bool, live: bool) -> (&'static str, String) {
    if live && token_saved && port_listening {
        ("ready", "Beeper MCP live (:23373) · chats synced read-only".into())
    } else if token_saved && port_listening {
        ("ready", "Beeper MCP reachable (:23373) · token in Keychain · read-only auto-sync pending".into())
    } else if !port_listening && token_saved {
        ("offline", "Beeper token saved · Beeper Desktop API (:23373) not running".into())
    } else if port_listening {
        ("offline", "Beeper Desktop API (:23373) detected · Access Token not saved".into())
    } else {
        ("planned", "Beeper Desktop API (:23373) not running · token not saved".into())
    }
}

pub fn beeper_live_now(st: &TunnelAppsState) -> bool {
    st.chat.lock().map(|c| c.beeper_live).unwrap_or(false)
}

pub fn beeper_port_listening_public() -> bool {
    beeper_port_listening()
}

/// 1.4.8: background read-only auto-sync. Runs at startup and keeps retrying (every 30 s while not live,
/// every 5 min once live) so beeper_live becomes true without a manual click when the Keychain token
/// com.aibuddy.hub.beeper exists and 127.0.0.1:23373 is listening. Never sends a Beeper message.
pub fn start_beeper_autosync(app: AppHandle, st: TunnelAppsState, link: crate::link::LinkState) {
    std::thread::Builder::new()
        .name("beeper-autosync".into())
        .spawn(move || {
            // Give the window a moment to load before the first probe.
            std::thread::sleep(std::time::Duration::from_millis(1500));
            let mut ticks: u64 = 0;
            loop {
                let live = beeper_live_now(&st);
                let token_saved = beeper_token().is_some();
                let listening = token_saved && beeper_port_listening();
                // Not live yet: sync as soon as token + port allow it. Already live: refresh read-only
                // every 5 min (10 ticks of 30 s) so chats do not stay frozen after the first success.
                ticks += 1;
                let refresh_due = live && token_saved && listening && ticks % 10 == 0;
                if beeper_autosync_should_run(token_saved, listening, live) || refresh_due {
                    match beeper_sync_readonly(&app, &st, &link) {
                        Ok(_) => eprintln!("beeper: read-only auto-sync ok"),
                        Err(e) => eprintln!("beeper: read-only auto-sync failed: {e}"),
                    }
                } else if live && (!token_saved || !listening) {
                    // Beeper Desktop closed or token removed: reflect it instead of staying "live".
                    if let Ok(mut c) = st.chat.lock() {
                        c.beeper_live = false;
                        c.beeper_token_saved = token_saved;
                        c.beeper_note = if !token_saved {
                            "Pega tu Access Token de Beeper Desktop (Settings > Integrations > +).".into()
                        } else {
                            "Abre Beeper Desktop y activa Beeper Desktop API (:23373)".into()
                        };
                    }
                    let _ = app.emit("tunnel_apps", snapshot(&st));
                }
                // Always tick every 30 s so a closed Beeper Desktop or removed token clears "live" promptly.
                std::thread::sleep(std::time::Duration::from_secs(30));
            }
        })
        .ok();
}

#[tauri::command]
pub fn tunnel_beeper_open_chat(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    chat_id: String,
) -> Result<TunnelAppsSnapshot, String> {
    let Some(tok) = beeper_token() else {
        return Err("Configura tu token de Beeper MCP primero.".into());
    };
    let mraw = beeper_mcp_call_tool(&tok, "list_messages", serde_json::json!({ "chatID": chat_id }))?;
    let msgs = parse_beeper_messages_text(&mraw);
    {
        let mut c = st.chat.lock().unwrap();
        if let Some((idx, item)) = c.chats.iter().enumerate().find(|(_, x)| x.chat_id == chat_id).map(|(i, x)| (i, x.clone())) {
            c.chat_idx = idx;
            c.selected_chat_id = item.chat_id.clone();
            c.from = format!("{} · {}", item.title, item.network).chars().take(26).collect();
            c.preview = msgs
                .first()
                .map(|m| format!("{}: {}", m.sender, m.text))
                .unwrap_or_else(|| item.preview.clone())
                .chars()
                .take(90)
                .collect();
        }
        c.messages = msgs;
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_chat_to_device(&app, &st, &link);
    Ok(snap)
}

pub fn handle_device_home_msg(
    app: &AppHandle,
    hub: &TunnelAppsState,
    link: &crate::link::LinkState,
    ty: &str,
    kv: &[(String, String)],
) {
    match ty {
        "hreq" => push_home_to_device(app, hub, link),
        "hact" => {
            let idx = kv
                .iter()
                .find(|(k, _)| k == "i")
                .and_then(|(_, v)| v.parse::<usize>().ok())
                .unwrap_or(99);
            let ok = kv
                .iter()
                .find(|(k, _)| k == "ok")
                .map(|(_, v)| v == "1")
                .unwrap_or(false);
            let target = {
                let devs = hub.home_devices.lock().unwrap();
                devs.get(idx).cloned()
            };
            let Some(dev) = target else { return };
            if dev.sensitive && !ok {
                return;
            }
            let st_c = Arc::clone(hub);
            let app_c = app.clone();
            let link_c = Arc::clone(link);
            std::thread::spawn(move || {
                let ha_res = execute_home_device_real(&st_c, &dev);
                {
                    let mut devs = st_c.home_devices.lock().unwrap();
                    if let Some(d) = devs.get_mut(idx) {
                        d.on = !d.on;
                    }
                    save_home_devices(&devs);
                }
                if let Some(note) = ha_res {
                    *st_c.ha_note.lock().unwrap() = note;
                }
                if dev.sensitive {
                    let ask_id = next_ask_id(&st_c);
                    let mut list = st_c.actions.lock().unwrap();
                    list.insert(
                        0,
                        PendingPhysicalAction {
                            ask_id,
                            kind: "home_sensitive".into(),
                            target: dev.name.clone(),
                            summary: format!("Confirmado físicamente: {}", dev.name),
                            status: "approved".into(),
                        },
                    );
                    list.truncate(12);
                }
                let _ = app_c.emit("tunnel_apps", snapshot(&st_c));
                push_home_to_device(&app_c, &st_c, &link_c);
            });
        }
        _ => {}
    }
}

fn next_ask_id(hub: &TunnelAppsHub) -> String {
    let n = hub.seq.fetch_add(1, Ordering::SeqCst);
    format!("ta{n:03}")
}

/// Processes a physically signed `@answer id=... ok=1|0` from the device.
/// Only this function can approve a sensitive Tunnel App action.
pub fn on_physical_answer(app: &AppHandle, hub: &TunnelAppsHub, ask_id: &str, ok: bool) -> bool {
    let mut matched = false;
    {
        let mut list = hub.actions.lock().unwrap();
        if let Some(act) = list.iter_mut().find(|a| a.ask_id == ask_id && a.status == "waiting_device") {
            act.status = if ok { "approved".into() } else { "denied".into() };
            matched = true;
        }
    }
    if matched && ok {
        let mut toggled_entity: Option<(String, bool)> = None;
        if let Some(dev_id) = hub.pending_home_toggle.lock().unwrap().remove(ask_id) {
            let mut devs = hub.home_devices.lock().unwrap();
            if let Some(d) = devs.iter_mut().find(|x| x.id == dev_id) {
                toggled_entity = Some((d.id.clone(), d.on));
                d.on = !d.on;
            }
        } else {
            let mut c = hub.chat.lock().unwrap();
            if c.status == "waiting_device" {
                c.status = "sent".into();
            }
        }
        if let Some((eid, prev_on)) = toggled_entity {
            if let Some(note) = call_ha_toggle_if_configured(hub, &eid, prev_on) {
                *hub.ha_note.lock().unwrap() = note;
            }
        }
    } else if matched {
        hub.pending_home_toggle.lock().unwrap().remove(ask_id);
        let mut c = hub.chat.lock().unwrap();
        if c.status == "waiting_device" {
            c.status = "idle".into();
        }
    }
    if matched {
        let _ = app.emit("tunnel_apps", snapshot(hub));
    }
    matched
}

#[tauri::command]
pub fn tunnel_apps_get(st: State<'_, TunnelAppsState>) -> TunnelAppsSnapshot {
    snapshot(&st)
}

#[tauri::command]
pub fn tunnel_terminal_run(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    preset: String,
) -> Result<TunnelAppsSnapshot, String> {
    let (label, lines) = run_shell_grid(&preset)?;
    *st.terminal_cmd.lock().unwrap() = label;
    *st.terminal_lines.lock().unwrap() = lines;
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_terminal_to_device(&app, &st, &link);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_reader_load(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    title: String,
    body: String,
) -> Result<TunnelAppsSnapshot, String> {
    let input = body.trim();
    if input.starts_with("http://") || input.starts_with("https://") {
        let (fetched_title, readable, links) = fetch_url_readable(input)?;
        *st.reader_title.lock().unwrap() = fetched_title;
        *st.reader_url.lock().unwrap() = input.to_string();
        *st.reader_pages.lock().unwrap() = paginate_reader(&readable, 135);
        *st.reader_page_idx.lock().unwrap() = 0;
        *st.reader_links.lock().unwrap() = links;
    } else {
        *st.reader_title.lock().unwrap() = if title.trim().is_empty() {
            "Lectura".into()
        } else {
            title.trim().chars().take(48).collect()
        };
        *st.reader_url.lock().unwrap() = String::new();
        *st.reader_pages.lock().unwrap() = paginate_reader(input, 135);
        *st.reader_page_idx.lock().unwrap() = 0;
        *st.reader_links.lock().unwrap() = Vec::new();
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_reader_page_to_device(&app, &st, &link, 0, true);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_chat_queue_draft(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    recipient: String,
    message: String,
) -> Result<TunnelAppsSnapshot, String> {
    if recipient.trim().is_empty() || message.trim().is_empty() {
        return Err("Escribe destinatario y mensaje antes de pedir confirmación física.".into());
    }
    if !crate::link::session_is_up(&link) {
        return Err("Conecta el AI Buddy (o modo Virtual) para confirmar el envío físicamente.".into());
    }
    let ask_id = next_ask_id(&st);
    let summary: String = format!("{}: {}", recipient.trim(), message.trim()).chars().take(64).collect();
    crate::link::send_msg(
        &app,
        &link,
        "ask",
        &[
            ("id", &ask_id),
            ("kind", "approve"),
            ("a", "Beeper"),
            ("title", &format!("Enviar a {}", recipient.trim().chars().take(24).collect::<String>())),
            ("body", &message.trim().chars().take(48).collect::<String>()),
        ],
    )?;
    {
        let mut c = st.chat.lock().unwrap();
        c.from = recipient.trim().chars().take(26).collect();
        c.draft = message.trim().chars().take(64).collect();
        c.status = "waiting_device".into();
    }
    push_chat_to_device(&app, &st, &link);
    {
        let mut list = st.actions.lock().unwrap();
        list.insert(
            0,
            PendingPhysicalAction {
                ask_id,
                kind: "chat_send".into(),
                target: recipient.trim().to_string(),
                summary,
                status: "waiting_device".into(),
            },
        );
        list.truncate(12);
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_ha_configure(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    url: String,
    token: String,
) -> Result<TunnelAppsSnapshot, String> {
    let clean_url = url.trim().trim_end_matches('/').to_string();
    if !clean_url.is_empty() && !(clean_url.starts_with("http://") || clean_url.starts_with("https://")) {
        return Err("La URL de Home Assistant debe empezar con http:// o https://".into());
    }
    save_ha_url(&clean_url);
    *st.ha_url.lock().unwrap() = clean_url.clone();
    if !token.trim().is_empty() {
        if !crate::platform::secret_set(HA_KC_SERVICE, HA_KC_ACCOUNT, token.trim().as_bytes()) {
            return Err("No se pudo guardar el token de Home Assistant en el Llavero.".into());
        }
    }
    if clean_url.is_empty() {
        *st.ha_live.lock().unwrap() = false;
        *st.ha_note.lock().unwrap() = "URL vacía · usando modo local".into();
    } else if let Some(tok) = ha_token() {
        match ha_curl_request(&format!("{clean_url}/api/states"), &tok, None)
            .and_then(|raw| parse_ha_states_json(&raw))
        {
            Ok(devs) if !devs.is_empty() => {
                *st.home_devices.lock().unwrap() = devs;
                *st.ha_live.lock().unwrap() = true;
                *st.ha_note.lock().unwrap() = "Conectado a Home Assistant (token solo en Llavero)".into();
            }
            Ok(_) => {
                *st.ha_live.lock().unwrap() = true;
                *st.ha_note.lock().unwrap() = "Conectado a HA (sin entidades light/switch/lock)".into();
            }
            Err(e) => {
                *st.ha_live.lock().unwrap() = false;
                *st.ha_note.lock().unwrap() = e;
            }
        }
    } else {
        *st.ha_live.lock().unwrap() = false;
        *st.ha_note.lock().unwrap() = "Falta token de Home Assistant en Llavero".into();
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_home_to_device(&app, &st, &link);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_home_add_action(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    name: String,
    provider: String,
    target: String,
    sensitive: bool,
) -> Result<TunnelAppsSnapshot, String> {
    let clean_name: String = name.trim().chars().take(24).collect();
    let clean_target = target.trim().to_string();
    if clean_name.is_empty() || clean_target.is_empty() {
        return Err("Escribe un nombre y la URL de rutina Alexa o nombre del Atajo macOS.".into());
    }
    if provider == "alexa_webhook" && !(clean_target.starts_with("http://") || clean_target.starts_with("https://")) {
        return Err("El webhook de Alexa (Voice Monkey / mkZense / IFTTT) debe empezar con https://".into());
    }
    let id = format!("{}_{}", provider, st.seq.fetch_add(1, Ordering::SeqCst));
    {
        let mut devs = st.home_devices.lock().unwrap();
        devs.push(HomeDevice {
            id,
            name: clean_name.clone(),
            sensitive,
            on: false,
            provider: provider.clone(),
            target: clean_target,
        });
        save_home_devices(&devs);
    }
    *st.ha_live.lock().unwrap() = true;
    *st.ha_note.lock().unwrap() = format!("Añadido ({provider}): {clean_name}");
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_home_to_device(&app, &st, &link);
    Ok(snap)
}

#[tauri::command]
pub fn tunnel_home_remove_action(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    device_id: String,
) -> TunnelAppsSnapshot {
    {
        let mut devs = st.home_devices.lock().unwrap();
        devs.retain(|d| d.id != device_id);
        save_home_devices(&devs);
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    push_home_to_device(&app, &st, &link);
    snap
}

#[tauri::command]
pub fn tunnel_home_list_shortcuts() -> Vec<String> {
    let out = Command::new("/usr/bin/shortcuts")
        .arg("list")
        .stderr(Stdio::null())
        .output();
    match out {
        Ok(o) if o.status.success() => String::from_utf8_lossy(&o.stdout)
            .lines()
            .map(|l| l.trim().to_string())
            .filter(|l| !l.is_empty())
            .take(30)
            .collect(),
        _ => Vec::new(),
    }
}

#[tauri::command]
pub fn tunnel_home_toggle(
    app: AppHandle,
    st: State<'_, TunnelAppsState>,
    link: State<'_, crate::link::LinkState>,
    device_id: String,
) -> Result<TunnelAppsSnapshot, String> {
    let target_dev = {
        let mut devs = st.home_devices.lock().unwrap();
        if let Some(d) = devs.iter_mut().find(|x| x.id == device_id) {
            let snap_d = d.clone();
            if !d.sensitive {
                d.on = !d.on;
                save_home_devices(&devs);
            }
            Some(snap_d)
        } else {
            None
        }
    };
    let Some(dev) = target_dev else {
        return Err("Dispositivo de Casa desconocido.".into());
    };
    if !dev.sensitive {
        if let Some(note) = execute_home_device_real(&st, &dev) {
            *st.ha_note.lock().unwrap() = note;
        }
        push_home_to_device(&app, &st, &link);
    } else {
        let name = dev.name.clone();
        if !crate::link::session_is_up(&link) {
            return Err("Las acciones sensibles (cerradura) requieren confirmación física en el AI Buddy.".into());
        }
        let ask_id = next_ask_id(&st);
        crate::link::send_msg(
            &app,
            &link,
            "ask",
            &[
                ("id", &ask_id),
                ("kind", "approve"),
                ("a", "Home"),
                ("title", &format!("Cambiar {name}")),
                ("body", "Acción sensible · requiere toque físico"),
            ],
        )?;
        st.pending_home_toggle.lock().unwrap().insert(ask_id.clone(), device_id);
        let mut list = st.actions.lock().unwrap();
        list.insert(
            0,
            PendingPhysicalAction {
                ask_id,
                kind: "home_sensitive".into(),
                target: name.clone(),
                summary: format!("Confirmación física para {name}"),
                status: "waiting_device".into(),
            },
        );
        list.truncate(12);
    }
    let snap = snapshot(&st);
    let _ = app.emit("tunnel_apps", &snap);
    Ok(snap)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn beeper_autosync_only_when_token_and_port_and_not_live() {
        assert!(beeper_autosync_should_run(true, true, false));
        assert!(!beeper_autosync_should_run(false, true, false));
        assert!(!beeper_autosync_should_run(true, false, false));
        assert!(!beeper_autosync_should_run(true, true, true));
    }

    #[test]
    fn beeper_hub_state_reflects_live_reachability() {
        assert_eq!(beeper_hub_state(true, true, true).0, "ready");
        assert_eq!(beeper_hub_state(true, true, false).0, "ready");
        assert_eq!(beeper_hub_state(true, false, false).0, "offline");
        assert_eq!(beeper_hub_state(false, true, false).0, "offline");
        assert_eq!(beeper_hub_state(false, false, false).0, "planned");
        // A stale live flag without token or port must not report ready.
        assert_ne!(beeper_hub_state(false, true, true).0, "ready");
        assert_ne!(beeper_hub_state(true, false, true).0, "ready");
    }

    #[test]
    fn terminal_grid_caps_at_32x16_and_reader_paginates() {
        let long_line = format!("\x1b[32m{}\x1b[0m", "a".repeat(80));
        let grid = format_terminal_grid(&long_line);
        assert!(grid.len() <= 16);
        assert!(grid.iter().all(|l| l.chars().count() <= 32));
        assert!(!grid[0].contains('\x1b'));

        let pages = paginate_reader("uno dos tres cuatro cinco seis siete ocho nueve diez once doce", 20);
        assert!(pages.len() >= 2);

        let html = r#"<html><head><title>Hola &amp; Mundo</title></head><body><script>bad()</script><p>Texto limpio.</p><a href="/docs">Ver Docs</a></body></html>"#;
        let (t, body, links) = extract_html_readable("https://example.com/start", html);
        assert_eq!(t, "Hola & Mundo");
        assert!(body.contains("Texto limpio."));
        assert!(!body.contains("bad()"));
        assert_eq!(links.len(), 1);
        assert_eq!(links[0].url, "https://example.com/docs");

        let ha_json = r#"[{"entity_id":"light.desk","state":"on","attributes":{"friendly_name":"Luz Desk"}},{"entity_id":"lock.front","state":"locked","attributes":{"friendly_name":"Cerradura"}}]"#;
        let devs = parse_ha_states_json(ha_json).unwrap();
        assert_eq!(devs.len(), 2);
        assert!(!devs[0].sensitive && devs[0].on);
        assert!(devs[1].sensitive && !devs[1].on);

        let sse = "event: message\ndata: {\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"[{\\\"id\\\":\\\"!c1\\\",\\\"title\\\":\\\"Equipo\\\",\\\"network\\\":\\\"WhatsApp\\\",\\\"unreadCount\\\":2}]\"}]}}\n\n";
        let v = parse_mcp_http_body(sse).unwrap();
        let txt = extract_mcp_tool_text(&v).unwrap();
        let chats = parse_beeper_chats_text(&txt);
        assert_eq!(chats.len(), 1);
        assert_eq!(chats[0].title, "Equipo");
        assert_eq!(chats[0].network, "WhatsApp");

        let md = "# Chats\n\nFound 2 chats\n\n## Cue (chatID: 823)\nChat on Telegram (telegram.1) with Cue. It has 3 unread messages.\n**Type**: single\n\n## Instinct (chatID: 84)\nChat on WhatsApp (whatsapp.1) with Instinct.\n**Last Activity**: 2026-12-07T20:51:26.000Z\n";
        let md_chats = parse_beeper_chats_text(md);
        assert_eq!(md_chats.len(), 2);
        assert_eq!(md_chats[0].chat_id, "823");
        assert_eq!(md_chats[0].title, "Cue");
        assert_eq!(md_chats[0].network, "Telegram");
        assert_eq!(md_chats[0].unread, 3);
        assert_eq!(md_chats[1].chat_id, "84");
        assert_eq!(md_chats[1].network, "WhatsApp");
    }
}
