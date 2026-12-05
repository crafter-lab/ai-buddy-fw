# Roadmap: AI buddy

Plan único de fases del firmware [crafter-lab/ai-buddy-fw](https://github.com/crafter-lab/ai-buddy-fw) y su Hub multiplataforma (`desktop-app/`).

Fecha: 2026-12-05 (America/Lima) · Plan v5 aprobado por Ignacio · Tablero en vivo: [AI buddy roadmap](https://github.com/orgs/crafter-lab/projects/1).

La placa es la Waveshare ESP32-S3-Touch-AMOLED-1.75C (AMOLED redonda 466×466, tabla de particiones Q, 32 MB).

## Principios y proceso

- **Paso 0 (grilling) y Paso 0b (contact sheet):** ninguna fase arranca a construir sin cerrar primero preguntas de alcance/criterios con Ignacio y revisar la hoja visual de la fase.
- **Verificación humana:** cada paso tiene criterio técnico medible y verificación en el aparato/app en <= 1 minuto, más lista de verificación en lote al cierre de cada fase.
- **Seguridad física:** los encargos de voz jamás aprueban envíos, instalaciones, borrados ni gastos; eso exige toque físico en el aparato (overlay **Aprobar**).
- **Escritura controlada:** toda escritura al aparato exige OK explícito de Ignacio, un paso a la vez, previa prueba en QEMU. Las escrituras a `0x0` (bootloader) requieren un permiso aparte.
- **Higiene MIT:** este repositorio público no lleva secretos, respaldos de flash, registros serie, NVS, audio ni arte/binarios de terceros sin licencia compatible.

## Reglas de tamaño y arte

1. **Procedural primero:** caras, íconos, reloj y UI se dibujan con primitivas de LVGL. `scripts/check-size.sh --sources` falla si aparecen bitmaps prohibidos.
2. **Presupuesto por partición (tabla Q, 32 MB):**

| Partición | Tamaño | Presupuesto | Estado en `0.5.3` |
|---|---|---|---|
| bootloader (`0x0`) | 32 KiB | 28 KiB | 22.4 KiB |
| `nvs` / `nvs_ext` | 16 KiB / 64 KiB | `nvs_ext`: 32 KiB | pocos bytes |
| `factory` (`0x410000`, launcher) | 4,128,768 B | **2.50 MiB (2,621,440 B)** | `2,044,048 B` (77 % presupuesto, 49 % slot) |
| `ota_0` (`0x20000`) | 4,128,768 B | 3.6 MiB | firmware de agente / pruebas |
| `assets` (`0x800000`) | 8 MiB | 4 MiB total | 2.85 MiB (modelos de voz y fuentes) |
| `storage` (`0x1000000`) | 16 MiB | paquetes y datos locales | LittleFS montado (`#58`) |

## Estructura aprobada (Home, anillo principal y submenús)

- **Ya aprobado (no rediseñar):** primer inicio, pantalla de bloqueo, emparejamiento inicial y todas las caras. La cara elegida en **Caras** queda como **Home**.
- **Fuera del anillo:** **Aprobar** salta en capa superior (`lv_layer_sys()`) encima de cualquier app abierta.
- **Visibilidad:** todo lo no construido todavía queda visible con **«Próximamente»**; los ítems de **Desktop** muestran tarjeta **«Sin hub»** cuando el Mac/Hub no está conectado.

### Anillo principal (13 entradas)
1. **Ajustes** *(App)*
2. **Reloj** *(App)*
3. **Uso** *(App)*
4. **Música** *(App)*
5. **Escuchar** *(App)*
6. **Focus** *(App, con Respiración adentro)*
7. **Caras** *(Menú — la elegida queda como Home)*
8. **Patio** *(App — espacio compartido de todos los agentes)*
9. **Agentes** *(Menú — 16 entradas en orden: `xiaozhi`, `Grok Bot`, `Claude Code`, `Orca`, `Hermes/Pana`, `T3 Code`, `Instinct`, `Cue`, `OpenBot`, `ZeroClaw`, `NullClaw`, `OpenClaw`, `Codex`, `Antigravity`, `Meta Muse`, `Tu mascota` al final. Tocar abre oficina con barras de mascota PokePET `Comida · Ánimo · Energía · Orden` y deslizando `Hablar · Encargos · Uso · Aprobar`; en `xiaozhi` también abre oficina y `BOOT` corto = hablar)*
10. **Desktop** *(Menú — tarjeta «Sin hub» sin Mac: Emparejar Mac giro/QR, Brillo y volumen del Mac DialKit, Trackpad / Puntero, Tailscale, Terminal, Lector, Beeper, Casa Home Assistant, Entornos IA Mac/Cua)*
11. **MCP Apps** *(Menú — Maritime y Composio como pasarelas principales conectando Google Workspace, Notion, Granola, Fathom, Firecrawl, Exa y GitHub; 0 tokens en el aparato)*
12. **App Store** *(App — buscar e instalar apps y conectores firmados)*
13. **Juegos** *(Menú — ranura opcional para compilación local privada si existe overlay, Pong, Echo, Radar del Dragón, Laberinto con giroscopio, Spinner, Burbujas, Tetris fácil, PokePET)*

---

## Fases y milestones en GitHub

### Milestone 0 (Cerrado) — `0. Base del OS (0.4.0-0.5.2)`
Cerrado con evidencia en hardware (`v0.4.9`, `v0.5.2`): `#5`, `#6`, `#9`, `#10`, `#12`, `#13`, `#14`, `#15`, `#43`, `#48`, `#51`, `#58` (más `#4`, `#42`, `#57` ya cerrados).

### Fase 1 — `1. OS Nativas` ([milestone #2](https://github.com/crafter-lab/ai-buddy-fw/milestone/2))
Sistema autónomo sólido en el aparato sin depender de la computadora.
1. `#65` Anillo principal de 13 entradas, submenús y overlay Aprobar fuera del anillo.
2. `#19` + `#47` Calibración QMI8658 (ruido `gz` 60 s reposo/mano) y gestos básicos (despertar/sacudida).
3. `#11` + `#18` + `#45` + `#46` Plan de energía real (`OFF`, atenuar 15 s, light sleep, pausa USB e IRQ AXP2101).
4. `#7` Gesto recientes (deslizar y mantener desde capa del sistema).
5. `#66` App `6. Focus` (temporizador de enfoque + Respiración integrada).
6. `#16` + `#17` Botón lateral (ciclo en LOCK) y menú de apagado en PWR largo.
7. `#67` Ajustes > Almacenamiento (`storage` LittleFS y limpieza segura).
- *Bloqueado aparte (requiere OK expreso para `0x0`):* `#8`, `#37`, `#44` Bootloader safe-exit (`Y-lite`).
- *Diferidos (después de escritorio + gyro + apps base):* `#68` Expresiones + aura en toda cara, `#69` Caras a 30 fps estables, `#70` Resto de sonidos del sistema, `#71` Alarma local.

### Fase 2 — `2. Escritorio Multiplataforma (Hub Tauri)` ([milestone #8](https://github.com/crafter-lab/ai-buddy-fw/milestone/8))
Hub Tauri 2 en Mac (y luego Windows en equipo por confirmar) + controles de escritorio.
1. `#29` Hub Tauri 2 macOS: sidecar `bridge.py`, BLE `tauri-plugin-blec` y Login Item *(en curso)*.
2. `#23` + `#25` + `#26` Emparejar Mac (ECDH P-256 por giro o QR), protocolo NUS y túnel WSS autenticado.
3. `#72` `Desktop > Brillo y volumen del Mac (DialKit)`.
4. `#27` `Desktop > Trackpad / Puntero` y gestos físicos del aparato (voltear para silenciar).
5. `#73` Capa de contexto: caras automáticas según la app al frente en el Mac.
6. `#74` Compilación y prueba Windows del Hub Tauri 2 *(equipo de prueba por confirmar)*.

### Fase 3 — `3. Agentes` ([milestone #3](https://github.com/crafter-lab/ai-buddy-fw/milestone/3))
Flota de agentes con oficinas, mascota PokePET, patio compartido y aprobación física universal.
1. `#75` Integrar y flashear rama `voice-mcp-f1` (herramientas locales `self.*` seguras) *(en curso)*.
2. `#20` + `#21` + `#24` + `#28` + `#49` + `#50` App de Agentes, STT en host, Entornos IA e historial.
3. `#22` + `#52` Aprobación física universal (`PermissionRequest` fail-safe) y buddy como servidor MCP (`self.*`).
4. `#76` Oficinas de agentes con barras de mascota PokePET (`Comida, Ánimo, Energía, Orden`), deslizar `Hablar · Encargos · Uso · Aprobar`, oficina/puerta/mascota `Meta Muse` y orden exacto de 16 entradas.
5. `#77` App `8. Patio` (espacio compartido donde se ven todos los agentes juntos, 16 puertas incluida `Meta Muse`).

### Fase 4 — `4. App Móvil (Android -> iOS)` ([milestone #9](https://github.com/crafter-lab/ai-buddy-fw/milestone/9))
Uso en calle por Bluetooth y hotspot + núcleo compartido en Rust.
1. `#78` `[Spike temprano]` `tauri-plugin-blec` en Android (pairing + 1 chunk) con Plan B Flutter+FFI.
2. `#79` Migrar puente HTTP/ABEC/HMAC a Rust nativo (núcleo compartido móvil/escritorio).
3. `#80` App Móvil Android del Hub (BLE + hotspot en calle).
4. `#81` Relevo de audio a auriculares Bluetooth (A2DP) desde Android.
5. `#82` App Móvil iOS del Hub.

### Fase 5 — `5. Apps Túnel (Módulos del Hub)` ([milestone #4](https://github.com/crafter-lab/ai-buddy-fw/milestone/4))
Apps ricas servidas por el Hub sobre WSS.
1. `#31` Módulo Escuchar: cierre completo (WER/nombres propios, Notion aprobado, 4 h CSV, dual xiaozhi, corte real Wi-Fi) *(en curso)*.
2. `#30` + `#53` Renderizador genérico de documentos de UI sobre WSS.
3. `#83` `Desktop > Tailscale` (estado de red remota y conexión al Hub fuera de casa).
4. `#84` `Desktop > Terminal` (PTY en host + grilla ANSI).
5. `#33` `Desktop > Lector` (texto limpio + máx 1 imagen 466 px).
6. `#32` + `#54` `Desktop > Beeper` (chats texto, envío solo con toque físico).
7. `#85` `Desktop > Casa` (Home Assistant local).
8. `#86` `3. Uso` (Panel de uso real: tokens, costos y cuotas por agente y conector).

### Fase 6 — `6. App Store y MCP Apps` ([milestone #5](https://github.com/crafter-lab/ai-buddy-fw/milestone/5))
1. `#34` + `#36` + `#55` `11. MCP Apps`: pasarela Maritime y Composio + 7 conectores (Google Workspace, Notion, Granola, Fathom, Firecrawl, Exa, GitHub), OAuth por QR y 0 tokens en el aparato.
2. `#35` + `#38` + `#56` `12. App Store`: búsqueda e instalación de paquetes firmados ECDSA P-256 + instalador web Web Serial.

### Fase 7 — `7. Juegos` ([milestone #6](https://github.com/crafter-lab/ai-buddy-fw/milestone/6))
1. `#39` Juego `Pong` circular offline.
2. `#3` Juego `Echo` (Tilt-a-tron).
3. `#88` Juego `Radar del Dragón` procedural.
4. `#87` Fidgets: `Laberinto con giroscopio`, `Spinner` y `Burbujas`.
5. `#89` Juego `Tetris fácil` adaptado a pantalla circular.
6. `#2` + `#59` + `#60` + `#61` + `#62` Mascota `PokePET` con skins de agentes (depende de Fase 3 Agentes).
7. `#40` Caras genéricas parametrizables para juegos script.

### Aparcado (`Parked`, [milestone #7](https://github.com/crafter-lab/ai-buddy-fw/milestone/7))
- `#1` Mi Band 5 como accesorio BLE vía Gadgetbridge.
- `#41` Puerto de la cara de bloqueo a un smartwatch ESP32.

## Referencias visuales (repo privado de diseño — solo texto en público)

Las hojas de diseño HTML editables viven en el repositorio privado de diseño (`design/src/*.src.html`, `design/pets/`, `design/faces/`, `design/scenes/`; nunca se suben imágenes de esas hojas al repo público MIT sin aprobación expresa):

- **Fase 1 (`1. OS Nativas`):** `design/src/flow_sheet.src.html` (`PRIMER ARRANQUE`, `APP CARAS`, `BLOQUEO`, `HOME`, `LAUNCHER · SELECTOR`, `AJUSTES`, `APROBAR`, `APPS` Focus, `RESPIRACIÓN`) y `design/src/faces_sheet.src.html`.
- **Fase 2 (`2. Escritorio Multiplataforma`):** `design/src/flow_sheet.src.html` (`MAC (companion)`, `APPS` Trackpad/Puntero, `HOME`, `CONEXIONES`) y `desktop_hub_sheet`.
- **Fase 3 (`3. Agentes`):** `design/src/flow_sheet.src.html` (`AGENTES`, `APP DE UN AGENTE · MODOS`, `APROBAR`, `POKEPET`, `PATIO COMÚN`, `OFICINAS`), `design/src/offices_sheet.src.html` y `design/pets/pets.py` (incluyendo **Meta Muse** en v5).
- **Fase 4 (`4. App Móvil`):** `design/src/flow_sheet.src.html` (`CONEXIONES`) y `mobile_android_sheet`.
- **Fase 5 (`5. Apps Túnel`):** `design/src/flow_sheet.src.html` (`REUNIONES`, `TAILSCALE`, `USO`, `CONEXIONES`), `escuchar_sheet` y `desktop_device_sheet`.
- **Fase 6 (`6. App Store y MCP Apps`):** `design/src/flow_sheet.src.html` (`COMPOSIO`, `APROBAR`, `CONEXIONES`), `mcp_apps_sheet` y `app_store_sheet`.
- **Fase 7 (`7. Juegos`):** `design/src/flow_sheet.src.html` (`APPS` Echo/Pong, `PATIO COMÚN`) y `games_sheet`.

## Referencias de terceros y licencia

Otros diales de escritorio sirven únicamente como inspiración de uso. No se copia código, arte, audio, textos ni binarios de terceros sin licencia compatible.

Este repositorio usa la licencia MIT, copyright Ignacio Velásquez / crafter-lab, 2026. Ver [LICENSE](../LICENSE).
