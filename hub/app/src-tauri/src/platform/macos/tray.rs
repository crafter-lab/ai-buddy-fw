use super::menu::item;
use tauri::{
    menu::{Menu, PredefinedMenuItem},
    tray::TrayIconBuilder,
    AppHandle,
};

pub fn install(a: &AppHandle) -> tauri::Result<()> {
    let menu = Menu::with_items(
        a,
        &[
            &item(a, "hub", "Open AI Buddy Hub")?,
            &item(a, "overview", "Overview")?,
            &item(a, "device", "Device")?,
            &item(a, "tailscale", "Tailscale")?,
            &item(a, "mcps", "MCPs")?,
            &item(a, "agents", "Agents")?,
            &item(a, "web", "Open Web Hub")?,
            &PredefinedMenuItem::quit(a, None)?,
        ],
    )?;
    TrayIconBuilder::new()
        .icon(a.default_window_icon().expect("bundled Hub icon").clone())
        .menu(&menu)
        .build(a)?;
    Ok(())
}
