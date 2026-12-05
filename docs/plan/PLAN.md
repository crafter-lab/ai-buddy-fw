# Plan final del AI Buddy (v5: aprobado 2026-12-05, rev 058c)

## Resumen para Ignacio

1. Reordenamos el proyecto en siete fases claras con pasos numerados, criterios técnicos, referencia visual exacta a las hojas de diseño editables y verificación humana en un minuto o menos por paso, más lista de verificación en lote al cierre de cada fase.
2. Ninguna fase arranca a construir sin pasar por **Paso 0 (ronda de grilling)** conducida por Grok Bot con Orca y **Paso 0b (hoja visual / contact sheet de la fase)** revisada por ti.
3. Quedan aprobados sin rediseño: primer inicio, pantalla de bloqueo, emparejamiento inicial y todas las caras (la cara elegida en **Caras** queda como **Home**; las expresiones pendientes de algunos agentes quedan diferidas al final).
4. El anillo principal queda fijado en trece entradas en orden exacto (Ajustes, Reloj, Uso, Música, Escuchar, Focus, Caras, Patio, Agentes, Desktop, MCP Apps, App Store, Juegos), con **Aprobar** como capa superior fuera del anillo y todo lo no construido aún visible con «Próximamente».
5. El agente nuevo en el puesto 15 de **Agentes** es **Meta Muse** (con oficina, puerta en el patio y mascota propias), y **Tu mascota** va siempre al final (puesto 16).
6. Incorporamos las cuatro observaciones de Grok Bot: estructura explícita de Home y menú en Fase 1, capa de contexto (caras automáticas según app al frente en el Mac) en Fase 2, Trackpad/Puntero y DialKit en Fase 2 (Desktop), y migración del puente a Rust diferida a Fase 4 (núcleo compartido móvil/escritorio).
7. En GitHub cerramos doce issues ya probados con evidencia en hardware (`0.4.0`–`0.5.2`), renombramos/creamos los milestones de las siete fases, abrimos veinticinco issues nuevos (`#65`–`#89`) que cubren uno a uno el anillo y submenús aprobados, y actualizamos el GitHub Project (`#1`).
8. El repositorio público está empujado desde rama limpia (`release/0.5.2-clean` → `main` por fast-forward puro, tags `v0.4.9` y `v0.5.2`), con puerta de higiene y `gitleaks` 100 % verdes. El repositorio privado y la ranura privada de emulador del overlay privado jamás se empujan al repositorio público MIT; la salida segura en `0x0` (`Y-lite`) sigue bloqueada hasta permiso expreso aparte.

---

## Fuente de verdad visual (hojas HTML editables: repo privado)

Ubicación local (rama `chore/agent-navigable`, **no editar mientras Grok Bot genera v5 y ordena el repo**):
`~/build/ai-buddy-private/ai-buddy-watt/design/` (ver `AGENTS.md`, `README.md`, `SCREENS.md`, `build.py`, `render.py`)

- `src/flow_sheet.src.html` → mapa de flujo del aparato por bandas (filas 0..16): `PRIMER ARRANQUE`, `APP CARAS`, `BLOQUEO`, `HOME`, `LAUNCHER · SELECTOR`, `AJUSTES`, `MAC (companion)`, `APROBAR`, `APPS`, `REUNIONES · Granola`, `RESPIRACIÓN`, `COMPOSIO`, `TAILSCALE`, `USO`, `AGENTES · 14`, `APP DE UN AGENTE · MODOS`, `CONEXIONES`, `PRÓXIMO · TAMAGOTCHI DE CADA AGENTE`, `PRÓXIMO · PATIO COMÚN`, `PRÓXIMO · OFICINAS`.
- `src/offices_sheet.src.html` + `scenes/scenes.js` → oficinas de cada agente + patio común 240×160 (a ampliar con **Meta Muse** en v6).
- `src/faces_sheet.src.html` + `faces/faces.js` → sección `A` (ojos de referencia, 16 expresiones, nombre de referencia del producto privado) y `B · TU MASCOTA · TheVeller · 12 EXPRESIONES`.
- `pets/` (`pets.py`, `pets.json`, `pets.js`, `make_pets_sheet.py`) → mascotas 24×24 de los agentes (a ampliar con **Meta Muse** en v6).
- **Regla pública:** en GitHub público (`crafter-lab/ai-buddy-fw`) se colocan únicamente referencias en texto (`design/src/<archivo> · <sección>`), nunca imágenes de las hojas ni marcas de terceros hasta aprobación explícita de Ignacio.
- **Mapa completo de hojas a construir/actualizar en paralelo:** `~/build/gb-xfer/orca/SHEETS-MAP.md`.

