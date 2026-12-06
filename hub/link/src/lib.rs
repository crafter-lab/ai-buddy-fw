//! AI Buddy hub link v1 (see `hub/PROTOCOL.md`).
//!
//! Rust port of the firmware's `ab_link.c`, both roles, transport-agnostic and I/O-free:
//! feed received bytes with [`Link::feed`], drain outgoing lines with [`Link::take_out`]
//! (without the trailing `\n`) and events with [`Link::take_events`].
//! Cross-tested against the C device core (`tests/cross_c.rs`).
#![forbid(unsafe_code)]

use hmac::{Hmac, Mac as _};
use sha2::{Digest, Sha256};
use subtle::ConstantTimeEq;
use x25519_dalek::{PublicKey, StaticSecret};

pub const VERSION: u32 = 1;
pub const LINE_MAX: usize = 256;
pub const KV_MAX: usize = 12;
pub const SAS_MOD: u32 = 100;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Role {
    Dev,
    Mac,
}
impl Role {
    fn byte(self) -> u8 {
        match self {
            Role::Dev => b'D',
            Role::Mac => b'M',
        }
    }
    fn peer(self) -> Role {
        match self {
            Role::Dev => Role::Mac,
            Role::Mac => Role::Dev,
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Event {
    /// Both: the three numbers are ready (Mac shows them, device asks the user to dial them).
    PairSas([u8; 3]),
    /// Both: pairing finished; persist [`Link::pairing`] (device: NVS, Mac: Keychain).
    Paired,
    PairFailed,
    SessionUp,
    /// Mac: the device does not know this Mac.
    NotPaired,
    /// Both: wrong key, bad tag or replay; the session was dropped.
    AuthFailed,
    /// Authenticated application message.
    Msg { ty: String, kv: Vec<(String, String)> },
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Pairing {
    pub peer_id: String,
    pub peer_name: String,
    pub key: [u8; 32],
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum P {
    Idle,
    MWait2,
    DWait3,
    MWait4,
    Sas,
    MWait5,
}
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum S {
    Down,
    MWaitHello,
    DWaitAuth,
    MWaitAuth,
    Up,
}

pub type Rng = Box<dyn FnMut(&mut [u8]) + Send>;

pub fn os_rng() -> Rng {
    Box::new(|b: &mut [u8]| getrandom::getrandom(b).expect("os random"))
}

pub struct Link {
    role: Role,
    my_id: String,
    my_name: String,
    fw: String,
    pub pairing: Option<Pairing>,
    pair_allow: bool,
    pstate: P,
    pend_id: String,
    pend_name: String,
    sk: [u8; 32],
    pk: [u8; 32],
    ppk: [u8; 32],
    nm: [u8; 16],
    nd: [u8; 16],
    commit: [u8; 32],
    h: [u8; 32],
    sas: [u8; 3],
    sstate: S,
    sn_m: [u8; 16],
    sn_d: [u8; 16],
    ks: [u8; 32],
    tx_seq: u32,
    rx_seq: u32,
    rx: Vec<u8>,
    rx_over: bool,
    rng: Rng,
    out: Vec<String>,
    events: Vec<Event>,
    /// Why the last pairing attempt ended in `PairFailed` (the peer's `why=`/`code=` or a local reason). Never secret.
    pub last_fail: String,
    /// Mac: firmware version the device reported in its last `hello` (empty until then). Never secret.
    pub peer_fw: String,
}

type HS = Hmac<Sha256>;
fn hmac(key: &[u8], parts: &[&[u8]]) -> [u8; 32] {
    let mut m = <HS as hmac::Mac>::new_from_slice(key).expect("hmac key");
    for p in parts {
        m.update(p);
    }
    m.finalize().into_bytes().into()
}
fn sha(parts: &[&[u8]]) -> [u8; 32] {
    let mut h = Sha256::new();
    for p in parts {
        h.update(p);
    }
    h.finalize().into()
}
pub fn hex(b: &[u8]) -> String {
    const H: &[u8; 16] = b"0123456789abcdef";
    let mut s = String::with_capacity(b.len() * 2);
    for x in b {
        s.push(H[(x >> 4) as usize] as char);
        s.push(H[(x & 15) as usize] as char);
    }
    s
}
fn hv(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    }
}
fn fromhex<const N: usize>(s: Option<&str>) -> Option<[u8; N]> {
    let s = s?.as_bytes();
    if s.len() != 2 * N {
        return None;
    }
    let mut o = [0u8; N];
    for i in 0..N {
        o[i] = hv(s[2 * i])? << 4 | hv(s[2 * i + 1])?;
    }
    Some(o)
}
fn ct_eq(a: &[u8], b: &[u8]) -> bool {
    a.len() == b.len() && bool::from(a.ct_eq(b))
}

/// Escapes a value: bytes <= 0x20, `%`, `=` and 0x7F become `%XX`; other UTF-8 bytes stay raw.
pub fn escape(v: &str) -> String {
    let mut o = String::with_capacity(v.len());
    for ch in v.chars() {
        let c = ch as u32;
        if c <= 0x20 || ch == '%' || ch == '=' || c == 0x7f {
            o.push_str(&format!("%{:02X}", c));
        } else {
            o.push(ch);
        }
    }
    o
}
pub fn unescape(v: &str) -> String {
    let b = v.as_bytes();
    let mut o = Vec::with_capacity(b.len());
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'%' && i + 2 < b.len() {
            if let (Some(x), Some(y)) = (hv(b[i + 1]), hv(b[i + 2])) {
                o.push(x << 4 | y);
                i += 3;
                continue;
            }
        }
        o.push(b[i]);
        i += 1;
    }
    String::from_utf8_lossy(&o).into_owned()
}
/// Builds `@type k=v ...` (escaped). `None` when it exceeds `cap` bytes.
pub fn build(ty: &str, kv: &[(&str, &str)], cap: usize) -> Option<String> {
    let mut s = format!("@{ty}");
    for (k, v) in kv {
        s.push(' ');
        s.push_str(k);
        s.push('=');
        s.push_str(&escape(v));
    }
    (s.len() < cap).then_some(s)
}
/// Parses `@type k=v ...`; `None` on a malformed line or more than [`KV_MAX`] pairs.
pub fn parse(line: &str) -> Option<(String, Vec<(String, String)>)> {
    let rest = line.strip_prefix('@')?;
    let mut it = rest.split(' ').filter(|t| !t.is_empty());
    let ty = it.next()?.to_string();
    let mut kv = Vec::new();
    for tok in it {
        let (k, v) = tok.split_once('=')?;
        if kv.len() >= KV_MAX {
            return None;
        }
        kv.push((k.to_string(), unescape(v)));
    }
    Some((ty, kv))
}
fn get<'a>(kv: &'a [(String, String)], k: &str) -> Option<&'a str> {
    kv.iter().find(|(a, _)| a == k).map(|(_, v)| v.as_str())
}

impl Link {
    pub fn new(role: Role, my_id: &str, my_name: &str, fw: &str, pairing: Option<Pairing>, rng: Rng) -> Self {
        Link {
            role,
            my_id: my_id.chars().take(16).collect(),
            my_name: my_name.chars().take(24).collect(),
            fw: fw.chars().take(24).collect(),
            pairing,
            pair_allow: false,
            pstate: P::Idle,
            pend_id: String::new(),
            pend_name: String::new(),
            sk: [0; 32],
            pk: [0; 32],
            ppk: [0; 32],
            nm: [0; 16],
            nd: [0; 16],
            commit: [0; 32],
            h: [0; 32],
            sas: [0; 3],
            sstate: S::Down,
            sn_m: [0; 16],
            sn_d: [0; 16],
            ks: [0; 32],
            tx_seq: 0,
            rx_seq: 0,
            rx: Vec::with_capacity(LINE_MAX),
            rx_over: false,
            rng,
            out: Vec::new(),
            events: Vec::new(),
            last_fail: String::new(),
            peer_fw: String::new(),
        }
    }
    pub fn role(&self) -> Role {
        self.role
    }
    pub fn session_up(&self) -> bool {
        self.sstate == S::Up
    }
    pub fn pairing_in_progress(&self) -> bool {
        self.pstate != P::Idle
    }
    pub fn take_out(&mut self) -> Vec<String> {
        std::mem::take(&mut self.out)
    }
    pub fn take_events(&mut self) -> Vec<Event> {
        std::mem::take(&mut self.events)
    }

