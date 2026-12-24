use super::menu::item;
use tauri::{
    menu::{Menu, MenuItem, PredefinedMenuItem},
    tray::TrayIconBuilder,
    AppHandle, Manager, Wry,
};

struct Tray {
    menu: Menu<Wry>,
    connect: MenuItem<Wry>,
}

pub fn install(a: &AppHandle) -> tauri::Result<()> {
    let connect = item(a, "connect_sim", "Connect Simulator")?;
    let menu = Menu::with_items(
        a,
        &[
            &item(a, "hub", "Open AI Buddy Hub")?,
            &item(a, "feed", "Feed")?,
            &item(a, "patio", "Patio")?,
            &item(a, "messages", "Messages")?,
            &connect,
            &PredefinedMenuItem::quit(a, None)?,
        ],
    )?;
    TrayIconBuilder::new()
        .icon(a.default_window_icon().expect("bundled Hub icon").clone())
        .menu(&menu)
        .build(a)?;
    a.manage(Tray { menu, connect });
    Ok(())
}

pub fn connected(app: &AppHandle, on: bool) {
    let a = app.clone();
    let _ = app.run_on_main_thread(move || {
        let tray = a.state::<Tray>();
        if on == tray.menu.get("connect_sim").is_some() {
            let result = if on {
                tray.menu.remove(&tray.connect)
            } else {
                tray.menu.insert(&tray.connect, 4)
            };
            if let Err(e) = result {
                crate::windows::report(&a, e.to_string())
            }
        }
    });
}
