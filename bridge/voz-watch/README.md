# voz-watch — vigilante de encargos de voz del AI buddy (xiaozhi)

**Qué hace** (cada 2 min, en tmux `voz-watch`):
1. **Watchdog del puente**: si la sesión tmux `xiaozhi-bridge` no existe o su `run.sh` murió, la relanza igual que siempre (`tmux new-session -d -s xiaozhi-bridge /home/box/xiaozhi-bridge/run.sh`) y lo anota en el log. Si está sana, no la toca.
2. **check_voz.py**: lee `/home/box/xiaozhi-bridge/voz-inbox.jsonl` y saca los encargos sin responder (ni `status: respondido` ni id en `voz-outbox.jsonl`) y aún no avisados.
3. **notify.py**: solo si hay pendientes, POST `{pending:[{id,text,ts}]}` al webhook de la rutina con `Authorization: Bearer <key>`. Marca los ids en `state/notified-ids.json` solo tras HTTP 2xx (cada encargo avisa una sola vez). Sin secretos: anota `sin webhook` y no hace nada.

**Archivos**: `check_voz.py`, `notify.py`, `scheduler.sh`, `state/notified-ids.json`, `voz-watch.log`.
**Secretos**: `/home/box/.secrets/voz-watch.env` (chmod 600) con `VOZ_WEBHOOK_URL` y `VOZ_WEBHOOK_KEY`. Nunca se imprimen.

**Reiniciar**:
```
tmux kill-session -t voz-watch; tmux new-session -d -s voz-watch /home/box/voz-watch/scheduler.sh
```
**Probar a mano**: `python3 check_voz.py` (código 10 = hay pendientes).

**Tras reinicio del box**: no hay cron ni systemd (PID 1 = tini). Hay que relanzar a mano `voz-watch` (y este relanza `xiaozhi-bridge`) y `fleet-watch`.

**Mantenimiento**: lo mantiene **Remote Homelab**.
