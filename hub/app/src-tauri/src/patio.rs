use reqwest::{header::CONTENT_TYPE, redirect::Policy, Client, StatusCode};
use std::fs;
use std::io::Write;
use std::path::Path;
use std::time::Duration;
use tauri::{ipc::Response, AppHandle, Manager, WebviewUrl, WebviewWindowBuilder};

const PATIO: &str = "https://ai-buddy-patio.lovable.app";
const MAX_BYTES: usize = 16 * 1024 * 1024;

#[tauri::command]
pub async fn open_patio(app: AppHandle) -> Result<(), String> {
    if let Some(window) = app.get_webview_window("patio") {
        window
            .unminimize()
            .and_then(|_| window.set_focus())
            .map_err(|e| e.to_string())?;
        return Ok(());
    }
    let url = PATIO.parse().expect("valid Patio URL");
    // Persistent storage keeps the owner Google session between launches, so the
    // DM chats stay signed in. Popups (window.open / target=_blank) are not
    // created as separate windows; https popups load in the Patio window itself.
    let popup_app = app.clone();
    WebviewWindowBuilder::new(&app, "patio", WebviewUrl::External(url))
        .title("AI Patio")
        .inner_size(1024.0, 760.0)
        .on_navigation(|url| url.scheme() == "https")
        .on_new_window(move |url, _features| {
            if url.scheme() == "https" {
                if let Some(window) = popup_app.get_webview_window("patio") {
                    let _ = window.navigate(url);
                }
            }
            tauri::webview::NewWindowResponse::Deny
        })
        .initialization_script(include_str!("patio-bridge.js"))
        .build()
        .map(|_| ())
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn open_patio_browser() -> Result<(), String> {
    open::that(PATIO).map_err(|_| "Could not open the system browser.".into())
}

// Native callers supply a single flat identifier. Generate the web route's
// fixed separators and extension here, never from a caller-supplied path.
fn remote_key(key: &str) -> Result<String, &'static str> {
    if key.is_empty()
        || key.len() > 128
        || !key
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || matches!(b, b'_' | b'-'))
    {
        return Err("Invalid art key.");
    }
    if key == "patio" {
        return Ok("patio.png".into());
    }
    for kind in ["pets", "offices"] {
        if let Some(name) = key.strip_prefix(&format!("{kind}_")) {
            if name.is_empty() {
                return Err("Missing art name.");
            }
            return Ok(format!("{kind}/{name}.png"));
        }
    }
    Ok(key.into())
}

fn store(dir: &Path, key: &str, bytes: &[u8]) -> std::io::Result<()> {
    let mut builder = fs::DirBuilder::new();
    builder.recursive(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::DirBuilderExt;
        builder.mode(0o700);
    }
    builder.create(dir)?;
    let mut temporary = tempfile::NamedTempFile::new_in(dir)?;
    temporary.write_all(bytes)?;
    temporary.persist(dir.join(format!("art-{key}.png")))?;
    Ok(())
}

#[tauri::command]
pub async fn cache_private_art(
    app: AppHandle,
    key: String,
    token: String,
) -> Result<Response, String> {
    let route = remote_key(&key)?;
    let client = Client::builder()
        .redirect(Policy::none())
        .timeout(Duration::from_secs(30))
        .build()
        .map_err(|_| "Could not initialize HTTPS.")?;
    let mut response = client
        .get(format!("{PATIO}/api/private-art/{route}"))
        .bearer_auth(token)
        .send()
        .await
        .map_err(|_| "Private art request failed.")?;
    if response.status() != StatusCode::OK {
        return Err(format!(
            "Private art returned HTTP {}.",
            response.status().as_u16()
        ));
    }
    if response
        .headers()
        .get(CONTENT_TYPE)
        .and_then(|v| v.to_str().ok())
        != Some("image/png")
    {
        return Err("Expected a PNG image.".into());
    }
    let mut bytes = Vec::new();
    while let Some(chunk) = response
        .chunk()
        .await
        .map_err(|_| "Incomplete private art response.")?
    {
        if chunk.len() > MAX_BYTES - bytes.len() {
            return Err("Private art exceeds the size limit.".into());
        }
        bytes.extend_from_slice(&chunk);
    }
    if !bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
        return Err("Invalid PNG image.".into());
    }
    let dir = app
        .path()
        .app_data_dir()
        .map_err(|_| "Missing app data directory.")?
        .join("patio-art");
    store(&dir, &key, &bytes).map_err(|_| "Could not cache private art.")?;
    Ok(Response::new(bytes))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cache_refresh_replaces_one_private_file() {
        let root = tempfile::tempdir().unwrap();
        let dir = root.path().join("patio-art");
        store(&dir, "pets_orca", b"first").unwrap();
        store(&dir, "pets_orca", b"new").unwrap();
        let file = dir.join("art-pets_orca.png");
        assert_eq!(fs::read(&file).unwrap(), b"new");
        assert_eq!(fs::read_dir(&dir).unwrap().count(), 1);
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(fs::metadata(file).unwrap().permissions().mode() & 0o077, 0);
        }
    }

    #[test]
    fn flat_keys_map_to_published_routes() {
        for (key, route) in [
            ("patio", "patio.png"),
            ("pets_orca", "pets/orca.png"),
            ("offices_t3code", "offices/t3code.png"),
            ("a-1_b", "a-1_b"),
        ] {
            assert_eq!(remote_key(key).unwrap(), route);
        }
        for key in [
            "",
            "..",
            "pets/orca.png",
            "%2f",
            "a?b",
            "pets_",
            "A",
            "🐶",
            "a\\b",
        ] {
            assert!(remote_key(key).is_err());
        }
    }
}
