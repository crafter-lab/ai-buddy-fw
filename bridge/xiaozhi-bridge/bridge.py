"""Lanzador del mcp_pipe.py oficial (78/mcp-calculator, sin modificar) con:
- endpoint leído de XIAOZHI_MCP_ENDPOINT (entorno, nunca argv),
- redacción del token en todo log/stderr,
- el proceso hijo (server.py) no hereda el endpoint,
- reconexión con backoff corto (2026-12-04): tope XIAOZHI_MAX_BACKOFF (30..60 s, por defecto 45), jitter, y el
  backoff vuelve a 1 s tras una conexión que duró >= 60 s (el original crecía hasta 600 s y nunca se reiniciaba),
- keepalive más tolerante (ping cada 20 s, espera 40 s) para cortar menos por "keepalive ping timeout"."""
import asyncio, functools, logging, os, random, re, signal, sys, time

BASE = os.path.dirname(os.path.abspath(__file__))
os.chdir(BASE)
ENDPOINT = os.environ.pop("XIAOZHI_MCP_ENDPOINT", "") or os.environ.pop("MCP_ENDPOINT", "")
TOKEN = ENDPOINT.split("token=", 1)[1] if "token=" in ENDPOINT else ""
_RX = re.compile(r"(token=)[^&\s'\"]+")


def redact(s: str) -> str:
    if not isinstance(s, str):
        s = str(s)
    if TOKEN:
        s = s.replace(TOKEN, "***")
    if ENDPOINT:
        s = s.replace(ENDPOINT, "wss://api.xiaozhi.me/mcp/?token=***")
    s = _RX.sub(r"\1***", s)
    return re.sub(r"eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}", "***", s)


class _RedactStream:
    def __init__(self, s): self._s = s
    def write(self, d): return self._s.write(redact(d))
    def flush(self): return self._s.flush()
    def __getattr__(self, n): return getattr(self._s, n)


sys.stdout = _RedactStream(sys.stdout)
sys.stderr = _RedactStream(sys.stderr)

import mcp_pipe  # noqa: E402  (configura logging al importar)


class _RedactFilter(logging.Filter):
    def filter(self, record):
        record.msg = redact(record.getMessage())
        record.args = ()
        return True


for h in logging.getLogger().handlers:
    h.addFilter(_RedactFilter())
    if hasattr(h, "stream"):
        h.stream = sys.stderr

_orig_build = mcp_pipe.build_server_command


def _build(target=None):
    cmd, env = _orig_build(target)
    env = {k: v for k, v in env.items() if k not in ("MCP_ENDPOINT", "XIAOZHI_MCP_ENDPOINT")}
    return cmd, env


mcp_pipe.build_server_command = _build

# ---- reconexión corta (mcp_pipe.py sigue sin modificar: se reemplaza su bucle aquí)
MAX_BACKOFF = min(60.0, max(30.0, float(os.environ.get("XIAOZHI_MAX_BACKOFF", "45") or 45)))
STABLE_S = 60.0


class _WsShim:
    """mcp_pipe usa websockets.connect(uri); aquí se le pasan pings más tolerantes."""
    def __init__(self, mod):
        self._m = mod
        self.connect = functools.partial(mod.connect, ping_interval=20, ping_timeout=40)
    def __getattr__(self, n):
        return getattr(self._m, n)


mcp_pipe.websockets = _WsShim(mcp_pipe.websockets)


def next_backoff(prev: float) -> float:
    return min(max(1.0, prev * 2), MAX_BACKOFF)


async def connect_with_retry(uri, target):
    attempt, backoff = 0, 1.0
    while True:
        if attempt > 0:
            wait = min(MAX_BACKOFF, backoff * random.uniform(0.8, 1.2))
            mcp_pipe.logger.info(f"[{target}] Waiting {wait:.1f}s before reconnection attempt {attempt} (cap {MAX_BACKOFF:.0f}s)...")
            await asyncio.sleep(wait)
        t0 = time.monotonic()
        try:
            await mcp_pipe.connect_to_server(uri, target)
        except Exception as e:
            mcp_pipe.logger.warning(f"[{target}] Connection closed (attempt {attempt + 1}): {e}")
        lived = time.monotonic() - t0
        if lived >= STABLE_S:          # estuvo conectado un rato: empezar de nuevo desde 1 s
            attempt, backoff = 1, 1.0
        else:
            attempt += 1
            backoff = next_backoff(backoff) if attempt > 1 else 1.0


mcp_pipe.connect_with_retry = connect_with_retry

if __name__ == "__main__":
    if not ENDPOINT:
        mcp_pipe.logger.error("Falta XIAOZHI_MCP_ENDPOINT en el entorno")
        sys.exit(1)
    signal.signal(signal.SIGINT, mcp_pipe.signal_handler)
    signal.signal(signal.SIGTERM, mcp_pipe.signal_handler)
    try:
        asyncio.run(mcp_pipe.connect_with_retry(ENDPOINT, os.path.join(BASE, "server.py")))
    except Exception as e:
        mcp_pipe.logger.error(f"Program execution error: {e}")
        sys.exit(1)
