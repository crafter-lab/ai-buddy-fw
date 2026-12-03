# Plan de flasheo y rollback (2026-12-02) -- NO EJECUTADO

NADA de esto se ha corrido. Cada bloque de ESCRITURA necesita el OK explícito de Ignacio.
Variables (Mac):
```sh
ES=~/build/.venv-esptool/bin/esptool        # esptool 5.7.0
PORT=/dev/cu.usbmodem1101                   # re-detectar con: ls /dev/cu.usbmodem*
D=~/build/ai-buddy-fw/dist
BK=~/build/ai-buddy-fw-backup/full-32MB-2026-12-02.bin
```
NO usar `idf.py flash` ni `merged-binary.bin` de ninguna build: IDF pone xiaozhi.bin en `factory` (0x410000). Los offsets van a mano, como abajo.

## Paso 0: pre-chequeos (solo lectura)
```sh
cd $D && shasum -a 256 -c SHA256SUMS
shasum -a 256 $BK    # debe ser f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76
ls /dev/cu.usbmodem*
$ES --port $PORT --baud 921600 --after no-reset chip-id
# foto previa de 0x0-0x20000 (NVS actual incluido; contiene credenciales: chmod 600, no subir a ningún lado)
$ES --port $PORT --baud 921600 --before no-reset --after no-reset read-flash 0x0 0x20000 ~/build/ai-buddy-fw-backup/pre-flash-0x0-0x20000.bin && chmod 600 ~/build/ai-buddy-fw-backup/pre-flash-0x0-0x20000.bin
```
Evidencia de que la flash NO está cifrada ni con secure boot: la tabla de particiones del respaldo se leyó en claro y se decodificó. Confirmable aparte con `$ES --port $PORT get-security-info` (solo lectura).

## Paso 1: escribir bootloader + tabla + launcher en factory (OK #1)
No toca nvs, otadata, phy_init, ota_0, assets. El aparato debe seguir arrancando xiaozhi.
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset \
  write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x0      $D/bootloader-idf6.1.1-32MBhdr.bin \
  0x8000   $D/partition-table-Q.bin \
  0x410000 $D/factory-launcher-brookesia-175c.bin
```
(write-flash borra solo los sectores que escribe y verifica el md5 de cada región; no usar --erase-all.)
Verificación (solo lectura):
```sh
$ES --port $PORT --baud 460800 verify-flash 0x0 $D/bootloader-idf6.1.1-32MBhdr.bin 0x8000 $D/partition-table-Q.bin 0x410000 $D/factory-launcher-brookesia-175c.bin
$ES --port $PORT read-flash 0x8000 0xc00 /tmp/pt-after.bin     # decodificar y comparar con partition-table-Q.bin
```
Esperado: la pantalla vuelve a xiaozhi como hoy (otadata sigue en ota_0). Si NO arranca: ir a ROLLBACK R2/R3.

## Paso 2: probar el launcher (OK #2, aparte)
Poner otadata en blanco: sin otadata válido el bootloader arranca `factory`.
```sh
$ES --port $PORT --baud 460800 write-flash --flash-mode keep --flash-freq keep --flash-size keep 0xd000 $D/ota_data_initial-blank.bin
```
Verificar pantalla/táctil del demo Brookesia. Volver a xiaozhi: ROLLBACK R1.

## Paso 3 (opcional, OK #3 aparte): reemplazar xiaozhi por la build es-ES
El aparato ya corre v2.5.2; esta build solo cambia el idioma a es-ES.
```sh
$ES --chip esp32s3 --port $PORT --baud 460800 write-flash --flash-mode keep --flash-freq keep --flash-size keep \
  0x20000  $D/ota0-xiaozhi-v2.5.2-175c-es-ES.bin \
  0x800000 $D/assets-xiaozhi-v2.5.2-es-ES.bin
```
Riesgos: reescribe assets (tema/wake word); NVS se conserva pero la reactivación en xiaozhi.me no está verificada si cambia el nombre de placa reportado (`esp32-s3-touch-amoled-1.75c`).

## ROLLBACK
Los cortes se sacan del respaldo, sin tocar nvs (0x9000-0xd000), que pudo cambiar después del respaldo.
```sh
S=~/build/ai-buddy-fw-backup/slices; mkdir -p $S && chmod 700 $S
dd if=$BK of=$S/0x0-0x9000.bin   bs=4096 skip=0  count=9     # bootloader + tabla original (sin nvs)
dd if=$BK of=$S/0xd000-0x10000.bin bs=4096 skip=13 count=3   # otadata + phy_init originales
dd if=$BK of=$S/otadata-0xd000.bin bs=4096 skip=13 count=2   # solo otadata original
```
- R1 (volver a xiaozhi tras el paso 2; 1 escritura, 8 KB):
  `$ES --port $PORT write-flash --flash-mode keep --flash-freq keep --flash-size keep 0xd000 $S/otadata-0xd000.bin`
- R2 (deshacer todo el paso 1 sin tocar nvs, ota_0 ni assets):
  `$ES --port $PORT --baud 460800 write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 $S/0x0-0x9000.bin 0xd000 $S/0xd000-0x10000.bin`
  y opcionalmente dejar factory en blanco como estaba: `$ES --port $PORT erase-region 0x410000 0x3f0000` (esto es un borrado: pide su propio OK).
- R3 (restauración total del 2026-12-02 02:05, sobrescribe también NVS con el estado de esa hora):
  `shasum -a 256 $BK` (debe dar f41c8a55...), luego
  `$ES --chip esp32s3 --port $PORT --baud 460800 --before default-reset --after hard-reset write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 $BK`
- Si el puerto no aparece o no arranca: modo descarga (mantener BOOT, pulsar y soltar RESET, soltar BOOT). El ROM USB-JTAG del ESP32-S3 no se puede sobrescribir, por lo que siempre hay camino de vuelta con R3.

## OKs necesarios (ninguno otorgado todavía)
1. Paso 1 (grabar bootloader+tabla+factory en /dev/cu.usbmodem1101) y su verify.
2. Paso 2 (escribir otadata en blanco para probar el launcher).
3. Paso 3 opcional (xiaozhi es-ES + assets).
4. Cualquier borrado (`erase-region`) del rollback R2.
