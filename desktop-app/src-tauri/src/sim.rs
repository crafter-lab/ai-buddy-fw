//! Embedded in-process `ab-sim` virtual AI Buddy device (0.4.2, platform-free shared core).
//! Speaks real `hub link v1` (`ab_link::Link` in `Role::Dev`) over an in-memory channel with zero
//! TCP ports, zero external terminals, and an isolated ephemeral pairing key in RAM (never touches
//! the OS Keychain or real hardware pairing).
use ab_link::{os_rng, Event, Link, Pairing, Role};
use serde::Serialize;
use std::sync::mpsc::{self, Receiver, Sender};
use std::sync::{Arc, Mutex};
use std::time::Duration;

pub const SIM_DEV_ID: &str = "sim0a1b2c";
pub const SIM_FW_VERSION: &str = "0.6.2-a";

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
pub struct VirtualAsk {
    pub id: String,
    pub agent: String,
    pub title: String,
    pub body: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct SimSnapshot {
    pub active: bool,
    pub connected: bool,
    pub fw: String,
    pub battery: u8,
    pub charging: bool,
    pub screen: String,
    pub active_ask: Option<VirtualAsk>,
    pub last_remote_key: String,
    pub last_remote_target: String,
    pub brightness: u8,
    pub volume: u8,
    pub muted: bool,
    pub last_ctl: String,
}

impl Default for SimSnapshot {
    fn default() -> Self {
        Self {
            active: false,
            connected: false,
            fw: SIM_FW_VERSION.to_string(),
            battery: 84,
            charging: false,
            screen: "idle".to_string(),
            active_ask: None,
            last_remote_key: String::new(),
            last_remote_target: String::new(),
            brightness: 70,
            volume: 55,
            muted: false,
            last_ctl: String::new(),
        }
    }
}

pub enum SimCmd {
    NetLine(String),
    Answer(bool),
    SetBattery(u8, bool),
    Dial(String, u8),
    SetMute(bool),
    DisconnectLink,
    ReconnectLink,
    Stop,
}

/// Core pure-Rust virtual device state machine, testable without Tauri runtime.
pub struct VirtualDevice {
    pub link: Link,
    pub snap: SimSnapshot,
    pub dropped: bool,
}

impl VirtualDevice {
    pub fn new(mac_id: &str, ephemeral_key: [u8; 32]) -> Self {
        let pairing = Pairing {
            peer_id: mac_id.to_string(),
            peer_name: "Mac (AI Buddy)".into(),
            key: ephemeral_key,
        };
        let link = Link::new(
            Role::Dev,
            SIM_DEV_ID,
            "AI Buddy (virtual)",
            SIM_FW_VERSION,
            Some(pairing),
            os_rng(),
        );
        let mut snap = SimSnapshot::default();
        snap.active = true;
        snap.connected = true;
        Self {
            link,
            snap,
            dropped: false,
        }
    }

    /// Feeds one line received from the Mac-role link and returns all outgoing wire lines.
    pub fn feed_from_mac(&mut self, line: &str) -> Vec<String> {
        if self.dropped {
            return Vec::new();
        }
        self.link.feed(format!("{line}\n").as_bytes());
        self.process_events()
    }

    pub fn set_battery(&mut self, pct: u8, charging: bool) -> Vec<String> {
        let pct = pct.min(100);
        self.snap.battery = pct;
        self.snap.charging = charging;
        if !self.dropped && self.link.session_up() {
            let p = pct.to_string();
            let c = if charging { "1" } else { "0" };
            let _ = self.link.send("bat", &[("p", &p), ("chg", c)]);
        }
        self.link.take_out()
    }

    pub fn send_dial(&mut self, kind: &str, val: u8) -> Vec<String> {
        let v = val.min(100);
        match kind {
            "bright" => {
                self.snap.brightness = v;
                self.snap.last_ctl = format!("Brillo {v} %");
            }
            "vol" => {
                self.snap.volume = v;
                self.snap.last_ctl = format!("Volumen {v} %");
            }
            _ => {}
        }
        if self.snap.active_ask.is_none() && !self.dropped {
            self.snap.screen = "dial".into();
        }
        if !self.dropped && self.link.session_up() {
            let vs = v.to_string();
            let _ = self.link.send("ctl", &[("k", kind), ("v", &vs)]);
        }
        self.link.take_out()
    }

