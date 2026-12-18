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

## Desktop Patio

Select **Patio > Abrir Patio** to open the published site in a dedicated webview with persistent storage, so the owner Google session survives closing the window and relaunching the app. Links that open a new window load inside the Patio window when they use https. Reopening focuses the same window. The site and its backend handle all Patio data. The simulator can remain disconnected.

Google can reject embedded sign-in with `disallowed_useragent`. Choose **Abrir en el navegador** and sign in and use Patio in the system browser. Browser cookies and tokens do not transfer back to the Hub. The native cache is available in the desktop webview only. [Google OAuth documentation](https://developers.google.com/identity/protocols/oauth2/native-app#disallowed_useragent)

The desktop bridge adapts the web client's relative, bearer-authenticated private PNG fetches. It passes the existing owner Supabase access token in memory to `cache_private_art`. The published origin in the window labeled `patio` can also invoke the command directly from its owner session:

```js
const bytes = await window.__TAURI__.core.invoke("cache_private_art", {
  key: "pets_orca",
  token: session.access_token,
});
const png = new Blob([new Uint8Array(bytes)], { type: "image/png" });
```

Desktop keys accept up to 128 ASCII characters matching `[a-z0-9_-]+`. The command maps `patio` to `patio.png`, and `pets_<name>` and `offices_<name>` to the published PNG routes. Other flat keys are sent verbatim. Every invocation requires a fresh successful HTTPS response. It atomically replaces `patio-art/art-<key>.png` under the app data directory and returns the bytes to the caller. On macOS the cache is under `~/Library/Application Support/lab.crafter.aibuddy.hub/patio-art/`. Delete that directory to clear downloaded art. Cache files persist across sign-outs. The Hub exposes no offline file reader. If the bridge cannot cache an image, the web client's normal authenticated fetch still handles it.
