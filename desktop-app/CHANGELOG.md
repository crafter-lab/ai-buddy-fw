# Changelog · AI Buddy Desktop App

Regla de versionado: la app de escritorio sigue SemVer independiente del firmware del ESP32-S3. La cabecera de la ventana muestra la versión de la app (`App v1.0.0`) y, por separado en la píldora de estado, la versión del firmware conectado (`fw 0.6.2-a`).

## [1.0.0] - 2026-12-06
- **App Store firmado (`#35`, `#38`, `#56`, `store.rs`):** catálogo local de módulos del Hub y paquetes del aparato con verificación de digest SHA-256 canónico y sobre de firma `ECDSA-P256-SHA256` antes de instalar (`Pomodoro Pro`, **Tilt-a-Tron**, **Radar del Dragón**, `Lector RSS limpio`, `DialKit Studio`).
- **Actualizador seguro de firmware (`fw_updater.rs`):** guardas duras por diseño que solo aceptan escribir en `0x410000` (rechazan explícitamente `0x0`, `0x8000`, `0xd000` y cualquier borrado total de flash), exigen verificación SHA-256 del `.bin`, presupuesto `<= 2,621,440 B`, carpeta de respaldo previo obligatoria, batería `>= 25 %` o USB-C y pausa automática durante llamadas o grabaciones Escuchar.
- **Puente opcional de juegos web (`#40`, `games_bridge.rs`):** servidor WebSocket estrictamente en loopback (`ws://127.0.0.1:7433`, apagado por defecto y activable por usuario) para `Pong`, **Tilt-a-Tron** y **Radar del Dragón**.
- **Pendiente de credenciales/hardware externo:** firma con Apple Developer ID + notarización macOS (requiere credenciales de pago), prueba física del proyector HY300 y binario Windows (`#74`).
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (funciones completas hasta Fase 7 con `>= 0.7.5` y modo Virtual `ab-sim`).

## [0.9.0] - 2026-12-06
- **Apps Túnel (Fase 5 · `#30`, `#53`, `#84`, `#33`, `#32`, `#54`, `#85`, `tunnel_apps.rs`):** nueva sección **Apps y MCP** con motor de **Terminal segura 32x16**, **Lector paginado**, cola de borradores **Chat / Beeper** y controles **Home Automation**. Toda acción externa o sensible (enviar mensaje Beeper, accionar cerradura) exige `answer ok=1` firmado por toque físico en el AI Buddy (nunca ejecutable desde el Mac).
- **Pasarela MCP Apps (Fase 6 · `#34`, `#36`, `#55`, `mcp_apps.rs`):** registro Maritime y Composio para los 7 conectores aprobados (`Google Workspace`, `Notion`, `Granola`, `Fathom`, `Firecrawl`, `Exa`, `GitHub`) con **0 tokens enviados al aparato** (solo resumen `@mcp on=...`).
- **Escuchar (`#31`):** diccionario persistente de nombres propios (`~/.aibuddy/mcp-apps.json`) editable desde la vista **Escuchar** y publicación en Notion mantenida en dry-run por defecto con confirmación explícita.
- **Módulos del Hub (`hub.rs`):** `Terminal`, `Lector`, `Beeper`, `IoT / Home Assistant`, `MCP Gateway` y `Panel de uso` promovidos a activos.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (confirmaciones físicas funcionan ya hoy con `0.6.2-a` y `ab-sim`; vistas de túnel completas en firmware `>= 0.7.0`).

