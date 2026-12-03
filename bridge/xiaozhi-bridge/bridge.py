"""Lanzador del mcp_pipe.py oficial (78/mcp-calculator, sin modificar) con:
- endpoint leído de XIAOZHI_MCP_ENDPOINT (entorno, nunca argv),
- redacción del token en todo log/stderr,
- el proceso hijo (server.py) no hereda el endpoint."""
import asyncio, logging, os, re, signal, sys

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
