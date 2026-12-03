# LAUNCHER-PLAN-v1: launcher ai-buddy con los agentes de Pana + 6 agentes de Ignacio

Fecha: 2026-12-02 09:20 (Lima). Autor: Grok Bot. Estado: PLAN (nada grabado; solo un spike de tamaños sin compilar).
Aparato: Waveshare ESP32-S3-Touch-AMOLED-1.75C (MAC b8:1f:3f:ca:ed:34), tabla Q, bootloader IDF 5.5.5 (32 MB),
xiaozhi 2.5.2 en ota_0 (otadata restaurado con R1 a las 08:36), launcher demo Brookesia en factory.

## 0. Hechos verificados hoy (base del plan)
- Paso 1, Paso 2 y R1 salieron bien: el bootloader 5.5.5 arranca factory (Brookesia, IDF 5.5.5) con otadata en blanco y ota_0 (xiaozhi, IDF 6.1) con otadata seq 1 VALID.
- Build C (spike de launcher mínimo, `work/launcher-175c-q-min`, no grabado): 2.611.616 B (0x27d9a0), 37 % libre en factory; Squareline quitado; app «Asistente» con `esp_ota_set_boot_partition(ota_0)` desde una tarea con stack interno.
- Puente de voz existente: `xiaozhi.me` MCP endpoint -> `/home/box/xiaozhi-bridge` (box de Grok Bot; `mcp_pipe.py` oficial + FastMCP `agentic-os-input` con `estado_del_dia`, `dejar_encargo_a_grok_bot`, `respuesta_de_grok_bot`). Hoy NO está corriendo (sesión tmux ausente; el box no tiene arranque automático). Regla: no editar `xiaozhi-bridge`; se extiende con un servidor nuevo al lado.

## 1. Roster
### 1.1 pana-companion (github.com/eriktaveras/pana-companion @811a695, MIT)
pana-companion NO tiene varios bots: tiene UN personaje, **Pana** (robot pixel art), que es la cara de UN agente, **Hermes Agent** (NousResearch), o de un LLM local. Lo que se replica es:
- Sprite: `tools/demo_avatar.py` (dibujado por código, MIT, 120x160 por cuadro, 278 cuadros en 16 estados).
- 16 estados con su rótulo en español (`tools/make_avatar.py`, `ROTULO`): idle «Listo», listening «Te escucho», thinking «Pensando», talking «Hablando», working «Trabajando», success «Hecho», wave «Hola», confused «Tengo una duda», reading «Leyendo», typing «Escribiendo», searching «Buscando», executing «Ejecutando», approval «¿Me autorizas?», error «Revisar error», reconnecting «Conectando», sleeping «Descansando».
- Fuentes: Hanken Grotesk y JetBrains Mono (OFL 1.1). Protocolo cuerpo<->cerebro: WebSocket propio (`protocol/PROTOCOL.md`, FastAPI :8770), STT whisper.cpp, TTS Piper, Hermes API server :8642.
- Instalación local de Ignacio: no hay checkout de pana-companion en el Mac (solo mi clon de lectura en `~/build/ai-buddy-fw/research/pana-companion`). Hermes SÍ está instalado (`~/.hermes`, gateway con WhatsApp y Beeper activos; plugins `herdr-agent-state`, `homeassistant`, `orca-status`; sin el plugin `companion`; sin `api_server` configurado; :8642 no escucha).
- Licencia: MIT (código y sprite de Pana), OFL 1.1 (fuentes). Reutilizable con aviso de copyright en THIRD_PARTY.

### 1.2 Tabla de agentes del launcher
| # | Agente (etiqueta) | Qué es en el setup de Ignacio | Sprite | Puente propuesto | Factibilidad |
|---|---|---|---|---|---|
| 0 | Asistente | xiaozhi 2.5.2 en ota_0 (voz, xiaozhi.me) | ícono propio 16x16 | es el propio xiaozhi | Listo (Build C) |
| 1 | Pana (Hermes) | personaje de pana-companion; agente = Hermes en el Mac | sprite real de Pana (MIT), 16 estados | herramienta MCP `hablar_con_agente("pana")` -> `hermes -z "<texto>"` (CLI local, sin red entrante) | Factible ahora en el Mac (CLI); falta que el Mac esté despierto |
| 2 | Grok Bot | este bot (nube); ya tiene puente: `dejar_encargo_a_grok_bot` | ícono pixel (robot) | ya existe (inbox/outbox JSONL en el box) | Factible ahora; falta relanzar `xiaozhi-bridge` |
| 3 | Cue | app Manus (`ai.manus.agents` 1.1.13) | ícono pixel nuevo | API de Manus (tareas) con clave de Ignacio | Necesita clave/cuenta |
| 4 | Instinct | agente que se habla por WhatsApp vía Hermes/Beeper en el Mac | ícono pixel nuevo | `hermes send -t whatsapp:<chat>` o Beeper Desktop API local (:23373, token) | Técnicamente factible, pero ENVÍA mensajes: necesita OK de Ignacio por diseño y el id del chat |
| 5 | OpenBot | OpenBot 0.81.3 (Mac) / 0.76.1 (Linux de Maritime, bajo demanda) | ícono pixel nuevo | API/dashboard de OpenBot | Desconocido (sin endpoint local visible; requiere token) |
| 6 | Orca | Orca 1.4.285 (Stably) en el Mac, CLI `orca` | ícono pixel (orca) | `orca orchestration send --to orca_session_id:<id>` desde el puente en el Mac | Factible ahora en el Mac (CLI local) |
| 7 | T3 Code | T3 Code 0.1.13 (`t3`), servidor HTTP/WebSocket en loopback | ícono pixel (terminal) | servidor `t3` en 127.0.0.1 (no `--lan`, no `t3 up`) + su API WS | Factible en local; protocolo por confirmar |

