//! AI Buddy 0.9.3 / Desktop 1.4.7 extensions for Patio Mac Bridge (:7435):
//! 1. Live watch telemetry parsed from Patio HTTP heartbeat headers (for `self.status`).
//! 2. Live Tamagotchi stats (`comida`, `animo`, `energia`, `orden`) derived from real Hub/agent telemetry.
//! 3. Safe local JSON-RPC 2.0 MCP endpoint (`POST /api/mcp`) exposing `self.*` tools and
//!    `hub.ask_agent` (Xiaozhi / MCP hands-free agent delegation) with strict auth/CSRF guards
//!    and fail-safe physical-approval invariants (MCP can NEVER approve or resolve approvals).

use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::sync::mpsc;
use std::sync::Arc;
use std::time::Duration;
use tauri::{AppHandle, Emitter};

pub const MAX_MCP_BODY_BYTES: usize = 16 * 1024;
pub const MAX_ASK_AGENT_PROMPT_CHARS: usize = 1000;
pub const ASK_AGENT_SYNC_TIMEOUT_SECS: u64 = 25;

/// Canonical 16-entry Agent order from docs/plan/ROADMAP.md (desktop roster IDs).
pub fn is_known_agent_id(raw: &str) -> bool {
    if !crate::patio_bridge::is_valid_agent_id(raw) {
        return false;
    }
    let canonical = crate::agent_router::normalize_agent_id(raw);
    CANONICAL_16_AGENT_IDS.contains(&canonical.as_str())
}

