# App Móvil (Android primero, luego iOS)

La Fase 4 del plan (`docs/plan/ROADMAP.md`) trae la app móvil del Hub.

## Estado (0.5.2)
- **Spike en curso (`#78`):** `tauri-plugin-blec` en Android para emparejar y enviar 1 chunk. Plan B si falla: Flutter + FFI.
- **Núcleo compartido:** el puente HTTP/ABEC/HMAC migra a Rust nativo que comparten móvil y escritorio (`#79`).
- **Permisos Android 12+:** `BLUETOOTH_SCAN` (sin location), `BLUETOOTH_CONNECT`, `FOREGROUND_SERVICE`, notificaciones para el overlay Aprobar.
- **Uso en calle:** hotspot del teléfono como túnel; el aparato conecta por Wi-Fi al hotspot y los módulos del Hub llegan por WSS.
- **Relevo de audio:** A2DP a audífonos Bluetooth desde Android (`#81`).
- **Paridad iOS:** la app iOS del Hub reusa el mismo núcleo Rust (`#82`).

## Referencias
- Hoja de diseño: `mobile_android_sheet` en el repositorio privado de diseño (texto solo, ver `docs/plan/ROADMAP.md`).
- Protocolo del enlace: `desktop-app/` y `bridge/`.