    pub fn send_mute(&mut self, muted: bool) -> Vec<String> {
        self.snap.muted = muted;
        self.snap.last_ctl = if muted { "Silencio" } else { "Audio activo" }.into();
        if self.snap.active_ask.is_none() && !self.dropped {
            self.snap.screen = "dial".into();
        }
        if !self.dropped && self.link.session_up() {
            let m = if muted { "1" } else { "0" };
            let _ = self.link.send("ctl", &[("k", "mute"), ("v", m)]);
        }
        self.link.take_out()
    }

    pub fn answer_active(&mut self, allow: bool) -> Result<Vec<String>, String> {
        let Some(ask) = self.snap.active_ask.take() else {
            return Err("No hay ninguna tarjeta ¿Permitir? activa en el aparato virtual.".into());
        };
        self.snap.screen = if self.dropped { "disconnected".into() } else { "idle".into() };
        if !self.dropped && self.link.session_up() {
            let ok = if allow { "1" } else { "0" };
            self.link
                .send("answer", &[("id", &ask.id), ("ok", ok)])
                .map_err(|e| e.to_string())?;
        }
        Ok(self.link.take_out())
    }

    pub fn disconnect(&mut self) {
        self.dropped = true;
        self.link.disconnected();
        self.snap.connected = false;
        self.snap.active_ask = None;
        self.snap.screen = "disconnected".into();
    }

    pub fn reconnect(&mut self) {
        self.dropped = false;
        self.link.disconnected();
        self.snap.connected = true;
        self.snap.screen = "idle".into();
    }

    fn process_events(&mut self) -> Vec<String> {
        for ev in self.link.take_events() {
            match ev {
                Event::SessionUp => {
                    self.snap.connected = true;
                    if self.snap.active_ask.is_none() {
                        self.snap.screen = "idle".into();
                    }
                    let p = self.snap.battery.to_string();
                    let c = if self.snap.charging { "1" } else { "0" };
                    let _ = self.link.send("bat", &[("p", &p), ("chg", c)]);
                }
                Event::Msg { ty, kv } => {
                    if ty == "ask" {
                        let get = |k: &str| {
                            kv.iter()
                                .find(|(a, _)| a == k)
                                .map(|(_, v)| v.clone())
                                .unwrap_or_default()
                        };
                        let id = get("id");
                        if !id.is_empty() {
                            self.snap.active_ask = Some(VirtualAsk {
                                id,
                                agent: get("a"),
                                title: get("title"),
                                body: get("body"),
                            });
                            self.snap.screen = "ask".into();
                        }
                    } else if ty == "cancel" {
                        let id = kv.iter().find(|(a, _)| a == "id").map(|(_, v)| v.as_str());
                        if self.snap.active_ask.as_ref().map(|a| a.id.as_str()) == id {
                            self.snap.active_ask = None;
                            self.snap.screen = "idle".into();
                        }
                    } else if ty == "rc" {
                        let k = kv
                            .iter()
                            .find(|(a, _)| a == "k")
                            .map(|(_, v)| v.clone())
                            .unwrap_or_default();
                        let t = kv
                            .iter()
                            .find(|(a, _)| a == "t")
                            .map(|(_, v)| v.clone())
                            .unwrap_or_else(|| "hy300".into());
                        self.snap.last_remote_key = k.clone();
                        self.snap.last_remote_target = t;
                        if self.snap.active_ask.is_none() {
                            self.snap.screen = "remote".into();
                        }
                        let _ = self.link.send("hid", &[("k", &k), ("ok", "1")]);
                    } else if ty == "ctlstate" {
                        if let Some(b) = kv.iter().find(|(a, _)| a == "bright" || a == "b").and_then(|(_, v)| v.parse::<u8>().ok()) {
                            self.snap.brightness = b.min(100);
                        }
                        if let Some(v) = kv.iter().find(|(a, _)| a == "vol" || a == "v").and_then(|(_, v)| v.parse::<u8>().ok()) {
                            self.snap.volume = v.min(100);
                        }
                        if let Some(m) = kv.iter().find(|(a, _)| a == "mute" || a == "m").map(|(_, v)| v == "1") {
                            self.snap.muted = m;
                        }
                    } else if ty == "cfg_set" {
                        let get = |k: &str| kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str()).unwrap_or("");
                        let _ = self.link.send(
                            "cfg_state",
                            &[
                                ("b", get("b")),
                                ("v", get("v")),
                                ("sfx", get("sfx")),
                                ("lang", get("lang")),
                                ("gyro", get("gyro")),
                                ("gnav", get("gnav")),
                                ("aod", get("aod")),
                                ("su", "412"),
                                ("st", "2048"),
                            ],
                        );
                    } else if ty == "alarm_set" {
                        let get = |k: &str| kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str()).unwrap_or("");
                        let _ = self.link.send(
                            "alarm_state",
                            &[("hm", get("hm")), ("on", get("on")), ("days", get("days"))],
                        );
                    } else if ty == "focus" {
                        let get = |k: &str| kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str()).unwrap_or("");
                        if get("on") == "1" && self.snap.active_ask.is_none() {
                            self.snap.screen = "focus".into();
                        } else if self.snap.screen == "focus" {
                            self.snap.screen = "idle".into();
                        }
                        let _ = self.link.send("focus", &[("m", get("m")), ("on", get("on"))]);
                    } else if ty == "pet_state" {
                        let get = |k: &str| kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str()).unwrap_or("80");
                        let _ = self.link.send(
                            "pet_state",
                            &[("c", get("c")), ("a", get("a")), ("e", get("e")), ("o", get("o"))],
                        );
                    }
                }
                _ => {}
            }
        }
        self.link.take_out()
    }
}

