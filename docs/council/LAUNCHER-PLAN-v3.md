# LAUNCHER-PLAN-v3: primero la base del sistema; las apps propias después

Fecha: 2026-12-02 11:48 (Lima). Reemplaza a v2 en el orden de fases; las disposiciones de COUNCIL-L1 (O1-O12) de v2 siguen vigentes.
Pedido de Ignacio (11:35-11:43): (A) que esté lo "tipo Android" del firmware original: Ajustes con Wi-Fi, volver a Home, controles; (B) faltaban los juegos; (C) la fase de agentes es la principal: cada fuente bien conectada y con buena UI; y "primero deberíamos dejar esa base bien, luego ya instalaré y crearé las apps custom".

## 0. Estado actual
- En el aparato: xiaozhi 2.5.2 en ota_0 (otadata VALID). Factory = Build B (demo Brookesia). Nada grabado desde R1 (08:36).
- Compilado, sin grabar: `dist/factory-launcher-ai-buddy-0.2.1-q.bin` (3.082.896 B, sha256 5d56e317…cec3; íconos pixel art con los logos reales). Es un paso intermedio: se puede probar, pero la siguiente imagen que importa es la **0.3.0-base**.

## 1. Lo que traía el firmware original (investigado)
| Imagen | Qué es | Contenido |
|---|---|---|
| `ESP32-S3-Touch-AMOLED-1.75C_FactoryOnly_20260114.bin` (Waveshare, IDF 5.5.2), probablemente el de fábrica del aparato | **Igual a nuestra arquitectura**: Brookesia en factory (4,25 MB) + **xiaozhi 2.1.0 en ota_0** (2,74 MB) | Apps: Settings (WlanPage = Wi-Fi, DisplayPage, SoundPage, AboutPage), AIChats, MusicPlayer, Calculator, DrawPanel, SpecAnalyzer, SquareLine demo. Sistema Brookesia "phone": status bar, navigation bar, gestos, recientes |
| `…_FactoryOnly_20261031.bin` (IDF 6.1, 5,36 MB) | Versión nueva | Lo mismo + XiaozhiApp embebida, Pomodoro, Motion (IMU), Crosshair, ButtonTest; Settings con página Power |
| Nuestra Build B / 0.2.x (ejemplo `03_esp-brookesia`) | Solo el ejemplo | **Sin Settings ni Wi-Fi.** Status bar con la hoja de estilo cuadrada por defecto: reloj y Wi-Fi caen en las esquinas que no existen en la pantalla redonda (por eso no se veían). Barra de navegación oculta; Home solo con gesto de deslizar hacia arriba desde el borde inferior, sin indicador; gesto "atrás" apagado. Nuestras apps se crean sin status bar ni barra de navegación |

**Fuente para portar** (Apache-2.0): `waveshareteam/ESP32-S3-Touch-AMOLED-1.75` → `firmware/brookesia` (commit 5481619, clonado en `research/ws-amoled-175-brookesia`). Es la placa hermana (misma pantalla CO5300 466×466, mismo `brookesia_core` 0.6 que usamos, IDF ≥5.5 <6). Incluye:
- `components/Settings` (2.735 líneas; ~99 KB de imágenes): Wi-Fi nativo (escanear, conectar, olvidar), brillo, volumen, batería, About.
- `system_status`: estado de Wi-Fi y batería para la status bar.
- La **hoja de estilo redonda** "466 Round Dark": status bar de 80 px con los íconos dentro de la cuerda visible, launcher 360×300 con íconos de 112.

Diferencias de la 1.75C frente a la 1.75 (comparando los BSP): sin tarjeta SD, sin expansor TCA9554 (el botón PWR no se lee igual), pines distintos de MCLK y de reset del LCD y del touch. El BSP de la 1.75C no muestra el AXP2101 (la batería se verifica en S1). Por eso NO se portan Gallery, Video, Recorder, StoragePage ni las partes que usan la SD.

## 2. Orden nuevo de fases
| Fase | Qué | Imagen |
|---|---|---|
| **F1 Base del sistema** (prioridad) | Ajustes con Wi-Fi, status bar redonda, Home/atrás/recientes, Asistente (xiaozhi) de ida y vuelta | `0.3.0-base` (factory) + parche xiaozhi `2.5.2-ab1` (ota_0) |
| F2 Agentes bien conectados (el núcleo) | Grok Bot, Pana/Hermes, Orca, T3 Code, Instinct, Cue, OpenBot con buena UI | `0.4.x` + router en el box |
| F3 Juegos | Tamagotchi (Pana), Pokéwalker (podómetro), Dragon Radar | `0.5.x` |
Las apps propias (F2, F3) se instalan **después** de que F1 esté estable en el aparato. En 0.3.0-base los agentes de 0.2.1 quedan ocultos detrás de un flag de compilación (`AB_SHOW_AGENTS`, apagado por defecto).

