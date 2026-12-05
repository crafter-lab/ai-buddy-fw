# index.md (ai-buddy-fw, PUBLICO)

Mapa del repo. Reglas y comandos en `AGENTS.md`. Una linea por carpeta o doc clave.

## Raiz
- `AGENTS.md`: reglas y comandos para agentes de codigo (empezar aca).
- `CLAUDE.md`: senal que apunta a `AGENTS.md` y `index.md`.
- `index.md`: este mapa.
- `README.md`: intro para humanos (que es, caracteristicas, capturas QEMU).
- `LICENSE`: MIT. `CHANGELOG.md`: versiones. `CONTRIBUTING.md`: como colaborar.

## Por producto
- `firmware/launcher/`: el OS (main/, components/ai_buddy_apps/, tests/, tools/, ylite/). Slot factory `0x410000`.
- `firmware/xiaozhi/`: patch del agente de voz xiaozhi (rama ab1).
- `firmware/brookesia08/`: prueba de Brookesia 0.8 (no va a produccion).
- `firmware/partitions/`: tabla de particiones Q (32 MB).
- `desktop-app/`: Hub Tauri 2 (macOS primero, luego Windows; menu bar, BLE, modulos tunel). Ver `desktop-app/README.md` y `docs/design/hub-architecture.md`.
- `bridge/voz-watch/`: supervisor del puente de voz (scheduler + notificaciones).
- `bridge/xiaozhi-bridge/`: server MCP host para encargos de voz (bridge.py, server.py).
- `mobile/`: app movil Android/iOS (plan de Fase 4, solo README por ahora).
- `dist/`: SHA256SUMS e IMAGE-INFO.txt (los binarios van a GitHub Releases).
- `tests/`: tests de host (pwr_det_test.c, xz/).
- `private/`: gitignoreado; clona aca el repo privado de diseno para ver las dos partes en local.

## tools/
- `tools/scripts/wtbuild.sh`: build del launcher de un worktree en scratch tree (Docker idf).
- `tools/scripts/wtqemu.sh`: build + QEMU con patch harness lock2.1.
- `tools/scripts/wtq3.sh`: build + QEMU con harness in-tree (`-DAB_QEMU=1`).
- `tools/scripts/check-size.sh`: puerta de tamano (presupuesto de particion y bitmaps).
- `tools/scripts/sync-from-workspace.sh`: refresca copias desde el workspace de desarrollo (solo el dueno).
- `tools/scripts/backup-commit.sh`: commit de respaldo + push.
- `tools/qemu/`: run.sh, fbdecode.py, pt-qemu.csv, patches harness (lock1, lock2, lock2.1), tests x8/x9.
- `tools/host-preview/`: preview de caras en host (Makefile, preview.c, compare.py).

## docs/
- `docs/plan/PLAN.md`: plan v5 paso a paso (las 7 fases, issues y criterios).
- `docs/plan/ROADMAP.md`: resumen de fases con issues y referencias visuales.
- `docs/build-flash/BUILD.md`: build con Docker. `docs/build-flash/QEMU.md`: harness QEMU. `docs/build-flash/FLASH-AND-ROLLBACK.md`: flasheo y rollback. `docs/build-flash/CHECKPOINTS.md`: checkpoints de flasheo.
- `docs/history/`: resultados y propuestas viejas (QEMU-X8/X9/X10, SIZE-REPORT, LOCK3, particiones 0.4.2, planes no ejecutados).
- `docs/hardware/OS-BASE-SPEC.md`: especificacion de la placa y del OS base.
- `docs/hardware/UPSTREAMS.md`: versiones pin y lo que esta vendoreado.
- `docs/hardware/BRIDGE.md`: arquitectura del puente de voz. `docs/hardware/MUSIC.md`: musica del launcher.
- `docs/design/`: referencias de diseno solo en texto, renders QEMU, scripts de render, assets de logos.
- `docs/design/hub-architecture.md`: arquitectura del Hub Tauri.
- `docs/decisions/SPEC-A-safe-exit.md`: spec de decision de salida segura (Y-lite, PWR).
- `docs/vision/`: notas de vision (vacio por ahora).

## Reglas rapidas
- Sin em dash. Sin marcas de terceros en publico (la ranura de emulador se llama "ranura privada de emulador"). Siempre "Meta Muse".
- Hojas de diseno: solo referencias de texto aqui; las hojas editables viven en el repo privado.