/// Spawns the embedded virtual device worker thread.
/// Calls `on_out_line` for each wire line emitted by the virtual device, `on_snapshot` whenever its
/// visible screen/state changes, and `on_drop_event(dropped)` when simulating a disconnect/reconnect.
pub fn spawn_virtual_device<FOut, FSnap, FDrop>(
    mac_id: String,
    ephemeral_key: [u8; 32],
    shared_snap: Arc<Mutex<SimSnapshot>>,
    on_out_line: FOut,
    on_snapshot: FSnap,
    on_drop_event: FDrop,
) -> Sender<SimCmd>
where
    FOut: Fn(String) + Send + 'static,
    FSnap: Fn(SimSnapshot) + Send + 'static,
    FDrop: Fn(bool) + Send + 'static,
{
    let (tx, rx): (Sender<SimCmd>, Receiver<SimCmd>) = mpsc::channel();
    std::thread::spawn(move || {
        let mut dev = VirtualDevice::new(&mac_id, ephemeral_key);
        let sync = |dev: &VirtualDevice| {
            if let Ok(mut g) = shared_snap.lock() {
                *g = dev.snap.clone();
            }
            on_snapshot(dev.snap.clone());
        };
        sync(&dev);

        loop {
            match rx.recv_timeout(Duration::from_secs(15)) {
                Ok(SimCmd::NetLine(line)) => {
                    let out = dev.feed_from_mac(&line);
                    sync(&dev);
                    for l in out {
                        on_out_line(l);
                    }
                }
                Ok(SimCmd::Answer(allow)) => {
                    if let Ok(out) = dev.answer_active(allow) {
                        sync(&dev);
                        for l in out {
                            on_out_line(l);
                        }
                    }
                }
                Ok(SimCmd::SetBattery(pct, chg)) => {
                    let out = dev.set_battery(pct, chg);
                    sync(&dev);
                    for l in out {
                        on_out_line(l);
                    }
                }
                Ok(SimCmd::Dial(kind, val)) => {
                    let out = dev.send_dial(&kind, val);
                    sync(&dev);
                    for l in out {
                        on_out_line(l);
                    }
                }
                Ok(SimCmd::SetMute(muted)) => {
                    let out = dev.send_mute(muted);
                    sync(&dev);
                    for l in out {
                        on_out_line(l);
                    }
                }
                Ok(SimCmd::DisconnectLink) => {
                    dev.disconnect();
                    sync(&dev);
                    on_drop_event(true);
                }
                Ok(SimCmd::ReconnectLink) => {
                    dev.reconnect();
                    sync(&dev);
                    on_drop_event(false);
                }
                Ok(SimCmd::Stop) => {
                    dev.snap.active = false;
                    dev.snap.connected = false;
                    dev.snap.active_ask = None;
                    sync(&dev);
                    break;
                }
                Err(mpsc::RecvTimeoutError::Timeout) => {
                    if !dev.dropped && dev.link.session_up() {
                        let out = dev.set_battery(dev.snap.battery, dev.snap.charging);
                        for l in out {
                            on_out_line(l);
                        }
                    }
                }
                Err(mpsc::RecvTimeoutError::Disconnected) => break,
            }
        }
    });
    tx
}