## [0.8.0] - 2026-12-06
- **Tailscale (`#83`, `tailscale.rs`):** lector local de `tailscale status --json` (solo lectura, 0 llaves en el aparato) que muestra estado de tailnet, IP Tailscale y pares en línea en **Ajustes**, y empuja el resumen `@net ts=on|off peers=<n>` al aparato.
- **Entornos IA (`#24`, `ai_envs.rs`):** catálogo en **Ajustes** (`Mac local`, `box-linux`, `Maritime`, `Cua`) con comprobación de estado local/tailnet y resumen `@env` hacia el aparato.
- **Motor nativo Rust Escuchar (`#79`, `escuchar_rust.rs`):** servidor HTTP/Bearer en tiempo constante embebido directamente dentro del binario Tauri (`127.0.0.1:7420`, con respaldo automático en `7422` si el sidecar Python heredado ocupa `7420`), eliminando la dependencia obligatoria de Python y dejando el núcleo listo para Android/iOS.
- **Paridad Windows (`#74`):** núcleo portable preparado sin llamadas macOS fuera de `#[cfg(target_os = "macos")]`; validación de binario Windows pospuesta hasta contar con equipo Windows.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (`@net`/`@env` listos para firmware `>= 0.6.6`).

## [0.7.0] - 2026-12-06
- **Trackpad y Puntero (`#27`, `pointer.rs`):** `PointerDriver` en macOS vía carga dinámica de `CoreGraphics`/`ApplicationServices` (`CGEvent`, `AXIsProcessTrusted` bajo demanda al activar la función), 6 parámetros persistidos (`air_speed`, `air_accel`, `pad_speed`, `pad_accel`, `scroll_speed`, `glide` + «Restaurar valores») y **voltear boca abajo para silenciar micrófono** (`@flip`) en llamadas.
- **Capa de contexto por app (`#73`, `context.rs`):** observador liviano que lee únicamente el `bundleIdentifier` de la app al frente (nunca títulos ni contenido de ventanas) y envía `@face m=<modo>` al aparato según reglas editables (`Terminal`/`Cursor`/`VS Code` -> `agents`, `Spotify`/`Music` -> `media`, `Zoom`/`FaceTime` -> `call`).
- **Barra de menú rica (aprobada):** menú en la barra de estado con accesos directos a **Abrir AI Buddy**, **Control remoto**, **Agentes y Patio**, **Aprobaciones (solo físico)**, **Mostrar / Ocultar Isla superior** y **Salir**.
- **Isla superior en macOS / Dynamic Island / Notch (`island.rs`, `island.html/css/js`, aprobada):** ventana secundaria transparente centrada en el borde superior, activable/desactivable desde **Ajustes > General** (no-op automático fuera de macOS), con 5 estados (`idle`, `ears`, `allow` pegajoso con **únicamente** «En terminal» y nunca botón Permitir en el Mac, `low_battery` y `expanded` al pasar el cursor con `150 ms` abrir / `450 ms` cerrar).
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (`@ms`/`@tilt`/`@flip`/`@face` listos para firmware `>= 0.6.5`).

## [0.6.0] - 2026-12-06
- **Flota de 16 agentes (incluida Meta Muse), sprites propios MIT y Patio (`#76`, `#77`, `agents.rs`, `sprites.js`):** nueva sección **Agentes y Patio** con la lista aprobada de 16 agentes (`Xiaozhi`, `Grok Bot`, `Claude Code`, `Orca`, `Hermes/Pana`, `T3 Code`, `Instinct`, `Cue`, `OpenBot`, `ZeroClaw`, `NullClaw`, `OpenClaw`, `Codex`, `Antigravity`, **Meta Muse**, `Tu mascota`), 16 sprites pixel-art `12x12` 100 % originales MIT renderizados con píxeles nítidos en SVG (más carga opcional de overlay local `~/.aibuddy/sprites.json`), indicador vivo `idle`/`busy`/`wait` vía `@agent` y cuota local **Uso** (`#86`, `@usage`, sin enviar tokens al aparato).
- **PokePET (`agents.rs`):** las 4 barras (`Comida`, `Ánimo`, `Energía`, `Orden`) con persistencia local en `~/.aibuddy/pokepet-state.json`, acciones rápidas (`Dar comida`, `Acariciar`, `Jugar`, `Descansar`) y sincronización `@pet_state`.
- **Ajustes remotos del aparato, Alarma local (`#71`) y Focus (`#66`, `device_cfg.rs`):** controles desde **Dispositivo** para brillo AMOLED, volumen del aparato, clics y tonos, idioma (`ES`/`EN`), giroscopio, AOD, almacenamiento LittleFS (`#67`), alarma (`HH:MM` y encendido) y Focus (`15`/`25`/`45`/`60` min) sincronizados vía `@cfg_set`, `@alarm_set` y `@focus` (probados extremo a extremo en `ab-sim` y con degradación limpia en firmware `0.6.2-a`).
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (sync remoto completo con `>= 0.6.4` y modo Virtual embebido).

