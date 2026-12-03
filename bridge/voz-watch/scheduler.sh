#!/usr/bin/env bash
# Bucle cada 20 s: watchdog del puente xiaozhi + check_voz.py | notify.py (solo si hay pendientes).
set -u
cd /home/box/voz-watch
export TZ=America/Lima PYTHONUNBUFFERED=1
LOG=/home/box/voz-watch/voz-watch.log
mkdir -p state
echo "$(date -Iseconds) scheduler: arrancando" >> "$LOG"
while true; do
  # Watchdog: misma forma de arranque que hoy (tmux new-session -d -s xiaozhi-bridge run.sh)
  if ! tmux has-session -t xiaozhi-bridge 2>/dev/null; then
    tmux new-session -d -s xiaozhi-bridge /home/box/xiaozhi-bridge/run.sh
    echo "$(date -Iseconds) watchdog: sesión xiaozhi-bridge no existía; relanzada" >> "$LOG"
  elif ! pgrep -f '/home/box/xiaozhi-bridge/run.sh' >/dev/null; then
    tmux kill-session -t xiaozhi-bridge 2>/dev/null
    tmux new-session -d -s xiaozhi-bridge /home/box/xiaozhi-bridge/run.sh
    echo "$(date -Iseconds) watchdog: run.sh muerto; sesión relanzada" >> "$LOG"
  fi
  out=$(python3 check_voz.py 2>>"$LOG"); rc=$?
  if [ "$rc" = 10 ]; then
    echo "$(date -Iseconds) check: $out" >> "$LOG"
    printf '%s' "$out" | python3 notify.py >> "$LOG" 2>&1
  fi
  sleep 20
done
