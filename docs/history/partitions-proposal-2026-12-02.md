# Propuesta de particiones 32 MB, AMOLED-1.75C (2026-12-02)

Estado: SOLO PROPUESTA. Nada se ha grabado en el aparato. Respaldo completo: `~/build/ai-buddy-fw-backup/full-32MB-2026-12-02.bin` (sha256 f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76).

## Tabla recomendada: Opción Q ("mínimo cambio"), archivo `partitions-proposal-2026-12-02.csv`

| Nombre | Tipo | Offset | Tamaño | Fin | Contenido |
|---|---|---|---|---|---|
| nvs | data/nvs | 0x9000 | 0x4000 (16K) | 0xd000 | SE PRESERVA (Wi-Fi, activación xiaozhi). Mismo offset y tamaño que hoy |
| otadata | data/ota | 0xd000 | 0x2000 (8K) | 0xf000 | hoy apunta a ota_0 (seq 1, estado 2). Se deja igual al grabar |
| phy_init | data/phy | 0xf000 | 0x1000 (4K) | 0x10000 | igual que hoy |
| nvs_ext | data/nvs | 0x10000 | 0x10000 (64K) | 0x20000 | NUEVA, en un hueco hoy en blanco. Ajustes del launcher sin tocar `nvs` |
| ota_0 | app/ota_0 | 0x20000 | 0x3f0000 (4032K) | 0x410000 | xiaozhi v2.5.2 es-ES (misma posición que hoy) |
| factory | app/factory | 0x410000 | 0x3f0000 (4032K) | 0x800000 | launcher Brookesia (hoy es ota_1, en blanco) |
| assets | data/spiffs | 0x800000 | 0x800000 (8M) | 0x1000000 | assets de xiaozhi (mismo offset y tamaño que hoy) |
| storage | data/spiffs | 0x1000000 | 0x1000000 (16M) | 0x2000000 | NUEVA, apps/sprites del launcher (flash hoy en blanco) |

Sin `ota_1`: xiaozhi no puede auto-actualizarse (esp_ota_get_next_update_partition devolvería la propia ota_0 y esp_ota_begin falla por conflicto). Es lo que pide el plan (OTA oficial bloqueado).

### Tamaños vs .bin reales (medidos)
| Imagen | Offset | Bytes | Slot | Libre |
|---|---|---|---|---|
| bootloader IDF 6.1.1 (cabecera 32MB) | 0x0 | 16 544 | 0x8000 | 50% |
| partition-table-Q.bin | 0x8000 | 3 072 | 0x1000 | 25% |
| launcher `esp-brookesia.bin` (IDF 5.5.5, ejemplo 03_esp-brookesia de la 1.75C) | 0x410000 | 2 657 120 | 0x3f0000 | 36% (1 471 648 B) |
| `xiaozhi.bin` v2.5.2 es-ES (IDF 6.1.1) | 0x20000 | 2 974 000 | 0x3f0000 | 28% (1 154 768 B) |
| `generated_assets.bin` es-ES | 0x800000 | 2 985 801 | 0x800000 | 64% |

Decisión D5 del plan (4M vs 5M para OTA): xiaozhi.bin = 2.97 MB < 3.5 MB, por lo tanto NO hace falta ampliar. El slot actual 0x3f0000 sobra.

### Preservado vs cambiado, y riesgo
| Cambio | Se preserva | Riesgo |
|---|---|---|
| Bootloader 0x0 (IDF 6.1.1, cabecera 32 MB, mismo DIO 80m) | n/a | MEDIO. Obligatorio si hay `storage` > 16 MB: el bootloader actual (IDF 6.1, cabecera 16 MB) valida particiones contra el tamaño de su cabecera y rechazaría la tabla (esp_partition_table_verify, flash_partitions.c). Mitigación: grabarlo en el mismo comando que la tabla. El ROM de USB no se puede sobrescribir, así que el peor caso es modo descarga y restaurar |
| Tabla 0x8000 | nvs, otadata, phy, ota_0, assets idénticos | MEDIO. Mal escrita = no arranca; recuperable por USB |
| factory en 0x410000 (antes ota_1 en blanco) | todo lo demás | BAJO. Region vacía hoy. Launcher compilado con IDF 5.5.5 sobre bootloader 6.1.1 sin probar en hardware |
| nvs_ext 0x10000 | n/a | BAJO. Hueco en blanco |
| storage 0x1000000 | n/a | MEDIO-BAJO. Flash GigaDevice c8/4019 (32MB, quad). Lectura con direcciones de 4 bytes en esp_flash no probada en este aparato. Las apps ejecutables y assets quedan < 16 MB a propósito (cache >16MB en quad es experimental en IDF 5.5.5/6.1.1) |
| otadata | NO se toca en el paso 1 | El aparato sigue arrancando xiaozhi hasta que se decida otra cosa |

## Opción P (ampliada), alternativa: `partitions-proposal-2026-12-02-optionP-expanded.csv`
nvs 0x9000/16K, otadata, phy, nvs_ext 0x10000/64K, factory 0x20000/0x7e0000 (~8 MB), ota_0 0x800000/4M, assets 0xc00000/4M, storage 0x1000000/16M.
- Úsala solo si el launcher supera ~4 MB. La referencia completa de Waveshare 1.75 (con todas las apps, IDF 5.5.5) mide 6 405 408 B y NO cabe en Q (4 128 768 B); en P sí (8 257 536 B).
- Costo: mueve xiaozhi (0x20000 a 0x800000) y assets (0x800000 a 0xc00000), o sea reescribe todo y se pierde la ventaja de "no tocar lo que ya funciona". Assets limitado a 4M (hoy usa 2.99 MB).
- Compilado y verificado con esta tabla: launcher 2 657 120 B y xiaozhi 2 974 000 B (artefactos en `dist-optionP/`).

## Qué NO está validado
- Nada se ha probado en hardware. Un build exitoso no valida pantalla, táctil, audio, PMU ni arranque.
- El launcher compilado es el DEMO de Waveshare/Brookesia (SquareLine) para la 1.75C, NO el launcher final: no tiene icono "Asistente", ni `agent_roster`, ni español, ni el cambio de arranque a ota_0. Es el spike 0B/0A de arranque.
- xiaozhi stock v2.5.2 no tiene el parche de "volver al launcher" (clear otadata). Una vez que se entra a xiaozhi desde el launcher no hay botón de regreso; se vuelve borrando otadata por USB.
- Bootloader IDF 6.1.1 arrancando app IDF 5.5.5 (factory) y bootloader 5.5.5 arrancando app 6.1.1: ambos sin probar. Se recomienda 6.1.1 por ser de la misma familia que el que corre hoy (6.1). Alterno: `bootloader-ALT-idf5.5.5-32MBhdr.bin`.
