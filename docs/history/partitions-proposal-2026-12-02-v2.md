# Propuesta de particiones 32 MB, AMOLED-1.75C (2026-12-02) — v2

Esta es la versión v2, corregida tras COUNCIL-R3 (Gemini Neon High). El original `partitions-proposal-2026-12-02.md` no se tocó.

Estado: SOLO PROPUESTA. Nada se ha grabado en el aparato. Respaldo: `~/build/ai-buddy-fw-backup/full-32MB-2026-12-02.bin` (sha256 f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76).

Cambio principal vs v1: el bootloader de Paso 1 es **`bootloader-ALT-idf5.5.5-32MBhdr.bin`**, no el de IDF 6.1.1. Motivo: la guía de Espressif (IDF 5.5.5 `docs/en/api-guides/bootloader.rst`, Bootloader Compatibility) dice que un bootloader puede arrancar apps de una IDF **más nueva**, y **no** soporta arrancar apps de una IDF **más vieja**. El launcher factory está compilado con IDF 5.5.5; xiaozhi (ota_0) es IDF 6.1 / 6.1.1. Un bootloader 6.1.1 no podría arrancar el factory 5.5.5. Un bootloader 5.5.5 sí puede (en contrato) arrancar ambas. El binario 6.1.1 queda solo como referencia, no se usa en el plan de flasheo.

## Tabla recomendada: Opción Q (sin cambios de offsets vs v1)

Archivo: `partitions-proposal-2026-12-02.csv` (el CSV de Q no cambió).

| Nombre | Tipo | Offset | Tamaño | Fin | Contenido |
|---|---|---|---|---|---|
| nvs | data/nvs | 0x9000 | 0x4000 (16K) | 0xd000 | SE PRESERVA. Solo Wi-Fi/phy/xiaozhi. El launcher NO debe llamar `nvs_flash_erase()` sobre `"nvs"` |
| otadata | data/ota | 0xd000 | 0x2000 (8K) | 0xf000 | Hoy: seq=1, estado 0x2 (`ESP_OTA_IMG_VALID`). No se toca en Paso 1 |
| phy_init | data/phy | 0xf000 | 0x1000 (4K) | 0x10000 | Igual que hoy. No se reescribe en Paso 1 |
| nvs_ext | data/nvs | 0x10000 | 0x10000 (64K) | 0x20000 | NUEVA, hueco en blanco. Todo estado del launcher/apps (`launcher`, `buddy`, `agent_roster`). Init con `nvs_flash_init_partition("nvs_ext")`. Auto-erase solo de esta partición, nunca de `"nvs"` |
| ota_0 | app/ota_0 | 0x20000 | 0x3f0000 (4032K) | 0x410000 | xiaozhi (misma posición que hoy). Bin medido: 2 974 000 B, 28% libre |
| factory | app/factory | 0x410000 | 0x3f0000 (4032K) | 0x800000 | launcher Brookesia (hoy ota_1, en blanco). Demo medido: 2 657 120 B, 36% libre |
| assets | data/spiffs | 0x800000 | 0x800000 (8M) | 0x1000000 | assets de xiaozhi, mismo offset. Pack medido: 2 985 801 B, 64% libre. Debe quedar < 16 MB (mmap) |
| storage | data/spiffs | 0x1000000 | 0x1000000 (16M) | 0x2000000 | NUEVA, 16 MB altos (hoy 0xFF). Solo acceso `esp_flash` de 4 bytes, no mmap/XIP. Sin probar aún en este chip |

Sin `ota_1`: `esp_ota_get_next_update_partition` cae en ota_0 y `esp_ota_begin` devuelve `ESP_ERR_OTA_PARTITION_CONFLICT`. Eso frena la escritura, no el bucle de consulta a `api.tenclass.net`. Para producción es-ES sigue haciendo falta el parche D3 en `ota.cc`.

D5 (ampliar OTA a 5M si xiaozhi.bin > 3.5 MB): no aplica (2.97 MB).

