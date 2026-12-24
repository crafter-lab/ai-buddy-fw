use tauri::{AppHandle, Emitter, Manager, PhysicalPosition, PhysicalSize, WebviewWindow};

type Action = Result<(), String>;

#[tauri::command]
pub fn open_feed(app: AppHandle) -> Action {
    navigate(&app, "/")
}
#[tauri::command]
pub fn open_patio(app: AppHandle) -> Action {
    navigate(&app, "/patio")
}
#[tauri::command]
pub fn open_dms(app: AppHandle) -> Action {
    navigate(&app, "/dms")
}

fn dm_path(id: &str) -> Result<String, String> {
    if !(1..=64).contains(&id.len())
        || !id
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
    {
        return Err("Invalid agent ID.".into());
    }
    Ok(format!("/dms/{id}"))
}
#[tauri::command]
pub fn open_dm(app: AppHandle, agent_id: String) -> Action {
    navigate(&app, &dm_path(&agent_id)?)
}

const DEFAULT: &str = "https://ai-buddy-patio.lovable.app";
fn https(value: &str) -> Result<tauri::Url, String> {
    let url = tauri::Url::parse(value).map_err(|_| "Invalid URL.")?;
    if !value
        .get(..8)
        .is_some_and(|s| s.eq_ignore_ascii_case("https://"))
        || value.chars().any(char::is_whitespace)
        || !url.has_host()
        || !url.username().is_empty()
        || url.password().is_some()
    {
        return Err("Enter an HTTPS URL without credentials.".into());
    }
    Ok(url)
}
fn settings(app: &AppHandle) -> Result<std::path::PathBuf, String> {
    app.path()
        .app_data_dir()
        .map(|d| d.join("web-hub.json"))
        .map_err(|e| e.to_string())
}
#[tauri::command]
pub fn get_web_hub_url(app: AppHandle) -> String {
    settings(&app)
        .ok()
        .and_then(|p| std::fs::read(p).ok())
        .and_then(|v| serde_json::from_slice::<String>(&v).ok())
        .filter(|s| https(s).is_ok())
        .unwrap_or_else(|| DEFAULT.into())
}
#[tauri::command]
pub fn save_web_hub_url(app: AppHandle, url: String) -> Action {
    https(&url)?;
    let path = settings(&app)?;
    std::fs::create_dir_all(path.parent().unwrap())
        .and_then(|_| std::fs::write(path, serde_json::to_vec(&url)?))
        .map_err(|e| e.to_string())
}
fn navigate(app: &AppHandle, path: &str) -> Action {
    let url = https(&get_web_hub_url(app.clone()))?
        .join(path)
        .map_err(|_| "Invalid route.")?;
    open_external(url.into())
}
#[tauri::command]
pub fn open_external(url: String) -> Action {
    open::that(https(&url)?.as_str()).map_err(|_| "Could not open browser.".into())
}

pub fn restore(app: &AppHandle) -> Action {
    let w = app
        .get_webview_window("main")
        .ok_or("Hub window unavailable.")?;
    w.show()
        .and_then(|_| w.unminimize())
        .and_then(|_| w.set_focus())
        .map_err(|e| e.to_string())
}
pub fn report(app: &AppHandle, error: String) {
    let _ = restore(app);
    let _ = app.emit_to("main", "hub-error", error);
}

#[cfg(target_os = "macos")]
pub fn dispatch(app: &AppHandle, id: &str) {
    let result = match id {
        "web" => open_external(get_web_hub_url(app.clone())),
        "hub" => restore(app),
        "overview" | "device" | "settings" | "diagnostics" | "tailscale" | "mcps" | "agents"
        | "ports" | "status" | "poll" => restore(app).and_then(|_| {
            app.emit_to("main", "hub-action", id)
                .map_err(|e| e.to_string())
        }),
        "logs" if crate::agents::root().join("logs").is_dir() => {
            open::that(crate::agents::root().join("logs")).map_err(|e| e.to_string())
        }
        "logs" => app
            .path()
            .app_log_dir()
            .map_err(|e| e.to_string())
            .and_then(|dir| {
                std::fs::create_dir_all(&dir)
                    .and_then(|_| open::that(dir))
                    .map_err(|e| e.to_string())
            }),
        _ => return,
    };
    if let Err(e) = result {
        report(app, e)
    }
}

#[derive(serde::Serialize, serde::Deserialize)]
struct Frame {
    x: i32,
    y: i32,
    width: u32,
    height: u32,
}
impl Frame {
    fn clamp(&mut self, x: i32, y: i32, width: u32, height: u32, scale: f64) {
        self.width = self.width.max((820. * scale) as u32).min(width);
        self.height = self.height.max((560. * scale) as u32).min(height);
        self.x = self.x.clamp(x, x + (width - self.width) as i32);
        self.y = self.y.clamp(y, y + (height - self.height) as i32);
    }
}
pub fn setup(w: WebviewWindow) -> tauri::Result<()> {
    let path = w.path().app_data_dir()?.join("main-window.json");
    if let Some(mut f) = std::fs::read(&path)
        .ok()
        .and_then(|data| serde_json::from_slice::<Frame>(&data).ok())
    {
        if let Some(m) = w
            .monitor_from_point(f.x.into(), f.y.into())?
            .or(w.primary_monitor()?)
        {
            let a = m.work_area();
            f.clamp(
                a.position.x,
                a.position.y,
                a.size.width,
                a.size.height,
                m.scale_factor(),
            );
            w.set_size(PhysicalSize::new(f.width, f.height))?;
            w.set_position(PhysicalPosition::new(f.x, f.y))?;
        }
    }
    let main = w.clone();
    w.on_window_event(move |event| {
        use tauri::WindowEvent::*;
        match event {
            CloseRequested { api, .. } if cfg!(target_os = "macos") => {
                api.prevent_close();
                if let Err(e) = main.hide() {
                    report(main.app_handle(), e.to_string())
                }
            }
            Moved(_) | Resized(_)
                if !main.is_minimized().unwrap_or(true)
                    && !main.is_fullscreen().unwrap_or(true) =>
            {
                if let (Ok(p), Ok(s)) = (main.outer_position(), main.inner_size()) {
                    let frame = Frame {
                        x: p.x,
                        y: p.y,
                        width: s.width,
                        height: s.height,
                    };
                    let _ = std::fs::create_dir_all(path.parent().unwrap());
                    let _ = std::fs::write(&path, serde_json::to_vec(&frame).unwrap());
                }
            }
            _ => {}
        }
    });
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn https_only() {
        assert!(https(DEFAULT).is_ok());
        for url in [
            "http://example.com",
            "javascript:alert(1)",
            "file:///tmp",
            "https://",
            "https://user:pw@example.com",
        ] {
            assert!(https(url).is_err());
        }
    }
    #[test]
    fn dm_ids() {
        assert_eq!(dm_path("claude_code").unwrap(), "/dms/claude_code");
        assert!(dm_path(&"0".repeat(64)).is_ok());
        for id in ["", "A", "../agent", "a-b", "a?b", "é", &"a".repeat(65)] {
            assert!(dm_path(id).is_err())
        }
    }
    #[test]
    fn fit_work_area() {
        let mut f = Frame {
            x: 5000,
            y: -100,
            width: 5000,
            height: 10,
        };
        f.clamp(-1920, 24, 1920, 1200, 2.);
        assert_eq!((f.x, f.y, f.width, f.height), (-1920, 24, 1920, 1120));
    }
}