## [0.5.0] - 2026-12-06
- **Controles del Mac (DialKit `#72`, `mac_controls.rs`):** nueva sección **Controles del Mac** en la barra lateral con brillo de pantalla nativo vía `DisplayServices` (carga dinámica sin SDKs de pago ni binarios externos), volumen y silencio de macOS, reproducción multimedia (**Media del Mac** promovido de planificado a **Listo** en `Control remoto` con pistas en Apple Music / Spotify) y conmutador rápido opcional de apps visibles (solo nombres de apps, nunca títulos de ventanas). Protocolo bidireccional `@ctl` / `@ctlstate` probado extremo a extremo también en el simulador `ab-sim` embebido (aplicar el dial virtual al Mac es opt-in y viene apagado por defecto).
- **Túnel LAN WebSocket autenticado (`#23`, `lan.rs`):** servidor WebSocket RFC 6455 limpio en Rust puro (`ws://<ip-lan>:7432`) que transporta las líneas firmadas `ab-link` (`hello`/`auth` + HMAC por secuencia) sobre Wi-Fi local, con interruptor de encendido/apagado desde **Controles del Mac**.
- **Emparejado alternativo con código QR (`#26`, `qr_pair.rs`):** panel plegable en el Paso 1 del asistente para validar códigos `AB1:<dev_id>:<pk_64hex>:<code_32hex>` por entrada manual o cámara bajo demanda (`getUserMedia` + `BarcodeDetector`).
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (DialKit y LAN WS operan inmediatamente en modo Virtual y contra el Mac, listos para el lado firmware en `0.6.3`).

## [0.4.2] - 2026-12-06
- **Simulador / Espejo `ab-sim` embebido con selector `Real | Virtual (ab-sim)` (`sim.rs`, `link.rs`, vista Dispositivo):**
  - Vista circular nativa del aparato dentro de la pestaña **Dispositivo** con selector segmentado **Real** / **Virtual (ab-sim)**.
  - En modo **Real**, espeja en vivo el enlace Bluetooth, batería, carga, última tecla de **Control remoto** y cualquier tarjeta `¿Permitir?` pendiente (solo lectura; en modo Real únicamente el toque físico en el aparato puede permitir).
  - En modo **Virtual (ab-sim)**, ejecuta `ab_link::Link` (`Role::Dev`) en un hilo Rust en memoria (sin puertos TCP externos ni terminales) con clave efímera en RAM que deja **intacto el emparejamiento real en el Llavero**. Permite disparar tarjetas de prueba `¿Permitir?`, simular toque Permitir / girar atrás Denegar (con rechazo estricto de `sim_answer` en modo Real), mover la batería virtual (5 % a 100 % y USB-C para probar batería baja) y simular caída/reconexión de enlace.
