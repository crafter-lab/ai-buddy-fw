#!/usr/bin/env python3
"""Lee JSON de check_voz.py por stdin y hace POST al webhook. Nunca imprime URL ni clave. Marca avisados solo tras 2xx."""
import json, os, sys, datetime, urllib.request
from zoneinfo import ZoneInfo
ENV = '/home/box/.secrets/voz-watch.env'
STATE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'state', 'notified-ids.json')
def log(m): print(f"{datetime.datetime.now(ZoneInfo('America/Lima')).isoformat(timespec='seconds')} notify: {m}")
def main():
    try: data = json.load(sys.stdin)
    except Exception: log('entrada inválida'); return 0
    pend = data.get('pending') or []
    if not pend: return 0
    env = {}
    if os.path.exists(ENV):
        for line in open(ENV):
            line = line.strip()
            if line and not line.startswith('#') and '=' in line:
                k, v = line.split('=', 1); env[k.strip()] = v.strip().strip('"\'')
    url, key = env.get('VOZ_WEBHOOK_URL'), env.get('VOZ_WEBHOOK_KEY')
    if not url or not key: log(f'sin webhook ({len(pend)} pendiente/s sin avisar)'); return 0
    req = urllib.request.Request(url, data=json.dumps({'pending': pend}, ensure_ascii=False).encode(), method='POST',
                                 headers={'Content-Type': 'application/json', 'Authorization': 'Bearer ' + key})
    try:
        with urllib.request.urlopen(req, timeout=30) as r: st = r.status
    except Exception as e:
        log(f'webhook falló: {type(e).__name__} {getattr(e, "code", "")}'); return 1
    log(f'webhook HTTP {st}')
    if 200 <= st < 300:
        ids = set(json.load(open(STATE))) if os.path.exists(STATE) else set()
        ids |= {p['id'] for p in pend}
        tmp = STATE + '.tmp'; json.dump(sorted(ids), open(tmp, 'w')); os.replace(tmp, STATE)
        log(f'marcados avisados: {", ".join(p["id"] for p in pend)}')
    return 0
if __name__ == '__main__': sys.exit(main())
