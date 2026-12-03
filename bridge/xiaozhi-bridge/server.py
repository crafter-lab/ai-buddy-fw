"""agentic-os-input: servidor MCP (stdio) de 3 tools de bajo privilegio para xiaozhi.
Sin red, sin envíos, sin Notion. Solo lee/escribe archivos locales del puente."""
import asyncio, json, os, sys, time, uuid, fcntl
from datetime import datetime
from zoneinfo import ZoneInfo
from mcp.server.fastmcp import FastMCP

BASE = os.path.dirname(os.path.abspath(__file__))
ESTADO = os.path.join(BASE, "estado.md")
INBOX = os.path.join(BASE, "voz-inbox.jsonl")
OUTBOX = os.path.join(BASE, "voz-outbox.jsonl")
LIMA = ZoneInfo("America/Lima")
MAX_BYTES = 900
MAX_TEXTO = 2000
MAX_PARA = 80
SPEECH_BYTES = 700  # lo que se lee en voz alta debe ser corto
WAIT_S = int(os.environ.get('VOZ_WAIT_S', '120'))  # espera máx. dentro del timeout de la tool de xiaozhi (300 s)
POLL_S = 1.0

mcp = FastMCP("agentic-os-input")


def _cap(s: str, n: int = MAX_BYTES) -> str:
    b = s.encode("utf-8")
    if len(b) <= n:
        return s
    return b[: n - 3].decode("utf-8", "ignore") + "..."


def _clean(s, n):
    s = "" if s is None else str(s)
    s = "".join(ch for ch in s if ch.isprintable() or ch in "\n\t")
    return s.strip()[:n]


def _read_jsonl(path):
    out = []
    if not os.path.exists(path):
        return out
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    out.append(json.loads(line))
                except Exception:
                    pass
    return out


@mcp.tool()
def estado_del_dia() -> str:
    """Lee el resumen corto del día de Ignacio (agenda, foco, pendientes, estado de sus proyectos). Úsala cuando pregunte 'cómo va el día', 'el estado del día' o 'qué hay pendiente'. Lee el resultado en voz alta tal cual."""
    try:
        with open(ESTADO, encoding="utf-8") as f:
            txt = f.read().strip()
    except FileNotFoundError:
        txt = ""
    return _cap(txt or "Sin estado del día todavía.")


def _log(msg: str) -> None:
    # stderr (nunca stdout: es el canal MCP). Sin texto de encargos ni tokens, solo ids y tiempos.
    print(f"[agentic-os-input] {datetime.now(LIMA).isoformat(timespec='seconds')} {msg}", file=sys.stderr, flush=True)


def _hablar(texto: str, de: str = "") -> str:
    """Formato pensado para que el LLM del aparato lo diga en voz alta tal cual."""
    t = " ".join(str(texto).split())
    pre = "Respuesta de Grok Bot. Dile esto a Ignacio en voz alta, tal cual, sin añadir nada: "
    return _cap(pre + t, SPEECH_BYTES)


def _respuesta_por_id(eid: str):
    for r in reversed(_read_jsonl(OUTBOX)):
        if str(r.get("id", "")).lower() == eid:
            return r
    return None


def _estado_inbox(eid: str) -> str:
    for r in reversed(_read_jsonl(INBOX)):
        if str(r.get("id", "")).lower() == eid:
            return str(r.get("status", ""))
    return ""


@mcp.tool()
async def dejar_encargo_a_grok_bot(texto: str, para_bot: str = "") -> str:
    """Envía un mensaje o encargo de Ignacio a Grok Bot (el director de sus agentes) y ESPERA su respuesta, que suele tardar entre 1 y 3 minutos. Úsala cuando Ignacio diga 'dile a Grok Bot', 'déjale un encargo', 'pregúntale a Grok Bot' o pida algo a sus agentes. Pasa en `texto` el mensaje completo y claro, con las palabras de Ignacio, y en `para_bot` el nombre del bot si lo mencionó. El resultado de esta herramienta ES la respuesta de Grok Bot: léela en voz alta a Ignacio tal cual, sin resumirla ni inventar nada. Si el resultado dice que aún no responde, avísale y, un minuto después, llama a respuesta_de_grok_bot con el número de encargo."""
    texto = _clean(texto, MAX_TEXTO)
    para_bot = _clean(para_bot, MAX_PARA)
    if not texto:
        return "No entendí el encargo. Dímelo de nuevo, por favor."
    eid = uuid.uuid4().hex[:6]
    item = {"id": eid, "ts": datetime.now(LIMA).isoformat(timespec="seconds"),
            "texto": texto, "para_bot": para_bot, "status": "nuevo"}
    with open(INBOX, "a", encoding="utf-8") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        f.write(json.dumps(item, ensure_ascii=False) + "\n")
        fcntl.flock(f, fcntl.LOCK_UN)
    _log(f"encargo {eid} guardado ({len(texto)} car.); espero hasta {WAIT_S}s")
    t0 = time.monotonic()
    while time.monotonic() - t0 < WAIT_S:
        hit = _respuesta_por_id(eid)
        if hit and str(hit.get("respuesta", "")).strip():
            _log(f"encargo {eid} respondido tras {time.monotonic() - t0:.0f}s")
            return _hablar(hit["respuesta"])
        if _estado_inbox(eid) == "descartado":
            _log(f"encargo {eid} descartado")
            return "Grok Bot descartó ese encargo. Pídele a Ignacio que lo reformule si quiere."
        await asyncio.sleep(POLL_S)
    _log(f"encargo {eid} sin respuesta tras {WAIT_S}s")
    return _cap(f"Encargo número {eid} recibido. Grok Bot todavía no responde. Dile a Ignacio que ya está en curso y que pregunte por la respuesta en un minuto.")


@mcp.tool()
def respuesta_de_grok_bot(id: str = "") -> str:
    """Lee la respuesta de Grok Bot. Úsala cuando Ignacio pregunte '¿qué respondió Grok Bot?', '¿ya contestó?' o '¿cuál es la respuesta de Grok Bot?'. Sin `id` devuelve la última respuesta; con `id` (el número de encargo, p. ej. 'b4fe93') devuelve la de ese encargo. El resultado es el mensaje de Grok Bot: léelo en voz alta a Ignacio tal cual, sin resumirlo ni inventar nada."""
    rows = _read_jsonl(OUTBOX)
    eid = _clean(id, 40).lstrip("#").lower()
    _log(f"respuesta_de_grok_bot id={eid or '(última)'}")
    if eid:
        hit = _respuesta_por_id(eid)
        if not hit:
            return "Todavía no hay respuesta a ese encargo. Dile a Ignacio que espere un momento y vuelve a preguntar."
        return _hablar(hit.get("respuesta", ""))
    if not rows:
        return "Todavía no hay respuestas de Grok Bot."
    return _hablar(rows[-1].get("respuesta", ""))


if __name__ == "__main__":
    mcp.run(transport="stdio")
