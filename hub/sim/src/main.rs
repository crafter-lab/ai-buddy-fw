//! `ab-sim`: a fake AI Buddy for the Hub. Speaks hub link v1 (device role) on 127.0.0.1:<port> (default 7421),
//! one line per protocol line, exactly as the device will over BLE NUS or the LAN socket.
//!
//! stdin commands: `allow 1|0`, `dial a b c`, `vol N`, `bright N`, `mute 0|1`, `hid <key>`, `bat N`, `unpair`, `drop`, `quit`.
//! Flags: `--port N`, `--auto` (accept pairing and dial the right numbers after 1.2 s, like a user would),
//! `--wrong` (with --auto: dial wrong numbers), `--store PATH` (pairing store, default $TMPDIR/ab-sim-pairing.txt).
//! Example data only; the store holds a test key for this simulator, never a device key.
use ab_link::{hex, os_rng, Event, Link, Pairing, Role, SAS_MOD};
use std::io::{BufRead, BufReader, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::mpsc;
use std::time::Duration;

enum In {
    Net(String),
    Cmd(String),
    Connected(TcpStream),
    Closed,
    AutoDial,
}

fn load(store: &str) -> Option<Pairing> {
    let s = std::fs::read_to_string(store).ok()?;
    let mut it = s.split_whitespace();
    let id = it.next()?.to_string();
    let k = it.next()?;
    let mut key = [0u8; 32];
    for i in 0..32 {
        key[i] = u8::from_str_radix(k.get(2 * i..2 * i + 2)?, 16).ok()?;
    }
    Some(Pairing { peer_id: id, peer_name: "Mac".into(), key })
}
fn save(store: &str, p: &Option<Pairing>) {
    match p {
        Some(p) => {
            let _ = std::fs::write(store, format!("{} {}\n", p.peer_id, hex(&p.key)));
        }
        None => {
            let _ = std::fs::remove_file(store);
        }
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let flag = |f: &str| args.iter().any(|a| a == f);
    let val = |f: &str| args.iter().position(|a| a == f).and_then(|i| args.get(i + 1)).cloned();
    let port: u16 = val("--port").and_then(|p| p.parse().ok()).unwrap_or(7421);
    let store = val("--store").unwrap_or_else(|| format!("{}/ab-sim-pairing.txt", std::env::temp_dir().display()));
    let (auto, wrong) = (flag("--auto"), flag("--wrong"));

    let mut link = Link::new(Role::Dev, "sim0a1b2c", "AI Buddy (sim)", "sim-0.1", load(&store), os_rng());
    link.dev_allow_pairing(auto);
    let (tx, rx) = mpsc::channel::<In>();

    let listener = TcpListener::bind(("127.0.0.1", port)).expect("bind 127.0.0.1");
    eprintln!("ab-sim: listening on 127.0.0.1:{port} (paired={})", link.pairing.is_some());
    let txl = tx.clone();
    std::thread::spawn(move || {
        for s in listener.incoming().flatten() {
            let _ = s.set_nodelay(true);
            let r = s.try_clone().expect("clone");
            let _ = txl.send(In::Connected(s));
            let txr = txl.clone();
            std::thread::spawn(move || {
                for l in BufReader::new(r).lines() {
                    match l {
                        Ok(l) => {
                            let _ = txr.send(In::Net(l));
                        }
                        Err(_) => break,
                    }
                }
                let _ = txr.send(In::Closed);
            });
        }
    });
    let txc = tx.clone();
    std::thread::spawn(move || {
        for l in std::io::stdin().lock().lines().map_while(Result::ok) {
            let _ = txc.send(In::Cmd(l));
        }
    });

    let mut conn: Option<TcpStream> = None;
    let (mut vol, mut bright, mut mute, mut bat) = (50u32, 60u32, 0u32, 84u32);
    loop {
        let Ok(ev) = rx.recv_timeout(Duration::from_secs(10)) else {
            if link.session_up() {
                let _ = link.send("bat", &[("p", &bat.to_string()), ("chg", "0")]);
            }
            flush(&mut link, &mut conn);
            continue;
        };
        match ev {
            In::Connected(s) => {
                link.disconnected();
                link.dev_allow_pairing(auto);
                conn = Some(s);
                eprintln!("EV CONNECTED");
            }
            In::Closed => {
                link.disconnected();
                conn = None;
                eprintln!("EV DISCONNECTED");
            }
            In::Net(l) => link.feed(format!("{l}\n").as_bytes()),
            In::AutoDial => {
                if let Some(s) = link.dev_sas() {
                    let d = |i: usize| if wrong && i == 0 { (s[i] as i32 + 1) % SAS_MOD as i32 } else { s[i] as i32 };
                    eprintln!("DIAL {}", if link.dev_dial(d(0), d(1), d(2)) { "ok" } else { "fail" });
                }
            }
            In::Cmd(c) => {
                let p: Vec<&str> = c.split_whitespace().collect();
                let n = |i: usize| p.get(i).and_then(|x| x.parse::<u32>().ok()).unwrap_or(0);
                match p.first().copied() {
                    Some("allow") => link.dev_allow_pairing(n(1) == 1),
                    Some("dial") => eprintln!("DIAL {}", if link.dev_dial(n(1) as i32, n(2) as i32, n(3) as i32) { "ok" } else { "fail" }),
                    Some("vol") | Some("bright") => {
                        let v = n(1).min(100);
                        if p[0] == "vol" { vol = v } else { bright = v }
                        let _ = link.send("ctl", &[("k", p[0]), ("v", &v.to_string())]);
                    }
                    Some("mute") => {
                        mute = n(1).min(1);
                        let _ = link.send("ctl", &[("k", "mute"), ("v", &mute.to_string())]);
                    }
                    Some("hid") => {
                        let _ = link.send("hid", &[("k", p.get(1).copied().unwrap_or("ok"))]);
                    }
                    Some("bat") => {
                        bat = n(1).min(100);
                        let _ = link.send("bat", &[("p", &bat.to_string()), ("chg", "0")]);
                    }
                    Some("unpair") => link.unpair(),
                    Some("drop") => {
                        if let Some(s) = conn.take() {
                            let _ = s.shutdown(std::net::Shutdown::Both);
                        }
                    }
                    Some("quit") => break,
                    _ => eprintln!("?"),
                }
            }
        }
        for e in link.take_events() {
            match &e {
                Event::PairSas(s) => {
                    eprintln!("EV PAIR_SAS {} {} {}", s[0], s[1], s[2]);
                    if auto {
                        let t = tx.clone();
                        std::thread::spawn(move || {
                            std::thread::sleep(Duration::from_millis(1200));
                            let _ = t.send(In::AutoDial);
                        });
                    }
                }
                Event::Paired => {
                    save(&store, &link.pairing);
                    eprintln!("EV PAIRED");
                }
                Event::SessionUp => {
                    eprintln!("EV SESSION_UP");
                    let _ = link.send("state", &[("bat", &bat.to_string()), ("vol", &vol.to_string()), ("bright", &bright.to_string()), ("mute", &mute.to_string())]);
                }
                Event::Msg { ty, kv } => {
                    let s: Vec<String> = kv.iter().map(|(k, v)| format!("{k}={v}")).collect();
                    eprintln!("MSG {ty} {}", s.join(" "));
                    // The sim never answers an `ask`: on the device an answer only comes from a tap.
                    if ty == "rc" {
                        // the device would send this action to the projector over BLE HID; the sim just confirms it
                        let k = kv.iter().find(|(a, _)| a == "k").map(|(_, v)| v.clone()).unwrap_or_default();
                        let _ = link.send("hid", &[("k", &k), ("ok", "1")]);
                    }
                }
                other => eprintln!("EV {other:?}"),
            }
        }
        flush(&mut link, &mut conn);
    }
}

fn flush(link: &mut Link, conn: &mut Option<TcpStream>) {
    for l in link.take_out() {
        if let Some(s) = conn.as_mut() {
            if s.write_all(format!("{l}\n").as_bytes()).is_err() {
                *conn = None;
            }
        }
    }
}