    fn raw(&mut self, ty: &str, kv: &[(&str, &str)]) {
        if let Some(s) = build(ty, kv, LINE_MAX) {
            self.out.push(s);
        }
    }
    fn wipe_pair(&mut self) {
        self.pend_id.clear();
        self.pend_name.clear();
        self.sk = [0; 32];
        self.h = [0; 32];
        self.sas = [0; 3];
        self.pstate = P::Idle;
    }
    fn drop_session(&mut self) {
        self.ks = [0; 32];
        self.sstate = S::Down;
        self.tx_seq = 0;
        self.rx_seq = 0;
    }
    pub fn disconnected(&mut self) {
        self.drop_session();
        self.wipe_pair();
        self.rx.clear();
        self.rx_over = false;
    }
    pub fn unpair(&mut self) {
        self.drop_session();
        self.wipe_pair();
        self.pairing = None;
    }
    fn newkeys(&mut self) {
        (self.rng)(&mut self.sk);
        self.pk = PublicKey::from(&StaticSecret::from(self.sk)).to_bytes();
    }
    fn tag(&self, role: Role, body: &[u8]) -> String {
        hex(&hmac(&self.ks, &[&[role.byte()], body])[..8])
    }

    /// Authenticated send. `Err` when there is no session or the line does not fit.
    pub fn send(&mut self, ty: &str, kv: &[(&str, &str)]) -> Result<(), &'static str> {
        if self.sstate != S::Up {
            return Err("no session");
        }
        let q = (self.tx_seq + 1).to_string();
        let mut all: Vec<(&str, &str)> = kv.to_vec();
        all.push(("q", &q));
        let body = build(ty, &all, LINE_MAX - 20).ok_or("line too long")?;
        let t = self.tag(self.role, body.as_bytes());
        self.tx_seq += 1;
        self.out.push(format!("{body} t={t}"));
        Ok(())
    }