- **Contador de 3 intentos de SAS en el asistente:** muestra `Intentos disponibles: N de 3` durante el paso 3 del emparejado.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a`.

## [0.4.1] - 2026-12-06
- **Llavero de macOS sin re-prompts en cada recompilación (`platform.rs`):** `secret_get`, `secret_set` y `secret_del` delegan la lectura/escritura del Llavero en `/usr/bin/security` (binario del sistema firmado por Apple cuya firma no cambia al recompilar la app) usando modo interactivo por `stdin` (`-i`, nunca `argv` ni disco) y `-T /usr/bin/security`, con migración automática única para ítems heredados. También se añade soporte opcional en `scripts/install-mac.sh` para firmar con una identidad local (`AI_BUDDY_SIGN_IDENTITY` o certificado `"AI Buddy Local Dev"`).
- **Aprobaciones mejoradas (`approve.rs`):** cola visible acotada (`MAX_QUEUE = 4`) para múltiples solicitudes concurrentes de Claude Code con fallback inmediato `{}` al desconectarse, más botón **«Probar en el aparato»** (`approve_send_test`) que envía una tarjeta `¿Permitir?` inocua sin ejecutar comandos en el Mac (se conserva estrictamente la regla de seguridad física: el Mac nunca tiene botón Permitir).
- **Compatibilidad mínima:** firmware `>= 0.6.2-a`.

## [0.4.0] - 2026-12-06
- **Apariencia nativa de macOS (HIG, Spokenly, Ajustes del Sistema):** tipografía del sistema (`-apple-system` / SF Pro, cuerpo 13 pt, secundario 11.5 pt), modo claro y oscuro automático (`prefers-color-scheme`), acento del sistema (`AccentColor` con respaldo `#007AFF` / `#0A84FF`), barra lateral de `212 px` con vibrancy real en macOS (`platform::apply_window_style` con `Effect::Sidebar` y `titleBarStyle: "Overlay"` con semáforos insertados) y respaldo sólido multiplataforma (incluye `prefers-reduced-transparency` y `prefers-reduced-motion`). Filas agrupadas (`radio 10 px`, alto mínimo `44 px`, interruptores `38 x 22 px`), iconos lineales estilo SF Symbols y CSP estricta sin estilos en línea.
- **Asistente de primer uso de una sola vez:** emparejamiento guiado en 4 pasos (1 Preparar aparato, 2 PIN Bluetooth de 6 dígitos en macOS, 3 Confirmar 3 números SAS `00..99`, 4 Listo + Login Item). Una vez emparejado, la app abre directo en el flujo diario con auto-conexión silenciosa al iniciar sesión y auto-reconexión en segundo plano, sin botones de «Conectar BLE» ni «Emparejar» en el flujo diario.
- **Navegación en 6 secciones + Avanzado oculto:** Dispositivo, Control remoto (lista de dispositivos destino debajo del título + atajos de teclado), Aprobaciones (tarjeta pendiente con «Responder en la terminal», toggle de hook e historial de sesión sin guardar comandos ni secretos), Escuchar (sesiones locales y vista previa dry-run de Notion), Notificaciones (preferencias persistidas por categoría en `~/.aibuddy/notify-prefs.json` + botón de prueba) y Ajustes (General + acordeón colapsado **Avanzado y diagnóstico** para Re-emparejar, Olvidar, Desconectar, Simulador `ab-sim`, Logs, Sidecar `bridge.py` y cliente BLE heredado).
- **Estados explícitos de enlace:** `unpaired` (Sin emparejar), `searching` (Buscando), `connected` (Conectado), `reconnecting` (Reconectando), `far` (Aparato lejos tras 3 fallos seguidos con botón «Buscar ahora»), `low_battery` (<= 20 % sin cargar) y `error` con acción clara.
- **Versionado propio desacoplado:** manifiestos en `0.4.0` con verificación de compatibilidad frente al firmware mínimo.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a`.

## [0.3.1] - 2026-12-06 (commits `6b8d1a0`, `35c7051`)
- Corregida la versión en el encabezado de la ventana para mostrar `HubSnapshot.app_version` en lugar de la versión del sidecar HTTP `bridge.py` (que pasa a una línea secundaria).
- Renombrado agnóstico al dispositivo a **«Control remoto»** (`remote_control`) con registro extensible de dispositivos destino (`control.rs`: `hy300`, `android_tv`, `mac_media` planificado) y selector debajo del título.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (envía clave opcional `t=<target_id>` en `@rc`, retrocompatible con `0.6.1-b`).

## [0.3.0] - 2026-12-06 (commits `d72cd90`, `477a61d`, `ec6a75d`)
- Capa de adaptadores de sistema operativo en `platform.rs` (Llavero de macOS y token del puente) separada del núcleo compartido multiplataforma.
- Supervisor automático de reconexión BLE (`5 s` con backoff hasta `30 s`), reutilización silenciosa del vínculo Bluetooth de macOS y aviso único si falta re-emparejar.
- Píldora superior de estado con enlace, batería `%` (`@bat`) y versión de firmware reportada por el aparato (`peer_fw`).
- Notificaciones nativas con `tauri-plugin-notification` v2 (permiso pendiente, pérdida inesperada de enlace, batería baja `<= 20 %`, vínculo faltante).
- Puente local de aprobaciones de Claude Code en `127.0.0.1:7431` con autenticación Bearer en tiempo constante, tarjeta de permiso pendiente con botón «Responder en la terminal» (solo el aparato permite), hook `~/.aibuddy/claude-permission-hook.sh` (`0700`) e instalador idempotente con respaldo de `~/.claude/settings.json`.
- **Compatibilidad mínima:** firmware `>= 0.6.2-a` (requiere advertising de reconexión, `@bat` y overlay `¿Permitir?`).

## [0.2.2] - 2026-12-06 (commit `0312b60`)
- Flujo guiado de emparejado sin fallos silenciosos: paso explícito de PIN Bluetooth de 6 dígitos, checklist por etapa, mensajes de error claros y registro estructurado en `~/build/escuchar-bridge/logs/hub-link.log` (sin secretos).
- **Compatibilidad mínima:** firmware `>= 0.6.1-b`.

## [0.2.1] - 2026-12-06 (commits `71ee6a3`, `90a38a6`, `903b407`)
- Rango SAS actualizado a `00..99` (3 números, 1 en 1,000,000 por intento).
- Escaneo BLE aceptando UUID Omi o NUS y reutilización de un AI Buddy ya conectado.
- Regla de instalación única en `/Applications/AI Buddy.app` con limpieza automática del bundle de `target/`.
- **Compatibilidad mínima:** firmware `>= 0.6.1-a` (no compatible con `0.6.1` por el cambio SAS `mod 60 -> mod 100`).

## [0.2.0] - 2026-12-06 (commit `8677a0a`)
- Integración del enlace hub v1 (`ab-link`, rol Mac) dentro de `desktop-app/`: transporte BLE Nordic UART (`tauri-plugin-blec`) y simulador TCP (`127.0.0.1:7421`), emparejamiento X25519 + SAS, persistencia de clave `K` en el Llavero de macOS (`com.aibuddy.hub.link`) y panel inicial de control remoto (`@rc`).
- **Compatibilidad mínima:** firmware `0.6.1`.

## [0.1.1] - 2026-12-05 (commits `4a2fc3e`, `6a72ad8`)
- Prototipo de shell y diseño en `hub/app/` (Estado, Emparejar, Módulos, Mando, Ajustes) y manifiesto del workspace Cargo, luego consolidado en la app única `desktop-app/`.
- **Compatibilidad mínima:** simulador `ab-sim` únicamente.

## [0.1.0] - 2026-12-05 (commit `9fee415`)
- Primera versión de `desktop-app/` en Tauri 2: supervisor del sidecar `bridge.py` (Modo Escuchar en `127.0.0.1:7420`), vista de sesiones locales, previsualización dry-run de Notion, Login Item (`tauri-plugin-autostart`) y lista de módulos del Hub.
- **Compatibilidad mínima:** firmware `>= 0.5.0` (solo puente LAN/BLE Escuchar, sin protocolo hub v1).