Nota: Musa y Levy (de Build C) salen del roster; quedan en el código como plantilla si Ignacio los quiere de vuelta.

## 2. Arquitectura
```
[Aparato] --voz--> xiaozhi (ota_0) --MQTT/WSS--> xiaozhi.me (LLM + STT/TTS)
                                                   | llama herramientas MCP
                                                   v
             wss://api.xiaozhi.me/mcp/?token=...  (conexión SALIENTE desde el host del puente)
                                                   |
     +---------------------------+------------------+---------------------------+
     | Box de Grok Bot (24/7)    |                  | Mac de Ignacio (duerme)   |
     | xiaozhi-bridge (existente)|                  | ai-buddy-router (nuevo)   |
     |  agentic-os-input:        |                  |  hablar_con_agente(agente, texto)
     |  estado_del_dia, encargos |                  |   pana -> hermes -z       |
     |  para Grok Bot            |                  |   orca -> orca orch. send |
     +---------------------------+                  |   t3   -> t3 loopback     |
                                                    |   instinct -> borrador, NO envía sin OK
                                                    |   cue/openbot -> pendiente de clave
                                                    +---------------------------+
```
- Un endpoint MCP de xiaozhi.me admite varios clientes por agente de consola (a verificar; si no, el router del Mac se agrega como segundo servidor detrás del mismo `mcp_pipe` con config de varios servidores).
- Selección de agente en el aparato: el launcher guarda `agent=<id>` en `nvs_ext` (ver 5) y xiaozhi la expone como herramienta MCP de dispositivo `self.ai_buddy.agente_seleccionado` y en el saludo; el prompt del rol en xiaozhi.me dice «si hay agente seleccionado, enruta cada petición con hablar_con_agente(agente, texto)».
- Alternativa B (más adelante): servidor xiaozhi propio (`xiaozhi-esp32-server`) en LAN, cambiando la URL de OTA. Control total del enrutado, pero más piezas. No para v1.

## 3. Fases y criterios de aceptación
| Fase | Qué | Aceptación | Rollback |
|---|---|---|---|
| F0 | Plan + consejo (este doc -> v2) | v2 con objeciones resueltas y OK de Ignacio | n/a |
| F1 | Launcher v1 (compilar, no grabar): 8 apps (Asistente + 7 agentes), sprite real de Pana, fuente con tildes, «Hablar» -> nvs_ext + ota_0 | build < 3,8 MB, sin warnings; renders; revisión de diff | borrar el árbol `work/launcher-175c-q-min` (nada grabado) |
| F2 | Grabar launcher v1 en factory (OK aparte) | verify-flash; con otadata en blanco arranca factory; las 8 apps abren; «Hablar» vuelve a xiaozhi y xiaozhi conecta | re-grabar `factory-launcher-brookesia-175c.bin` (Build B) en 0x410000, o R1 para volver a xiaozhi |
| F3 | Parche xiaozhi: leer `nvs_ext/ai_buddy/agent`, herramienta MCP de dispositivo, `RebootToFactory` (voz + pulsación larga BOOT), guarda OTA de una sola ranura | build A' < 0x3f0000; xiaozhi arranca, conecta, anuncia el agente; «volver al launcher» funciona | re-grabar `ota0-...-v2.5.2` original desde el respaldo (slice ota_0) + R1 |
| F4 | Router MCP en el Mac (`~/build/ai-buddy-router`, venv local, conexión saliente) con pana/orca/t3 | herramienta visible en la consola de xiaozhi.me; una petición por voz llega a Orca y vuelve | parar el proceso; nada persistente |
| F5 | Instinct/Cue/OpenBot | cada uno con su clave/OK; Instinct solo borrador hasta OK por mensaje | quitar la herramienta |

## 4. Riesgos
1. Ciclos de escritura de otadata: cada «Hablar» escribe otadata (2 sectores). Bajo uso: aceptable; documentar.
2. `APP_ROLLBACK_ENABLE=y` en el launcher: `esp_ota_set_boot_partition(ota_0)` deja ota_0 en NEW; si xiaozhi reinicia antes de `MarkCurrentVersionValid` (sin Wi-Fi/servidor), el bootloader vuelve a factory. Comportamiento deseado (escape seguro), pero puede confundir.
3. Mac dormido: el router no responde -> el LLM debe decir «el Mac está dormido».
4. Prompt injection por voz: cualquiera cerca puede dictar; ningún agente envía, publica o compra sin OK humano; Instinct (WhatsApp) solo borradores.
5. Tamaño: sprites a todo color crecen rápido (los 278 cuadros de Pana ocupan 9,3 MB en RGB565A8): v1 lleva un cuadro por estado.
6. RAM: Brookesia + LVGL en PSRAM; los sprites son const en flash (mmap), no copian a RAM.
7. Táctil CST9217 colgado (problema conocido de pana): requiere corte de corriente total.
8. Token del endpoint MCP: secreto; vive solo en `/home/box/.secrets/xiaozhi.env` (box) y, si se usa el Mac, en un archivo 600 bajo `~/build`.