    pub fn feed(&mut self, data: &[u8]) {
        for &c in data {
            if c == b'\n' {
                if !self.rx_over {
                    let l = String::from_utf8_lossy(&self.rx).into_owned();
                    self.rx_line(&l);
                }
                self.rx.clear();
                self.rx_over = false;
                continue;
            }
            if self.rx.len() + 1 >= LINE_MAX {
                self.rx_over = true;
                continue;
            }
            self.rx.push(c);
        }
    }

    pub fn rx_line(&mut self, line: &str) {
        let mut b = line;
        if b.is_empty() || b.len() >= LINE_MAX {
            return;
        }
        if let Some(x) = b.strip_suffix('\r') {
            b = x;
        }
        let len = b.len();
        let bytes = b.as_bytes();
        if len > 20 && &bytes[len - 19..len - 16] == b" t=" {
            if self.sstate != S::Up {
                return;
            }
            let body = &b[..len - 19];
            let want = self.tag(self.role.peer(), body.as_bytes());
            if !ct_eq(want.as_bytes(), &bytes[len - 16..]) {
                self.drop_session();
                self.events.push(Event::AuthFailed);
                return;
            }
            let Some((ty, mut kv)) = parse(body) else { return };
            let q = match kv.last() {
                Some((k, v)) if k == "q" => v.parse::<u32>().ok(),
                _ => None,
            };
            if q != Some(self.rx_seq + 1) {
                self.drop_session();
                self.events.push(Event::AuthFailed);
                return;
            }
            self.rx_seq += 1;
            kv.pop();
            if ty == "ping" {
                let _ = self.send("pong", &[]);
                return;
            }
            self.events.push(Event::Msg { ty, kv });
            return;
        }
        let Some((ty, kv)) = parse(b) else { return };
        if ty.starts_with("pair") || (ty == "err" && self.pstate != P::Idle) {
            self.on_pair(&ty, &kv);
        } else if ty == "hello" || ty == "auth" || ty == "err" {
            self.on_session(&ty, &kv);
        }
    }

