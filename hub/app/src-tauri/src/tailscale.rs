use crate::local_env::run;
use serde_json::{json, Value};
use std::process::Command;
fn ip(node: &Value) -> Option<&str> {
    node["TailscaleIPs"]
        .as_array()?
        .iter()
        .filter_map(Value::as_str)
        .find(|s| {
            s.parse::<std::net::Ipv4Addr>()
                .is_ok_and(|ip| ip.octets()[0] == 100)
        })
}
fn parse(bytes: &[u8]) -> Option<Value> {
    let v: Value = serde_json::from_slice(bytes).ok()?;
    let state = v["BackendState"].as_str()?;
    let node = &v["Self"];
    let peers: Vec<_> = v["Peer"]
        .as_object()
        .into_iter()
        .flat_map(|p| p.values())
        .map(|p| {
            json!({
                "host_name":p["HostName"].as_str(),
                "dns_name":p["DNSName"].as_str(),
                "os":p["OS"].as_str(),
                "ipv4":ip(p),
                "online":p["Online"]==true
            })
        })
        .collect();
    Some(json!({
        "connected":state=="Running",
        "backend_state":state,
        "tailnet_name":v["CurrentTailnet"]["Name"].as_str().or(v["MagicDNSSuffix"].as_str()),
        "self_hostname":node["HostName"].as_str(),
        "self_dns_name":node["DNSName"].as_str(),
        "self_ipv4":ip(node),
        "online_peers_count":peers.iter().filter(|p|p["online"]==true).count(),
        "total_peers_count":peers.len(),
        "peers":peers,
        "error":null
    }))
}
#[tauri::command]
pub async fn get_tailscale_status() -> Result<Value, String> {
    tauri::async_runtime::spawn_blocking(status_snapshot)
        .await
        .map_err(|_| "Tailscale check failed.".into())
}
fn status_snapshot() -> Value {
    for bin in [
        "/Applications/Tailscale.app/Contents/MacOS/Tailscale",
        "tailscale",
    ] {
        if let Ok((0, data)) = run(Command::new(bin).args(["status", "--json"]), 3, true) {
            if let Some(v) = parse(&data) {
                return v;
            }
        }
    }
    json!({"connected":false,"backend_state":"Unavailable","peers":[],"online_peers_count":0,"total_peers_count":0,"error":"Cannot read Tailscale status. Check the app or CLI."})
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn status() {
        let s=parse(br#"{"BackendState":"Running","Self":{"TailscaleIPs":["::1","100.70.1.4"]},"Peer":{"a":{"Online":true},"b":{}}}"#).unwrap();
        assert_eq!(s["self_ipv4"], "100.70.1.4");
        assert_eq!(s["online_peers_count"], 1);
        assert_eq!(s["total_peers_count"], 2);
        assert!(parse(b"{}").is_none());
    }
}