#[cfg(test)]
mod tests {
    use super::*;

    fn pump_pair(mac: &mut Link, dev: &mut VirtualDevice) {
        for _ in 0..8 {
            let mut moved = false;
            for line in mac.take_out() {
                moved = true;
                for back in dev.feed_from_mac(&line) {
                    mac.feed(format!("{back}\n").as_bytes());
                }
            }
            if !moved {
                break;
            }
        }
    }

    #[test]
    fn embedded_virtual_device_authenticates_handles_rc_and_answers_ask() {
        let key = [0x5Au8; 32];
        let mac_id = "mac123456789";
        let mut mac = Link::new(
            Role::Mac,
            mac_id,
            "Mac (AI Buddy)",
            "0.4.2",
            Some(Pairing {
                peer_id: SIM_DEV_ID.into(),
                peer_name: "AI Buddy (virtual)".into(),
                key,
            }),
            os_rng(),
        );
        let mut dev = VirtualDevice::new(mac_id, key);

        mac.mac_hello();
        pump_pair(&mut mac, &mut dev);
        assert!(mac.session_up());
        assert!(dev.link.session_up());
        assert_eq!(mac.peer_fw, SIM_FW_VERSION);

        // Remote control action -> dev records key + target and replies @hid ok=1
        mac.send("rc", &[("k", "ok"), ("t", "hy300")]).unwrap();
        pump_pair(&mut mac, &mut dev);
        assert_eq!(dev.snap.last_remote_key, "ok");
        assert_eq!(dev.snap.last_remote_target, "hy300");
        assert_eq!(dev.snap.screen, "remote");
        let events = mac.take_events();
        assert!(events.iter().any(|e| matches!(e, Event::Msg { ty, .. } if ty == "hid")));

        // Approval ask -> dev displays ask card -> virtual tap answers ok=1 -> Mac receives authenticated @answer
        mac.send(
            "ask",
            &[
                ("id", "t01"),
                ("kind", "approve"),
                ("a", "Claude Code"),
                ("title", "Bash: cargo test"),
                ("body", "ai-buddy-fw"),
            ],
        )
        .unwrap();
        pump_pair(&mut mac, &mut dev);
        assert_eq!(dev.snap.screen, "ask");
        assert_eq!(dev.snap.active_ask.as_ref().unwrap().id, "t01");

        let reply_lines = dev.answer_active(true).unwrap();
        assert!(dev.snap.active_ask.is_none());
        assert_eq!(dev.snap.screen, "idle");
        for l in reply_lines {
            mac.feed(format!("{l}\n").as_bytes());
        }
        let ans_events = mac.take_events();
        assert!(ans_events.iter().any(|e| matches!(
            e,
            Event::Msg { ty, kv } if ty == "answer"
                && kv.iter().any(|(k, v)| k == "id" && v == "t01")
                && kv.iter().any(|(k, v)| k == "ok" && v == "1")
        )));

        // DialKit: virtual device sends @ctl k=vol v=64 and receives @ctlstate back
        let ctl_lines = dev.send_dial("vol", 64);
        for l in ctl_lines {
            mac.feed(format!("{l}\n").as_bytes());
        }
        let ctl_events = mac.take_events();
        assert!(ctl_events.iter().any(|e| matches!(
            e,
            Event::Msg { ty, kv } if ty == "ctl"
                && kv.iter().any(|(k, v)| k == "k" && v == "vol")
                && kv.iter().any(|(k, v)| k == "v" && v == "64")
        )));
        mac.send("ctlstate", &[("bright", "80"), ("vol", "64"), ("mute", "1")]).unwrap();
        pump_pair(&mut mac, &mut dev);
        assert_eq!(dev.snap.brightness, 80);
        assert_eq!(dev.snap.volume, 64);
        assert!(dev.snap.muted);
    }
}
