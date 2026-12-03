# Plan de flasheo y rollback (2026-12-02) — v2 — NO EJECUTADO

Versión v2 tras COUNCIL-R3 (Gemini Neon High). El original `FLASH-AND-ROLLBACK-PLAN-NOT-EXECUTED.md` no se tocó.
NADA de esto se ha corrido. Cada bloque de ESCRITURA necesita el OK explícito de Ignacio.

Cambios vs v1: bootloader de Paso 1 = IDF **5.5.5** (no 6.1.1); se quita el `read-flash` de 0x0–0x20000 del Paso 0 por defecto (evita un volcado extra de NVS); flags `--chip` / `--before` / `--after` / `--flash-mode keep` unificados; `verify-flash` también en rollback; comprobación de tamaños de los cortes `dd`; `pt-after.bin` bajo `~/build/ai-buddy-fw/tmp/`.

Variables (Mac):
```sh
ES=~/build/.venv-esptool/bin/esptool        # esptool 5.7.0
PORT=/dev/cu.usbmodem1101                   # re-detectar con: ls /dev/cu.usbmodem*
D=~/build/ai-buddy-fw/dist
BK=~/build/ai-buddy-fw-backup/full-32MB-2026-12-02.bin
TMP=~/build/ai-buddy-fw/tmp
mkdir -p $TMP
```
NO usar `idf.py flash` ni `merged-binary.bin` de ninguna build: en la tabla Q, IDF coloca xiaozhi.bin en `factory` (0x410000). Los offsets van a mano.

## Paso 0: pre-chequeos (solo lectura) — OK #0
```sh
cd $D && shasum -a 256 -c SHA256SUMS
shasum -a 256 $BK    # debe ser f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76
ls /dev/cu.usbmodem*
$ES --chip esp32s3 --port $PORT --baud 921600 --before default-reset --after hard-reset chip-id
$ES --chip esp32s3 --port $PORT --before default-reset --after hard-reset get-security-info
```
No se vuelve a leer 0x0–0x20000 por defecto: Paso 1 no escribe 0x9000–0x20000 y ya existe el respaldo completo de las 02:05. Si Ignacio pide una foto fresca de esa franja (incluye NVS con credenciales), va con OK propio, `--before default-reset --after hard-reset`, `chmod 600`, y no se sube a ningún lado.

## Paso 1: bootloader 5.5.5 + tabla Q + launcher en factory — OK #1
No toca nvs, otadata, phy_init, ota_0 ni assets. El aparato debe seguir arrancando xiaozhi (otadata sigue en VALID/ota_0).
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0      $D/bootloader-ALT-idf5.5.5-32MBhdr.bin \
  0x8000   $D/partition-table-Q.bin \
  0x410000 $D/factory-launcher-brookesia-175c.bin

$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0      $D/bootloader-ALT-idf5.5.5-32MBhdr.bin \
  0x8000   $D/partition-table-Q.bin \
  0x410000 $D/factory-launcher-brookesia-175c.bin

$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  read-flash 0x8000 0xc00 $TMP/pt-after.bin
# decodificar y comparar con $D/partition-table-Q.bin
```
(write-flash borra solo los sectores que escribe y verifica el md5 de cada región; no usar --erase-all.)
Esperado: la pantalla vuelve a xiaozhi. En el monitor serie (OK incluido en #1): el bootloader reporta flash 32MB, acepta la tabla Q, arranca el ota_0 actual, mmap de assets OK, Wi-Fi/activación/altavoz/micrófono OK, 0 errores AFE. Si NO arranca: ROLLBACK R2 o R3.

## Paso 2: otadata en blanco para probar el launcher — OK #2
Sin otadata válido el bootloader elige `factory` (`bootloader_utility.c`, "Defaulting to factory image"). `APP_ROLLBACK_ENABLE` no aborta factory (factory no tiene estado en otadata).
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0xd000 $D/ota_data_initial-blank.bin

$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0xd000 $D/ota_data_initial-blank.bin
```
Comprobar pantalla/táctil del demo Brookesia, y un **cold boot** (PWR 4 s apagado y volver a encender, no solo RESET) que caiga en factory.

