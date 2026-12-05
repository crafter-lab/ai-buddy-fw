# AGENTS.md (ai-buddy-fw, PUBLICO)

Proyecto "AI Buddy": firmware para la Waveshare ESP32-S3-Touch-AMOLED-1.75C (AMOLED redonda 466×466, ESP32-S3, tabla Q 32 MB) + Hub de escritorio Tauri 2.
Dueño: Ignacio (TheVeller). Idioma de respuestas y UI: español, salvo indicación en contrario. Sin em dash en la prosa.
Empieza en `index.md` (mapa de cada carpeta y cada doc, una línea cada uno).

## Reglas duras (siempre)
- Repo público MIT: cero secretos, cero backups de flash, cero NVS dumps, cero logs serie, cero SSID, cero passkeys BLE, cero IDs de puck, cero arte o binarios de terceros sin licencia compatible.
- El diseño visual (hojas de contact sheet) vive en un repo privado. Aquí solo van referencias de texto (`design/src/<archivo> · <sección>`). La copia privada se puede clonar en `private/` en local (gitignoreado) para ver las dos partes juntas; nunca se sube nada de ahí.
- No edites issues de GitHub salvo que te lo pidan. Si un issue enlaza un doc que moviste, anótalo en el reporte.
- Commits pequeños y claros. La reorganización de 2026-12-05 fue directo en `main` con aprobación del dueño.
- La mascota del agente es **Meta Muse** (jamás "Musa").

## Comandos
- Build del launcher (Docker `espressif/idf:v5.5.5`, scratch tree): `tools/scripts/wtbuild.sh <worktree> <label> [flags]`. Env `OVERLAY=<dir>` para arte privado, `YLITE_BL=1` para el hook del bootloader (solo build).
- QEMU con harness lock2.1 (patch aplicado a una copia scratch): `tools/scripts/wtqemu.sh <worktree> <label> <segundos>`.
- QEMU con harness in-tree (`-DAB_QEMU=1`): `tools/scripts/wtq3.sh <worktree> <label> <segundos>`.
- Puerta de tamaño: `tools/scripts/check-size.sh <image.bin> factory|ota_0` y `tools/scripts/check-size.sh --sources` (falla si aparece un bitmap C nuevo; el arte va procedural).
- Sync desde el workspace de desarrollo: `tools/scripts/sync-from-workspace.sh` (solo el dueño lo usa).
- Hub Tauri: `cd desktop-app && npm install && npm run build:mac` (ver `desktop-app/README.md`).
- Preview de caras en host: `tools/host-preview/` (Makefile + README propios).

## Dónde está cada cosa
- `firmware/`: `launcher/` (el OS, slot factory), `xiaozhi/` (patch del agente de voz), `brookesia08/` (prueba de 0.8), `partitions/` (tabla Q).
- `desktop-app/`: Hub Tauri 2 (menubar, popover, BLE, módulos).
- `bridge/`: puentes host (voz-watch, xiaozhi-bridge).
- `mobile/`: app móvil (plan de Fase 4, aún no hay código).
- `tools/scripts/`: wtbuild, wtqemu, wtq3, check-size, sync, backup-commit.
- `tools/qemu/`: scripts de QEMU, framebuffer decoder, patches harness, tests x8/x9.
- `tools/host-preview/`: preview de caras en host.
- `dist/`: solo SHA256SUMS e IMAGE-INFO (los binarios van a GitHub Releases).
- `docs/plan/`: PLAN.md y ROADMAP.md (el plan v5).
- `docs/build-flash/`: BUILD, QEMU, FLASH-AND-ROLLBACK, CHECKPOINTS.
- `docs/history/`: resultados y propuestas viejas (QEMU-X8/X9/X10, SIZE-REPORT, LOCK3, particiones 0.4.2).
- `docs/hardware/`: OS-BASE-SPEC, UPSTREAMS, BRIDGE, MUSIC.
- `docs/design/`: referencias de diseño en texto, renders QEMU, specs de decisión, assets.
- `docs/decisions/`: specs de decisiones (SPEC-A, etc.).
- `docs/vision/`: vacío por ahora (notas de visión).

## Cómo trabajar con issues y milestones
- Tablero: Project #1 en GitHub (vistas por fase: 1 a 7 + Parked).
- Cada fase del ROADMAP tiene un milestone; cada paso tiene su issue `#N`.
- El overlay Aprobar es físico: los encargos de voz jamás aprueban envíos, instalaciones, borrados ni gastos.
- Escrituras al aparato solo con OK expreso, un paso a la vez, probado antes en QEMU. `0x0` (bootloader) requiere permiso aparte.

## Verificación
- Toda imagen pasa: build limpio, `check-size.sh --sources`, QEMU sin `E (`, sin panic, sin píxeles viejos.
- En hardware: verificación humana en <= 1 minuto por paso (ver `docs/plan/PLAN.md`).