---

## Parte 1: Fases (resumen, cierre y referencia visual)

| Fase | Milestone en GitHub | Descripción corta y qué cierra | Referencia visual principal (repo privado `design/`) |
|---|---|---|---|
| **Fase 1** | `1. OS Nativas` *(`#2`; `#1` cerrado `0.4.0`–`0.5.2`)* | Sistema autónomo sólido en el aparato: anillo de 13 entradas + submenús + overlay Aprobar, gyro calibrado, energía real (`OFF/LOCK`), gesto recientes, Focus+Respiración, botón lateral/PWR largo y Ajustes > Almacenamiento. *(Diferidos: expresiones+aura, 30 fps, resto sonidos, alarma; bloqueado: `Y-lite` `0x0`.)* | `src/flow_sheet.src.html` (`PRIMER ARRANQUE`, `APP CARAS`, `BLOQUEO`, `HOME`, `LAUNCHER · SELECTOR`, `AJUSTES`, `APROBAR`, `APPS` Focus, `RESPIRACIÓN`) + `src/faces_sheet.src.html` (`A`, `B`) |
| **Fase 2** | `2. Escritorio Multiplataforma (Hub Tauri)` *(`#8`)* | Hub Tauri 2 en Mac (y Windows en equipo por confirmar), emparejamiento seguro ECDH/QR + túnel WSS, **DialKit** (brillo/volumen del Mac), **Trackpad/Puntero** y **capa de contexto** (caras automáticas según app al frente en Mac). | `src/flow_sheet.src.html` (`MAC (companion)`, `APPS` Trackpad/Puntero, `HOME`, `CONEXIONES`) + nueva hoja `desktop_hub_sheet` (ver `SHEETS-MAP.md`) |
| **Fase 3** | `3. Agentes` *(`#3`)* | Flota de 16 entradas (`xiaozhi` … `Meta Muse` + `Tu mascota` al final), **Patio**, **Oficinas** con Tamagotchi (`Comida, Ánimo, Energía, Orden`) y deslizar (`Hablar · Encargos · Uso · Aprobar`), `self.*` (`voice-mcp-f1`), STT en host, Entornos IA y **Aprobación física universal**. | `src/flow_sheet.src.html` (`AGENTES`, `APP DE UN AGENTE · MODOS`, `APROBAR`, `PRÓXIMO · TAMAGOTCHI`, `PRÓXIMO · PATIO COMÚN`, `PRÓXIMO · OFICINAS`) + `src/offices_sheet.src.html` + `pets/pets.py` |
| **Fase 4** | `4. App Móvil (Android -> iOS)` *(`#9`)* | Uso en calle con teléfono y hotspot: spike temprano `tauri-plugin-blec` en Android (Plan B Flutter+FFI), migración del puente HTTP/ABEC/HMAC a Rust nativo compartido, app Android, relevo de audio BT A2DP y app iOS. | `src/flow_sheet.src.html` (`CONEXIONES`) + nueva hoja `mobile_android_sheet` (ver `SHEETS-MAP.md`) |
| **Fase 5** | `5. Apps Túnel (Módulos del Hub)` *(`#4`)* | Cierre completo de **Escuchar** (WER/nombres propios, Notion aprobado, 4 h CSV, dual xiaozhi, corte real Wi-Fi) + renderizador WSS + **Tailscale**, **Terminal**, **Lector**, **Beeper**, **Casa (Home Assistant)** y **Uso** real. | `src/flow_sheet.src.html` (`REUNIONES`, `TAILSCALE`, `USO`, `CONEXIONES`) + nuevas hojas `escuchar_sheet`, `desktop_tunnel_sheet` (ver `SHEETS-MAP.md`) |
| **Fase 6** | `6. App Store y MCP Apps` *(`#5`)* | Menú **MCP Apps** con **Maritime** y **Composio** como pasarelas principales conectando Google Workspace, Notion, Granola, Fathom, Firecrawl, Exa y GitHub (0 tokens en el aparato) + **App Store** firmado. | `src/flow_sheet.src.html` (`COMPOSIO`, `APROBAR`, `CONEXIONES`) + nuevas hojas `mcp_apps_sheet`, `app_store_sheet` (ver `SHEETS-MAP.md`) |
| **Fase 7** | `7. Juegos` *(`#6`)* | Menú **Juegos** en orden aprobado: ranura privada de emulador (solo overlay privado, nunca MIT) primero, luego **Pong**, **Echo**, **Radar del Dragón**, **Laberinto con giroscopio**, **Spinner**, **Burbujas**, **Tetris fácil**, **PokePET** (mascota tipo Tamagotchi, solo agentes de Ignacio) y caras genéricas. | `src/flow_sheet.src.html` (`APPS` Echo/Pong, `PRÓXIMO · PATIO COMÚN`) + nueva hoja `games_sheet` (ver `SHEETS-MAP.md`) |
| **Aparcado** | `Parked` *(`#7`)* | Mi Band 5 (`#1`) y smartwatch ESP32 (`#41`). | Sin hoja asignada hasta desaparcar |

