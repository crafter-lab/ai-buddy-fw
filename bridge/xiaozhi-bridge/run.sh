#!/usr/bin/env bash
# Supervisor del puente xiaozhi: carga el endpoint desde el .env (sin imprimirlo) y relanza si se cae.
set -u
cd /home/box/xiaozhi-bridge
set -a; . /home/box/.secrets/xiaozhi.env; set +a
export PYTHONUNBUFFERED=1
LOG=/home/box/xiaozhi-bridge/bridge.log
while true; do
  echo "$(date -Iseconds) supervisor: arrancando bridge.py" >> "$LOG"
  ./.venv/bin/python bridge.py >> "$LOG" 2>&1
  echo "$(date -Iseconds) supervisor: bridge.py salió (código $?); relanzo en 10s" >> "$LOG"
  sleep 10
done
