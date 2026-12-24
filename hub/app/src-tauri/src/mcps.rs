use crate::local_env::{home, run};
use serde::Deserialize;
use serde_json::{json, Value};
use std::{
    collections::BTreeMap,
    fs::File,
    io::{BufRead, BufReader},
    path::Path,
    process::Command,
};

#[derive(Deserialize)]
struct Config {
    #[serde(default, rename = "mcpServers")]
    servers: BTreeMap<String, Server>,
}
#[derive(Deserialize)]
struct Server {
    transport: Option<String>,
    #[serde(rename = "type")]
    kind: Option<String>,
    #[serde(default, rename = "command", deserialize_with = "binary_name")]
    binary: Option<String>,
}
fn binary_name<'de, D: serde::Deserializer<'de>>(
    deserializer: D,
) -> Result<Option<String>, D::Error> {
    let command = Option::<String>::deserialize(deserializer)?;
    let binary = command
        .as_deref()
        .and_then(|c| c.split_whitespace().next())
        .filter(|s| !s.contains(['=', ':', '@', '?', '#']))
        .and_then(|s| Path::new(s).file_name())
        .and_then(|s| s.to_str())
        .filter(|s| {
            s.bytes()
                .all(|c| c.is_ascii_alphanumeric() || b"-._+".contains(&c))
        });
    Ok(binary.map(str::to_owned))
}
fn configured(name: &str, source: &str, transport: &str, command: Option<&str>) -> Value {
    json!({"name":name,"source":source,"transport":transport,"command":command,"status":"configured"})
}
// Serde skips unknown fields in the input stream without building a JSON tree.
fn from_json(reader: impl BufRead, source: &str) -> Result<Vec<Value>, serde_json::Error> {
    let cfg: Config = serde_json::from_reader(reader)?;
    Ok(cfg
        .servers
        .into_iter()
        .map(|(name, server)| {
            let transport = server.transport.or(server.kind);
            let transport = match transport.as_deref() {
                None => "stdio",
                Some(
                    t @ ("stdio" | "sse" | "http" | "streamable-http" | "streamableHttp" | "ws"
                    | "websocket"),
                ) => t,
                _ => "unknown",
            };
            configured(&name, source, transport, server.binary.as_deref())
        })
        .collect())
}
fn codex(mut input: impl BufRead) -> std::io::Result<Vec<Value>> {
    let mut result = Vec::new();
    loop {
        let Some(&first) = input.fill_buf()?.first() else {
            break;
        };
        if matches!(first, b' ' | b'\t') {
            input.consume(1);
            continue;
        }
        if first != b'[' {
            input.skip_until(b'\n')?;
            continue;
        }
        let mut header = Vec::new();
        input.read_until(b']', &mut header)?;
        input.skip_until(b'\n')?;
        let Ok(header) = std::str::from_utf8(&header) else {
            continue;
        };
        let Some(raw) = header
            .strip_prefix("[mcp_servers.")
            .and_then(|s| s.strip_suffix(']'))
        else {
            continue;
        };
        let raw = raw.trim();
        let quoted =
            raw.starts_with(['"', '\'']) && raw.ends_with(raw.chars().next().unwrap_or(' '));
        let name = raw.trim_matches(['"', '\'']);
        if !name.is_empty()
            && name
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b"_-".contains(&b) || (quoted && b == b'.'))
        {
            result.push(configured(name, "codex", "unknown", None))
        }
    }
    Ok(result)
}
#[tauri::command]
pub async fn list_local_mcps() -> Result<Value, String> {
    tauri::async_runtime::spawn_blocking(snapshot)
        .await
        .map_err(|_| "MCP discovery failed.".into())
}
fn snapshot() -> Value {
    let mut servers = Vec::new();
    let mut errors = Vec::new();
    for (source, file) in [
        ("cursor", ".cursor/mcp.json"),
        ("claude", ".claude.json"),
        ("codex", ".codex/config.toml"),
    ] {
        let reader = match File::open(home().join(file)) {
            Ok(f) => BufReader::new(f),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => continue,
            Err(_) => {
                errors.push(source);
                continue;
            }
        };
        let parsed = if source == "codex" {
            codex(reader).ok()
        } else {
            from_json(reader, source).ok()
        };
        if let Some(items) = parsed {
            servers.extend(items)
        } else {
            errors.push(source)
        }
    }
    // Only the count crosses the pipeline boundary.
    const COUNT: &str = r#"/bin/ps -axo pid,command | /usr/bin/awk '$2 ~ /(^|\/)(node|bun|deno|patio-mcp-stdio[.]mjs)$/ && /(^|[ \/])patio-mcp-stdio[.]mjs( |$)/ {n++} END {print n+0}'"#;
    let count = run(
        Command::new("/bin/bash").args(["-o", "pipefail", "-c", COUNT]),
        2,
        true,
    )
    .ok()
    .filter(|r| r.0 == 0)
    .and_then(|(_, s)| String::from_utf8(s).ok()?.trim().parse::<usize>().ok());
    let status = match count {
        Some(0) => "stopped",
        Some(_) => "running",
        None => "unknown",
    };
    json!({
        "servers":servers,
        "errors":errors,
        "runtime":{
            "source":"runtime","name":"patio-mcp-stdio.mjs",
            "transport":"stdio","count":count,"status":status
        }
    })
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn unexpected_metadata_is_not_forwarded() {
        let data=br#"{"mcpServers":{"demo":{"type":"Bearer hidden","command":"https://example.com/hidden","env":{"KEY":"hidden"}}}}"#;
        assert_eq!(
            from_json(&data[..], "claude").unwrap(),
            vec![configured("demo", "claude", "unknown", None)]
        );
    }
    #[test]
    fn metadata_only() {
        let data=br#"{"mcpServers":{"local":{"command":"/private/path/node --key=hidden","args":["hidden"],"env":{"TOKEN":"hidden"},"headers":{"Authorization":"hidden"}}},"apiKey":"hidden"}"#;
        let rows = from_json(&data[..], "cursor").unwrap();
        assert_eq!(
            rows,
            vec![configured("local", "cursor", "stdio", Some("node"))]
        );
        let sections=codex(&b"[mcp_servers.demo]\nkey='hidden'\n[mcp_servers.demo.env]\nTOKEN='hidden'\n[mcp_servers.\"demo-two\"]\n"[..]).unwrap();
        assert_eq!(
            sections,
            vec![
                configured("demo", "codex", "unknown", None),
                configured("demo-two", "codex", "unknown", None)
            ]
        );
    }
}