---

## Parte 2: Requerimientos aprobados (Home, anillo principal y submenús)

### Ya aprobado (no rediseñar)
- **Primer inicio**, **pantalla de bloqueo**, **emparejamiento inicial** y **todas las caras** (`src/flow_sheet.src.html` filas 0–2, `src/faces_sheet.src.html` secciones `A` y `B`).
- **Home:** la cara elegida en `7. Caras` queda como pantalla Home.
- Expresiones pendientes de algunos agentes quedan para el final (`#68`).

### Reglas transversales del launcher
- **Fuera del anillo:** **Aprobar** salta en capa superior (`lv_layer_sys()`) encima de lo que esté abierto y no ocupa lugar en el anillo (`src/flow_sheet.src.html` · `APROBAR`).
- **Estado «Próximamente»:** toda app o subítem aún no implementado queda visible en su posición con **«Próximamente»**.
- **Estado «Sin hub»:** los ítems de `10. Desktop` muestran tarjeta **«Sin hub»** cuando el Mac/Hub no está conectado.

### Anillo principal (13 entradas, orden exacto)
1. **Ajustes** *(App)*
2. **Reloj** *(App)*
3. **Uso** *(App)*
4. **Música** *(App)*
5. **Escuchar** *(App)*
6. **Focus** *(App, con Respiración adentro)*
7. **Caras** *(Menú)*: selector de caras aprobadas; la elegida queda como Home
8. **Patio** *(App)*: espacio compartido donde se ven todos los agentes juntos
9. **Agentes** *(Menú)*
10. **Desktop** *(Menú)*
11. **MCP Apps** *(Menú)*
12. **App Store** *(App)*
13. **Juegos** *(Menú)*

### Submenú `9. Agentes`
- El selector se mantiene como hoy (sub-anillo).
- Al tocar cualquier agente se abre su **oficina con su Tamagotchi** (`Comida, Ánimo, Energía, Orden`) y deslizando: **Hablar · Encargos · Uso · Aprobar**.
- En **xiaozhi** también abre su oficina; **`BOOT` corto = hablar**.
- **Orden exacto (16 entradas):**
  1. `xiaozhi`
  2. `Grok Bot`
  3. `Claude Code`
  4. `Orca`
  5. `Hermes/Pana`
  6. `T3 Code`
  7. `Instinct`
  8. `Cue`
  9. `OpenBot`
  10. `ZeroClaw`
  11. `NullClaw`
  12. `OpenClaw`
  13. `Codex`
  14. `Antigravity`
  15. `Meta Muse` *(nuevo: con oficina, puerta en el patio y mascota propias)*
  16. `Tu mascota` *(siempre al final)*

### Submenú `10. Desktop`
- Tarjeta **«Sin hub»** si el Mac no está conectado.
- Entradas: **Emparejar Mac (giro o QR)** · **Brillo y volumen del Mac (DialKit)** · **Trackpad / Puntero** · **Tailscale** · **Terminal** · **Lector** · **Beeper** · **Casa (Home Assistant)** · **Entornos IA (Mac, Cua)**.
- Transversal en Fase 2: **Capa de contexto** (caras automáticas según la app al frente en el Mac).

### Submenú `11. MCP Apps`
- **Maritime** y **Composio** son las principales y por ellas se conecta el resto: `Maritime, Composio, Google Workspace, Notion, Granola, Fathom, Firecrawl, Exa, GitHub`.

### App `12. App Store`
- Buscar e instalar apps y conectores nuevos.

