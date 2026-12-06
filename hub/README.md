# hub/ · AI Buddy Hub (phase 2)

| Path | What |
|---|---|
| `PROTOCOL.md` | Hub link v1: lines, X25519 + SAS pairing, HMAC-tagged session, app messages |
| `link/` | `ab-link` crate: Rust port of `firmware/launcher/main/link/ab_link.c`, both roles, no I/O. `cargo test` includes a cross-test against the C device core |
| `sim/` | `ab-sim`: a fake device (device role) on TCP 127.0.0.1:7421, so the Hub can be tested without flashing |
| `app/` | Tauri 2 Hub: `ui/` vanilla HTML/CSS/JS (no bundler), `src-tauri/` Rust core. Tokens in `app/DESIGN-TOKENS.md` |
| `tools/fakedev.c` | the C device core on stdin/stdout, used by the cross-test |

## Try it (no device needed)
```bash
cd hub && cargo test                       # protocol tests + Rust↔C cross-test
cargo run -p ab-sim -- --auto              # terminal 1: fake device, accepts pairing and "dials" the numbers after 1.2 s
cd app/src-tauri && cargo run              # terminal 2: the Hub → Conectar → Emparejar → Mando
```
Browser preview of the screens without Tauri: open `app/ui/index.html?demo=1&v=emparejar`.

Example data only. The simulator and the dev Hub keep a **test** pairing key in a temp/app-data file; real device keys go
to NVS (device) and the Keychain (Mac) in milestone 2.0-b and are never printed or committed.