    // ---- pairing ----
    fn transcript(&mut self) {
        let (pm, pd) = if self.role == Role::Mac { (self.pk, self.ppk) } else { (self.ppk, self.pk) };
        self.h = sha(&[b"ab-pair-v1", &pm, &pd, &self.nm, &self.nd]);
        let t = hmac(&self.h, &[b"ab-sas"]);
        for i in 0..3 {
            let v = u32::from_be_bytes([t[4 * i], t[4 * i + 1], t[4 * i + 2], t[4 * i + 3]]);
            self.sas[i] = (v % SAS_MOD) as u8;
        }
    }
    fn derive_key(&self) -> Option<[u8; 32]> {
        let z = StaticSecret::from(self.sk).diffie_hellman(&PublicKey::from(self.ppk));
        if !z.was_contributory() {
            return None;
        }
        Some(hmac(z.as_bytes(), &[b"ab-key", &self.h]))
    }
    fn commit_of(pm: &[u8; 32], pd: &[u8; 32], nd: &[u8; 16]) -> [u8; 32] {
        sha(&[b"ab-commit", pm, pd, nd])
    }
    fn confirm_of(key: &[u8; 32], who: &str) -> String {
        hex(&hmac(key, &[who.as_bytes()])[..16])
    }
    fn pair_fail(&mut self, why: &str) {
        self.raw("pair5", &[("ok", "0"), ("why", why)]);
        self.wipe_pair();
        self.events.push(Event::PairFailed);
    }
    /// Mac: start pairing.
    pub fn mac_pair(&mut self) {
        if self.role != Role::Mac {
            return;
        }
        self.drop_session();
        self.wipe_pair();
        self.newkeys();
        let pk = hex(&self.pk);
        let (id, name) = (self.my_id.clone(), self.my_name.clone());
        self.raw("pair1", &[("v", "1"), ("pk", &pk), ("id", &id), ("name", &name)]);
        self.pstate = P::MWait2;
    }
    /// Device: pairing is only accepted while the user is on the Emparejar screen.
    pub fn dev_allow_pairing(&mut self, on: bool) {
        self.pair_allow = on;
        if !on && self.pstate != P::Idle {
            self.wipe_pair();
        }
    }
    /// Device: the numbers the device must ask for (only meaningful after `PairSas`).
    pub fn dev_sas(&self) -> Option<[u8; 3]> {
        (self.pstate == P::Sas).then_some(self.sas)
    }
    /// Device: the user dialled three numbers and tapped. `true` when they matched (paired).
    pub fn dev_dial(&mut self, a: i32, b: i32, c: i32) -> bool {
        if self.role != Role::Dev || self.pstate != P::Sas {
            return false;
        }
        let ok = [a, b, c].iter().all(|x| (0..SAS_MOD as i32).contains(x));
        if !ok || !ct_eq(&[a as u8, b as u8, c as u8], &self.sas) {
            self.pair_fail("numbers");
            return false;
        }
        let Some(key) = self.derive_key() else {
            self.pair_fail("key");
            return false;
        };
        let p = Self::confirm_of(&key, "ab-confirm-d");
        self.pairing = Some(Pairing { peer_id: self.pend_id.clone(), peer_name: self.pend_name.clone(), key });
        self.raw("pair5", &[("ok", "1"), ("p", &p)]);
        self.wipe_pair();
        self.events.push(Event::Paired);
        true
    }
    fn on_pair(&mut self, ty: &str, kv: &[(String, String)]) {
        if self.role == Role::Dev {
            if ty == "pair1" {
                if !self.pair_allow {
                    self.raw("err", &[("code", "not_pairing")]);
                    return;
                }
                let id = get(kv, "id").map(str::to_string);
                let name = get(kv, "name").unwrap_or("Mac").chars().take(24).collect::<String>();
                self.wipe_pair();
                let ppk = fromhex::<32>(get(kv, "pk"));
                match (ppk, id) {
                    (Some(ppk), Some(id)) if (4..=16).contains(&id.len()) => {
                        self.drop_session();
                        self.ppk = ppk;
                        self.pend_name = name;
                        self.pend_id = id;
                        self.newkeys();
                        (self.rng)(&mut self.nd);
                        self.commit = Self::commit_of(&self.ppk, &self.pk, &self.nd);
                        let (pk, c, myid, fw) = (hex(&self.pk), hex(&self.commit), self.my_id.clone(), self.fw.clone());
                        self.raw("pair2", &[("pk", &pk), ("c", &c), ("id", &myid), ("fw", &fw)]);
                        self.pstate = P::DWait3;
                    }
                    _ => self.raw("err", &[("code", "bad_pair1")]),
                }
            } else if ty == "pair3" && self.pstate == P::DWait3 {
                let Some(nm) = fromhex::<16>(get(kv, "n")) else {
                    self.pair_fail("bad_pair3");
                    return;
                };
                self.nm = nm;
                let nd = hex(&self.nd);
                self.raw("pair4", &[("n", &nd)]);
                self.transcript();
                self.pstate = P::Sas;
                self.events.push(Event::PairSas(self.sas));
            }
            return;
        }
        // Mac
        let fail = |l: &mut Link| {
            l.wipe_pair();
            l.events.push(Event::PairFailed);
        };
        if ty == "pair2" && self.pstate == P::MWait2 {
            let id = get(kv, "id");
            match (fromhex::<32>(get(kv, "pk")), fromhex::<32>(get(kv, "c")), id) {
                (Some(ppk), Some(c), Some(id)) if id.len() <= 16 => {
                    self.ppk = ppk;
                    self.commit = c;
                    self.pend_id = id.to_string();
                    self.pend_name = get(kv, "name").unwrap_or("AI Buddy").to_string();
                    (self.rng)(&mut self.nm);
                    let n = hex(&self.nm);
                    self.raw("pair3", &[("n", &n)]);
                    self.pstate = P::MWait4;
                }
                _ => { self.last_fail = "bad_pair2".into(); fail(self) }
            }
        } else if ty == "pair4" && self.pstate == P::MWait4 {
            let Some(nd) = fromhex::<16>(get(kv, "n")) else { self.last_fail = "bad_pair4".into(); return fail(self) };
            self.nd = nd;
            let c = Self::commit_of(&self.pk, &self.ppk, &self.nd);
            if !ct_eq(&c, &self.commit) {
                self.last_fail = "commit_mismatch".into();
                return fail(self);
            }
            self.transcript();
            self.pstate = P::MWait5;
            self.events.push(Event::PairSas(self.sas));
        } else if ty == "pair5" && self.pstate == P::MWait5 {
            let ok = get(kv, "ok") == Some("1");
            let p = get(kv, "p").map(str::to_string);
            let key = if ok { self.derive_key() } else { None };
            match (key, p) {
                (Some(key), Some(p)) if p.len() == 32 && ct_eq(p.as_bytes(), Self::confirm_of(&key, "ab-confirm-d").as_bytes()) => {
                    self.pairing = Some(Pairing { peer_id: self.pend_id.clone(), peer_name: self.pend_name.clone(), key });
                    self.wipe_pair();
                    self.events.push(Event::Paired);
                }
                _ => { self.last_fail = "bad_confirm".into(); fail(self) }
            }
        } else if ty == "pair5" || (ty == "err" && self.pstate != P::Idle) {
            self.last_fail = get(kv, "why").or(get(kv, "code")).unwrap_or("unknown").chars().take(24).collect();
            fail(self);
        }
    }