### Submenú `13. Juegos`
- Orden exacto: **Ranura privada de emulador** *(emulador de portátil, PRIMERO; vive SOLO en overlay privado, NUNCA en repo MIT)*, **Pong**, **Echo**, **Radar del Dragón**, **Laberinto con giroscopio**, **Spinner**, **Burbujas**, **Tetris fácil**, **PokePET**.

---

## Parte 3: Detalle paso a paso por fase (con issues reales `#1`–`#89` y referencia visual)

### FASE 1: `1. OS Nativas` (Milestone `#2`)

- **Paso 0: Ronda de grilling (Grok Bot + Orca):** cerrar autonomía mínima en `OFF`/LOCK, gestos obligatorios de gyro, menú de PWR largo y confirmación de `Y-lite` fuera de fase salvo OK aparte.
- **Paso 0b: Contact sheet de la fase:** revisar v6 de `flow_sheet` + hojas de apps base (ver `SHEETS-MAP.md` Lotes A/B).

- **Paso 1: [`#65`] Anillo principal de 13 entradas + submenús + overlay Aprobar + «Próximamente» / «Sin hub»**
  - Ref visual: `design/src/flow_sheet.src.html` · `LAUNCHER · SELECTOR`, `HOME`, `APROBAR` *(base aprobada v6 de 13 entradas)*.
  - Listo cuando: Orden 1..13 y submenús verificados en `host-preview`, QEMU y hardware; «Sin hub» en <= 5 s; Aprobar encima de cualquier app; 20 vueltas <= 1 KB fuga.
  - Cómo lo verifica Ignacio: Recorre `1..13`, abre Agentes (`xiaozhi` → `Meta Muse` → `Tu mascota`), Desktop, MCP Apps y Juegos viendo «Próximamente» y «Sin hub», y prueba overlay Aprobar.
  - Deps: Paso 0 + Paso 0b, base `0.5.2`.

- **Paso 2: [`#91` + `#92`] Calibración del giroscopio (QMI8658, ruido `gz` 60 s reposo/mano) y navegación por giroscopio**
  - Ref visual: `design/src/flow_sheet.src.html` · `PRIMER ARRANQUE` (Calibrar giroscopio) y `AJUSTES` (Giroscopio).
  - Listo cuando: CSV 60 s reposo + 60 s mano; 0 falsos positivos en 10 min; >= 9/10 despertares intencionales; fuga <= 1 KB.
  - Cómo lo verifica Ignacio: Reposo 30 s en mesa (sin despertar), giro de muñeca para despertar, sacudida y switch en Ajustes > Giroscopio.
  - Deps: Paso 0, `0.5.2`.

- **Paso 3: [`#11` + `#18` + `#45` + `#46`] Plan de energía real (`OFF`, atenuar 15 s, light sleep, pausa USB e IRQ AXP2101)**
  - Ref visual: `design/src/flow_sheet.src.html` · `BLOQUEO`, `AJUSTES` (Bloqueo), `REGLAS GLOBALES`.
  - Listo cuando: Drenaje %/h medido; despertar PWR < 500 ms; 30 ciclos LOCK↔Home <= 2 KB fuga.
  - Cómo lo verifica Ignacio: Desconecta USB, espera 15 s (atenúa), pulsa PWR en LOCK para apagar y vuelve a pulsar PWR para despertar en < 0,5 s.
  - Deps: Paso 0.

- **Paso 4: [`#7`] Gesto recientes (deslizar y mantener)**
  - Ref visual: `design/src/flow_sheet.src.html` · `REGLAS GLOBALES` y `LAUNCHER · SELECTOR`.
  - Listo cuando: Cambia entre >= 2 apps en < 1,5 s en QEMU y hardware; 10 ciclos <= 2 KB fuga.
  - Cómo lo verifica Ignacio: Abre 2 apps, desliza desde abajo y mantiene 1 s para saltar a la anterior.
  - Deps: Paso 0.

- **Paso 5: [`#66`] App `6. Focus` (temporizador de enfoque + Respiración integrada)**
  - Ref visual: `design/src/flow_sheet.src.html` · `APPS` (Focus) + `RESPIRACIÓN` (Inicio, Patrón, Duración, Prepárate, Inhala, Mantén, Exhala, Resumen).
  - Listo cuando: Temporizador + Respiración fluidos en QEMU y hardware, audio respeta voz/Escuchar, 10 ciclos <= 2 KB.
  - Cómo lo verifica Ignacio: Abre `6. Focus`, inicia 1 min de enfoque y cambia a Respiración viendo la guía animada.
  - Deps: `#65`.

