# Hub link v1 · device ⟷ Mac (own design)

Clean-room protocol of our own. Reference code: `firmware/launcher/main/link/ab_link.c`
(both roles, used by the firmware), `hub/link` (Rust port, both roles, used by the Tauri Hub and `hub/sim`), cross-tested in
`hub/link/tests/cross_c.rs`.

## Transport
- BLE GATT, Nordic UART service `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`: RX `…0002` (Mac writes), TX `…0003` (device notifies).
  The device is the peripheral and advertises the service with the name `AI Buddy`. A line may span several writes or
  notifications; the receiver reassembles up to `\n`.
- The characteristics require an encrypted link (LE Secure Connections bonding, Just Works) against passive sniffing. The
  security of pairing and of every message does NOT depend on it: it comes from the layer below.
- Same lines over a LAN socket (WebSocket text frames, one line per frame, issue #23) and over TCP 127.0.0.1:7421 to the
  simulator (`hub/sim`); nothing above the transport changes.

## Lines
`@type k=v k=v ...\n`, UTF-8, at most 255 bytes before `\n`. In values, bytes `<= 0x20`, `%`, `=` and `0x7F` are written `%XX`
(other UTF-8 bytes raw). Unknown keys are ignored; unknown types are passed to the app layer.

## Pairing (Ajustes › Emparejar Mac, "elige 3 números girando")
X25519 with a committed nonce and a short authentication string, the BLE Secure Connections numeric-comparison idea with the
device as the one that checks. The device only answers `pair1` while the user is on the Emparejar Mac screen.

| # | dir | line |
|---|---|---|
| 1 | M→D | `@pair1 v=1 pk=<PKm 32B hex> id=<mac id ≤16> name=<mac name>` |
| 2 | D→M | `@pair2 pk=<PKd> c=SHA256("ab-commit"‖PKm‖PKd‖Nd) id=<device id> fw=<version>` |
| 3 | M→D | `@pair3 n=<Nm 16B hex>` |
| 4 | D→M | `@pair4 n=<Nd>`; the Mac checks the commitment |
| 5 | both | `h = SHA256("ab-pair-v1"‖PKm‖PKd‖Nm‖Nd)`, `t = HMAC(h, "ab-sas")`, numbers `i = BE32(t[4i..4i+3]) mod 100`, i = 0..2 |
| 6 | user | the Mac shows the 3 numbers; the user turns the device to each one and taps |
| 7 | D→M | match: `K = HMAC(X25519(sk, PKpeer), "ab-key"‖h)`, store K + Mac id in NVS, `@pair5 ok=1 p=HMAC(K,"ab-confirm-d")[:16]`; no match: `@pair5 ok=0 why=numbers` and the attempt is over |
| 8 | Mac | checks `p`, stores K + device id in the Keychain |

A man in the middle has to fix his nonce on one side before seeing the other side's, so he matches the numbers with
probability 1/1 000 000 per attempt, and each attempt needs the user to dial on the device. A failed attempt keeps the
previous pairing; a successful one replaces it (one Mac per device, v1).

## Session
| dir | line |
|---|---|
| M→D | `@hello v=1 id=<mac id> n=<Nm'>` |
| D→M | `@hello v=1 id=<dev id> paired=1 n=<Nd'> fw=…` (or `paired=0` for an unknown Mac) |
| M→D | `@auth p=HMAC(K, "ab-auth-m"‖Nm'‖Nd')[:16]` |
| D→M | `@auth p=HMAC(K, "ab-auth-d"‖Nm'‖Nd')[:16]`, or `@err code=auth` |

Session key `Ks = HMAC(K, "ab-sess"‖Nm'‖Nd')`. Every later line carries `q=<seq>` (1, 2, … per direction) and ends in
` t=<HMAC(Ks, sender role byte 'M' or 'D' ‖ line up to q)[:8] hex>`. A bad tag or a sequence gap drops the session.
Untagged application lines are ignored.

## Application messages (tagged)
| type | dir | keys | meaning |
|---|---|---|---|
| `ping` / `pong` | both | | keepalive (the link answers `ping` by itself) |
| `ask` | M→D | `id kind title body` | an outside action waits for the user (`kind=approve`): send, post, create, approve, a Claude Code permission… |
| `answer` | D→M | `id ok=1/0` | only from a **tap** on the device's ¿Permitir? screen (turn or swipe = deny). Voice never answers. |
| `cancel` | M→D | `id` | the Mac withdrew the ask (timeout, handled elsewhere) |
| `ctl` | D→M | `k=bright/vol v=0..100`, `k=mute v=0/1` | DialKit: the device's dial sets the Mac's brightness / volume |
| `ctlstate` | M→D | `bright vol mute` | current Mac values, so the dial starts where the Mac is |
| `usage` | M→D | `a=<service> p=<0..100>` | Uso numbers (Mac trims and summarises) |
| `net` | M→D | `ts=on/off peers lat` | Tailscale summary |
| `agent` | M→D | `a=<agent id> st=idle/busy/wait` | agent status for the Agentes ring |
| `bye` | both | | clean disconnect |
| `state` | D→M | `bat vol bright mute` | sent once after SESSION_UP |
| `bat` | D→M | `p=<0..100> chg=0/1` | battery report (every 60 s on the device, 10 s in the sim) |
| `rc` | M→D | `k=up/down/left/right/ok/back/home/menu/vol_up/vol_down/mute/play_pause` `[t=<target_id>]` | Hub asks the device to send one Control remoto action to the selected target device (optional `t=` selects the registered target, e.g. `hy300`, `android_tv`) |
| `hid` | D→M | `k ok=1/0` | the device sent (or could not send) that action over BLE HID / IR |

Rules (CONNECTIONS.md): no token or key other than K ever crosses the link; the Mac never runs an outside action without an
authenticated `answer ok=1` for that `id`; the device gets short text and numbers.
