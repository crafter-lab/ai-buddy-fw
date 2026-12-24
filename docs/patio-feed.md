# Patio feed and Agent Chat · launcher 0.8.7

The launcher enables `AB_PATIO_FEED` by default. Use `-DAB_PATIO_FEED=ON` explicitly
for release builds. One worker handles all requests. It stays idle until a device
token is provisioned. No BLE chat service or relay software is included.

## USB provisioning

Generate a dedicated device token on the Patio Me page. Disable local echo and
transcript recording before entering it. End each command with Return. The
console discards an entire line if it exceeds 255 bytes or contains a NUL.

| Command | Effect |
| --- | --- |
| `patio url` | Show the active origin. |
| `patio url http://192.168.1.42:7435` | Save a trusted relay origin and reuse the device token there. |
| `patio url reset` | Restore `https://ai-buddy-patio.lovable.app` and keep the token. |
| `patio token <64hex>` | Save a 64-digit hex token and enable polling. |
| `patio status` | Show health, origin, token presence, Wi-Fi, HTTP result, feed age in seconds (-1 if none), stale state, DM agent, message count and queue depth. |
| `patio poll` | Request a feed refresh and refresh the selected thread, if any. |
| `patio dm claude_code` | Fetch the latest six messages once. Check status for the result. |
| `patio dm claude_code Status?` | Queue a message. The remainder after the agent separator is the body. |
| `patio clear` | Disable polling, erase the token and saved origin, restore the default and wipe snapshots and pending sends. |

The console reports command acceptance. Delivery is asynchronous. Neither
tokens nor message bodies appear in status logs. Only one thread can be active.
Close the on-screen chat before selecting a different agent over serial.
Changing the token, origin or selected agent cancels queued sends and invalidates
late results. A request already received by the server cannot be withdrawn.
Settings live in `nvs_ext` under `patio_tok`, `patio_on` and `patio_url`. Revoke
the token on the server separately when retiring a device.

## LAN and Tailscale

Enter an origin of at most 127 bytes with a DNS name or IPv4 address, optional
port 1–65535 and optional trailing slash. The device appends each API path.
Credentials in the URL, paths, queries, fragments, spaces and controls are
rejected. Redirects are disabled. HTTPS uses the CA bundle and hostname
verification and waits for SNTP.

**HTTP sends the token and messages in cleartext.** Use it only on a trusted
network. Saving an HTTP origin opts in and prints a warning. It works without
SNTP for these hosts only.

- IPv4 within `10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16` or
  `100.64.0.0/10` with a final octet from 1 to 254.
- Names ending at a label boundary in `.local` or `.ts.net`, such as
  `mac.local` or `hub.tailnet.ts.net`.

Prefer the Mac relay's LAN IP. The watch must have DNS resolution and a route
to the configured host. Hub's Tailscale indicator describes the Mac. The watch
does not join a tailnet or acquire MagicDNS. A typical setup sends requests
over Wi-Fi to a separately deployed Mac relay that can reach the tailnet.

## Operation

`GET /api/device/feed` keeps its Phase C response and 60-second cadence.
Green indicates busy, amber waiting and gray idle. The white Patio badge
indicates unread DMs. The office shows the count. Tap it or **Chat** to open
the mapped agent's thread. Scroll within the thread. Swipe down outside it
or use the left edge to return to that office. **Status?**, **Next**, **OK**,
**Wait** and **Ping** send literal text. **Refresh** requests a poll. The
office Talk and Approve controls remain separate.

An awake, visible thread polls every eight seconds. The worker preserves the
last good snapshots on transient failure and marks them stale. Retries use
2, 4, 8, 16, 32 and 60 seconds with ±20% jitter capped at 60 seconds.
Wi-Fi recovery wakes the worker. A 401 or 403 suspends requests until the
token or origin is set again. A DM 404 shows Unsupported and stops automatic
thread polling while the feed continues. Refresh retries the endpoint.
The two-slot FIFO lives in RAM and does not survive a restart.

## Device API

All requests carry `Authorization: Bearer <64 lowercase hex>`,
`Accept: application/json` and `Accept-Encoding: identity`. Responses are
bounded to 8192 bytes. Live chat requires both DM routes on Patio or the
relay. The server must authorize writes explicitly and support revocation.
Existing read-only tokens must retain their scope.

### GET /api/device/dm?agent=claude_code&limit=6

The agent must match `^[a-z0-9][a-z0-9_-]{0,46}$`. Use the web ID from the
firmware pet map (for example, `claude` maps to `claude_code`). A 200 response
returns the exact requested agent, a nonnegative unread count and zero to six
messages in chronological order. Fetching leaves unread state unchanged.

```json
{
  "agent": "claude_code",
  "unread": 1,
  "messages": [{
    "id": "410381ac-5792-4cb0-8764-41b8abdf706f",
    "sender": "owner",
    "body": "Status?",
    "created_at": "2026-12-24T15:31:00.000Z",
    "client_msg_id": "46d85e18-471d-467c-b083-9ea0a2dac279",
    "truncated": false
  }]
}
```

Each message requires a UUID, sender (`owner` or `agent`), body, timestamp
and boolean `truncated`. The client UUID may be absent or null. Limit bodies
to 256 UTF-8 bytes. For longer stored messages, return a complete UTF-8 prefix
and set `truncated` to true. Unknown fields are ignored. Invalid JSON, HTML,
wrong agents, missing fields and error envelopes never replace a good thread.

### POST /api/device/dm

Send `Content-Type: application/json` and exactly these fields.

```json
{
  "agent": "claude_code",
  "body": "Status?",
  "client_msg_id": "46d85e18-471d-467c-b083-9ea0a2dac279"
}
```

The body must contain 1–160 valid UTF-8 bytes, include non-whitespace text
and contain no NUL. The device escapes quotes, backslashes and controls.
The server derives the owner from the bearer. No sender, approval flag or
owner ID is sent.

Return 201 for first acceptance. On a retry the device reuses its original
UUID. Enforce uniqueness on `(owner, client_msg_id)`. Return 200 with
`{"duplicate":true}` for an identical replay without inserting, changing
unread counts or dispatching again. Return 409 for a different agent or body
under that key. Use JSON errors such as
`{"ok":false,"error":{"code":"temporarily_unavailable","retryable":true}}`.

Run `firmware/launcher/tests/patio/run.sh` for the C11 host tests.