- **Paso 6: [`#17`] Menú de apagado en PWR largo**
  - Ref visual: `design/src/flow_sheet.src.html` · `BLOQUEO` y `REGLAS GLOBALES`.
  - Listo cuando: 10 ciclos <= 2 KB; menú PWR largo probado en QEMU y equipo.
  - Cómo lo verifica Ignacio: Mantiene PWR 1,5 s y ve el menú de apagado.
  - Deps: `#11/#18`, `#66`.

- **Paso 7: [`#67`] Ajustes > Almacenamiento (`storage` LittleFS)**
  - Ref visual: `design/src/flow_sheet.src.html` · `AJUSTES` (extensión Almacenamiento en `ajustes_sheet` v6).
  - Listo cuando: Lee `esp_littlefs_info`, limpiar libera bloques, 0 credenciales alteradas.
  - Cómo lo verifica Ignacio: Abre Ajustes > Almacenamiento, ve espacio usado/libre y confirma tras limpiar que el Wi-Fi sigue guardado.
  - Deps: Paso 0, `#58`.

- **Paso 8: [`#8` + `#37` + `#44`: bloqueado aparte] Bootloader safe-exit (`Y-lite`) en `0x0`**
  - Ref visual: `design/src/flow_sheet.src.html` · `REGLAS GLOBALES` (salida universal por PWR).
  - Deps: OK explícito aparte para `0x0`.

- **Pasos 9: [`#68`]** Expresiones + aura en toda cara: Ref visual: `design/src/faces_sheet.src.html` (`A`, `B`) + `design/faces/faces.js` + `design/pets/pets.py`.

*(Los pasos 10 a 12 del v5 (`#69`, `#70`, `#71`) quedaron en `Parked` y se retoman al cerrar la Fase 3: Caras a 30 fps estables, resto de sonidos del sistema y alarma local en Reloj.)*

---

### FASE 2: `2. Escritorio Multiplataforma (Hub Tauri)` (Milestone `#8`)

- **Paso 0 / 0b:** grilling (popover vs ventana, mapa de apps de capa de contexto, equipo Windows) + contact sheet `desktop_hub_sheet` (Lote E).
- **Paso 1: [`#29` en curso]** Hub Tauri 2 macOS (`bridge.py` sidecar, `tauri-plugin-blec`, Login Item): Ref visual: `design/src/flow_sheet.src.html` · `CONEXIONES` + `desktop_hub_sheet` (nueva).
- **Paso 2: [`#23` + `#25` + `#26`]** `Desktop > Emparejar Mac` (ECDH P-256 giro/QR, NUS, WSS): Ref visual: `design/src/flow_sheet.src.html` · `PRIMER ARRANQUE` (Números) y `MAC (companion)` (Gira y toca, QR, Emparejado).
- **Paso 3: [`#72`]** `Desktop > Brillo y volumen del Mac (DialKit)`: Ref visual: `design/src/flow_sheet.src.html` · `MAC (companion)` (Brillo y Volumen del Mac).
- **Paso 4: [`#27`]** `Desktop > Trackpad / Puntero` y gestos físicos (voltear para silenciar): Ref visual: `design/src/flow_sheet.src.html` · `APPS` (Trackpad, Puntero).
- **Paso 5: [`#73`]** Capa de contexto (caras automáticas según app al frente en Mac): Ref visual: `design/src/flow_sheet.src.html` · `HOME` + `design/src/faces_sheet.src.html` + `desktop_hub_sheet` (nueva).
- **Paso 6: [`#74`]** Compilación y prueba Windows *(equipo por confirmar)*: Ref visual: `desktop_hub_sheet` (nueva).
- **Paso 7: [`#24`]** `Desktop > Entornos IA` (Maritime, Mac y box): Ref visual: `desktop_hub_sheet` (nueva).

