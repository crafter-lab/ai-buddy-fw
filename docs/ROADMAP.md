# Roadmap: AI buddy

Plan único de fases del firmware [crafter-lab/ai-buddy-fw](https://github.com/crafter-lab/ai-buddy-fw).

Fecha: 2026-12-02 (America/Lima). Unifica `docs/OS-BASE-SPEC.md` (sección 11) y `docs/council/LAUNCHER-PLAN-v3.md`, e incorpora lo aprendido del análisis de Watt (solo referencia). El detalle de diseño sigue en esas fuentes. Este archivo es el orden de trabajo vigente, aprobado por Ignacio.

La placa es la Waveshare ESP32-S3-Touch-AMOLED-1.75C (AMOLED redonda 466×466, tabla de particiones Q, 32 MB).

## Principios

- Toda escritura al aparato exige un OK explícito de Ignacio, un paso a la vez.
- Toda imagen se prueba en QEMU antes de pedir ese OK.
- Orca entra solo en la revisión final antes de un flash, en un bug poco claro tras un intento, en cambios de nvs, arranque o particiones, o en decisiones de diseño grandes.
- Los encargos de voz no aprueban envíos, instalaciones ni gastos. Eso pide un toque físico en el aparato.
- Este repo no lleva secretos, respaldos de flash, registros serie ni binarios de terceros.
- Watt es solo referencia. Ver la nota más abajo.

## Reglas del proyecto

Regla de Ignacio (2026-12-03): **todo lo que se pueda es código procedural en vez de assets, y tanto el código como los assets que queden se optimizan por tamaño.** Detalle y cómo contribuir en [CONTRIBUTING.md](../CONTRIBUTING.md).

1. **Procedural primero.** Caras, íconos, reloj y el cromo de la UI se dibujan en tiempo de ejecución con primitivas de LVGL (rectángulo, arco, línea, triángulo), a veces en un buffer chico de PSRAM. No se agregan PNG ni arreglos C de bitmaps nuevos. `scripts/check-size.sh --sources` falla si aparece uno.
2. **Solo se quedan los assets inevitables**: fuentes (subconjunto de glifos, 4 bpp sin compresión RLE (con 2 unidades de dibujo de LVGL la descompresión corrompe glifos), regenerables con `firmware/launcher/tools/gen_fonts.sh`) y contenido de terceros que no se puede dibujar (por ejemplo los modelos de palabra de activación de xiaozhi en `assets`).
3. **Tamaño con presupuesto por partición** (tabla Q, sin cambiar particiones). El límite duro es el tamaño de la partición; el presupuesto es el objetivo del proyecto y deja aire para Wi-Fi, audio y Fase 3.
4. **Cada cambio informa el tamaño antes y después** de la imagen. `scripts/check-size.sh <imagen.bin> factory` compara contra el presupuesto.
5. **Compilación de tamaño**: `-Os`, aserciones silenciosas, solo los widgets y fuentes de LVGL que se usan, sin SquareLine, sin demos, logs de LVGL apagados.

| Partición | Tamaño | Presupuesto | Hoy |
|---|---|---|---|
| bootloader (0x0 a 0x8000) | 32 KiB | 28 KiB | 22.4 KiB |
| `nvs` 0x9000 / `nvs_ext` 0x10000 | 16 KiB / 64 KiB | nvs_ext: 32 KiB | pocos bytes |
| `factory` 0x410000 (launcher) | 4,128,768 B | **2.50 MiB (2,621,440 B)** (subido desde 1.75 MiB en 0.5.0 para NimBLE + LittleFS) | ver CHANGELOG (0.4.9: 1,804,880 B) |
| `ota_0` 0x20000 (agentes de terceros) | 4,128,768 B | 3.6 MiB (90 %) | xiaozhi ab1: 2.84 MiB |
| `assets` 0x800000 | 8 MiB | 4 MiB en total, 256 KiB nuestros | 2.85 MiB (xiaozhi: fuente CJK 2.49 MiB, modelos de voz 0.28 MiB, emoji 0.08 MiB) |
| `storage` 0x1000000 | 16 MiB | paquetes del Store y datos de usuario | vacía |

Estado de la regla en el launcher 0.4.0-lock2: los íconos de Asistente, Ajustes y Reloj, los de Wi-Fi y batería de la barra de estado y toda la cara de bloqueo (reloj y ojos) son procedurales. Quedan como bitmaps solo los íconos de agentes y los sprites de Pana, que ya no se compilan en el build base (`AB_SHOW_AGENTS=0`) y se pasan a código en la Fase 3.

## Watt: solo referencia

[Watt, the puck](https://watt.sourabhdaroji.com/) corre en la misma placa y sirve como inspiración de uso (caras, gestos, aprobar en el aparato, emparejar girando). El repo [gizmofalcon/watt-puck](https://github.com/gizmofalcon/watt-puck) no tiene LICENSE: todos los derechos reservados.

**No se copia** su código, arte, paleta, tipografía (Nunito), textos, nombre ("Watt", "the puck") ni binarios (`watt.bin`, la app de Mac, el DMG). No se redistribuyen. El protocolo propio no imita su gramática literal de comandos.

Reutilizable **con aviso de copyright**, y solo estas piezas de terceros:

- DialKit y `dialkit-watt` (MIT). Preferible un cliente nuestro del puente.
- media-control (BSD-3).
- NimBLE y ESP-IDF (Apache-2.0).

Las ideas no tienen copyright: las reimplementamos en limpio, con nuestro código, LVGL y nuestra estética. Los UUID del Nordic UART Service son un servicio estándar; el formato de los mensajes es nuestro (JSON corto o campos tipados, no su gramática).

En QEMU, Watt arrancó desde `ota_0` bajo nuestra tabla Q (FreeRTOS en idle, sin pánico ni reinicio). Eso no cambia la licencia: no es un paquete publicable del Store salvo permiso expreso del autor, y jamás se sube su binario a este repo.

## Estado actual (2026-12-05)

- **0.4.9 (`checkpoint-20261204-resources`, 1,80 MB):** optimización de recursos (DMA interno 2×24 filas, halo A8 SDF, `AbPerf v2`, mínimo interno 101 KB en reposo / 94,6 KB en voz activa, `0 E i2s_common`).
- **0.5.0 (`checkpoint-20261204-escuchar`, 2,07 MB):** BLE NimBLE (Omi audio + NUS + LE SC passkey), `ab_audio_cap`, `ABEC` v1, LittleFS `storage` (16 MiB, tope 14 MiB), subida HTTP LAN HMAC, banner «Estoy grabando» y punto rojo con deriva en `lv_layer_sys()`.
- **0.5.1 (`checkpoint-20261204-escuchar-051`, 2,07 MB):** hotfix Opus (`out_len >= 180` en búfer 256 B) y recorte RAM opción A (`draw_buf` 20 filas, Wi-Fi 6/4, BA 4/4) → mínimo interno real `49,260 B` (> 45 KB meta) con BLE activo + Opus Codec 21 + LittleFS + HTTP LAN; drenado offline validado con sesiones reales (`9b93` 23 s y `1a40` 7 min 13 s, 87/87 chunks).
- **0.5.2 (`checkpoint-20261205-escuchar-052`, 2,07 MB, activa en `factory 0x410000`):** pantalla Escuchar muestra estado del puente (`/v1/health` OK/caído) y cola pendiente en LittleFS manteniendo «Estoy grabando» y punto rojo; supresión del transitorio inicial de 200 ms del ES7210 y ganancia PGA +34,5 dB; telemetría `esc status` con `br=` y `batt=`.
- **Decisión de hoy (2026-12-05): App de escritorio multiplataforma (`desktop-app/`, Tauri 2)** en Rust + UI web (`docs/hub-architecture.md`) como **Hub único** (macOS → Windows → Android → iOS) donde todas las apps túnel viven como módulos enchufables; hoy supervisa el sidecar `bridge.py` + BLE (`tauri-plugin-blec`), ASR local `faster-whisper medium int8` con AGC, resumen local Ollama (`qwen3.5:4b`) + respaldo extractivo, y escritor Notion estrictamente en `dry-run`.
- **Rama `voice-mcp-f1`:** sigue **sin flashear** en el equipo (pendiente de integrar tras cerrar base de Etapa 2 + Hub).
- **Aparte — Bootloader safe-exit (`Y-lite`):** revisado y listo en `firmware/launcher/ylite/`, **espera OK explícito de Ignacio para escribir `0x0`**.
- El Asistente (xiaozhi) sigue como firmware aparte en `ota_0`, como referencia viva.
- Herramientas: `tools/host-preview/` genera las caras y pieles como PNG en segundos; QEMU queda para la comprobación final antes de flashear.

## Clasificación por tipo de app y orden de trabajo (2026-12-05)

Esta tabla resume el mapa completo por tipo de app en orden de trabajo, con su estado real (sin marcas de terceros).

| # | Tipo de app | Qué incluye | Estado real |
|---|---|---|---|
| **1** | **Del OS (nativas)** | Anillo launcher, Ajustes (Wi-Fi, brillo, volumen, idioma, reloj, acento, giroscopio NVS), barra redonda, SNTP, caras v4 + selector de estilo, sonidos de anillo v2, xiaozhi por BOOT | **Hecho en 0.4.x–0.5.2** (base estable). **Pendiente núcleo Etapa 2:** lectura real del giroscopio QMI8658 (ruido `gz` + gestos), plan de energía real (atenuar 15 s, OFF/light sleep, pausa USB, verificar IRQ AXP2101), ciclo de botón lateral (temporizador/dados), menú PWR largo, Ajustes > Almacenamiento, `voice-mcp-f1` (sin flashear) |
| **2** | **App de escritorio multiplataforma (Hub)** | Tauri 2 (Rust + UI web): **Mac primero → Windows después**. Núcleo Hub único con interfaz de módulos (`docs/hub-architecture.md`), supervisión de sidecar `bridge.py`, Login Item, BLE multiplataforma (`tauri-plugin-blec`), instalador/actualizador futuro respetando tabla Q | **En curso (0.5.2):** base Tauri 2 compilada en macOS (`desktop-app/`), sidecar supervisado + `/v1/health` + módulo `escuchar` activo + Notion `dry-run`. **Pendiente:** probar BLE con passkey en vivo, compilar Windows, migrar puente a Rust, túnel WSS |
| **3** | **App móvil** | Misma base Tauri 2 (**Android primero → iOS después**): emparejamiento BLE, uso sobre hotspot en la calle, relevo de audio a auriculares Bluetooth (A2DP) | **Pendiente** (después de cerrar escritorio Mac + Windows) |
| **4** | **Apps túnel (módulos del Hub)** | Todas corren como módulos del Hub sobre un único endpoint: **Escuchar** (Omi BLE + HTTP LAN HMAC + Whisper/Ollama + borrador Notion), **Terminal** (PTY en host + grilla ANSI), **Lector** (texto + máx 1 imagen 466 px), **Beeper** (chats texto, envío con toque), **IoT / Home Assistant** (control local, acciones sensibles con toque), **Panel de uso** | **Escuchar: en curso (0.5.2 activo en equipo + Hub; falta aprobación del primer resumen para Notion y prueba BLE en vivo).** **Terminal, Lector, Beeper, IoT/HA, Panel de uso: registrados en el Hub como `planned`** (requieren túnel WSS + renderizador de documentos UI) |
| **5** | **App Store de MCPs** | Catálogo de conectores MCP compartidos en el Hub (Composio, Maritime, otros MCP); **el buddy expuesto como servidor MCP (`self.*`)** para los agentes; autorización por toque físico (**la voz nunca conecta ni aprueba**) | **Pendiente** (diseño en backlog; `voice-mcp-f1` sin flashear; sin tokens en el aparato) |
| **6** | **Juegos** | Mascota tipo PokePET con skins de agentes, Echo (Tilt-a-tron), apps de fidget (laberinto gyro, spinner, burbujas), mascota/Tamagotchi por voz, juego redondo offline mínimo | **Pendiente** (después de Hub + giroscopio + apps base). **Aparcados:** Dragon Radar, Pokéwalker. **Solo overlay privado (GPL):** retro-go |

> **Bootloader safe-exit (aparte):** la salida universal a nivel bootloader (`Y-lite`) sigue **a la espera del OK explícito de Ignacio para escribir `0x0`**. Nunca se escribe `0x0` sin su confirmación directa.

## Orden de fases

| Fase | Qué | Imagen de referencia |
|---|---|---|
| **1. Base del OS** | Brookesia 0.8 (o 0.6 si el spike falla), xiaozhi como app, gesto Home, salida universal sin depender de GPIO0 | spike 0.8, o continuar el linaje 0.3.x / 0.4.0 |
| **2. Bloqueo, estados y energía** | Reloj configurable, cara RoboEyes blanca y jugetona, ciclo de caras con el botón, PWR bloquea, BOOT escucha, PIN después | build de caras y energía |
| **3. Apps base** | App de agentes (tap-hablar-tap y aprobaciones en el aparato), túnel WSS, Entorno IA | 0.4.x + router en el box |
| **4. Apps túnel** | Modo Escuchar (protocolo Omi + Minutes en el Mac, micrófono compartido con xiaozhi), Beeper, lector (clientes delgados) | mismo launcher + documentos de UI |
| **5. App Store** | Niveles puente, script y firmware completo; instalador web después | catálogo fuera del aparato |
| **6. Juegos de agentes** | Mascota tipo PokePET con skins de los agentes (issue #2), Tilt-a-tron con todos sus juegos (issue #3) | paquetes del Store |

Aparcado: Mi Band 5 vía Gadgetbridge (issue #1); puerto a un smartwatch ESP32.

## En GitHub

- Tablero del proyecto: [crafter-lab/projects/1](https://github.com/orgs/crafter-lab/projects/1) (público). Hay vistas Tabla, Tablero y Roadmap, más una vista filtrada por cada milestone. La API no deja agrupar una vista por milestone; en el Tablero se puede agrupar a mano (Group by → Milestone). La vista Roadmap usa fechas: como los milestones no tienen fecha límite, esa vista puede verse vacía.
- Milestones: [1. Base del OS](https://github.com/crafter-lab/ai-buddy-fw/milestone/1) · [2. Bloqueo, estados y energía](https://github.com/crafter-lab/ai-buddy-fw/milestone/2) · [3. Apps base](https://github.com/crafter-lab/ai-buddy-fw/milestone/3) · [4. Apps túnel](https://github.com/crafter-lab/ai-buddy-fw/milestone/4) · [5. App Store](https://github.com/crafter-lab/ai-buddy-fw/milestone/5) · [6. Juegos de agentes](https://github.com/crafter-lab/ai-buddy-fw/milestone/6) · [Parked](https://github.com/crafter-lab/ai-buddy-fw/milestone/7)
- Las issues de cada entregable y de cada incógnita están enlazadas más abajo. Las issues ya existentes ([#1](https://github.com/crafter-lab/ai-buddy-fw/issues/1)), ([#2](https://github.com/crafter-lab/ai-buddy-fw/issues/2)) y ([#3](https://github.com/crafter-lab/ai-buddy-fw/issues/3)) no se reescribieron: solo cambiaron etiqueta y milestone.


---

## Fase 1. Base del OS

### Objetivo

Dejar una base de sistema estable, tipo teléfono en disco redondo: Home, Ajustes, barra de estado, Asistente dentro del launcher. Nadie se queda atrapado en una app.

### Entregables

- Spike de **esp-brookesia 0.8** (System Core + System Super) en IDF 6.x para la 1.75C, tabla Q (`factory` de 0x3f0000 en 0x410000). ([#4](https://github.com/crafter-lab/ai-buddy-fw/issues/4))
- **Respaldo:** si el spike no pasa, se sigue con Brookesia 0.6 (linaje del launcher 0.3.0 / 0.4.0) con las mismas funciones de esta fase. ([#5](https://github.com/crafter-lab/ai-buddy-fw/issues/5))
- **xiaozhi como app** dentro del launcher (`brookesia_agent_xiaozhi` 0.8.x). Se abandona el parche de cambio de ranura (ab2). El parche ab1 queda solo como imagen de recuperación. ([#6](https://github.com/crafter-lab/ai-buddy-fw/issues/6))
- **Gesto Home:** deslizar hacia arriba desde el borde inferior, en un overlay del sistema, desde cualquier app (incluido el Asistente). Gesto atrás desde el borde izquierdo; recientes al deslizar y mantener. ([#7](https://github.com/crafter-lab/ai-buddy-fw/issues/7))
- **Salida universal** al launcher o al bloqueo que **no dependa de GPIO0 / BOOT**. PWR corto lleva a LOCK desde cualquier app propia. El desliz a Home no puede ser opcional ni quedar en manos de la app. ([#8](https://github.com/crafter-lab/ai-buddy-fw/issues/8))
- Conservar lo ya estable en 0.3.0-base2 al portar a 0.8: Ajustes en español (Wi-Fi, brillo, volumen, Acerca de), barra de estado redonda (reloj, Wi-Fi, batería dentro del círculo), SNTP America/Lima. ([#9](https://github.com/crafter-lab/ai-buddy-fw/issues/9))
- Contrato de app: Home lo decide el sistema; una sola app en primer plano; trabajo de flash en una tarea obrera, no en la tarea de LVGL. ([#10](https://github.com/crafter-lab/ai-buddy-fw/issues/10))

### Listo cuando

- El spike 0.8 arranca en QEMU sin pánico, o queda documentado el no-go y el plan 0.6 con fecha.
- La imagen de `factory` cabe en 0x3f0000 con al menos 10 % libre.
- Deslizar a Home desde el Asistente (y desde Ajustes) vuelve al launcher en menos de 1,5 s, en cualquier estado de la app.
- PWR corto desde el Asistente lleva a LOCK **sin usar BOOT**.
- 20 idas y vueltas al Asistente sin reinicio no deseado. 10 entradas y salidas seguidas de cualquier app del sistema, sin pánico.
- 30 min en Home + Ajustes sin pánico. Heap interno libre ≥ 40 KB en reposo. Se registra la PSRAM libre.
- Tras conectar Wi-Fi, el reloj de la barra queda en hora de Lima en ≤ 30 s.
- El parche de cambio de ranura ya no es el camino normal del Asistente.

### Incógnitas

- Veredicto del spike 0.8: tamaño frente a la ranura, cáscara cuadrada en panel redondo, techo de RAM interna (audio, Opus, AFE, Wi-Fi y TLS). ([#42](https://github.com/crafter-lab/ai-buddy-fw/issues/42))
- Si hace falta mover pilas y buffers de mbedtls a PSRAM para que xiaozhi quepa como app. ([#43](https://github.com/crafter-lab/ai-buddy-fw/issues/43))
- Cómo forzar la salida de un firmware de terceros en una ranura que ignore PWR (queda atado a la fase 5). En las apps del launcher, PWR y el gesto bastan. ([#44](https://github.com/crafter-lab/ai-buddy-fw/issues/44))

---

## Fase 2. Bloqueo, estados y energía

### Objetivo

El aparato arranca en un reloj siempre visible, no en el launcher. Las caras se eligen en Ajustes y se recorren con el botón. PWR bloquea, BOOT escucha. El PIN no entra en esta fase.

### Entregables

- Estados: OFF, LOCK, LAUNCHER, APP. El arranque va a LOCK. El launcher se alcanza desde el bloqueo (desliz o toque). ([#11](https://github.com/crafter-lab/ai-buddy-fw/issues/11))
- **Ajustes > Reloj:** estilo **analógico B/N** o **digital**; segundos sí o no (apagados por defecto); brillo de siempre encendido; tiempo de la cara; acción del toque. ([#12](https://github.com/crafter-lab/ai-buddy-fw/issues/12))
- Reloj analógico: fondo negro, manecillas y 12 marcas blancas, sin búfer a pantalla completa, redibujo 1 Hz o 1/min si no hay segundos, desplazamiento de 1 a 2 px por minuto contra el quemado del AMOLED. ([#13](https://github.com/crafter-lab/ai-buddy-fw/issues/13))
- Reloj digital (layout de referencia en 466×466): HH y MM apilados a la izquierda, grandes; a la derecha icono del tiempo, fecha `MM·DD` y temperatura. El tiempo y la temperatura llegan **solo por el puente**; si no hay datos, se ocultan. Variante AOD: sin icono de color y sin temperatura, dígitos y fecha en gris claro, el resto negro. Subconjunto LVGL de dígitos más `·°:`. ([#14](https://github.com/crafter-lab/ai-buddy-fw/issues/14))
- **Cara RoboEyes blanca**, reimplementada en limpio (ver licencia abajo): por defecto alegre y juguetona, con parpadeos y miradas en reposo. Ánimos ligados al estado del agente (escuchar, pensar, listo, error, espera de aprobación). ([#15](https://github.com/crafter-lab/ai-buddy-fw/issues/15))
- El **botón lateral recorre caras**, al estilo de Watt pero con implementación propia: reloj, cara, temporizador de enfoque, dados. Tiempos de transición: usar como partida los valores de referencia de la sección de aprendizajes. ([#16](https://github.com/crafter-lab/ai-buddy-fw/issues/16))
- PWR corto: de cualquier estado a LOCK (pantalla encendida); en LOCK, a OFF. PWR largo (~1,5 s): menú de apagado. El corte forzado a 4 s ya está en el hardware. ([#17](https://github.com/crafter-lab/ai-buddy-fw/issues/17))
- BOOT corto en LOCK o LAUNCHER: abre el Asistente y empieza a escuchar. En una app, dispara la acción declarada en el manifiesto.
- Plan de energía: atenuar a los 15 s sin toque (salvo el Asistente mientras escucha); LOCK a brillo bajo; OFF apaga el AMOLED y pasa a light sleep cuando no hay trabajo. USB presente pausa el apagado. Sin barridos de Wi-Fi en LOCK ni OFF. ([#18](https://github.com/crafter-lab/ai-buddy-fw/issues/18))
- **PIN: después**, no en esta fase.
- Giroscopio QMI8658: medir el ruido de gz en el aparato antes de fijar el detent. En esta fase, gestos que vivan en las caras (agitar para los dados, giro para el temporizador). Levantar como puntero y voltear para silenciar se cierran en la fase 3, junto al canal con el Mac. ([#19](https://github.com/crafter-lab/ai-buddy-fw/issues/19))

**Licencia de la cara:** RoboEyes (FluxGarage) es GPL-3.0. Copiar su código haría GPL-3.0 todo el firmware. Nuestra cara es una reimplementación en limpio del aspecto, a partir de la descripción pública de formas y ánimos, sin leer ni copiar el fuente. Se mantiene así, o se decide de forma explícita licenciar el firmware como GPL-3.0.

### Listo cuando

- En Ajustes > Reloj se puede elegir analógico o digital y segundos sí o no; el cambio se ve al volver a LOCK y sobrevive un reinicio.
- El digital respeta el layout de referencia (HH/MM a la izquierda, icono + `MM·DD` + temperatura a la derecha). La variante AOD no muestra icono de color ni temperatura.
- La cara por defecto es la alegre: en 60 s de reposo se ve al menos un parpadeo y una mirada. Un toque o un saludo dispara un ánimo juguetón (risa o salto).
- El botón lateral recorre reloj, cara, temporizador y dados, en bucle, y vuelve a la cara elegida en Ajustes tras un tiempo de espera.
- **Apps de fidget (Ignacio, 4 dic; sin implementar; movidas para después de app de Mac + giroscopio + apps base, t1189u):** laberinto con bolita que se mueve inclinando el giroscopio (QMI8658); fidget spinner que gira con el dedo por el borde, con inercia; burbujas para reventar con el touch, con sonido (ES8311) como feedback (la placa no tiene motor de vibración en el esquemático revisado; confirmar). Dibujadas por código, dentro del presupuesto. Referencias de Ignacio (sin verificar): https://www.instagram.com/whatsabilly/ y https://www.instagram.com/p/DgVk2olTyjW/.
- PWR corto desde Home o desde una app lleva a LOCK. BOOT corto desde LOCK abre el Asistente en escucha.
- LOCK nunca deja la pantalla en negro vacío: el reloj sigue visible (AOD o reloj mínimo).
- Hay medición de corriente o, como mínimo, un registro de que PWR despierta el aparato (IRQ del AXP2101 o el camino equivalente).
- 30 ciclos de LOCK ↔ launcher ↔ app dejan el heap interno a menos de 2 KB del valor de partida.

### Incógnitas

- Si la IRQ del AXP2101 llega a un GPIO del ESP32 (hace falta para despertar con PWR en light sleep). ([#45](https://github.com/crafter-lab/ai-buddy-fw/issues/45))
- Consumo real en LOCK y OFF (medición con amperímetro USB, en el lado de Ignacio). ([#46](https://github.com/crafter-lab/ai-buddy-fw/issues/46))
- Umbral de detent del gyro (medir ruido de gz antes de fijarlo). ([#47](https://github.com/crafter-lab/ai-buddy-fw/issues/47))
- Si el conjunto juguetón de la cara y el digital ya cableados en el prototipo entran en el presupuesto de flash con el subconjunto de fuentes. ([#48](https://github.com/crafter-lab/ai-buddy-fw/issues/48))

---

## Fase 3. Apps base

### Objetivo

Hablar con los agentes y aprobar lo que piden, en el aparato, por un túnel directo. El entorno de IA se elige en Ajustes.

### Entregables

- **App de agentes** (tap-hablar-tap). Estados visibles: Listo, Escuchando, Enviando, Esperando, Respuesta, Error (motivo corto), Sin conexión. ([#20](https://github.com/crafter-lab/ai-buddy-fw/issues/20))
- **Voz a texto en el host** (Mac o box), no en el aparato. Al agente solo llega texto. Autostop de partida: 20 s de silencio o 5 min en total. Deslizar descarta lo dicho, sin dejar registro de contenido. ([#21](https://github.com/crafter-lab/ai-buddy-fw/issues/21))
- **Hook genérico de aprobación** para todos los agentes, al estilo de un `PermissionRequest` (como el de Claude Code, reimplementado por nosotros): el aparato muestra el comando o la acción; tocar permite; girar atrás deniega; si nadie responde, el hook no decide (falla seguro) y el agente pregunta como siempre. Los encargos de voz no aprueban nada. ([#22](https://github.com/crafter-lab/ai-buddy-fw/issues/22))
- **Túnel WSS directo** al puente (decisión D6), con autenticación por dispositivo. El token vive fuera del repo y no se imprime. ([#23](https://github.com/crafter-lab/ai-buddy-fw/issues/23))
- **Ajustes > Entorno IA:** primarios = Maritime (Linux Bots + Android remoto), el Mac de Ignacio, el ordenador de Grok Bot. Cua solo como caja aislada opcional en el Mac, apagada por defecto. ([#24](https://github.com/crafter-lab/ai-buddy-fw/issues/24))
- **Protocolo de línea propio** sobre BLE estilo NUS (y/o el mismo WSS del puente): mensajes cortos con tipo y campos, no la gramática de Watt. Cada evento de entrada cabe en poco más de 20 B. ([#25](https://github.com/crafter-lab/ai-buddy-fw/issues/25))
- **Emparejamiento ECDH P-256:** el aparato muestra números y se confirman girando hasta cada uno (SAS), o un QR que lee el Mac. 3 intentos. Reconexión con desafío HMAC. Entrada a emparejar: mantener la pantalla ~2 s o una acción en Ajustes. ([#26](https://github.com/crafter-lab/ai-buddy-fw/issues/26))
- Gestos de aparato ya medidos como lenguaje de entrada: girar, levantar como puntero, voltear para silenciar (reimplementados, con nuestra estética). ([#27](https://github.com/crafter-lab/ai-buddy-fw/issues/27))
- Historial reciente por agente, visible sin red. Canal de enrutado: xiaozhi + router del box (`hablar_con_agente` / `respuesta_agente`), no un hook atado a un solo proveedor. ([#28](https://github.com/crafter-lab/ai-buddy-fw/issues/28))
- Opcional, no bloqueante: un helper propio de Mac (no Watt) que hable nuestro protocolo o el WSS, para hooks locales. ([#29](https://github.com/crafter-lab/ai-buddy-fw/issues/29))

La plantilla de agentes prevista (se pueden ir cerrando uno a uno): Grok Bot, Orca, Pana/Hermes, T3 Code, Instinct, Cue, OpenBot. El primero en extremo a extremo es Grok Bot.

### Listo cuando

- Tap-hablar-tap con Grok Bot: la respuesta se lee y se guarda en el historial en ≤ 60 s; si el box no está, "Sin conexión" en ≤ 5 s.
- Una petición de aprobación aparece en el aparato, se ve el comando, un toque permite y un giro atrás deniega. Si se ignora, el agente no queda aprobado por silencio.
- El STT corre en el Mac o el box; en el tráfico hacia el agente solo se observa texto.
- Se empareja un dispositivo por giro a los números o por QR, y se reconecta sin repetir el emparejado. A los 3 fallos, hay que empezar de nuevo.
- En Entorno IA se ven y se seleccionan Maritime, el Mac y el box. Cua aparece apagada por defecto.
- El gesto de voltear silencia (o muestra el estado de silencio) en una prueba controlada; levantar puede actuar como puntero o se documenta como aplazado si falta el driver del Mac.
- 30 entradas y salidas de la app de agentes no fugan más de 2 KB de heap interno.

### Incógnitas

- Dónde vive el historial: en almacenamiento del launcher (recomendado para empezar, sin servicio expuesto) o en un relay autenticado (hace falta OK, porque implica un servicio alcanzable). ([#49](https://github.com/crafter-lab/ai-buddy-fw/issues/49))
- Con xiaozhi ya dentro del launcher, el esquema viejo "escribir y volver de `ota_0`" deja de aplicar: hay que definir el bus interno de historial. ([#49](https://github.com/crafter-lab/ai-buddy-fw/issues/49))
- Orden y alcance de los agentes tras Grok Bot; sesiones en lista blanca (Orca) y perfiles restringidos (Hermes), solo con datos que dé Ignacio. ([#50](https://github.com/crafter-lab/ai-buddy-fw/issues/50))
- Helper de Mac: ¿entra en esta fase o después? ([#51](https://github.com/crafter-lab/ai-buddy-fw/issues/51))
- Puerto, empaquetado y API estable del hook genérico (el de referencia es un evento tipo `PermissionRequest` en local, falla seguro). ([#52](https://github.com/crafter-lab/ai-buddy-fw/issues/52))

---

## Fase 4. Apps túnel

### Objetivo

Modo Escuchar, Beeper y un lector ligero en el aparato, como clientes delgados. El aparato dibuja y dicta; el puente hace el trabajo.

### Entregables

- Un renderizador genérico de documentos de UI (lista, texto, botón, imagen, progreso) sobre el túnel WSS de la fase 3. Es también el nivel "puente" del Store. ([#30](https://github.com/crafter-lab/ai-buddy-fw/issues/30))
- **Modo Escuchar (protocolo Omi + Minutes en el Mac, micrófono compartido con xiaozhi):** decidido el 4 dic 2026 (Ignacio, t1201u y decisiones 14:35 Lima). Reemplaza al antiguo cliente de Granola. ([#31](https://github.com/crafter-lab/ai-buddy-fw/issues/31))

  **Producto (cerrado)**
  - Activación a mano, desde el launcher (app «Escuchar» en el anillo) o con un gesto deliberado (el gesto concreto, tras medir el ruido de `gz`, issue #47). Nunca siempre encendido ni por palabra clave. El micrófono de Escuchar solo se abre mientras el modo está activo.
  - Consentimiento: al iniciar una sesión, el equipo muestra el aviso «Estoy grabando».
  - Sesión de 4 h como máximo; se detiene sola al 10 % de batería (`reason=max_duration` o `reason=battery`).
  - Opus códec 21, 16 kHz mono, tramas de 20 ms, 32 kb/s VBR, complejidad 3, DTX y FEC apagados (unos 70 min sin conexión en 16 MiB de `storage`; unos 35 min si el tope de Escuchar es 8 MiB) [estimado].
  - Mientras graba: punto rojo en el borde, en la capa superior de LVGL, visible también en bloqueo y en AOD mínimo; deriva de 1–2 px contra el quemado. Cara atenta (ánimo de escuchar sostenido). El punto no se puede ocultar mientras hay captura.
  - Transporte (cerrado 14:35 Lima): el audio sale por **BLE**, o por **Wi-Fi solo al puente emparejado en la red local (con HMAC)**. Nunca a xiaozhi.me ni a internet.
  - Notas (cerrado 14:35 Lima): el Markdown de Minutes se queda en el Mac. A Notion va solo un resumen al **Meetings Ledger existente** (base `Voice Notes`, `Source = Escuchar`, título `{Escuchar} …`, dedupe por `Source + External ID = session_id`, resumen y acciones bajo `H2 Resumen`; sin crear base nueva), nunca la transcripción completa. El primer resumen se le muestra a Ignacio y no se escribe en Notion sin su sí explícito.
  - El audio crudo se borra 7 días después de transcribirlo (existe el Markdown). Si la transcripción falla, se conserva y se avisa. En el aparato, el pendiente se borra cuando el puente confirma la sincronización.
  - Una sola conexión BLE a la vez, hasta medir la RAM con BLE activo.

  **Contrato con el puente (escuchar-if-v1)**
  - BLE, ruta principal: servicio de audio Omi (`19B10000-E8F2-537E-4F6C-D104768A1214`, datos `…0001`, códec `…0002` = 21), cabecera de 3 bytes (contador uint16 LE + índice) y payload Opus. Solo está anunciado mientras Escuchar graba. Enlace cifrado con passkey (LE Secure Connections). El control va por el protocolo de línea del aparato (JSON UTF-8 en una línea): `escuchar.start`, `escuchar.mark` (pausa o marca de TTS del buddy), `escuchar.pause`, `escuchar.stop`, y del puente `escuchar.ack` y `escuchar.cursor`.
  - Identificador de sesión: `esc-YYYYMMDDTHHMMSSZ-<4 hex>`. No usar ni registrar el id del puck emparejado.
  - Sin conexión y al reanudar tras una caída: chunks `ABEC` v1 de 250 tramas (5,000 s, unos 20 KB) [estimado], numerados con `seq` uint32 desde 0. El puente expone un cursor (`next_seq`) y acepta `PUT` idempotentes. El detalle binario, los endpoints locales y el HMAC están en el diseño del lado fuera del equipo (box: `escuchar-backend/DESIGN.md`).
  - Subida Wi-Fi local (aprobada 14:35 Lima): solo al puente ya emparejado en la LAN (con HMAC-SHA256 en `X-AB-Mac`), nunca a un host público ni a xiaozhi.me. Sin conexión, el firmware escribe `ABEC` en `storage` y los vacía al reconectar usando el cursor.
  - Durante el TTS del buddy (el launcher no tiene AEC): marcar y no transcribir esa pista. AEC queda para después.

  **Lado fuera del equipo (paso A, sin tocar el firmware; lo lleva Grok Bot)**
  - Un cliente de puente (hoy un prototipo en el box; en producto, el Mac) decodifica Opus a PCM 16 kHz, escribe un WAV por sesión (Minutes acepta WAV; el soporte de Opus en OGG de Minutes sigue sin verificar) y, si Minutes está instalado, lo deja en su bandeja.
  - Transcripción local: Minutes en el Mac, o faster-whisper en el box (modelos ya presentes, sin red y sin cuentas nuevas). Sin diarización de locutor en v0 (cortes por pausa solamente).
  - Job de borrado a 7 días y borrador de Notion en Meetings Ledger (`Voice Notes`), nunca un escrito automático.
  - El prototipo del 4 dic 2026 en el box ya recorre muestra sintética → ABEC → reanudación → transcripción → resumen → borrador. No se midió en el aparato.

  **Firmware (pasos B y C, lote 0.5.0)**
  - B1. Servicio único de captura, dueño del micrófono; GATT de audio estilo Omi sobre NimBLE; aviso «Estoy grabando», punto rojo con deriva y cara atenta; límites autónomos de 4 h y 10 % de batería. Si el enlace cae, se pausa, se avisa y se reanuda con el cursor; no se tira la sesión.
  - B2. Modo dual: un anillo PCM en PSRAM de bloques de 20 ms; Escuchar consume siempre; xiaozhi solo durante un turno abierto. Preferible un solo encoder y recosido 3×20 ms → 60 ms para xiaozhi, si el repaquetizador y el servidor lo aceptan [no verificado]. Si no, segundo `esp_opus_enc` en PSRAM.
  - C. Buffer sin conexión en `storage` (LittleFS), formato ABEC, mismos límites de 70 min / 35 min de arriba, y subida Wi-Fi local autenticada por HMAC al puente emparejado en LAN.

  **Listo cuando**
  - Se inicia y se detiene a mano, muestra «Estoy grabando», el punto rojo (con deriva) se ve en todas las pantallas y la cara pasa a atenta. Nunca arranca solo. Corta solo a las 4 h o al 10 % de batería.
  - Una sesión de 30 min llega al puente sin huecos irrecuperables, queda como WAV (y Markdown de Minutes si corre en el Mac) y se transcribe en local.
  - El resumen se le muestra a Ignacio; no se escribe en Notion sin su sí. El escrito, cuando exista, va al Meetings Ledger (`Voice Notes`) y no lleva la transcripción.
  - El audio crudo con más de 7 días desde su transcripción ya no está en el puente ni en la bandeja.
  - Un turno de xiaozhi a mitad de grabación funciona, la grabación sigue y el TTS queda marcado.
  - Se cumplen los criterios de memoria y CPU medidos en el aparato con `AbPerf v2`: mínimo interno ≥ 40 KB con BLE prendido y grabando (≥ 25 KB en modo dual si aplica, objetivo mantener ≥ 40 KB), sin fuga mayor a 2 KB tras 30 ciclos, ninguna trama de 20 ms que tarde más de 40 ms en codificarse, y fps de la cara medidos mientras graba.

  **Incógnitas que siguen abiertas**
  - Si el repaquetizador está disponible y si el servidor de xiaozhi acepta un paquete de 3 tramas (en `esp_audio_codec` actual no se expone `opus_repacketizer`, así que el camino seguro inicial es un segundo `esp_opus_enc` en PSRAM).
  - Si cerrar el micrófono de `esp_codec_dev` afecta al I2S del altavoz.
  - Si el controlador BLE desde flash aguanta escrituras de flash en `storage` a la vez (paso C, con `SPIRAM_XIP_FROM_PSRAM=y`).
  - Coste real de RAM interna y flash de NimBLE en *este* launcher (los 35 a 70 KB de RAM salen de terceros; en flash `0.4.9` está a 30 KB del presupuesto blando de 1,75 MiB aunque el slot es de 4,13 MiB) [no verificado aquí].
  - Si Minutes decodifica Opus dentro de OGG. Mientras no se sepa, el puente escribe WAV.
  - El gesto de activación, tras la medición de `gz`.
- **Beeper:** lista de chats, últimos mensajes (solo texto), dictar una respuesta; **enviar exige un toque** en el aparato. El token de Beeper no sale del puente ni entra en este repo. ([#32](https://github.com/crafter-lab/ai-buddy-fw/issues/32))
- **Lector:** el puente trae la URL, extrae el texto legible y devuelve páginas de texto más, como máximo, una imagen ya escalada a 466 px. Enlaces numerados, se abren con un toque. No hay motor de navegador ni JavaScript en el aparato. ([#33](https://github.com/crafter-lab/ai-buddy-fw/issues/33))
- Cualquier envío o acción hacia afuera pide toque físico. Los encargos de voz no confirman.

### Listo cuando

- Las tres apps abren, muestran un estado "Sin conexión" si el puente no está, y vuelven al launcher con el gesto Home en < 1,5 s.
- En Beeper (o un doble de prueba), un envío no sale sin toque de confirmación, y un encargo de voz no lo salta.
- Una página de lector (texto + como máximo una imagen) se pinta sin colgar el aparato; la imagen no supera el tope de ~150 KB.
- 30 ciclos abrir/cerrar no fugan más de 2 KB de heap interno.
- Ningún secreto de esos servicios aparece en el firmware ni en el repo.

### Incógnitas

- Tamaño final del renderizador genérico en flash y RAM. ([#53](https://github.com/crafter-lab/ai-buddy-fw/issues/53))
- Formato exacto del documento de UI (se propone JSON declarativo de pocos KB por pantalla). ([#53](https://github.com/crafter-lab/ai-buddy-fw/issues/53))
- Qué cuenta como "N mensajes" por chat y la lista blanca de operaciones en el puente. ([#54](https://github.com/crafter-lab/ai-buddy-fw/issues/54))

---

## Fase 5. App Store

### Objetivo

Instalar apps después de que la base esté estable, en tres niveles, con firma y catálogo fuera del aparato.

### Entregables

- Tres niveles: ([#34](https://github.com/crafter-lab/ai-buddy-fw/issues/34))
  - **Puente:** la UI se pinta desde documentos que manda el puente. Sin código nativo nuevo. Primeras en salir (Modo Escuchar, Beeper, lector, consolas de agentes).
  - **Script:** paquete (Lua o JS, WASM después) en un runtime acotado, heap en PSRAM, sin acceso crudo a flash ni nvs.
  - **Firmware completo:** una imagen entera para una ranura. Caso raro, con desgaste y tiempo de copia. Watt es el **primer candidato** de este nivel, solo si el autor lo permite y el build respeta la tabla Q (no sustituye la nuestra). Sin ese permiso, el mecanismo se prueba con imágenes nuestras.
- Formato de paquete (propuesta `.abp`), firma ECDSA P-256, permisos concedidos con un toque al instalar, instalación atómica y un rollback. ([#35](https://github.com/crafter-lab/ai-buddy-fw/issues/35))
- Catálogo fuera del aparato (`index.json` en un Release o Pages de `crafter-lab`, o en el box). El puente filtra compatibilidad y descarga; el aparato verifica hash y firma. ([#36](https://github.com/crafter-lab/ai-buddy-fw/issues/36))
- Contrato de **salida universal** para el nivel firmware completo: el paquete documenta y respeta un retorno al launcher que no dependa de GPIO0 (por ejemplo PWR, o una política de `otadata`). Si un firmware de terceros la ignora, no se publica en el catálogo. ([#37](https://github.com/crafter-lab/ai-buddy-fw/issues/37))
- **Instalador web** (Chrome/Edge Web Serial, estilo esp-web-tools): después de que el Store esté en pie. Grabar sigue exigiendo OK explícito. ([#38](https://github.com/crafter-lab/ai-buddy-fw/issues/38))

### Listo cuando

- Se instala, abre y desinstala al menos una app de nivel puente, sin reiniciar, con diálogo de permisos y firma válida. Un paquete con firma mala se rechaza.
- Una app script de prueba (puede ser un juego mínimo o un hola mundo) corre acotada y no escribe fuera de su cupo.
- Un ensayo de firmware completo (imagen nuestra, en QEMU primero) ocupa la ranura y **vuelve al launcher** por el camino documentado, sin borrar otadata a mano y sin usar GPIO0 como única salida.
- El catálogo se lista en el aparato. La voz no puede instalar ni conceder permisos.
- Watt no aparece como paquete nuestro, ni su binario está en el repo. Si algún día entra, es con permiso del autor y un build compatible con la tabla Q.

### Incógnitas

- Quién aloja el catálogo y quién puede publicar (hace falta decisión de Ignacio). ([#55](https://github.com/crafter-lab/ai-buddy-fw/issues/55))
- Custodia de la clave de firma. ([#56](https://github.com/crafter-lab/ai-buddy-fw/issues/56))
- Permiso del autor de Watt, o se descarta como entrada del Store y solo queda la referencia de uso. ([#57](https://github.com/crafter-lab/ai-buddy-fw/issues/57))
- Cómo imponer la salida universal si un binario de terceros ignora PWR (¿solo política de catálogo, o algo en bootloader/PMU?). ([#44](https://github.com/crafter-lab/ai-buddy-fw/issues/44))
- Cambiar `storage` a LittleFS en el primer montaje (no exige cambiar la tabla). ([#58](https://github.com/crafter-lab/ai-buddy-fw/issues/58))
- D8 decía "primero apps puente": encaja con este plan (se publican primero), no abre un cuarto nivel.

---

## Fase 6. Juegos de agentes, como apps del Store

> Movida para después de la app de Mac, el giroscopio y las apps base (t1189u).

### Objetivo

Los juegos se instalan como paquetes, no van soldados al OS. Están basados en agentes, no son un puerto de los minijuegos de Watt.

### Entregables

- **Mascota tipo PokePET** con skins de los agentes de Ignacio (([#2](https://github.com/crafter-lab/ai-buddy-fw/issues/2))). La actividad de los agentes (encargos resueltos, rachas) puede alimentar a la mascota. Arte propio, sin sprites con marca ajena.
- **Tilt-a-tron**, con todos sus juegos (([#3](https://github.com/crafter-lab/ai-buddy-fw/issues/3))), como paquetes del Store.
- Un juego redondo **offline** cuando el puente no está (idea: pong circular u otro mínimo), para que el aparato no quede mudo. ([#39](https://github.com/crafter-lab/ai-buddy-fw/issues/39))
- Pocas **caras genéricas parametrizables** nuestras (bola, medidor, panel, radar) que un juego script pueda manejar por mensajes. No se portan Torch, Pants, Catch, Tasks, Hamlet ni Tower. ([#40](https://github.com/crafter-lab/ai-buddy-fw/issues/40))
- Ideas anteriores (podómetro con la IMU, un radar de encargos pendientes) pueden alimentar la mascota o una cara nuestra. Ya no son entregables con marca de Tamagotchi, Pokéwalker o Dragon Radar.
- **Aparcado:** Emulador retro-go (GB/GBC/NES), app aparte en overlay privado por ser GPL. Controles: táctil, giroscopio o mando BLE. Solo homebrew o copias propias. (Ignacio, t1203u, 4 dic 2026)

### Listo cuando

- La mascota se instala desde el Store (nivel script o puente), abre y cierra 10 veces sin fugas, guarda estado tras un reinicio y funciona sin red.
- Tilt-a-tron se instala igual, se juega sin red si aplica, y vuelve al launcher con el gesto Home.
- Hay al menos un fallback offline jugable en la pantalla redonda (≥ 20 fps basta; no se exige 60).
- El arte publicado es propio o con licencia libre compatible. Cero sprites o nombres registrados ajenos en el repo público.

### Incógnitas

- Qué agentes y skins salen primero. ([#59](https://github.com/crafter-lab/ai-buddy-fw/issues/59))
- Nivel del paquete (script en el aparato vs puente) para la mascota y para Tilt-a-tron. ([#60](https://github.com/crafter-lab/ai-buddy-fw/issues/60))
- Presupuesto de PSRAM para sprites. ([#61](https://github.com/crafter-lab/ai-buddy-fw/issues/61))
- Licencias de arte: hay que encargar o dibujar en limpio. ([#62](https://github.com/crafter-lab/ai-buddy-fw/issues/62))

---

## Backlog de Ignacio (2026-12-03, sin empezar)

Anotado a pedido de Ignacio. No se trabaja hasta que lo priorice; respeta el orden base primero (OS base, apps base, juegos).

- **Ajustes > Almacenamiento (app base).** Gestor sobre la partición `storage`: uso por app y botón para borrar datos o partidas guardadas de cada app. Fase 3 (apps base).
- **Cara del launcher y del buddy.** Reacciones: alegría, sorpresa, sueño. Ignacio quiere usar la cara original de Watt para uso personal y no comercial (su creador es amigo de la familia). Esa cara vive solo en una capa privada local en su Mac (`~/build/ai-buddy-private/watt-face/`), fuera de este repo, a la espera de un OK escrito o una licencia de su creador. En este repo no entra código ni arte de Watt: aquí solo va la versión procedural propia y el punto de enganche para la capa privada. Fase 2 y 3. El autor de Watt (Sourabh Daroji) dio un OK informal por WhatsApp el 2026-12-02 («sure man! all yours»); no es una licencia, así que la cara se queda en la capa privada `~/build/ai-buddy-private/watt-face/` y nunca entra al repo público.
- **Desktop app propia para instalar y actualizar el AI buddy** (idea de Ignacio, inspirada en Watt; código propio). Debe respetar la tabla Q y nunca reescribir el bootloader ni la tabla sin avisar (lección del 2026-12-03).
- **Portar las apps de xiaozhi (MIT) como versiones propias.** xiaozhi queda instalado en `ota_0` como referencia viva; sus apps se reescriben como apps del launcher según la planificación de Ignacio, respetando la licencia MIT (aviso de copyright).
- **Conectar apps** (Ignacio, 2026-12-03). Acceso MCP por defecto, que vive en el puente (box o Mac), no en el aparato. El puente actúa como pasarela MCP (cualquier URL MCP, y Composio como un proveedor más). En el aparato, Ajustes > Conectar apps: lista de catálogo, estado por app (conectada / falta conectar / error); conectar muestra un QR para hacer el OAuth en el teléfono o el Mac, y los tokens nunca salen del puente. Cada app conectada se vuelve una app del Store a nivel puente, dibujada con documentos de UI (renderizador de la fase 4, #30; nivel puente de la fase 5, #34). Toda acción hacia afuera pide un toque físico; la voz no puede conectar ni aprobar. Inspirado en el flujo de conectar apps de Grok Bot (catálogo, tarjeta de conectar, estado needs-auth). Objetivo: fase 4, después del túnel WSS (#23). Maritime entra en la fase 3 por Ajustes > Entorno IA (#24).
- **La pasarela MCP del puente cubre los dos niveles de puente.** Sirve a las apps túnel de la fase 4 y simplifica el nivel puente del Store de la fase 5: una sola conexión por servicio, compartida por todas las apps y agentes.
- **Capa de agentes.** Cada agente (Grok Bot, Orca, Pana/Hermes, T3 Code, Instinct, Cue, OpenBot) tiene su propia app en el aparato, todas ligadas a las mismas conexiones MCP del puente, con alcances de permiso por agente (qué conectores puede usar y qué acciones piden toque físico).
- **Panel de uso.** Tokens, costos y cuota por agente y por conector, leídos del puente, en una pantalla de Ajustes. Backlog, sin fase asignada.
- **Salida segura primero (2026-12-03).** El Asistente queda oculto en lock2.1 hasta que el bootloader Y-lite (revisado, `docs/REVIEW-Y-lite-bootloader.md`) esté flasheado; Y-lite necesita OK de Ignacio para escribir 0x0. Orden de prioridad: salida segura, cara (capa privada), Almacenamiento en Ajustes, juegos.
- **Regla ultra eficiente.** `scripts/check-size.sh` corre en cada build; ningún build se da por bueno sin su informe de tamaño.

---

## Herramientas de desarrollo

- **Vista previa en el host** (`tools/host-preview/`, 4 dic): compila LVGL y el código de caras y pieles de forma nativa (RGB565, mismo `lv_conf` del firmware) y escribe PNG en ~0,06 s por cuadro, con modo de relojes congelados para animaciones. Los cuadros congelados y las pieles estáticas salen idénticos a QEMU (0 píxeles distintos). Lee el arte privado del overlay por ruta. QEMU queda solo para la comprobación final antes de flashear.

## Aparcado

- **Mi Band 5 vía Gadgetbridge** (([#1](https://github.com/crafter-lab/ai-buddy-fw/issues/1))).
- **Puerto a un smartwatch ESP32.** El módulo de cara de bloqueo ya está pensado en función del diámetro, sin API de placa dentro, para poder recompilarlo pasando el lado corto como diámetro. ([#41](https://github.com/crafter-lab/ai-buddy-fw/issues/41))

No se trabaja en lo aparcado hasta que Ignacio lo saque del estacionamiento.

---

## Aprendizajes de Watt (reimplementación limpia)

Valores de partida medidos en el `puck.js` público y en cadenas del producto, para diseñar lo nuestro. No son una especificación a clonar. Paleta, Nunito y arte quedan fuera.

| Tema | Qué tomamos como idea | Nuestra versión | Fase |
|---|---|---|---|
| Protocolo | Líneas sobre BLE NUS | Protocolo propio (JSON corto o campos tipados) sobre NUS y/o WSS | 3 |
| Emparejar | ECDH y confirmar un SAS girando a números, o QR; 3 intentos; reconexión HMAC | Igual de flujo, cripto y UI nuestras | 3 |
| Gestos | Girar el aparato (gyro), levantar como puntero, voltear para silenciar, agitar, mantener 2 s | Los mismos gestos, calibrados en nuestra placa (QMI8658) | 2 y 3 |
| Voz | STT en el Mac, al agente solo texto, autostop 20 s / 5 min | STT en Mac o box, misma regla de privacidad | 3 |
| Aprobar | Hook local tipo `PermissionRequest`, toque permite, giro atrás deniega, silencio no decide | Hook genérico para todos los agentes del router | 3 |
| Caras | Botón lateral recorre utilidades (timer, dados) | Reloj, cara, temporizador, dados, en Ajustes y con el botón | 2 |
| Juegos | Caras genéricas parametrizables; un pong circular offline | Caras nuestras; mascota y Tilt-a-tron como paquetes; pong u otro mínimo offline | 6 |
| Instalar | Página web con Web Serial | Instalador web después del Store; flash con OK explícito | después de 5 |

Tiempos de referencia (unidad 466, a adaptar):

| Evento | Valor de partida |
|---|---|
| Parpadeo | 0,16 s, cada 2,6 a 6,4 s (en nuestra cara de bloqueo ya está escrito 3 a 8 s) |
| Morph de ojos | τ 0,07 s; mirada con lerp 0,14 / frame |
| Barrido al cambiar de cara | 0,42 s, ease-out cuadrático desde las 12 |
| "Salto" al tocar | 12 px, 0,38 s |
| Resultado de permitir o denegar | 1,6 s en pantalla |
| "Enviado" en voz | 1,6 s |
| Toque vs giro | toque si < 4° y < 500 ms; el arrastre cuenta como giro a partir de 3° |
| Detent de partida | 6° a 24°, a fijar tras medir ruido de gz |
| Timeout del hook de aprobación | ~595 s; sin respuesta, no decide |
| Autostop de voz | 20 s de silencio o 5 min totales |

---

## Apéndice. Qué cambió al unificar

### Respecto a `LAUNCHER-PLAN-v3`

- El plan v3 tenía **tres fases** (F1 base, F2 agentes, F3 juegos). El orden vigente tiene **seis**, porque Ignacio aprobó después la lista de `OS-BASE-SPEC` §11 (base, bloqueo, apps base, túnel, Store, juegos).
- v3 dejaba xiaozhi 2.5.2 **completo en `ota_0`**, con vuelta por BOOT 3 s (parche ab1). Ahora xiaozhi es **una app del launcher**. ab1 queda solo como recuperación. Eso también responde la decisión 2 de v3.
- v3 partía de portar Settings sobre **Brookesia 0.6**. Ahora el camino principal es **0.8**; 0.6 es el respaldo si el spike falla. Lo ya hecho en 0.3.0-base2 (Ajustes, barra redonda, SNTP, gesto) se conserva y se porta.
- Los juegos de v3 eran Tamagotchi (Pana), Pokéwalker y Dragon Radar, soldados a una imagen 0.5.x. Pasan a ser **apps del Store**: mascota tipo PokePET con skins de agentes, Tilt-a-tron con todos sus juegos. El podómetro o un radar de encargos pueden alimentar esas apps, sin esas marcas.
- El roster y los estados de F2 (Listo, Escuchando, etc.) se mantienen, dentro de la fase 3.
- La salida de emergencia ya no puede depender solo de GPIO0 (lección de quedar atrapado en el Asistente y de probar firmware en una ranura).
- La decisión 1 de v3 (Wi-Fi compartido vs `nvs_ext`) en la práctica ya está resuelta en 0.3.0-base2 (Wi-Fi compartido). Se revisa solo si el puerto a 0.8 obliga a cambiarlo.
- Las decisiones 3 y 4 de v3 (historial; claves y listas blancas de agentes) siguen abiertas y se listan como incógnitas de la fase 3.

## Orden vigente (aprobado por Ignacio el 2026-12-04)

Fuente: decisiones de Ignacio del 4 dic 2026. Este orden manda sobre las listas anteriores cuando choquen.

### Orden de trabajo (Ignacio, t1189u y t1190u, 4 dic 2026)

Este bloque manda sobre las listas de abajo. Las listas numeradas siguen como detalle de cada punto.

**AHORA**

1. ~~**Sonidos del sistema estilo XMB**~~ **Hecho y aprobado el 4 dic 2026** (Ignacio eligió el tick v2, t1198u): en 0.4.8 suena el tick de scroll v2 en cada paso del anillo y el de cambio de categoría; confirmar, volver y error quedan como provisionales. Original: tick al girar el anillo, abrir, cerrar, volver; sonidos propios sintetizados, sin audio de Sony (ver nota t1171u).
2. ~~**Piel de Meta Muse**~~ **Hecho y aprobado el 4 dic 2026** (t1198u): visible en 0.4.8, rejilla 48×48 en la Cara, placa #FEE8D0 (contraste medio), pelo sin cambios, con aura. Original: colores reales de Jolly, tomados de las imágenes de referencia, no los de nuestro estilo v4 (corrige la nota anterior que decía "estilo v4"). Oculta en 0.4.7 hasta que Ignacio la apruebe.
3. **Terminar el núcleo de la etapa 2:** bloqueo, estados y energía; medición del giroscopio (ruido de gz del QMI8658); y gestos de giroscopio.

**SIGUIENTE**

4. **Etapa 3:** app de Mac + emparejamiento + herramientas MCP del aparato.
5. **Apps base del núcleo** (fase 3: Ajustes > Almacenamiento, agentes, Entorno IA, etc.).

**MOVIDO PARA DESPUÉS** de app de Mac + giroscopio + apps base (siguen escritos, solo más tarde):

- **Alarma** (nota de la etapa 2).
- Resto de sonidos PSP (confirmar, volver, error, alarma) para después; requiere video de referencia con esos sonidos.
- **Apps de fidget:** laberinto, fidget spinner, burbujas (detalle en la fase 2).
- **Todos los personajes con todas sus expresiones** (criterio de cierre de Ignacio, t1188u y t1191u): cada piel de agente con su set completo de parches (reposo, parpadeo, feliz, sueño, sorpresa, guiño, y el resto de ánimos), no solo el ganso recoloreado. **Además: el aura (resplandor suave) alrededor de los ojos de la cara base v4 tiene que estar en TODA cara y TODA expresión en el aparato real.** Hoy la sonrisa y otras expresiones sin ese halo se ven planas, como un SVG recortado. Medición con `tools/host-preview/` (4 dic, relojes congelados t=1000 ms, mood_ms=2000; anillo de 2 a 8 px fuera del núcleo brillante, filas < 425; un aura real llena ese anillo: en v4 reposo cobertura 1,00, luma media 83, máximo 125; un borde plano solo deja anti-alias, luma media 14–20, máximo 17–31):
  - **v4 (cara base), SIN aura (se ven planas), medido en 0.4.7:** feliz (cov 0,29, media 14, máx 17), celebrando (igual que feliz), risa (0,43 / 16 / 30), amor (0,32 / 16 / 46), sorpresa (0,46 / 20 / 31).
  - **0.4.8 (4 dic):** v4 usa el halo ajustado también en sonrisa, anillo y corazones: feliz 0,94 / 78 / 125, celebrando 0,94, sorpresa 0,95 / 81; risa 0,73 / 88 (la boca negra recorta el halo); amor sigue parcial (0,55 / 56 / 166) en v4 y Grok Bot. **Meta Muse (Jolly)** tiene aura (resplandor por campo de distancia alrededor de la silueta). Siguen sin aura: mascota propia y las otras 14 pieles de agentes.
  - **Fluidez (0.4.8):** antes se redibujaba la cara entera (466 px) en cada cuadro (~21,7 ms de envío por QSPI) con un reloj de pasos fijos; ahora solo la zona que cambia, reloj real y temporizador de 30 ms. En el host la zona redibujada baja a 25–117 mil px por cuadro (antes 217 mil), salvo escuchando (95 %) y Meta Muse (~90 %, el aura se mueve con el balanceo). En el aparato todavía no hay una medición limpia: el banco AbPerf cuenta intervalos entre redibujados (7–11 fps en v4, peor intervalo ~190–400 ms) y no el tiempo de render. **Pendiente (siguiente tanda de optimización):** medir el tiempo de dibujo y de envío por cuadro en el aparato y llegar a 30 fps estables.
  - **v4, CON aura:** reposo, escuchando, hablando, pensando, concentrado, confundido, parpadeo (abierto y a 95 ms), sueño (todas cov 1,00, media 81–87, máx 125); decidido (0,72 / 86 / 125); guiño (0,64 / 68 / 125, un ojo cerrado); triste (presente pero más tenue: 1,00 / 42 / 127).
  - **Grok Bot:** el aura está en 15 de 16 expresiones (feliz, risa, sorpresa y celebrando sí la tienen, a diferencia de v4). Falta o queda débil solo en **amor** (cov 0,95, media 33, máx 107: hay algo de resplandor en los corazones, mucho más tenue que el de las pastillas).
  - **Mascota propia (mine):** ninguna de las 16 tiene el aura suave de v4 (sprite 24×24 de píxeles duros; los ojos son puntos negros sin halo).
  - **Pieles de agentes (15, las 16 expresiones de cada una):** ninguna tiene el aura suave de los ojos v4. Son sprites 24×24 de píxeles duros (el recuento automático a veces confunde el color del cuerpo con un halo; la revisión visual de los PNG lo descarta).
- **Juegos de agentes** (fase 6: mascota tipo PokePET, Tilt-a-tron, fallback offline).

**App Store = catálogo de conectores MCP** (Ignacio, t1183u; etapas 4 y 5): sobre la conexión de xiaozhi, el Store del aparato es un catálogo de conectores MCP (Composio, Maritime, Granola), no un repositorio de firmware. Ya anotado en el backlog (Conectar apps y pasarela MCP del puente). Además, el buddy se expone como servidor MCP hacia los bots (`self.*` del aparato), de modo que los agentes también lo usan. Conectar sigue pidiendo toque físico; la voz no conecta ni aprueba.


### Carriles paralelos (Ignacio, t1191u, 4 dic 2026)

Para avanzar más rápido, con el mismo listón de calidad. Los carriles pueden correr a la vez; el ensamblado y el flasheo no.

- **Firmware / aparato: solo Grok Bot.** Un único dueño de build y flash. Nadie más flashea ni publica un binario del aparato.
- **Sonidos XMB:** síntesis en el box (sonidos propios, sin audio de Sony).
- **Meta Muse y arte de expresiones:** el Reverse Engineering Bot mide (referencias, colores, proporciones); Musa Bot dibuja (solo archivos de arte). Grok Bot integra el arte en el overlay y el firmware.
- **App de Mac (etapa 3):** SWE Bot, en Orca, en su propio repo o worktree.
- **Puente MCP en dos sentidos y diseño del App Store (catálogo de conectores):** SWE Bot, en un segundo worktree; primero el diseño, después el código.
- **Toda fusión pasa por Grok Bot**, con una puerta de `host-preview` (PNG de caras y pieles, comparación píxel a píxel cuando aplique) y revisión de un segundo agente. QEMU solo en la comprobación final, antes de flashear.

### Detalle del orden anterior (aprobado el 2026-12-04)

0. **xiaozhi estable (prioridad).** Hecho en 0.4.3: el envio de audio ya no corta la conversacion (timeout de escritura de 200 ms a 3 s). 0.4.5: reintento con espera (1,5 s y 3 s) solo cuando el usuario llama a xiaozhi, refresco del OTA en el ultimo intento, mensajes claros (sin Wi-Fi, servidor que no responde, reintentando), reposo tras 12 s de silencio. xiaozhi nunca se abre ni reconecta solo: se llama con BOOT corto en la Cara o el Inicio, pulsacion larga en la Cara o xiaozhi en Agentes. Tras cada respuesta vuelve a escuchar sin boton.
1. **Base 0.4.x entregada:** anillo, Agentes, Musica, idioma, Wi-Fi, reloj y clima.
2. **Caras v4** (hoja "AI buddy caras y expresiones v4"): Escuchando primero (dos ojos verticales de reposo y anillo de puntos verdes #2EE6A6 animado), luego las 16 expresiones A ligadas a los estados de xiaozhi, despues las 12 del ganso propio (24x24, nunca el sprite de Petdex). Dibujadas por codigo, dentro del presupuesto de tamano.
3. **App de Mac y emparejamiento (lo fundacional)**, con la voz que controla el OS en paralelo:
   - Herramientas MCP del aparato (rama `voice-mcp-f1`, sin flashear): `self.list_apps`, `self.open_app` (ajustes, reloj, uso, musica, agentes), `self.go_home`, `self.lock`, `self.unlock`, `self.set_volume`, `self.set_brightness`, `self.set_mood`, descripciones en espanol con frases de ejemplo y cara de respuesta (bien / fallo).
   - Despues: lectura (`get_time`, `get_battery`, `get_wifi_status` sin SSID, `now_playing`, `agents_status`), controles por app (reproductor, Respiracion, Agentes), "dile a Grok Bot..." que solo encola, mascota y Tamagotchi por voz.
   - Regla: la voz es no confiable. Solo navegacion, lectura y ajustes reversibles; nada de borrar, flashear, enviar, gastar ni red saliente nueva; lo sensible pide confirmacion tactil.
   - El MCP en la nube de xiaozhi ya existe: el puente `bridge/xiaozhi-bridge` (agentic-os-input) en el box.
   - **Principio (Ignacio, 4 dic):** xiaozhi es la voz unica de todos los puentes de agentes. La respuesta de cualquier agente vuelve como texto y la habla el TTS de xiaozhi, sin otro TTS. xiaozhi es tambien el orquestador principal por MCP en dos sentidos, sobre el puente agentic-os-input existente: `hablar_con_agente` hacia la flota, y `respuesta_agente` / alertas de vuelta ("Orca termino", "Instinct pide aprobacion"). La voz sigue siendo no confiable: aprobar, enviar o gastar siempre pide el toque en pantalla.
   - **Mejor voz (Ignacio, 4 dic):** (a) el reconocimiento de voz (声纹识别) de xiaozhi.me, que activa Ignacio en su cuenta (Config del agente > Reconocimiento de voz, eligiendo una grabacion suya clara); solo identifica, nunca reemplaza el toque de aprobacion. (b) cancelacion de ruido y eco con ESP-SR AFE (NS, AEC, VAD) usando los 2 mics del ES7210 (MIC1 y MIC2 en el esquematico; MIC3/MIC4 sin microfono, uno puede llevar la referencia de eco del ES8311), si cabe en el slot factory (hoy 1,78 MB de 4,13 MB; el presupuesto propio de 1,83 MB habria que subirlo); si no cabe, limpieza de audio en el Mac. (c) Verificacion de hablante opcional en el Mac (por ejemplo sherpa-onnx o SpeechBrain ECAPA, Apache 2.0) con enrolamiento de Ignacio; el resto queda como invitado.
4. **Apps tunel** (no empezadas; fuente: spike terminal y navegador, ronda 2):
   - **Terminal:** cliente delgado. El Mac ejecuta (PTY), el aparato pinta con el TSM de esperdeck (MIT); libtmt y breezy_term de plan B. Teclado en pantalla, atajos fijos, voz y scroll con el bisel. Primer hito en QEMU antes de la app de Mac: grilla LVGL ~32x16 comiendo una secuencia ANSI de ejemplo.
   - **Lector / browser:** Trafilatura en el Mac (mozilla/readability de respaldo) saca el articulo; el aparato muestra texto y enlaces tocables, scroll con el bisel, voz para abrir una pagina. Primer hito en QEMU con texto de ejemplo.

### Notas de Ignacio (t1168u, 4 dic 2026)

Notas por etapa, tal como las dio Ignacio. Son propuestas por etapa; no abren trabajo nuevo y no cambian el orden vigente de arriba.

- **Etapa 2:** alarma (sin temporizador). **Movida para después** de la app de Mac, el giroscopio y las apps base (t1189u).
- **Etapa 2 (nota t1171u): sonidos del sistema** inspirados en la sensación del XMB de la PSP: un tick suave al girar entre apps en el anillo, abrir, cerrar y volver.
  - No se usa audio de Sony (tiene derechos de autor y este repo es MIT). Se mide la referencia solo como guía de sensación (duración en ms, frecuencia fundamental en Hz, ataque y caída, LUFS) y se sintetizan sonidos propios con esa sensación.
  - Procedurales (generados por código) o WAV cortos propios; cuidar el presupuesto de flash.
  - Solo anotado: no se empieza antes de terminar las caras.
- **Etapa 2 (nota t1176u): selector de estilo de cara** en el menú del anillo (parada Caras). Opciones: «v4 (propio)» (por defecto, no cambia), «Grok Bot» (ronda 5: parpadeo de 260 ms, reposo en 3/4 con ojos inclinados 18°, óvalos tranquilos al escuchar, tres puntos al pensar), «Mascota propia» y una piel por agente. La elección se guarda en la clave `face_style` de nvs_ext (0 v4, 1 Grok Bot, 2 mascota propia, 3 + n piel del agente n) y se lee al bloquear; los valores no van en el repo. Solo QEMU, sin flashear.
- **Etapa 6 (notas t1176u, t1177u-t1180u): pieles de agentes.** Cada agente del anillo Agentes es una piel elegible en el selector de estilo de la Cara. **Meta Muse** es un agente más de esta capa (no forma parte de la ronda de caras). **Corrección (t1190u):** no usa nuestro estilo v4 recoloreado; usa los colores reales de Jolly tomados de las imágenes de referencia (aprobada por Ignacio el 4 dic 2026, t1198u; visible desde 0.4.8 con rejilla 48×48 en la Cara). Su personaje es Jolly (Jollybot, diseño de Alex Cornell), la mascota de la IA Muse de Meta, no el logo ni el gadget de gadgets.muse.ai (t1182u corrige el primer intento). Del personaje real solo se toma la identidad (capucha de pelo que enmarca una cara lisa, dos ojos redondos pequeños, sonrisa mínima, mejillas rosadas, cuerpo en forma de pera, brazos y pies cortos); el arte (24x24, parches de reposo/parpadeo/feliz/sueño/sorpresa/guiño) es un redibujo propio que vive en el overlay privado, y en el repo público solo está el nombre. Pendiente: confirmar con Ignacio el diseño, y parches de expresión propios para el resto de pieles (hoy reutilizan el cuerpo del ganso con su paleta); el set completo de expresiones por personaje (t1188u) queda para después de la app de Mac, el giroscopio y las apps base.
- **Etapa 3 (app de Mac):**
  - Gestionar el servidor MCP de xiaozhi desde la app.
  - Instalador automático de versiones nuevas, en Ajustes.
  - Ajustes de agentes.
  - Spike de audio a auriculares Bluetooth. El ESP32-S3 solo tiene BLE, sin A2DP, así que el spike evalúa el teléfono como relevo; BLE queda para emparejar y para la presencia.
- **Etapa 3 (nota t1170u):** la app de escritorio es primero para Mac, pero sobre una base multiplataforma para que Windows llegue después. Se comparan Tauri, Electron y otras opciones en `docs/MAC-APP-PLAN.md` (sección 11).
- **Etapa 3b (nueva, t1170u): app móvil.** Primero Android (Ignacio tiene Android), después iOS.
  - Emparejamiento por BLE con el buddy.
  - Uso en la calle sobre el hotspot del teléfono.
  - Relevo de audio a auriculares Bluetooth: el teléfono recibe el audio y lo reproduce por A2DP, lo que resuelve la falta de A2DP en el S3.
  - La comparación de stack de escritorio y móvil está en `docs/MAC-APP-PLAN.md` (sección 11).
- **Etapa 4:** app de IoT sobre el túnel, con una base de código abierto (Home Assistant o similar).

### Respecto a `OS-BASE-SPEC` sección 11

- El **orden de las seis fases no cambia**; este documento lo detalla (objetivo, entregables, listo cuando, incógnitas).
- Se hace explícita la **salida universal sin GPIO0** en la fase 1 (y como contrato del nivel firmware completo en la 5). El spec lo apuntaba sobre todo como gesto Home al meter xiaozhi dentro del launcher.
- El spec pedía un test QEMU de Watt antes de considerarlo candidato del Store. **Ese test ya pasó** (arranca en `ota_0` con la tabla Q). Sigue **sin licencia**, así que no se publica ni se redistribuye; el candidato queda condicionado al permiso del autor.
- El breakdown posterior aporta el protocolo propio, el emparejado ECDH, los gestos de gyro, el STT en el host, el hook genérico de aprobación y los tiempos de cara como valores de partida. El spec 13.1 solo había mapeado ideas de producto.
- La sección 14 del spec (resultado del spike 0.8) **aún no existe**. El go/no-go sigue siendo incógnita de la fase 1.
- D8 ("primero apps puente") se interpreta como orden de publicación dentro de la fase 5, no como un plan distinto.
- El pong circular offline y el instalador web se mantienen, en las fases 6 y "después de 5".

### Licencia de este repo

Este repositorio usa la licencia MIT, copyright Ignacio Velasquez / crafter-lab, 2026. Ver [LICENSE](../LICENSE). Watt, the puck, no está cubierto por esa licencia (solo referencia; ver la nota al inicio).

