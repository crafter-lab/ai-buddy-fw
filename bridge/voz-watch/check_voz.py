#!/usr/bin/env python3
"""Lista encargos de voz sin responder y aún no avisados. Salida JSON {pending:[{id,text,ts}]}. Código 10 si hay pendientes."""
import json, os, sys
BR = '/home/box/xiaozhi-bridge'
STATE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'state', 'notified-ids.json')
def rows(p):
    out = []
    if os.path.exists(p):
        for l in open(p, encoding='utf-8'):
            l = l.strip()
            if l:
                try: out.append(json.loads(l))
                except Exception: pass
    return out
def main():
    answered = {str(r.get('id')) for r in rows(f'{BR}/voz-outbox.jsonl')}
    notified = set(json.load(open(STATE))) if os.path.exists(STATE) else set()
    pend = [{'id': str(r.get('id')), 'text': r.get('texto', ''), 'ts': r.get('ts', '')}
            for r in rows(f'{BR}/voz-inbox.jsonl')
            if r.get('status') != 'respondido' and str(r.get('id')) not in answered and str(r.get('id')) not in notified]
    print(json.dumps({'pending': pend}, ensure_ascii=False))
    return 10 if pend else 0
if __name__ == '__main__': sys.exit(main())