### Tamaños vs .bin reales
| Imagen | Offset | Bytes | Slot | Libre |
|---|---|---|---|---|
| bootloader IDF **5.5.5** (cabecera 32MB) — el de Paso 1 | 0x0 | 22 368 | 0x8000 | 32% |
| bootloader IDF 6.1.1 (cabecera 32MB) — NO usar mientras factory sea 5.5.5 | 0x0 | 16 544 | 0x8000 | 50% |
| partition-table-Q.bin | 0x8000 | 3 072 | 0x1000 | 25% |
| launcher demo `esp-brookesia.bin` (IDF 5.5.5) | 0x410000 | 2 657 120 | 0x3f0000 | 36% |
| `xiaozhi.bin` v2.5.2 es-ES (IDF 6.1.1) | 0x20000 | 2 974 000 | 0x3f0000 | 28% |
| `generated_assets.bin` es-ES | 0x800000 | 2 985 801 | 0x800000 | 64% |

### Preservado vs cambiado, y riesgo
| Cambio | Se preserva | Riesgo |
|---|---|---|
| Bootloader 0x0, IDF **5.5.5**, cabecera 32 MB, DIO 80m | n/a | MEDIO, pero el contrato de Espressif lo cubre para apps más nuevas. Obligatorio si hay `storage` > 16 MB: `g_rom_flashchip.chip_size` sale del **header** del bootloader (`bootloader_flash_config_esp32s3.c`), no de JEDEC. El bootloader actual (IDF 6.1, header 16 MB) rechazaría la tabla Q. `APP_ROLLBACK_ENABLE` no muta otadata en estado VALID (0x2), así que Paso 1 debe seguir arrancando ota_0. Primera prueba en hardware: 5.5.5 BL → xiaozhi 6.1 actual |
| Tabla 0x8000 | nvs, otadata, phy, ota_0, assets en los mismos offsets | MEDIO. Mal escrita = no arranca; recuperable por USB. Siempre grabar bootloader y tabla juntos |
| factory en 0x410000 (antes ota_1 en blanco) | todo lo demás | BAJO para la escritura (región vacía). El demo no es el launcher final |
| nvs_ext 0x10000 | nvs default intacto | BAJO si se respeta la regla de no borrar `"nvs"` |
| storage 0x1000000 | n/a | MEDIO-BAJO. Sin probar en GigaDevice c8/4019. Apps y assets quedan < 16 MB |
| otadata | no se toca en Paso 1 | El aparato sigue arrancando xiaozhi hasta Paso 2 |

## Opción Q2 (solo si el launcher real supera ~3.8 MB)

Archivo: `partitions-proposal-2026-12-02-optionQ2-fallback.csv`. No es la tabla de Spike 0A.

- `factory 0x5F0000` (~5.94 MB) @0x410000, termina en 0xA00000
- `assets 6M` @0xA00000, termina en 0x1000000 (sigue mmap-able)
- `nvs`, `otadata`, `phy_init`, `ota_0` y `nvs_ext` igual que Q

## Opción P (no recomendada para Spike 0A)

Sigue en `partitions-proposal-2026-12-02-optionP-expanded.csv`. Mueve xiaozhi y assets, assets baja a 4 MB. Usar solo si se decide un factory ~8 MB y se acepta reescribir ota_0/assets en el primer flash.

## Qué sigue sin validar en hardware
- Bootloader IDF 5.5.5 (32 MB) arrancando el ota_0 actual (IDF 6.1, header 16 MB) y, más adelante, el ota_0 nuevo (IDF 6.1.1)
- `esp_flash` de 4 bytes / SPIFFS en `storage` @0x1000000
- Tamaño final del launcher en español + `agent_roster` frente a los 4 032 KB de Q
- Si la activación de xiaozhi.me sobrevive al Paso 3
- eFuses de flash encryption / secure boot (paso 0, `get-security-info`)
- mAh de la LiPo, corriente de sleep, pin PWR/GPIO3