## 5. Particiones y presupuesto
Tabla Q sin cambios (nvs 0x9000/16K · otadata 0xd000 · phy 0xf000 · nvs_ext 0x10000/64K · ota_0 0x20000/0x3f0000 · factory 0x410000/0x3f0000 · assets 0x800000/8M · storage 0x1000000/16M).
| Pieza | Bytes (estimado) |
|---|---|
| Base Brookesia sin íconos de Build C | ~2.410.000 |
| Pana 16 estados, 1 cuadro, recorte 95x118 RGB565A8 | 538.080 |
| 7 íconos 112x112 RGB565A8 (Asistente + 6) | 263.424 |
| 4 tamaños de Hanken Grotesk con tildes (14/16/22/30, bpp4) | ~60.000 |
| Código apps | ~25.000 |
| **Total** | **~3,30 MB (0x34xxxx)**, margen ~0,8 MB hasta 0x3f0000; por debajo del umbral Q2 de 3,8 MB |
Animación completa de Pana -> fuera de la app: `storage` (>16 MB, solo lectura con `esp_partition_read` a PSRAM, no mmap) en una fase posterior.

## 6. Cambio de arranque y selección de agente
- Launcher -> xiaozhi: tarea con stack en RAM interna (el stack de LVGL está en PSRAM y no puede operar la flash), `esp_ota_get_partition_description(ota_0)` -> `esp_ota_set_boot_partition(ota_0)` (verifica la imagen antes de tocar otadata) -> `esp_restart()`. Error = mensaje en pantalla, sin reinicio.
- «Hablar» en un agente: antes de lo anterior, `nvs_flash_init_partition("nvs_ext")` + `nvs_open_from_partition("nvs_ext","ai_buddy",RW)` + `nvs_set_str("agent", id)` + `nvs_set_u32("agent_ts", uptime)` + `nvs_commit`. Si `nvs_flash_init_partition` devuelve NO_FREE_PAGES/NEW_VERSION_FOUND, se permite `nvs_flash_erase_partition("nvs_ext")` (SOLO nvs_ext). Nunca se llama a `nvs_flash_erase()` ni se toca "nvs".
- xiaozhi -> launcher: `esp_ota_set_boot_partition(factory)` borra otadata; disparo por voz (MCP de dispositivo `self.system.return_to_launcher`) o pulsación larga de BOOT.
- El agente seleccionado se borra (o se marca `consumed`) al volver al launcher, para que «Asistente» a secas sea xiaozhi normal.

## 7. Fuente
Hanken Grotesk (OFL 1.1, la misma de pana) convertida con `lv_font_conv` 1.5.3 (en Docker `node:22-alpine`, sin instalación global) a 14/16/22/30 px, bpp 4, rango ASCII + á é í ó ú Á É Í Ó Ú ñ Ñ ü Ü ¿ ¡ · … Ya generadas en `components/ai_buddy_apps/fonts/`. Los textos del sistema Brookesia que no controlamos siguen en Montserrat.

## 8. Claves y cuentas
- xiaozhi.me: token del endpoint MCP (ya existe en el box para `xiaozhi-bridge`); el router del Mac necesitaría el mismo token u otro endpoint -> decisión de Ignacio.
- Cue/Manus: clave API de Manus.
- OpenBot: token de su API/dashboard.
- Instinct: id del chat de WhatsApp en Beeper/Hermes y una regla de envío (por defecto: no envía).
- Hermes: ninguna nueva (CLI local); opcional activar `api_server`.
- T3 Code y Orca: ninguna (CLI local, loopback).

## 9. Rollback por fase (resumen)
F1 nada que deshacer · F2 re-grabar Build B en factory o R1 · F3 re-grabar ota_0 original (slice `ota0-0x20000.bin` del respaldo) + R1 · F4/F5 parar procesos y quitar herramientas. Respaldo completo de 32 MB intacto (sha f41c8a55…).

## 10. Decisiones abiertas para Ignacio
1. Roster final (¿8 apps: Asistente, Pana, Grok Bot, Cue, Instinct, OpenBot, Orca, T3 Code?).
2. ¿Dónde corre el router: Mac (acceso a CLIs, pero duerme) o box (24/7, sin acceso a las apps del Mac)? Propuesta: router en el Mac + `xiaozhi-bridge` en el box.
3. ¿Se relanza `xiaozhi-bridge` en el box?
4. Claves de Cue y OpenBot; regla para Instinct (¿solo borrador?).
5. OK de F2 (grabar factory) cuando F1 esté listo.