    // ---- session ----
    fn auth_of(&self, who: &str) -> String {
        let key = self.pairing.as_ref().map(|p| p.key).unwrap_or([0; 32]);
        hex(&hmac(&key, &[who.as_bytes(), &self.sn_m, &self.sn_d])[..16])
    }
    fn session_keys(&mut self) {
        let key = self.pairing.as_ref().map(|p| p.key).unwrap_or([0; 32]);
        self.ks = hmac(&key, &[b"ab-sess", &self.sn_m, &self.sn_d]);
        self.tx_seq = 0;
        self.rx_seq = 0;
    }
    /// Mac: start a session with the remembered device.
    pub fn mac_hello(&mut self) {
        if self.role != Role::Mac || self.pairing.is_none() {
            return;
        }
        self.drop_session();
        (self.rng)(&mut self.sn_m);
        let (n, id) = (hex(&self.sn_m), self.my_id.clone());
        self.raw("hello", &[("v", "1"), ("id", &id), ("n", &n)]);
        self.sstate = S::MWaitHello;
    }
    fn on_session(&mut self, ty: &str, kv: &[(String, String)]) {
        if self.role == Role::Dev {
            if ty == "hello" {
                self.drop_session();
                let (myid, fw) = (self.my_id.clone(), self.fw.clone());
                let peer_ok = matches!((&self.pairing, get(kv, "id")), (Some(p), Some(id)) if p.peer_id == id);
                let n = fromhex::<16>(get(kv, "n"));
                match (peer_ok, n) {
                    (true, Some(n)) => {
                        self.sn_m = n;
                        (self.rng)(&mut self.sn_d);
                        let nd = hex(&self.sn_d);
                        self.raw("hello", &[("v", "1"), ("id", &myid), ("paired", "1"), ("n", &nd), ("fw", &fw)]);
                        self.sstate = S::DWaitAuth;
                    }
                    _ => self.raw("hello", &[("v", "1"), ("id", &myid), ("paired", "0"), ("fw", &fw)]),
                }
            } else if ty == "auth" && self.sstate == S::DWaitAuth {
                let want = self.auth_of("ab-auth-m");
                if !matches!(get(kv, "p"), Some(p) if p.len() == 32 && ct_eq(p.as_bytes(), want.as_bytes())) {
                    self.drop_session();
                    self.raw("err", &[("code", "auth")]);
                    self.events.push(Event::AuthFailed);
                    return;
                }
                let p = self.auth_of("ab-auth-d");
                self.raw("auth", &[("p", &p)]);
                self.session_keys();
                self.sstate = S::Up;
                self.events.push(Event::SessionUp);
            }
            return;
        }
        if ty == "hello" && self.sstate == S::MWaitHello {
            self.peer_fw = get(kv, "fw").unwrap_or("").chars().take(24).collect();
            let ok = get(kv, "paired") == Some("1")
                && matches!((&self.pairing, get(kv, "id")), (Some(p), Some(id)) if p.peer_id == id);
            match (ok, fromhex::<16>(get(kv, "n"))) {
                (true, Some(n)) => {
                    self.sn_d = n;
                    let p = self.auth_of("ab-auth-m");
                    self.raw("auth", &[("p", &p)]);
                    self.sstate = S::MWaitAuth;
                }
                _ => {
                    self.drop_session();
                    self.events.push(Event::NotPaired);
                }
            }
        } else if ty == "auth" && self.sstate == S::MWaitAuth {
            let want = self.auth_of("ab-auth-d");
            if !matches!(get(kv, "p"), Some(p) if p.len() == 32 && ct_eq(p.as_bytes(), want.as_bytes())) {
                self.drop_session();
                self.events.push(Event::AuthFailed);
                return;
            }
            self.session_keys();
            self.sstate = S::Up;
            self.events.push(Event::SessionUp);
        } else if ty == "err" && self.sstate != S::Down && self.sstate != S::Up {
            self.drop_session();
            self.events.push(Event::AuthFailed);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn pump(a: &mut Link, b: &mut Link) {
        loop {
            let (oa, ob) = (a.take_out(), b.take_out());
            if oa.is_empty() && ob.is_empty() {
                break;
            }
            for l in oa {
                b.feed(format!("{l}\n").as_bytes());
            }
            for l in ob {
                a.feed(format!("{l}\n").as_bytes());
            }
        }
    }
    fn pair() -> (Link, Link) {
        let mut m = Link::new(Role::Mac, "mac0a1b2", "MacBook Air", "hub", None, os_rng());
        let mut d = Link::new(Role::Dev, "dev12345", "AI Buddy", "0.5.9", None, os_rng());
        d.dev_allow_pairing(true);
        m.mac_pair();
        pump(&mut m, &mut d);
        let sas = d.dev_sas().unwrap();
        assert_eq!(m.take_events(), vec![Event::PairSas(sas)]);
        assert!(d.dev_dial(sas[0] as i32, sas[1] as i32, sas[2] as i32));
        pump(&mut m, &mut d);
        assert!(m.take_events().contains(&Event::Paired));
        assert_eq!(m.pairing.as_ref().unwrap().key, d.pairing.as_ref().unwrap().key);
        (m, d)
    }
    #[test]
    fn escape_roundtrip() {
        let s = "a b=c%d\u{7f}ñ";
        assert_eq!(unescape(&escape(s)), s);
        assert_eq!(escape("a b"), "a%20b");
    }
    #[test]
    fn pair_and_session() {
        let (mut m, mut d) = pair();
        d.take_events();
        m.mac_hello();
        pump(&mut m, &mut d);
        assert!(m.session_up() && d.session_up());
        m.send("ctlstate", &[("bright", "40"), ("vol", "70"), ("mute", "0")]).unwrap();
        d.send("ctl", &[("k", "vol"), ("v", "75")]).unwrap();
        pump(&mut m, &mut d);
        assert!(d.take_events().iter().any(|e| matches!(e, Event::Msg{ty,..} if ty == "ctlstate")));
        assert!(m.take_events().iter().any(|e| matches!(e, Event::Msg{ty,kv} if ty == "ctl" && kv[1].1 == "75")));
    }
    #[test]
    fn wrong_numbers_fail() {
        let mut m = Link::new(Role::Mac, "mac0a1b2", "Mac", "hub", None, os_rng());
        let mut d = Link::new(Role::Dev, "dev12345", "AI Buddy", "fw", None, os_rng());
        d.dev_allow_pairing(true);
        m.mac_pair();
        pump(&mut m, &mut d);
        let s = d.dev_sas().unwrap();
        assert!(!d.dev_dial(((s[0] as u32 + 1) % SAS_MOD) as i32, s[1] as i32, s[2] as i32));
        pump(&mut m, &mut d);
        assert!(m.take_events().contains(&Event::PairFailed));
        assert!(m.pairing.is_none() && d.pairing.is_none());
    }
    #[test]
    fn not_in_pairing_mode() {
        let mut m = Link::new(Role::Mac, "mac0a1b2", "Mac", "hub", None, os_rng());
        let mut d = Link::new(Role::Dev, "dev12345", "AI Buddy", "fw", None, os_rng());
        m.mac_pair();
        pump(&mut m, &mut d);
        assert!(m.take_events().contains(&Event::PairFailed));
    }
    #[test]
    fn tamper_and_replay_drop_session() {
        let (mut m, mut d) = pair();
        m.mac_hello();
        pump(&mut m, &mut d);
        m.send("ask", &[("id", "1"), ("kind", "approve")]).unwrap();
        let mut l = m.take_out().pop().unwrap();
        l = l.replace("kind=approve", "kind=approvE");
        d.feed(format!("{l}\n").as_bytes());
        assert!(d.take_events().contains(&Event::AuthFailed));
        assert!(!d.session_up());
        // replay
        let (mut m, mut d) = pair();
        m.mac_hello();
        pump(&mut m, &mut d);
        d.take_events();
        m.send("ping", &[]).unwrap();
        let l = m.take_out().pop().unwrap();
        d.feed(format!("{l}\n").as_bytes());
        d.feed(format!("{l}\n").as_bytes());
        assert!(d.take_events().contains(&Event::AuthFailed));
    }
    #[test]
    fn unknown_mac_not_paired() {
        let (_m, mut d) = pair();
        let mut other = Link::new(Role::Mac, "macffff1", "Other", "hub", Some(Pairing { peer_id: "dev12345".into(), peer_name: "x".into(), key: [7; 32] }), os_rng());
        other.mac_hello();
        pump(&mut other, &mut d);
        assert!(other.take_events().contains(&Event::NotPaired));
    }
}
