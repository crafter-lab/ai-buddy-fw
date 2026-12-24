use tauri::{
    menu::{Menu, MenuItem, PredefinedMenuItem as Native, Submenu},
    AppHandle, Wry,
};

pub fn item(app: &AppHandle, id: &str, title: &str) -> tauri::Result<MenuItem<Wry>> {
    MenuItem::with_id(app, id, title, true, None::<&str>)
}
pub fn install(a: &AppHandle) -> tauri::Result<()> {
    let settings = MenuItem::with_id(a, "settings", "Settings…", true, Some("CmdOrCtrl+,"))?;
    let application = Submenu::with_items(
        a,
        "AI Buddy Hub",
        true,
        &[
            &Native::about(a, Some("About AI Buddy Hub"), None)?,
            &settings,
            &Native::separator(a)?,
            &Native::hide(a, None)?,
            &Native::quit(a, None)?,
        ],
    )?;
    let file = Submenu::with_items(
        a,
        "File",
        true,
        &[
            &item(a, "feed", "Open Feed")?,
            &item(a, "messages", "Open Messages")?,
            &Native::separator(a)?,
            &Native::close_window(a, None)?,
        ],
    )?;
    let edit = Submenu::with_items(
        a,
        "Edit",
        true,
        &[
            &Native::undo(a, None)?,
            &Native::redo(a, None)?,
            &Native::separator(a)?,
            &Native::cut(a, None)?,
            &Native::copy(a, None)?,
            &Native::paste(a, None)?,
            &Native::select_all(a, None)?,
        ],
    )?;
    let view = Submenu::with_items(
        a,
        "View",
        true,
        &[
            &item(a, "overview", "Overview")?,
            &item(a, "device", "Device")?,
            &item(a, "feed", "Feed")?,
            &item(a, "patio", "Patio")?,
            &item(a, "messages", "Messages")?,
        ],
    )?;
    let device = Submenu::with_items(
        a,
        "Device",
        true,
        &[
            &item(a, "connect_sim", "Connect Simulator")?,
            &item(a, "pair", "Pair")?,
            &item(a, "hello", "Reconnect")?,
            &item(a, "diagnostics", "Diagnostics")?,
        ],
    )?;
    let window = Submenu::with_items(
        a,
        "Window",
        true,
        &[
            &Native::minimize(a, None)?,
            &Native::zoom(a, None)?,
            &Native::separator(a)?,
            &item(a, "hub", "Hub")?,
            &item(a, "patio", "Patio")?,
        ],
    )?;
    let help = Submenu::with_items(a, "Help", true, &[&item(a, "logs", "Open Logs")?])?;
    a.set_menu(Menu::with_items(
        a,
        &[&application, &file, &edit, &view, &device, &window, &help],
    )?)?;
    window.set_as_windows_menu_for_nsapp()?;
    help.set_as_help_menu_for_nsapp()?;
    a.on_menu_event(|app, event| crate::windows::dispatch(app, event.id().as_ref()));
    Ok(())
}
