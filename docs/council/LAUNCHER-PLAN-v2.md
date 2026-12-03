# LAUNCHER-PLAN-v2: launcher ai-buddy (Pana + 6 agentes) con las objeciones de COUNCIL-L1 resueltas

Fecha: 2026-12-02 09:40 (Lima). Base: LAUNCHER-PLAN-v1.md + LAUNCHER-PLAN-v1-REPLY.md (Orca Antigravity, Gemini 4 Neon High, O1-O12).
Estado: F1 lista para probar. Nada grabado en el aparato desde R1 (08:36).

## 1. Disposición de COUNCIL-L1
| ID | Sev | Objeción | Disposición | Dónde |
|---|---|---|---|---|
| O1 | B | Uso tras liberar / reintento bloqueado en Asistente | **Aceptada.** La tarea de flash ya no toca LVGL; cada pantalla tiene un `lv_timer` de sondeo creado en `run()` (Brookesia lo borra al cerrar, `enable_recycle_resource=1`); `s_busy` se libera al fallar, así que se puede reintentar. | `ai_buddy_apps.cpp` 0.2.0 |
| O2 | B | Lock de LVGL desde la tarea + stack no garantizado en RAM interna | **Aceptada (variante).** Sin `lv_async_call` ni `LvLockGuard` fuera del hilo de LVGL; tarea `xTaskCreateStatic` con stack estático en `.bss` (DRAM interna). `SPIRAM_MALLOC_RESERVE_INTERNAL` se queda en 4096 (la tarea ya no reserva memoria); se vigila el heap interno en la prueba serie. | idem |
| O3 | B | `AddUserOnlyTool` no lo ve el LLM de voz | **Aceptada.** v1 de xiaozhi: el retorno es la pulsación larga de BOOT. La herramienta de voz `self.system.return_to_launcher` pasa a `AddTool` solo en una fase posterior, tras decisión de Ignacio. | parche xiaozhi (F3) |
| O4 | B | Pulsación larga ~1,5 s, solo en Idle; `vTaskDelay` dentro de `Schedule` | **Aceptada.** `boot_button_(BOOT_BUTTON_GPIO, false, 3000)`; se permite en Idle, WifiConfiguring, Starting, Connecting y Activating; el reinicio va directo, sin bloquear el bucle. | F3 |
| O5 | B | `APP_ROLLBACK_ENABLE=y`: ota_0 queda NEW -> PENDING_VERIFY; xiaozhi solo se marca válido tras `CheckVersion()` con red; si reinicia antes, el bootloader marca ABORTED y vuelve a factory. `RebootToFactory` hacía una escritura de más. | **Aceptada.** (a) Para la prueba F2 se ACEPTA y se documenta el rebote a factory como red de seguridad (xiaozhi sin Wi-Fi vuelve al launcher en el siguiente arranque). (b) En F3, xiaozhi llama a `MarkCurrentVersionValid()` justo tras iniciar pantalla y audio, antes de la red. (c) Se quita `esp_ota_mark_app_valid_cancel_rollback()` de `RebootToFactory`. (d) La guarda de una sola ranura OTA va también en `Ota::CheckVersion()`. (e) Desgaste: ~3 borrados de sector de otadata por ida y vuelta; con ~100k ciclos da ~33k idas y vueltas: aceptable. | F2 (prueba) y F3 |
| O6 | B | Varios clientes en un mismo endpoint MCP no verificado; copiar el token al Mac | **Aceptada.** Un solo cliente xiaozhi.me: `xiaozhi-bridge` en el box. El Mac NO recibe el token; en F4 el Mac se conecta hacia afuera al box (túnel autenticado) y el box responde «tu Mac está dormida» en ≤2 s. | F4 |
| O7 | B | Inyección por voz: `hermes -z` con WhatsApp/Beeper activos, Orca con acceso total, T3 sin autenticación, llamadas síncronas lentas | **Aceptada.** `hablar_con_agente` asíncrono (encargo + `respuesta_agente`), como `dejar_encargo_a_grok_bot`. Pana/Hermes con perfil restringido (sin envíos ni shell); Orca: UNA sesión en lista blanca, de solo cola; Instinct: solo borradores en una cola local, sin credenciales de envío; T3 Code: después, tras verificar su protocolo de loopback. Límite de longitud, de frecuencia y log redactado. | F4/F5 |
| O8 | M | Falta `close()`, escala 1,375x, animación infinita | **Aceptada.** `close()` anula los punteros; escala entera 1x; sin animación continua (el estado cambia al tocar). | 0.2.0 |
| O9 | M | Fuentes y `nvs_flash` fuera del CMake; `SPIRAM_RODATA=y` copia los const a PSRAM | **Aceptada.** CMake incluye `fonts/*.c` y `nvs_flash`. Corrección del v1: con `SPIRAM_RODATA=y` (heredado de Brookesia) los ~3,0 MB de rodata SÍ se copian a PSRAM (8 MB); se mide la PSRAM libre en la prueba F2 y, si aprieta, se evalúa `SPIRAM_RODATA=n`. | 0.2.0 |
| O10 | M | `agent_ts = uptime` sin sentido; xiaozhi borra "nvs" si falla | **Aceptada.** `nvs_ext/ai_buddy`: `agent` (str), `agent_seq` (u32, +1 en cada «Hablar»), `agent_pending` (u8: 1 desde un agente, 0 desde Asistente; xiaozhi lo pone a 0 al consumirlo). Se escribe en la tarea de flash ANTES de `esp_ota_set_boot_partition`. `CONFIG_NVS_ENCRYPTION` está apagado en las dos builds (verificado). El launcher solo puede borrar `nvs_ext`, nunca "nvs". | 0.2.0 |
| O11 | M | RGB565A8 desperdicia flash frente a I8 | **Aceptada en Pana**: 48 colores exactos, I8 con paleta compartida: 16 estados = 195.744 B (antes 538 KB). Los íconos del launcher siguen en ARGB8888 porque Brookesia puede escalarlos (I8 no admite transformaciones). | 0.2.0 |
| O12 | M/S | Faltan avisos de licencia; 3 agentes sin backend | **Licencias: aceptada** (`components/ai_buddy_apps/THIRD_PARTY.md` con el MIT completo de pana-companion y la OFL de Hanken Grotesk). **Recorte del roster: rechazada para 0.2.0**, porque Ignacio pidió explícitamente esos 6; Cue, Instinct y OpenBot quedan como accesos marcados «Demo: estados sin conexión» hasta tener clave y OK. Ignacio puede decidir quitarlos. | 0.2.0 |

