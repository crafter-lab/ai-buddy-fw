# Voice bridge (xiaozhi.me <-> Grok Bot)

Lets the device's voice assistant leave errands for the agent fleet. It runs on the Grok Bot box, not on the ESP32.

```
 device (xiaozhi 2.5.2) --voice--> xiaozhi.me --MCP over wss--> bridge.py (outbound only)
                                                                 \-> server.py (FastMCP, stdio, "agentic-os-input", 3 low-privilege tools)
 server.py <-> voz-inbox.jsonl / voz-outbox.jsonl  <-> Grok Bot (reads errands, writes replies)
 voz-watch: check_voz.py + notify.py + scheduler.sh  -> webhook to a routine when errands are pending
```

Sources in `bridge/`:
- `xiaozhi-bridge/bridge.py`: wrapper around the official `mcp_pipe.py` (unmodified, from 78/mcp-calculator). Redacts the token in every log line and strips the endpoint from the child process env.
- `xiaozhi-bridge/server.py`: the MCP tools. No network, no sending, no Notion; replies capped at 900 bytes.
- `xiaozhi-bridge/run.sh`: supervisor, restarts `bridge.py` 10 s after a crash.
- `voz-watch/`: polls the inbox and notifies a webhook.

Secrets (**not in the repo**): `/home/box/.secrets/xiaozhi.env` (`XIAOZHI_MCP_ENDPOINT`, contains the token) and `/home/box/.secrets/voz-watch.env` (`VOZ_WEBHOOK_URL`, `VOZ_WEBHOOK_KEY`). Create them with `chmod 600`.
If the token leaks: rotate it in the xiaozhi.me console, update the `.env`, restart the tmux session.

Security notes: errands spoken at the device are untrusted (anyone nearby can dictate); they never count as the owner's approval.
Also excluded: `.venv`, `bridge.log`, `voz-inbox/outbox.jsonl` (voice transcripts), `*.bak`.

Deploy: `cd bridge/xiaozhi-bridge && python3 -m venv .venv && .venv/bin/pip install -r requirements.lock.txt && ./run.sh`.