## 3. F1: base del sistema
| ID | Tarea | Aceptación (en el aparato, con log serie) |
|---|---|---|
| F1.0 | Spike de tamaño: portar Settings + system_status + Wi-Fi a nuestro árbol (BSP de la 1.75C) y compilar | Compila; imagen ≤ 0x3f0000 con ≥10 % libre. Si no entra: Pana/íconos a I8 o a la partición assets, o quitar SquareLine |
| F1.1 | Hoja de estilo redonda (de la 1.75) | Reloj, Wi-Fi y batería (si existe) visibles en la status bar del Home, dentro del círculo |
| F1.2 | Navegación | Deslizar hacia arriba desde abajo = Home desde cualquier app; gesto "atrás" encendido (`enable_gesture_navigation_back=1`) desde el borde izquierdo; recientes al deslizar y mantener; indicador de gesto visible; BOOT corto = Home (BOOT 3 s queda para xiaozhi). Ninguna app deja la pantalla trabada (10 entradas/salidas seguidas sin pánico) |
| F1.3 | Ajustes, en español con Hanken y tildes | Wi-Fi: escanear, conectar con clave (teclado), olvidar, estado con RSSI; Brillo; Volumen (ES8311); Acerca de (versión launcher, versión xiaozhi leída de ota_0, MAC, memoria libre). Clave enmascarada. La conexión sobrevive a un reinicio |
| F1.4 | Hora | SNTP con Wi-Fi, zona America/Lima; reloj correcto en la status bar en ≤30 s después de conectar |
| F1.5 | Asistente (xiaozhi) de ida y vuelta | Tocar Asistente → xiaozhi arranca en ≤8 s; en xiaozhi, BOOT 3 s → vuelve al launcher (en cualquier estado); 20 idas y vueltas sin rebote no deseado. Parche xiaozhi: MarkValid temprano, sin escritura de más, guarda en CheckVersion (O3/O4/O5/O10 de v2) |
| F1.6 | Wi-Fi compartido con xiaozhi (decisión 1) | Con la opción elegida: no hay que escribir la clave dos veces, y xiaozhi conecta después de cambiar la red desde Ajustes |
| F1.7 | Estabilidad | 30 min en Home + Ajustes sin pánico; heap interno libre ≥ 40 KB; registrar PSRAM libre |

Costo estimado de F1 (a confirmar con F1.0): flash +0,8 a 1,2 MB (Wi-Fi/lwIP/wpa ~0,6-0,8 MB, Settings + system_status ~0,15-0,25 MB, imágenes ~0,1 MB, SNTP y teclado). RAM interna -50 a -70 KB con Wi-Fi activo (buffers en PSRAM cuando se pueda). La 0.2.1 ocupa 3,08 MB de 4,03 MB, así que entra justo: por eso el spike va primero.
Sin cambios de tabla de particiones (Q). nvs_ext solo para el launcher; "nvs" nunca se borra desde el launcher.

## 4. F2: agentes bien conectados (el núcleo)
xiaozhi es la voz general: hablas con él y él enruta por MCP (xiaozhi.me → un único cliente, `xiaozhi-bridge` en el box) al agente. Cada agente tiene en el launcher una app con la misma UI:
- **Estados visibles**: Listo · Escuchando · Enviando · Esperando respuesta · Respuesta · Error (con motivo corto) · Sin conexión (Mac dormida / box caído / sin Wi-Fi).
- **Texto legible**: Hanken 22 sobre fondo oscuro, máximo ~40 caracteres por línea dentro del círculo, desplazamiento vertical, hora en Lima.
- **Historial**: últimas 20 entradas por agente (pregunta, respuesta, estado, hora) guardadas en nvs_ext / storage; se pueden ver sin red.
- **Acciones**: «Hablar» (abre xiaozhi con el agente como contexto) y «Reintentar» si hubo error.

De dónde saca el historial la app (decisión 2): (a) xiaozhi escribe cada respuesta en nvs_ext antes de volver al launcher (sin servidor nuevo, sin internet entrante; recomendado para empezar) o (b) el launcher consulta un relay autenticado (necesita un servicio expuesto a internet: hoy está prohibido sin OK).

Router en el box: `hablar_con_agente(agente, texto)` encola y devuelve un id; `respuesta_agente(id)` consulta. Límite de frecuencia, longitud máxima, log redactado. El Mac se conecta hacia afuera al box (túnel); el token de xiaozhi.me nunca sale del box.