## Paso 3 (opcional): xiaozhi es-ES + assets — OK #4, solo después de #1–#3
Idealmente con el parche D3 de `ota.cc` ya aplicado. Si no, aceptar el riesgo de bucles de consulta OTA que fallan en `esp_ota_begin` con `ESP_ERR_OTA_PARTITION_CONFLICT`.
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x20000  $D/ota0-xiaozhi-v2.5.2-175c-es-ES.bin \
  0x800000 $D/assets-xiaozhi-v2.5.2-es-ES.bin

$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x20000  $D/ota0-xiaozhi-v2.5.2-175c-es-ES.bin \
  0x800000 $D/assets-xiaozhi-v2.5.2-es-ES.bin
```
Riesgos: se reescriben assets (tema/wake word); NVS se conserva, pero la reactivación en xiaozhi.me no está verificada. Después: UI en español y un soak de voz de 5–10 min (30 min antes del ok de v1).

## ROLLBACK
Los cortes salen del respaldo y **no incluyen nvs** (0x9000–0xd000), que pudo cambiar después de las 02:05.
```sh
S=~/build/ai-buddy-fw-backup/slices
mkdir -p $S && chmod 700 $S
dd if=$BK of=$S/0x0-0x9000.bin     bs=4096 skip=0  count=9   # bootloader + tabla original
dd if=$BK of=$S/0xd000-0x10000.bin bs=4096 skip=13 count=3   # otadata + phy_init
dd if=$BK of=$S/otadata-0xd000.bin bs=4096 skip=13 count=2   # solo otadata
# tamaños obligatorios antes de escribir:
#   $S/0x0-0x9000.bin      = 36864
#   $S/0xd000-0x10000.bin  = 12288
#   $S/otadata-0xd000.bin  = 8192
```

- **R1** (volver a xiaozhi tras Paso 2; 8 KB) — OK #3:
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0xd000 $S/otadata-0xd000.bin
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0xd000 $S/otadata-0xd000.bin
```
  Confirmar que xiaozhi vuelve con Wi-Fi y activación.

- **R2** (deshacer Paso 1 sin tocar nvs, ota_0 ni assets):
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0    $S/0x0-0x9000.bin \
  0xd000 $S/0xd000-0x10000.bin
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0    $S/0x0-0x9000.bin \
  0xd000 $S/0xd000-0x10000.bin
```
  Bootloader y tabla se restauran juntos (36 864 B cubren el slot de 32 KB más la tabla). Eso evita el cruce de un bootloader de 16 MB con una tabla que declara `storage` a 32 MB. La imagen nueva en 0x410000 puede quedarse: con la tabla vieja esa región vuelve a ser `ota_1` y el bootloader, con seq=1 VALID, arranca ota_0 e ignora ota_1.
  Opcional, dejar factory/ota_1 en blanco otra vez: `$ES --chip esp32s3 --port $PORT --before default-reset --after hard-reset erase-region 0x410000 0x3f0000` (es un borrado: pide OK #5).

- **R3** (restauración total del 2026-12-02 02:05; también vuelve el NVS de esa hora) — parte de OK #5:
```sh
shasum -a 256 $BK    # f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0 $BK
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  verify-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0 $BK
```

Si el puerto no aparece o no arranca: modo descarga (mantener BOOT, pulsar y soltar RESET, soltar BOOT). El ROM USB-JTAG del ESP32-S3 no se sobrescribe, siempre hay vuelta con R3.

## OKs (ninguno otorgado todavía)
0. Paso 0, solo lectura: checksums, `chip-id`, `get-security-info` (sin volcar NVS).
1. Paso 1: bootloader **5.5.5** 32 MB + tabla Q + demo factory, `verify-flash` y revisión del monitor serie (xiaozhi sigue arrancando).
2. Paso 2: otadata en blanco, demo en pantalla/táctil y cold boot a factory.
3. R1: restaurar otadata y confirmar que xiaozhi vuelve con Wi-Fi y activación.
4. Paso 3 opcional: xiaozhi es-ES + assets, solo si #1–#3 salieron bien (mejor con parche `ota.cc`).
5. Solo si hace falta: `erase-region` de R2, o restauración total R3 (avisa que el NVS vuelve al de las 02:05).
