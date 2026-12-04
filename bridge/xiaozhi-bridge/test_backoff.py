"""Prueba del backoff corto del puente (sin red, sin token): simula caídas con connect_to_server falso."""
import asyncio, importlib.util, os, sys
os.environ.pop("XIAOZHI_MCP_ENDPOINT", None); os.environ.pop("MCP_ENDPOINT", None)
spec = importlib.util.spec_from_file_location("bridge", os.path.join(os.path.dirname(os.path.abspath(__file__)), "bridge.py"))
b = importlib.util.module_from_spec(spec); spec.loader.exec_module(b)
import mcp_pipe, time

waits, calls, clock = [], [0], [0.0]
script = ["fail"] * 8 + ["live90", "fail", "fail", "live90", "fail"]   # live90: conexión que dura 90 s antes de caer
class Stop(BaseException): pass
async def fake_connect(uri, target):
    i = calls[0]; calls[0] += 1
    if i >= len(script): raise Stop()
    if script[i] == "live90": clock[0] += 90
    raise RuntimeError("keepalive ping timeout (simulado)")
async def fake_sleep(s): waits.append(round(s, 1)); clock[0] += s
mcp_pipe.connect_to_server = fake_connect
b.asyncio.sleep = fake_sleep
b.time.monotonic = lambda: clock[0]
try: asyncio.run(b.connect_with_retry("wss://x/?token=NOPE", "t"))
except Stop: pass
print("cap:", b.MAX_BACKOFF, "esperas:", waits)
assert max(waits) <= b.MAX_BACKOFF and 30 <= b.MAX_BACKOFF <= 60, "tope fuera de 30..60"
assert max(waits) < 60
assert waits[0] <= 1.3 * 1 and waits[1] < 3, "arranque rápido"
# tras un enlace estable (live90) el backoff vuelve a ~1 s
i = 8  # espera previa a la conexión estable = waits[8]? la que sigue a live90 es waits[9]
print("tras live90:", waits[8], waits[11])
assert waits[8] <= 1.3 and waits[11] <= 1.3, "no reinició el backoff tras conexión estable"
print("OK backoff corto")