### Reglas de navegación (Fase 1, aprobadas en v6)
- `#90` Selector de anillo único: todo menú reusa el selector del anillo principal.
- `#91` Navegación por giroscopio: 24° por paso con arrastre, tope en extremos, bisel = mismo evento, tick ES8311, levantar = puntero.
- `#92` Ajustes > Giroscopio con calibración.
- `#93` Menú `Caras`.
- `#94` App `Música`.
- `#95` Menú `Juegos`.
- `#96` Niveles de paquete («Próximamente» y «Sin hub»).
- Hojas de diseño por fase: `#97` desktop_hub_sheet, `#98` agentes_sheet, `#99` mobile_android_sheet, `#100` escuchar_sheet, `#101` uso_sheet, `#102` desktop_device_sheet, `#103` mcp_apps_sheet, `#104` app_store_sheet, `#105` ajustes_sheet, `#106` games_sheet, `#107` reloj_sheet, `#108` focus_sheet, `#109` aprobar_sheet, `#110` musica_sheet, `#111` hoja de niveles de paquete.

---

### FASE 3: `3. Agentes` (Milestone `#3`)

- **Paso 0 / 0b:** grilling (permisos por agente, reglas de los 4 stats Tamagotchi, historial, oficina `Meta Muse`) + hojas v6 de `offices_sheet`, `pets`, `agentes_sheet`, `patio_sheet` (Lote C).
- **Paso 1: [`#75` en curso]** Integrar y flashear `voice-mcp-f1` (`self.*`): Ref visual: `design/src/flow_sheet.src.html` · `HOME` (Escuchando, Pensando, Hablando).
- **Paso 2: [`#20` + `#21` + `#28` + `#49` + `#50`]** App de Agentes (Hablar/Encargos/Uso), STT en host, Entornos IA e historial: Ref visual: `design/src/flow_sheet.src.html` · `APP DE UN AGENTE · MODOS` y `CONEXIONES`. (`#24` quedó en Fase 2, `Desktop > Entornos IA`.)
- **Paso 3: [`#22` + `#52`]** Aprobación física universal (`PermissionRequest` fail-safe) y buddy como servidor MCP (`self.*`): Ref visual: `design/src/flow_sheet.src.html` · `APROBAR` (¿Permitir?, Permitido).
- **Paso 4: [`#76`]** Oficinas de agentes con Tamagotchi (`Comida, Ánimo, Energía, Orden`), deslizar `Hablar · Encargos · Uso · Aprobar`, oficina/mascota **Meta Muse** y orden exacto 16: Ref visual: `design/src/offices_sheet.src.html` + `design/src/flow_sheet.src.html` (`AGENTES`, `PRÓXIMO · TAMAGOTCHI`, `PRÓXIMO · OFICINAS`) + `design/pets/pets.py` + `design/scenes/scenes.js` *(actualizar a v6 con Meta Muse)*.
- **Paso 5: [`#77`]** App `8. Patio` (espacio compartido con 16 puertas incluida **Meta Muse**): Ref visual: `design/src/offices_sheet.src.html` (`PATIO COMÚN · 240×160`) + `design/src/flow_sheet.src.html` (`PRÓXIMO · PATIO COMÚN`, `patioDoor`).

---

### FASE 4: `4. App Móvil (Android -> iOS)` (Milestone `#9`)

- **Paso 0 / 0b:** grilling (Redmi Note 13, Plan B Flutter+FFI, prioridad iOS) + `mobile_android_sheet` (Lote F).
- **Paso 1: [`#78`]** Spike `tauri-plugin-blec` Android (pairing + 1 chunk, Plan B): Ref visual: `mobile_android_sheet` (nueva).
- **Paso 2: [`#79`]** Migrar puente HTTP/ABEC/HMAC a Rust nativo (núcleo compartido móvil/escritorio): Ref visual: `design/src/flow_sheet.src.html` · `CONEXIONES`.
- **Paso 3: [`#80`]** App Móvil Android (BLE + hotspot en calle): Ref visual: `mobile_android_sheet` (nueva).
- **Paso 4: [`#81`]** Relevo de audio a auriculares BT (A2DP) desde Android: Ref visual: `mobile_android_sheet` (nueva).
- **Paso 5: [`#82`]** App Móvil iOS del Hub: Ref visual: `mobile_android_sheet` (variante iOS).

---

### FASE 5: `5. Apps Túnel (Módulos del Hub)` (Milestone `#4`)