## 2. Roster 0.2.0 (8 apps)
Asistente (xiaozhi), Pana (Hermes; sprite real con 16 estados), Grok Bot, Cue (Manus), Instinct (WhatsApp vía Hermes), OpenBot, Orca, T3 Code. Cada agente: anillo de color, avatar, nombre, rol, estado (los 16 rótulos de pana-companion; tocar el avatar los recorre) y botón «Hablar».

## 3. Arquitectura (corregida)
```
Aparato (xiaozhi) -> xiaozhi.me -> endpoint MCP -> UN cliente: xiaozhi-bridge en el box (24/7)
                                                    |  agentic-os-input (encargos para Grok Bot)  [ya existe]
                                                    |  ai-buddy-router (nuevo, async): hablar_con_agente / respuesta_agente
                                                    +-- túnel saliente desde el Mac (F4) -> Pana restringido, Orca (1 sesión), T3 (después)
                                                    +-- Instinct: solo cola de borradores; Cue/OpenBot: cuando haya clave
```
El agente elegido llega a xiaozhi por `nvs_ext/ai_buddy` (F3: xiaozhi lo lee y lo pasa al router como contexto `agente`).

## 4. Fases y aceptación
| Fase | Qué | Aceptación | Rollback |
|---|---|---|---|
| F1 ✅ | Build 0.2.0 (`dist/factory-launcher-ai-buddy-0.2.0-q.bin`, 3.082.896 B, sha e9d27af2…) | compila sin warnings; 25 % libre; sin Squareline | n/a (no grabado) |
| F2 | Grabar SOLO 0x410000 (factory), verify, vaciar otadata (como Paso 2) y probar | arranca «Defaulting to factory image», 8 íconos, Pana cambia de estado, «Hablar» -> log `agent='orca' -> ota_0` y arranca xiaozhi con Wi-Fi; sin panic en 2 min; heap interno y PSRAM libres registrados | (a) volver a xiaozhi: R1 (otadata del respaldo); (b) launcher anterior: re-grabar `factory-launcher-brookesia-175c.bin` en 0x410000 |
| F3 | Parche xiaozhi (O3/O4/O5/O10) | build < 0x3f0000; BOOT 3 s vuelve al launcher en cualquier estado; MarkValid temprano; lee y limpia `agent_pending` | re-grabar ota_0 original (slice del respaldo) + R1 |
| F4 | Router async en el box + túnel del Mac | herramienta visible en la consola; un encargo por voz a Orca (sesión en lista blanca) vuelve; Mac dormido -> «está dormida» en ≤2 s | parar el proceso; quitar la herramienta |
| F5 | Cue / OpenBot / Instinct | clave y OK de cada uno; Instinct sigue en borradores | quitar la herramienta |

## 5. Particiones y tamaño
Tabla Q sin cambios. factory 0.2.0 = 3.082.896 B (0x2f0a90) de 0x3f0000 (25 % libre); umbral Q2 (3,8 MB) lejos. nvs (0x9000) intacto; solo `nvs_ext` (0x10000, hoy en blanco).

## 6. Riesgos que quedan
- Rebote a factory si xiaozhi no valida (O5a): esperado en F2 sin red; se documenta.
- PSRAM: rodata copiada (O9); se mide en F2.
- I8 de Pana: el decodificador de LVGL 9.5 lo admite; si un estado no se dibuja, se ve en F2 (el resto de la app sigue).
- Textos del sistema Brookesia que no controlamos siguen en Montserrat (sin tildes).

## 7. Claves y cuentas
xiaozhi.me: un solo token, ya en el box. Cue: clave de Manus. OpenBot: token. Instinct: id del chat y una regla (por defecto solo borradores). Hermes: perfil restringido nuevo (sin clave nueva). Orca/T3: ninguna.

## 8. Decisiones para Ignacio
1. OK para F2: grabar solo factory (0x410000) + vaciar otadata + probar (R1 listo).
2. ¿Se queda el roster de 8 o se ocultan Cue, Instinct y OpenBot hasta tener backend (O12)?
3. ¿Se relanza `xiaozhi-bridge` en el box (se puede: env, venv y tmux OK)?
4. ¿Volver al launcher por voz (riesgo de que alguien en la sala lo diga) o solo con BOOT 3 s?
5. Router F4 en el box con túnel desde el Mac (recomendado) frente a router en el Mac.
