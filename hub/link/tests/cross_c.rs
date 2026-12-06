//! Cross-test: Rust Mac role against the firmware's C device core (`firmware/launcher/main/link/`), via `hub/tools/fakedev.c`.
//! Builds fakedev with the system C compiler; skipped (with a note) when no compiler is found.
use ab_link::{os_rng, Event, Link, Role};
use std::io::{BufRead, BufReader, Write};
use std::path::PathBuf;
use std::process::{Command, Stdio};

fn fakedev() -> Option<PathBuf> {
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    let core = root.join("firmware/launcher/main/link");
    let out = std::env::temp_dir().join(format!("ab-fakedev-{}", std::process::id()));
    let st = Command::new(std::env::var("CC").unwrap_or("cc".into()))
        .args(["-O1", "-w", "-I"]).arg(&core).arg("-o").arg(&out)
        .arg(root.join("hub/tools/fakedev.c")).arg(core.join("ab_link.c")).arg(core.join("ab_crypto.c"))
        .status().ok()?;
    st.success().then_some(out)
}

#[test]
fn rust_mac_pairs_and_talks_with_c_device() {
    let Some(bin) = fakedev() else { eprintln!("no C compiler: skipped"); return };
    let store = std::env::temp_dir().join(format!("ab-fakedev-store-{}", std::process::id()));
    let mut ch = Command::new(&bin).env("AB_FAKEDEV_STORE", &store)
        .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped()).spawn().unwrap();
    let mut din = ch.stdin.take().unwrap();
    let mut dout = BufReader::new(ch.stdout.take().unwrap());
    let mut derr = BufReader::new(ch.stderr.take().unwrap());
    let mut m = Link::new(Role::Mac, "mac0a1b2", "MacBook Air", "hub", None, os_rng());
    let mut line = String::new();
    let mut recv = |m: &mut Link, dout: &mut BufReader<_>| {
        let mut l = String::new();
        dout.read_line(&mut l).unwrap();
        m.feed(l.as_bytes());
    };
    let mut send = |m: &mut Link, din: &mut std::process::ChildStdin| {
        for l in m.take_out() { writeln!(din, "{l}").unwrap(); }
        din.flush().unwrap();
    };
    writeln!(din, "!allow 1").unwrap();
    m.mac_pair();
    send(&mut m, &mut din);
    recv(&mut m, &mut dout); // pair2
    send(&mut m, &mut din); // pair3
    recv(&mut m, &mut dout); // pair4
    let ev = m.take_events();
    let Some(Event::PairSas(sas)) = ev.first().cloned() else { panic!("no sas: {ev:?}") };
    // the C device computed the same numbers
    loop { line.clear(); derr.read_line(&mut line).unwrap(); if line.starts_with("EV PAIR_SAS") { break; } }
    assert_eq!(line.trim(), format!("EV PAIR_SAS {} {} {}", sas[0], sas[1], sas[2]));
    writeln!(din, "!dial {} {} {}", sas[0], sas[1], sas[2]).unwrap();
    din.flush().unwrap();
    recv(&mut m, &mut dout); // pair5
    assert!(m.take_events().contains(&Event::Paired));
    m.mac_hello();
    send(&mut m, &mut din);
    recv(&mut m, &mut dout); // hello
    send(&mut m, &mut din); // auth
    recv(&mut m, &mut dout); // auth
    assert!(m.take_events().contains(&Event::SessionUp));
    m.send("ctlstate", &[("bright", "40"), ("vol", "70"), ("mute", "0")]).unwrap();
    m.send("ping", &[]).unwrap();
    send(&mut m, &mut din);
    recv(&mut m, &mut dout); // pong from C
    writeln!(din, "!send ctl k vol v 75").unwrap();
    din.flush().unwrap();
    recv(&mut m, &mut dout);
    let ev = m.take_events();
    assert!(ev.iter().any(|e| matches!(e, Event::Msg { ty, .. } if ty == "pong")), "{ev:?}");
    assert!(ev.iter().any(|e| matches!(e, Event::Msg { ty, kv } if ty == "ctl" && kv == &vec![("k".into(), "vol".into()), ("v".into(), "75".into())])), "{ev:?}");
    loop { line.clear(); derr.read_line(&mut line).unwrap(); if line.starts_with("MSG ctlstate") { break; } }
    let _ = ch.kill();
    let _ = std::fs::remove_file(store);
}