- **Paso 0 / 0b:** grilling (`hotwords` Escuchar, orden módulos, permisos Beeper/Casa) + hojas `escuchar_sheet` y `desktop_tunnel_sheet` (Lotes B/D).
- **Paso 1: [`#31` en curso]** `5. Escuchar` (WER/nombres propios, Notion aprobado, 4 h CSV, dual xiaozhi, corte real Wi-Fi): Ref visual: `design/src/flow_sheet.src.html` · `REUNIONES · Granola` + `escuchar_sheet` (nueva).
- **Paso 2: [`#30` + `#53`]** Renderizador genérico de documentos de UI sobre WSS: Ref visual: `design/src/flow_sheet.src.html` · `CONEXIONES`.
- **Paso 3: [`#83`]** `Desktop > Tailscale`: Ref visual: `design/src/flow_sheet.src.html` · `TAILSCALE` (Red, Un equipo, Sin tailnet).
- **Paso 4: [`#84`]** `Desktop > Terminal`: Ref visual: `desktop_tunnel_sheet` (nueva).
- **Paso 5: [`#33`]** `Desktop > Lector`: Ref visual: `desktop_tunnel_sheet` (nueva).
- **Paso 6: [`#32` + `#54`]** `Desktop > Beeper` (envío solo con toque físico): Ref visual: `desktop_tunnel_sheet` (nueva) + `design/src/flow_sheet.src.html` · `APROBAR`.
- **Paso 7: [`#85`]** `Desktop > Casa` (Home Assistant): Ref visual: `desktop_tunnel_sheet` (nueva) + `design/src/flow_sheet.src.html` · `APROBAR`.
- **Paso 8: [`#86`]** `3. Uso` (Panel real de tokens, costos y cuotas): Ref visual: `design/src/flow_sheet.src.html` · `USO` (Uso por agente, Aviso) y `BLOQUEO` (Uso acumulado).

---

### FASE 6: `6. App Store y MCP Apps` (Milestone `#5`)

- **Paso 0 / 0b:** grilling (prioridad de los 7 conectores sobre Maritime/Composio, hosting catálogo, custodia clave ECDSA) + hojas `mcp_apps_sheet` y `app_store_sheet` (Lote D).
- **Paso 1: [`#34` + `#36` + `#55`]** `11. MCP Apps`: Maritime + Composio + 7 conectores (Google Workspace, Notion, Granola, Fathom, Firecrawl, Exa, GitHub): Ref visual: `design/src/flow_sheet.src.html` · `COMPOSIO` (Acciones, Confirmar, Conexiones) + `APROBAR` + `mcp_apps_sheet` (nueva).
- **Paso 2: [`#35` + `#38` + `#56`]** `12. App Store`: búsqueda e instalación de paquetes firmados ECDSA P-256 + instalador web: Ref visual: `app_store_sheet` (nueva) + `design/src/flow_sheet.src.html` · `APROBAR`.

---

### FASE 7: `7. Juegos` (Milestone `#6`)

- **Paso 0 / 0b:** grilling (presupuesto PSRAM/flash, controles Tetris fácil y Radar del Dragón) + `games_sheet` (Lote D).
- **Ranura 0 (sin issue propio):** ranura privada de emulador: slot para una compilación local privada del emulador; va primera en el menú y solo existe en el overlay privado, nunca en este repo MIT.
- **Paso 1: [`#39`]** `Pong` circular offline: Ref visual: `design/src/flow_sheet.src.html` · `APPS` (Pong) + `games_sheet` (nueva).
- **Paso 2: [`#3`]** `Echo` (Tilt-a-tron): Ref visual: `design/src/flow_sheet.src.html` · `APPS` (Echo) + `games_sheet` (nueva).
- **Paso 3: [`#88`]** `Radar del Dragón`: Ref visual: `games_sheet` (nueva).
- **Paso 4: [`#87`]** Fidgets: `Laberinto con giroscopio`, `Spinner`, `Burbujas`: Ref visual: `games_sheet` (nueva).
- **Paso 5: [`#89`]** `Tetris fácil`: Ref visual: `games_sheet` (nueva).
- **Paso 6: [`#2` + `#59` + `#60` + `#61` + `#62`]** `PokePET`: mascota virtual tipo Tamagotchi que funciona solo con los agentes de Ignacio (comida, ánimo, energía y orden por agente), sin nombres de terceros. Ref visual: `design/src/flow_sheet.src.html` · `PRÓXIMO · PATIO COMÚN` + `design/src/offices_sheet.src.html` + `games_sheet` (nueva).
- **Paso 7: [`#40`]** Caras genéricas parametrizables: Ref visual: `games_sheet` (nueva).

*(Las listas de verificación en lote al cierre de cada fase se mantienen idénticas al Plan v5, sustituyendo `Musa` por **Meta Muse** en Fase 3.)*