pub const CANONICAL_16_AGENT_IDS: [&str; 16] = [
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

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct DeviceTelemetry {
    pub firmware_version: String,
    pub battery_pct: Option<u8>,
    pub charging: Option<bool>,
    pub wifi_ssid: String,
    pub wifi_rssi: Option<i32>,
    pub wifi_ip: String,
    pub active_app: String,
    pub free_ram_bytes: Option<u64>,
    pub free_psram_bytes: Option<u64>,
    pub updated_at: String,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct TamagotchiStats {
    pub comida: u8,
    pub animo: u8,
    pub energia: u8,
    pub orden: u8,
}

impl Default for TamagotchiStats {
    fn default() -> Self {
        Self {
            comida: 78,
            animo: 76,
            energia: 74,
            orden: 82,
        }
    }
}

fn sanitize_header_str(raw: &str, max_chars: usize) -> String {
    let mut out = String::new();
    for ch in raw.chars() {
        if out.chars().count() >= max_chars {
            break;
        }
        if !ch.is_control() {
            out.push(ch);
        }
    }
    out.trim().to_string()
}

/// Updates a `DeviceTelemetry` record from optional `X-AB-*` HTTP headers sent by the watch.
/// Returns true if at least one recognized header was present.
pub fn apply_telemetry_headers<'a, I>(
    dst: &mut DeviceTelemetry,
    headers: I,
    now_iso: &str,
) -> bool
where
    I: IntoIterator<Item = (&'a str, &'a str)>,
{
    let mut updated = false;
    for (k, v) in headers {
        if k.eq_ignore_ascii_case("x-ab-fw") {
            let s = sanitize_header_str(v, 24);
            if !s.is_empty() {
                dst.firmware_version = s;
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-batt") {
            if let Ok(n) = v.trim().parse::<i32>() {
                dst.battery_pct = Some(n.clamp(0, 100) as u8);
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-chg") {
            let t = v.trim();
            dst.charging = Some(t == "1" || t.eq_ignore_ascii_case("true"));
            updated = true;
        } else if k.eq_ignore_ascii_case("x-ab-rssi") {
            if let Ok(n) = v.trim().parse::<i32>() {
                dst.wifi_rssi = Some(n.clamp(-127, 0));
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-ip") {
            let s = sanitize_header_str(v, 45);
            if !s.is_empty() {
                dst.wifi_ip = s;
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-ssid") {
            let s = sanitize_header_str(v, 36);
            if !s.is_empty() {
                dst.wifi_ssid = s;
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-app") {
            let s = sanitize_header_str(v, 32);
            if !s.is_empty() {
                dst.active_app = s;
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-ram") {
            if let Ok(n) = v.trim().parse::<u64>() {
                dst.free_ram_bytes = Some(n.min(16 * 1024 * 1024));
                updated = true;
            }
        } else if k.eq_ignore_ascii_case("x-ab-psram") {
            if let Ok(n) = v.trim().parse::<u64>() {
                dst.free_psram_bytes = Some(n.min(64 * 1024 * 1024));
                updated = true;
            }
        }
    }
    if updated {
        dst.updated_at = now_iso.to_string();
    }
    updated
}

/// Computes deterministic, clamped Tamagotchi stats (`0..=100`) from live agent telemetry:
/// - `comida`: quota / token headroom health
/// - `animo`: reachability + recent activity - error penalty
/// - `energia`: workload responsiveness (idle vs thinking vs offline)
/// - `orden`: clean queue (penalized by pending approvals and errors)
pub fn compute_tamagotchi_stats(
    reachable: bool,
    running: bool,
    thinking: bool,
    has_error: bool,
    usage_pct: u8,
    pending_approvals: usize,
    history_turns: usize,
) -> TamagotchiStats {
    let up = usage_pct.min(100) as i32;

    let mut comida = 100 - (up * 7 / 10);
    if reachable {
        comida += 6;
    } else {
        comida -= 10;
    }

    let mut animo = if reachable {
        84
    } else if running {
        70
    } else {
        52
    };
    if running || history_turns > 0 {
        animo += 8;
    }
    if has_error {
        animo -= 28;
    }

    let mut energia = if thinking {
        70
    } else if reachable {
        90
    } else {
        58
    };
    if up > 80 {
        energia -= (up - 80) / 2;
    }

    let mut orden = 94 - (pending_approvals.min(5) as i32 * 14);
    if has_error {
        orden -= 22;
    }
    if !reachable {
        orden -= 8;
    }

    TamagotchiStats {
        comida: comida.clamp(12, 100) as u8,
        animo: animo.clamp(12, 100) as u8,
        energia: energia.clamp(12, 100) as u8,
        orden: orden.clamp(12, 100) as u8,
    }
}

#[derive(Debug, PartialEq, Eq)]
pub enum McpAuthOutcome {
    Allowed,
    ForbiddenOrigin,
    Unauthorized,
}

fn is_allowed_origin(origin: &str) -> bool {
    let o = origin.trim().to_ascii_lowercase();
    if o == "tauri://localhost" || o == "https://tauri.localhost" {
        return true;
    }
    let rest = if let Some(r) = o.strip_prefix("http://") {
        r
    } else if let Some(r) = o.strip_prefix("https://") {
        r
    } else {
        return false;
    };
    // Reject path/userinfo/query tricks in Origin header
    if rest.contains('/') || rest.contains('@') || rest.contains('?') || rest.contains('#') {
        return false;
    }
    let host = if let Some(after_lbrack) = rest.strip_prefix('[') {
        let Some((h, tail)) = after_lbrack.split_once(']') else { return false; };
        if !tail.is_empty() {
            let Some(port_s) = tail.strip_prefix(':') else { return false; };
            if port_s.is_empty() || !port_s.chars().all(|c| c.is_ascii_digit()) { return false; }
        }
        h
    } else if let Some((h, port_s)) = rest.split_once(':') {
        if port_s.is_empty() || !port_s.chars().all(|c| c.is_ascii_digit()) { return false; }
        h
    } else {
        rest
    };
    host == "localhost" || host == "127.0.0.1" || host == "::1"
}

/// Guards `POST /api/mcp`:
/// - Blocks cross-origin browser requests (CSRF defense).
/// - Allows valid Bearer token from any authorized client OR strictly loopback peers (127.0.0.1 / ::1).
pub fn check_mcp_auth(
    is_loopback: bool,
    auth_header: Option<&str>,
    expected_token: &str,
    origin_header: Option<&str>,
) -> McpAuthOutcome {
    if let Some(origin) = origin_header {
        if !origin.trim().is_empty() && !is_allowed_origin(origin) {
            return McpAuthOutcome::ForbiddenOrigin;
        }
    }
    if crate::patio_bridge::verify_bearer(auth_header, expected_token) {
        return McpAuthOutcome::Allowed;
    }
    if is_loopback {
        return McpAuthOutcome::Allowed;
    }
    McpAuthOutcome::Unauthorized
}

pub fn mcp_tools_list() -> Value {
    json!({
        "tools": [
            {
                "name": "self.status",
                "description": "Read-only Hub status, LAN/hotspot/Tailscale URLs, watch telemetry (firmware, battery, Wi-Fi, RAM/PSRAM), and pending physical approval count.",
                "inputSchema": {
                    "type": "object",
                    "properties": {},
                    "additionalProperties": false
                }
            },
            {
                "name": "self.agents.list",
                "description": "Read-only list of all 16 AI Buddy agents in canonical order with reachability, backend, thinking state, unread count, usage summary, and live Tamagotchi stats.",
                "inputSchema": {
                    "type": "object",
                    "properties": {},
                    "additionalProperties": false
                }
            },
            {
                "name": "self.patio.feed",
                "description": "Read-only latest Patio feed posts and per-agent DM thread summaries.",
                "inputSchema": {
                    "type": "object",
                    "properties": {},
                    "additionalProperties": false
                }
            },
            {
                "name": "self.approvals.list",
                "description": "Read-only snapshot of pending physical approvals and recent resolution history.",
                "inputSchema": {
                    "type": "object",
                    "properties": {},
                    "additionalProperties": false
                }
            },
            {
                "name": "self.approvals.request",
                "description": "Enqueue a PermissionRequest for physical touch approval on the AI Buddy watch. MCP can NEVER approve or resolve approvals.",
                "inputSchema": {
                    "type": "object",
                    "required": ["agent_id", "action", "summary"],
                    "properties": {
                        "agent_id": { "type": "string", "description": "Target agent ID (e.g. codex, claude_code, grok_bot)" },
                        "action": { "type": "string", "description": "Short action label (max 40 chars)" },
                        "summary": { "type": "string", "description": "Human-readable description shown on the watch (max 140 chars)" },
                        "risk": { "type": "string", "enum": ["low", "medium", "high"] },
                        "ttl_sec": { "type": "integer", "minimum": 5, "maximum": 300 }
                    },
                    "additionalProperties": false
                }
            },
            {
                "name": "hub.ask_agent",
                "description": "Delegate a question or task to any of the 16 AI Buddy agents via the local agent router (e.g. from Xiaozhi or another MCP client). Records the turn in that agent's Patio DM thread so it appears on the watch.",
                "inputSchema": {
                    "type": "object",
                    "required": ["agent_id", "prompt"],
                    "properties": {
                        "agent_id": { "type": "string", "description": "Any of the 16 AI Buddy agent IDs (firmware or desktop ID)" },
                        "prompt": { "type": "string", "description": "Question or task for the target agent (max 1000 chars)" },
                        "wait": { "type": "boolean", "description": "Wait up to 25s for the reply (default true); set false for async dispatch" }
                    },
                    "additionalProperties": false
                }
            }
        ]
    })
}

fn rpc_ok(id: Value, result: Value) -> Value {
    json!({
        "jsonrpc": "2.0",
        "id": id,
        "result": result
    })
}

fn rpc_err(id: Value, code: i32, message: &str) -> Value {
    json!({
        "jsonrpc": "2.0",
        "id": id,
        "error": {
            "code": code,
            "message": message
        }
    })
}

fn tool_ok(id: Value, structured: Value) -> Value {
    let text = serde_json::to_string(&structured).unwrap_or_else(|_| "{}".into());
    rpc_ok(
        id,
        json!({
            "content": [{ "type": "text", "text": text }],
            "structuredContent": structured,
            "isError": false
        }),
    )
}

fn sanitize_prompt(raw: &str) -> String {
    let mut out = String::new();
    for ch in raw.chars() {
        if out.chars().count() >= MAX_ASK_AGENT_PROMPT_CHARS {
            break;
        }
        if ch == '\n' || ch == '\t' || !ch.is_control() {
            out.push(ch);
        }
    }
    out.trim().to_string()
}

pub fn handle_mcp_jsonrpc<F>(
    raw_body: &[u8],
    hub: &Arc<crate::patio_bridge::PatioBridgeHub>,
    agents: &crate::agents::AgentsHub,
    router: &Arc<crate::agent_router::AgentRouterHub>,
    app: Option<AppHandle>,
    dispatch_fn: F,
) -> Value
where
    F: Fn(&Arc<crate::agent_router::AgentRouterHub>, &str, &str) -> Result<crate::agent_router::AgentReplyResult, String>
        + Send
        + Sync
        + 'static,
{
    let Ok(req) = serde_json::from_slice::<Value>(raw_body) else {
        return rpc_err(Value::Null, -32700, "Parse error: invalid JSON");
    };
    let id = req.get("id").cloned().unwrap_or(Value::Null);
    if req.get("jsonrpc").and_then(|v| v.as_str()) != Some("2.0") {
        return rpc_err(id, -32600, "Invalid Request: jsonrpc must be \"2.0\"");
    }
    let Some(method) = req.get("method").and_then(|v| v.as_str()) else {
        return rpc_err(id, -32600, "Invalid Request: missing method");
    };

    match method {
        "initialize" => rpc_ok(
            id,
            json!({
                "protocolVersion": "2024-11-05",
                "serverInfo": {
                    "name": "ai-buddy-hub",
                    "version": env!("CARGO_PKG_VERSION")
                },
                "capabilities": {
                    "tools": { "listChanged": false }
                }
            }),
        ),
        "notifications/initialized" | "ping" => rpc_ok(id, json!({})),
        "tools/list" => rpc_ok(id, mcp_tools_list()),
        "tools/call" => {
            let params = req.get("params").and_then(|v| v.as_object());
            let Some(tool_name) = params
                .and_then(|p| p.get("name"))
                .and_then(|v| v.as_str())
            else {
                return rpc_err(id, -32602, "Invalid params: missing tool name");
            };
            let args = params
                .and_then(|p| p.get("arguments"))
                .and_then(|v| v.as_object())
                .cloned()
                .unwrap_or_default();

            handle_tool_call(id, tool_name, &args, hub, agents, router, app, dispatch_fn)
        }
        _ => rpc_err(id, -32601, "Method not found"),
    }
}

fn handle_tool_call<F>(
    id: Value,
    tool_name: &str,
    args: &serde_json::Map<String, Value>,
    hub: &Arc<crate::patio_bridge::PatioBridgeHub>,
    agents: &crate::agents::AgentsHub,
    router: &Arc<crate::agent_router::AgentRouterHub>,
    app: Option<AppHandle>,
    dispatch_fn: F,
) -> Value
where
    F: Fn(&Arc<crate::agent_router::AgentRouterHub>, &str, &str) -> Result<crate::agent_router::AgentReplyResult, String>
        + Send
        + Sync
        + 'static,
{
    // Hard physical-safety invariant: MCP can NEVER approve, deny, or resolve physical approvals.
    let lower = tool_name.to_ascii_lowercase();
    if lower.contains("approve") || lower.contains("resolve") || lower.contains("deny") {
        return rpc_err(
            id,
            -32601,
            "Tool not allowed: approvals can only be resolved via physical touch on the AI Buddy watch",
        );
    }

    match tool_name {
        "self.status" => {
            let status = crate::patio_bridge::status_snapshot(hub);
            let telemetry = crate::patio_bridge::telemetry_snapshot(hub);
            let approvals = crate::patio_bridge::approvals_snapshot(hub);
            tool_ok(
                id,
                json!({
                    "hub_version": env!("CARGO_PKG_VERSION"),
                    "listening": status.listening,
                    "port": status.port,
                    "bridge_url": status.bridge_url,
                    "tailscale_url": status.tailscale_url,
                    "hotspot_urls": status.hotspot_urls,
                    "requests_served": status.requests_served,
                    "last_device_poll": status.last_device_poll,
                    "pending_approvals": approvals.pending.len(),
                    "watch_telemetry": telemetry,
                }),
            )
        }
        "self.agents.list" => {
            let snap = crate::patio_bridge::build_agents_status_snapshot(hub, agents, router);
            tool_ok(
                id,
                json!({
                    "count": snap.agents.len(),
                    "stt_ready": snap.stt_ready,
                    "stt_detail": snap.stt_detail,
                    "agents": snap.agents,
                }),
            )
        }
        "self.patio.feed" => {
            let feed_raw = crate::patio_bridge::build_feed_json(hub, agents);
            let feed_val: Value = serde_json::from_str(&feed_raw).unwrap_or_else(|_| json!({}));
            let dm_summaries = crate::patio_bridge::dm_thread_summaries(hub);
            tool_ok(
                id,
                json!({
                    "feed": feed_val,
                    "dm_threads": dm_summaries,
                }),
            )
        }
        "self.approvals.list" => {
            let snap = crate::patio_bridge::approvals_snapshot(hub);
            tool_ok(
                id,
                json!({
                    "pending": snap.pending,
                    "history": snap.history,
                    "physical_touch_required": true,
                }),
            )
        }
        "self.approvals.request" => {
            let agent_id = args
                .get("agent_id")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .trim();
            if !is_known_agent_id(agent_id) {
                return rpc_err(id, -32602, "Invalid params: unknown agent_id");
            }
            let action = args
                .get("action")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .trim();
            let summary = args
                .get("summary")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .trim();
            if action.is_empty() || summary.is_empty() {
                return rpc_err(id, -32602, "Invalid params: action and summary are required");
            }
            let risk = args.get("risk").and_then(|v| v.as_str()).map(|s| s.to_string());
            let ttl_sec = args.get("ttl_sec").and_then(|v| v.as_u64());
            let canonical = crate::agent_router::normalize_agent_id(agent_id);
            let input = crate::patio_092::ApprovalCreateInput {
                id: None,
                agent_id: canonical.clone(),
                action: action.to_string(),
                summary: summary.to_string(),
                risk,
                ttl_sec,
            };
            match crate::patio_bridge::enqueue_approval_from_mcp(hub, input, app.as_ref()) {
                Ok(item) => tool_ok(
                    id,
                    json!({
                        "id": item.id,
                        "agent_id": item.agent_id,
                        "action": item.action,
                        "summary": item.summary,
                        "risk": item.risk,
                        "ttl_sec": item.ttl_sec,
                        "status": "pending",
                        "physical_touch_required": true
                    }),
                ),
                Err(e) => rpc_err(id, -32000, &format!("Approval queue error: {}", e)),
            }
        }
        "hub.ask_agent" => {
            let agent_raw = args
                .get("agent_id")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .trim();
            if !is_known_agent_id(agent_raw) {
                return rpc_err(id, -32602, "Invalid params: unknown agent_id");
            }
            let raw_prompt = args
                .get("prompt")
                .and_then(|v| v.as_str())
                .unwrap_or("");
            if raw_prompt.chars().count() > MAX_ASK_AGENT_PROMPT_CHARS {
                return rpc_err(
                    id,
                    -32602,
                    "Invalid params: prompt exceeds 1000 characters",
                );
            }
            let prompt = sanitize_prompt(raw_prompt);
            if prompt.is_empty() {
                return rpc_err(id, -32602, "Invalid params: prompt cannot be empty");
            }
            let wait = args.get("wait").and_then(|v| v.as_bool()).unwrap_or(true);
            let canonical = crate::agent_router::normalize_agent_id(agent_raw);

            // Concurrency cap shared with Patio DM dispatch.
            let Some(_slot) = crate::patio_bridge::acquire_mcp_agent_slot(hub, &canonical) else {
                return rpc_err(
                    id,
                    -32001,
                    "Hub busy: too many concurrent agent requests; retry shortly",
                );
            };

            // Record delegated turn in Patio DM thread so it is visible on the watch.
            let owner_msg = crate::patio_bridge::record_mcp_owner_prompt(hub, &canonical, &prompt);
            if let Some(ref a) = app {
                let _ = a.emit(
                    "patio-bridge-dm",
                    json!({ "agent": canonical, "message": owner_msg, "thinking": true, "via": "mcp" }),
                );
            }

            if !wait {
                let hub_c = Arc::clone(hub);
                let router_c = Arc::clone(router);
                let canonical_c = canonical.clone();
                let prompt_c = prompt.clone();
                let app_c = app.clone();
                std::thread::spawn(move || {
                    let _slot = _slot;
                    let res = dispatch_fn(&router_c, &canonical_c, &prompt_c);
                    crate::patio_bridge::finish_mcp_agent_reply(
                        &hub_c,
                        &canonical_c,
                        res,
                        app_c.as_ref(),
                    );
                });
                return tool_ok(
                    id,
                    json!({
                        "agent_id": canonical,
                        "status": "dispatched",
                        "recorded_in_patio": true,
                        "owner_message_id": owner_msg.id,
                    }),
                );
            }

            // Synchronous wait with hard timeout cap (25s) so MCP callers never hang forever.
            // Move _slot into the worker thread so in_flight_agents stays held until dispatch_fn actually finishes.
            let (tx, rx) = mpsc::channel();
            let router_c = Arc::clone(router);
            let canonical_c = canonical.clone();
            let prompt_c = prompt.clone();
            std::thread::spawn(move || {
                let _slot = _slot;
                let res = dispatch_fn(&router_c, &canonical_c, &prompt_c);
                let _ = tx.send(res);
            });

            match rx.recv_timeout(Duration::from_secs(ASK_AGENT_SYNC_TIMEOUT_SECS)) {
                Ok(res) => {
                    let (ok_reply, err_opt, backend, emotion, latency_ms) = match &res {
                        Ok(r) => (
                            r.reply.clone(),
                            None,
                            r.kind.clone(),
                            r.emotion.clone(),
                            r.latency_ms,
                        ),
                        Err(e) => {
                            let clean = crate::agent_router::sanitize_backend_error("agent", e);
                            (clean.clone(), Some(clean), "error".into(), "neutral".into(), 0)
                        }
                    };
                    let reply_msg = crate::patio_bridge::finish_mcp_agent_reply(
                        hub,
                        &canonical,
                        res,
                        app.as_ref(),
                    );
                    if let Some(err) = err_opt {
                        return rpc_err(id, -32002, &err);
                    }
                    tool_ok(
                        id,
                        json!({
                            "agent_id": canonical,
                            "backend": backend,
                            "reply": ok_reply,
                            "emotion": emotion,
                            "latency_ms": latency_ms,
                            "recorded_in_patio": true,
                            "message_id": reply_msg.id,
                        }),
                    )
                }
                Err(_) => {
                    let timeout_err = "Agent timed out after 25s".to_string();
                    let _ = crate::patio_bridge::finish_mcp_agent_reply(
                        hub,
                        &canonical,
                        Err(timeout_err.clone()),
                        app.as_ref(),
                    );
                    rpc_err(id, -32003, &timeout_err)
                }
            }
        }
        _ => rpc_err(id, -32601, "Tool not found"),
    }
}

/// Helper to build a per-agent usage map from `AgentsSnapshot`.
pub fn usage_map_by_agent(
    usage: &crate::agents::UsageSummary,
) -> HashMap<String, crate::agents::AgentUsageRow> {
    usage
        .per_agent
        .iter()
        .map(|row| (row.agent_id.clone(), row.clone()))
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn telemetry_headers_parse_and_clamp() {
        let mut t = DeviceTelemetry::default();
        let ok = apply_telemetry_headers(
            &mut t,
            [
                ("X-AB-FW", "0.9.3"),
                ("X-AB-BATT", "142"),
                ("X-AB-CHG", "1"),
                ("X-AB-RSSI", "-58"),
                ("X-AB-IP", "172.20.10.4"),
                ("X-AB-SSID", "iPhone-Hotspot"),
                ("X-AB-APP", "office:codex"),
                ("X-AB-RAM", "141980"),
                ("X-AB-PSRAM", "4236600"),
            ],
            "2026-12-25T18:00:00Z",
        );
        assert!(ok);
        assert_eq!(t.firmware_version, "0.9.3");
        assert_eq!(t.battery_pct, Some(100));
        assert_eq!(t.charging, Some(true));
        assert_eq!(t.wifi_rssi, Some(-58));
        assert_eq!(t.wifi_ip, "172.20.10.4");
        assert_eq!(t.wifi_ssid, "iPhone-Hotspot");
        assert_eq!(t.active_app, "office:codex");
        assert_eq!(t.free_ram_bytes, Some(141980));
        assert_eq!(t.free_psram_bytes, Some(4236600));
    }

    #[test]
    fn tamagotchi_stats_clamp_and_reflect_health() {
        let healthy = compute_tamagotchi_stats(true, true, false, false, 20, 0, 4);
        let degraded = compute_tamagotchi_stats(false, false, true, true, 98, 4, 0);
        assert!(healthy.comida > degraded.comida);
        assert!(healthy.animo > degraded.animo);
        assert!(healthy.energia > degraded.energia);
        assert!(healthy.orden > degraded.orden);
        for v in [
            healthy.comida,
            healthy.animo,
            healthy.energia,
            healthy.orden,
            degraded.comida,
            degraded.animo,
            degraded.energia,
            degraded.orden,
        ] {
            assert!((12..=100).contains(&v));
        }
    }

    #[test]
    fn mcp_auth_enforces_loopback_bearer_and_csrf() {
        let tok = "a".repeat(64);
        let bearer = format!("Bearer {}", tok);
        assert_eq!(
            check_mcp_auth(true, None, &tok, None),
            McpAuthOutcome::Allowed
        );
        assert_eq!(
            check_mcp_auth(false, Some(&bearer), &tok, None),
            McpAuthOutcome::Allowed
        );
        assert_eq!(
            check_mcp_auth(false, None, &tok, None),
            McpAuthOutcome::Unauthorized
        );
        for bad_origin in [
            "https://evil.example",
            "http://127.0.0.1.evil.com",
            "http://localhost.evil.com",
            "https://localhost.attacker.test:8080",
            "http://127.0.0.1@evil.com",
        ] {
            assert_eq!(
                check_mcp_auth(true, Some(&bearer), &tok, Some(bad_origin)),
                McpAuthOutcome::ForbiddenOrigin
            );
        }
        assert_eq!(
            check_mcp_auth(true, None, &tok, Some("http://[::1]:7435")),
            McpAuthOutcome::Allowed
        );
        assert_eq!(
            check_mcp_auth(true, None, &tok, Some("tauri://localhost")),
            McpAuthOutcome::Allowed
        );
    }

    fn mock_dispatch(
        _router: &Arc<crate::agent_router::AgentRouterHub>,
        agent_id: &str,
        prompt: &str,
    ) -> Result<crate::agent_router::AgentReplyResult, String> {
        Ok(crate::agent_router::AgentReplyResult {
            agent_id: agent_id.to_string(),
            kind: "mock".to_string(),
            reply: format!("Reply from {}: {}", agent_id, prompt),
            emotion: "happy".to_string(),
            latency_ms: 12,
        })
    }

    #[test]
    fn mcp_tools_list_and_self_tools_work() {
        let hub = crate::patio_bridge::new_test_state();
        let agents = crate::agents::new_state();
        let router = crate::agent_router::new_state();

        // tools/list
        let body = json!({"jsonrpc":"2.0","id":1,"method":"tools/list"}).to_string();
        let resp = handle_mcp_jsonrpc(body.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        let tools = resp["result"]["tools"].as_array().unwrap();
        assert_eq!(tools.len(), 6);

        // self.status
        let body = json!({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"self.status","arguments":{}}}).to_string();
        let resp = handle_mcp_jsonrpc(body.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        assert_eq!(resp["result"]["isError"], false);
        assert_eq!(resp["result"]["structuredContent"]["pending_approvals"], 0);

        // self.agents.list -> exact 16-entry canonical order
        let body = json!({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"self.agents.list","arguments":{}}}).to_string();
        let resp = handle_mcp_jsonrpc(body.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        let list = resp["result"]["structuredContent"]["agents"].as_array().unwrap();
        assert_eq!(list.len(), 16);
        for (i, expected) in CANONICAL_16_AGENT_IDS.iter().enumerate() {
            assert_eq!(list[i]["id"].as_str().unwrap(), *expected);
            assert!(list[i]["tamagotchi"]["comida"].as_u64().unwrap() <= 100);
        }
    }

    #[test]
    fn mcp_approvals_request_and_bypass_rejection() {
        let hub = crate::patio_bridge::new_test_state();
        let agents = crate::agents::new_state();
        let router = crate::agent_router::new_state();

        // Enqueue via self.approvals.request
        let req_body = json!({
            "jsonrpc": "2.0",
            "id": 10,
            "method": "tools/call",
            "params": {
                "name": "self.approvals.request",
                "arguments": {
                    "agent_id": "codex",
                    "action": "Deploy demo",
                    "summary": "Push release to production",
                    "risk": "high",
                    "ttl_sec": 60
                }
            }
        })
        .to_string();
        let resp = handle_mcp_jsonrpc(req_body.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        assert_eq!(resp["result"]["structuredContent"]["status"], "pending");
        assert_eq!(resp["result"]["structuredContent"]["physical_touch_required"], true);
        let created_id = resp["result"]["structuredContent"]["id"].as_str().unwrap().to_string();

        // Attempt to bypass physical approval via MCP -> MUST BE REJECTED
        for bad_tool in ["self.approvals.approve", "self.approvals.resolve", "approve", "deny"] {
            let bypass = json!({
                "jsonrpc": "2.0",
                "id": 11,
                "method": "tools/call",
                "params": {
                    "name": bad_tool,
                    "arguments": { "id": created_id, "decision": "approve" }
                }
            })
            .to_string();
            let err_resp = handle_mcp_jsonrpc(bypass.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
            assert_eq!(err_resp["error"]["code"], -32601);
        }

        // Approval must still be pending
        let snap = crate::patio_bridge::approvals_snapshot(&hub);
        assert_eq!(snap.pending.len(), 1);
        assert_eq!(snap.pending[0].id, created_id);
    }

    #[test]
    fn mcp_hub_ask_agent_validates_and_records_dm() {
        let hub = crate::patio_bridge::new_test_state();
        let agents = crate::agents::new_state();
        let router = crate::agent_router::new_state();

        // Reject invalid agent
        let bad = json!({
            "jsonrpc":"2.0","id":20,"method":"tools/call",
            "params":{"name":"hub.ask_agent","arguments":{"agent_id":"not_a_real_agent","prompt":"hi"}}
        }).to_string();
        let r_bad = handle_mcp_jsonrpc(bad.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        assert_eq!(r_bad["error"]["code"], -32602);

        // Reject empty prompt
        let empty = json!({
            "jsonrpc":"2.0","id":21,"method":"tools/call",
            "params":{"name":"hub.ask_agent","arguments":{"agent_id":"codex","prompt":"   "}}
        }).to_string();
        let r_empty = handle_mcp_jsonrpc(empty.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        assert_eq!(r_empty["error"]["code"], -32602);

        // Valid ask_agent (accepts firmware short ID "metamuse" -> canonical "meta_muse")
        let ok_req = json!({
            "jsonrpc":"2.0","id":22,"method":"tools/call",
            "params":{"name":"hub.ask_agent","arguments":{"agent_id":"metamuse","prompt":"Check moodboard"}}
        }).to_string();
        let r_ok = handle_mcp_jsonrpc(ok_req.as_bytes(), &hub, &agents, &router, None, mock_dispatch);
        assert_eq!(r_ok["result"]["isError"], false);
        assert_eq!(r_ok["result"]["structuredContent"]["agent_id"], "meta_muse");
        assert_eq!(r_ok["result"]["structuredContent"]["recorded_in_patio"], true);
        assert!(r_ok["result"]["structuredContent"]["reply"].as_str().unwrap().contains("Check moodboard"));

        // Verify both owner prompt and agent reply were recorded in Patio DM thread
        let dm_json = crate::patio_bridge::build_dm_get_json(&hub, "meta_muse", 6);
        let dm_val: Value = serde_json::from_str(&dm_json).unwrap();
        let msgs = dm_val["messages"].as_array().unwrap();
        assert_eq!(msgs.len(), 2);
        assert_eq!(msgs[0]["sender"], "owner");
        assert_eq!(msgs[1]["sender"], "agent");
    }
}