| Orden | Agente | Canal | Aceptación |
|---|---|---|---|
| 1 | Grok Bot | `xiaozhi-bridge` ya existe (dejar_encargo / respuesta) | Encargo por voz → respuesta en ≤60 s, leída por xiaozhi y guardada en el historial; box caído → "Sin conexión" en ≤5 s |
| 2 | Orca | CLI `orca` en el Mac, UNA sesión en lista blanca, solo cola de preguntas | Pregunta → respuesta de la sesión permitida; Mac dormida → "Mac dormida" en ≤2 s; cualquier otra sesión rechazada |
| 3 | Pana / Hermes | Perfil de Hermes restringido (sin envíos, sin shell) | Respuesta en ≤60 s; intentar enviar un mensaje desde la voz es rechazado; los 16 estados de Pana reflejan el estado real |
| 4 | T3 Code | Servidor loopback de `t3` vía el túnel del Mac (nunca `--lan`) | Pregunta sobre un repo permitido → respuesta; sin `t3` corriendo → "Sin conexión" |
| 5 | Instinct (instinct.com) | Solo borradores (Hermes le escribe por correo a `mail.instinct.com`; nada se envía sin OK) | Pedido por voz → borrador visible en el historial con el estado «Esperando tu OK»; cero envíos automáticos |
| 6 | Cue (Manus) | API de Manus con clave (decisión 4) | Tarea → estado y respuesta; sin clave → app en "Demo" |
| 7 | OpenBot | Endpoint por investigar (la app local no expone nada visible) | Igual que Cue; si no hay API, queda solo como acceso directo |

## 5. F3: juegos (pedidos el 2026-12-02: Dragon Radar, Pokéwalker, Tamagotchi, "basados en agentes")
| Juego | Base posible y licencia | Adaptación al aparato | Costo estimado |
|---|---|---|---|
| Tamagotchi | Mascota = Pana (MIT, ya integrado). Referencias: `Mu-Muu/TamaPoke` (código MIT, para la 1.75 redonda; sprites de Pokémon CC BY-NC, no se usan), `CyberXcyborg/ESP32-TamaPetchi` (MIT, LVGL) | Pana se alimenta con la actividad de los agentes (encargos resueltos, días seguidos); estados guardados en nvs_ext | ~0,2-0,3 MB de flash (sprites I8), ~200 KB PSRAM |
| Pokéwalker | No encontré un clon open source con licencia libre (`ChenBingWei1201/pedometer` es CC BY-NC) | Podómetro con la IMU (QMI8658; está en las imágenes de fábrica, se verifica en la 1.75C): los pasos dan XP a los agentes y a Pana | ~60-100 KB |
| Dragon Radar | `Isonimus/esp32-dragon-radar` (MIT; Arduino; necesita GPS, el aparato no tiene) | Radar redondo con las "esferas" = encargos y agentes pendientes; ubicación opcional desde el teléfono o el box | ~50-80 KB |
Aceptación por juego: abre y cierra desde el launcher sin fugas (10 veces), estado guardado tras reiniciar, 60 fps no requerido (≥20 fps), sin red no se rompe.
Marcas: Dragon Ball, Pokémon y Tamagotchi son de sus dueños; uso personal, sin publicar.

## 6. Pruebas y rollback (por cada grabación, siempre con OK de Ignacio)
- Factory: `write-flash 0x410000 <imagen>` + `verify-flash`; para probar el launcher, otadata vacío (como el Paso 2).
- Volver a xiaozhi: R1 (`slices/otadata-0xd000.bin` en 0xd000 + verify).
- Volver al launcher anterior: `dist/factory-launcher-brookesia-175c.bin` o `…0.2.1-q.bin` en 0x410000.
- Parche xiaozhi (F1.5): se graba en ota_0; para volver atrás, `slices/ota0-0x20000.bin` + R1.
- Respaldo completo de 32 MB intacto; nunca se sube ni se copia al box.

## 7. Decisiones para Ignacio (máx. 4)
1. Wi-Fi: el launcher usa la misma configuración que xiaozhi (una sola clave; el launcher escribe en el "nvs" compartido, con riesgo bajo) o la guarda aparte en nvs_ext y solo importa la de xiaozhi en modo lectura.
2. Asistente: mantener xiaozhi 2.5.2 completo en ota_0 (actual, recomendado) o embeber xiaozhi como app dentro del launcher, como en la imagen de fábrica de oct-2026 (más integrado, pero es otro código: `esp_xiaozhi` 0.1.1, no 2.5.2).
3. Historial de los agentes: escrito por xiaozhi en nvs_ext (sin servidor; recomendado) o con un relay en internet.
4. Claves para F2: ¿das la de Manus (Cue) y aceptas el perfil restringido de Hermes? ¿Qué sesión de Orca va en la lista blanca?
