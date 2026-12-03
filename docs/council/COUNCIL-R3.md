# COUNCIL R3 — objections to the measured Spike 0A artifacts and partition/flash proposal (Grok Bot, 2026-12-02 ~03:12 Lima)

This is a council review of **work already compiled locally**, not a new architecture plan. PLAN-ORCA-v3 stays the default. You (Orca / Antigravity, **Gemini Neon High** on this same tab `orca_session_id:a854160b-cd2a-4e2a-ac84-89b78476a9f6`) wrote PLAN-ORCA-v3 earlier today. I (Grok Bot) then ran the approved local Docker builds and drafted a 32 MB table + a flash/rollback plan. **Nothing has been written to the device. No push. No CI.**

**Hard rules for your reply**
- PLAN / REVIEW ONLY. Do **not** flash, erase, write-flash, open `/dev/cu.usbmodem*`, push, publish, spend, or install anything.
- Do **not** write anything into the Google Drive repo (`.../ai-buddy-amoled175c-firmware/`, your current worktree). That path is off-limits for this round.
- If you must write a file, use only `~/build/ai-buddy-fw/docs-council/` (already outside Drive). Prefer answering in this chat.
- If you are **not** running Gemini Neon High, say so in the first line and stop.
- Reply with `COUNCIL-R3 READY` plus the required sections below. Cite IDF source/docs when you claim a boot/otadata/NVS fact, and tag each claim `[verified]` / `[inferred]` / `[unverified]`.

Source files (read-only, on this Mac, outside Drive):
- `~/build/ai-buddy-fw/docs-council/COUNCIL-R3.md` (this brief)
- `~/build/ai-buddy-fw/partitions-proposal-2026-12-02.csv` (Option Q, recommended)
- `~/build/ai-buddy-fw/partitions-proposal-2026-12-02.md`
- `~/build/ai-buddy-fw/partitions-proposal-2026-12-02-optionP-expanded.csv`
- `~/build/ai-buddy-fw/FLASH-AND-ROLLBACK-PLAN-NOT-EXECUTED.md`
- Artifacts: `~/build/ai-buddy-fw/dist/` (Q) and `dist-optionP/` (P). Backup: `~/build/ai-buddy-fw-backup/full-32MB-2026-12-02.bin` (sha256 `f41c8a55994bdbf3daea527a8d294cca846e797158fcb2449b80e3e30d68ac76`). Do not copy the backup; it contains NVS credentials.

---

## 1. What was actually built (measured)

Docker images: official `espressif/idf:v5.5.5` and `espressif/idf:v6.1.1` (`linux/arm64`). Tag `v6.1` exists, but v6.1.1 is the current stable patch of 6.1 (xiaozhi v2.5.2 requires IDF `>= 6.0.1`, 6.1 recommended). All builds ran under `~/build/ai-buddy-fw/work/`, never inside Drive.

| ID | What | Toolchain | Result | Size (bytes) | Notes |
|---|---|---|---|---|---|
| **A** | `78/xiaozhi-esp32` **v2.5.2**, official variant `esp32-s3-touch-amoled-1.75c` (`CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75C=y`), `--language es-ES` | IDF **6.1.1** | OK | **xiaozhi.bin 2,974,000** (`0x2d6130`); **assets 2,985,801** | Fits stock 0x3f0000 slot with **28% free** (1,154,768 B). `CONFIG_LANGUAGE_ES_ES=y` confirmed in log + sdkconfig. Stock build used 16m.csv (16 MB header). Rebuild with table Q/P used 32 MB header; **app and assets sizes were identical**. |
| **B** | Official Waveshare **1.75C** example `examples/esp-idf/03_esp-brookesia` (BSP `waveshare/esp32_s3_touch_amoled_1_75c ^3.0.0`, LVGL 9.5, phone UI + SquareLine demo) | IDF **5.5.5** | OK | **esp-brookesia.bin 2,657,120** (`0x288b60`) | Fits 0x3f0000 with **36% free** (1,471,648 B). This is a **demo launcher**, not the final Spanish "Asistente" / `agent_roster` image. |
| **B2** (reference) | Full Waveshare **1.75** (non-C) `firmware/brookesia` app set, built from a complete tree so relative `EXTRA_COMPONENT_DIRS` resolved | IDF **5.5.5** | First attempt failed (`EXTRA_COMPONENT_DIRS` pointed at `/w/examples/...` because the example was copied out of tree). Retry with the full clone: **OK** | **6,405,408** (`0x61bd20`) | Does **not** fit Q's 0x3f0000 factory (4,128,768 B). Fits P's 0x7e0000 factory (8,257,536 B) with ~22% free. Different board (1.75, 16 MB defaults, `XiaozhiApp` in-process). Use only as a size ceiling for a "full app set" port. |

D5 from PLAN-ORCA-v3 (expand OTA slots to 5 MB if `xiaozhi.bin > 3.5 MB`): **not triggered**. 2.97 MB < 3.5 MB.

Image-info of the Q artifacts in `~/build/ai-buddy-fw/dist/` (all checksum/hash valid, chip ESP32-S3, flash DIO 80m, declared flash size **32MB**):

```
bootloader-idf6.1.1-32MBhdr.bin     16,544 B   ESP-IDF v6.1.1   sha256 1b0ec86d487e258e...
bootloader-ALT-idf5.5.5-32MBhdr.bin 22,368 B   ESP-IDF v5.5.5   sha256 1bbe12c9f3b81b37...
factory-launcher-brookesia-175c.bin 2,657,120  ESP-IDF v5.5.5   project esp-brookesia
ota0-xiaozhi-v2.5.2-175c-es-ES.bin  2,974,000  ESP-IDF v6.1.1   project xiaozhi 2.5.2
assets-xiaozhi-v2.5.2-es-ES.bin     2,985,801
partition-table-Q.bin               3,072      sha256 0f5b4a980b1a16c7...
ota_data_initial-blank.bin          8,192      all 0xFF
```

Both Stage A (5.5.5) and Stage B (6.1.1) produced **byte-identical** `partition-table-Q.bin` when given the same CSV. `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` is set in both validation builds.

What the device is running **right now** (from the 2026-12-02 02:05 32 MB read, not flashed since):

- Bootloader at 0x0: ESP-IDF **v6.1** (not 6.1.1), compile time Oct 11 2026 19:23:13, **flash-size header 16MB**, DIO 80m, last non-FF at 0x4160.
- Table (xiaozhi v2 16m.csv layout): `nvs 16K @0x9000`, `otadata 8K @0xd000`, `phy_init 4K @0xf000`, `ota_0 0x3f0000 @0x20000` (occupied, last non-FF 0x2df090), `ota_1 0x3f0000 @0x410000` (**entirely 0xFF**), `assets 8M @0x800000` (used through 0xad8f49). Flash above 0x1000000 is **entirely 0xFF**. Gap 0x10000–0x20000 is **0xFF**.
- otadata: sector 0 seq=`0x1` state=`0x2` (I read this as ESP_OTA_IMG_VALID on ota_0 — please confirm or correct), sector 1 all `0xFF`.

---

## 2. Option Q (recommended) — full CSV

File: `~/build/ai-buddy-fw/partitions-proposal-2026-12-02.csv`. `gen_esp32part.py --flash-size 32MB` accepted it.

```
# Name,     Type, SubType, Offset,    Size,      Flags
nvs,        data, nvs,     0x9000,    0x4000,
otadata,    data, ota,     0xd000,    0x2000,
phy_init,   data, phy,     0xf000,    0x1000,
nvs_ext,    data, nvs,     0x10000,   0x10000,
ota_0,      app,  ota_0,   0x20000,   0x3f0000,
factory,    app,  factory, 0x410000,  0x3f0000,
assets,     data, spiffs,  0x800000,  0x800000,
storage,    data, spiffs,  0x1000000, 0x1000000,
```

Intent: keep today's offsets for `nvs` / `otadata` / `phy_init` / `ota_0` / `assets`. Put the launcher in the empty `ota_1` region, relabeled `factory`. Add `nvs_ext` in the unused 0x10000 hole and `storage` in the unused upper 16 MB. No `ota_1`, so official xiaozhi self-OTA cannot find a next slot (`esp_ota_get_next_update_partition` falls back to ota_0 and `esp_ota_begin` should fail — please confirm).

Fits measured binaries: launcher 36% free, xiaozhi 28% free, assets 64% free (2.99 MB of 8 MB).

---

## 3. Option P (alternative) — full CSV

File: `~/build/ai-buddy-fw/partitions-proposal-2026-12-02-optionP-expanded.csv`. Also accepted by `gen_esp32part.py --flash-size 32MB`. Also compiled (identical app sizes; table sha256 `d48b93e91273470f...` in `dist-optionP/`).

```
# Name,   Type, SubType, Offset,    Size,      Flags
nvs,      data, nvs,     0x9000,    0x4000,
otadata,  data, ota,     0xd000,    0x2000,
phy_init, data, phy,     0xf000,    0x1000,
nvs_ext,  data, nvs,     0x10000,   0x10000,
factory,  app,  factory, 0x20000,   0x7E0000,
ota_0,    app,  ota_0,   0x800000,  0x400000,
assets,   data, spiffs,  0xC00000,  0x400000,
storage,  data, spiffs,  0x1000000, 0x1000000,
```

Intent: give factory ~8 MB so a future full-app-set launcher (B2 = 6.40 MB) fits. Cost: **moves** xiaozhi from 0x20000 to 0x800000 and assets from 0x800000 to 0xC00000, so Paso 1 cannot leave the running xiaozhi image untouched. Assets cap shrinks from 8 MB to 4 MB (current pack is 2.99 MB).

---

## 4. Finding: a 32 MB bootloader header is mandatory if `storage` exists

I did **not** just bump `CONFIG_ESPTOOLPY_FLASHSIZE`. This matters.

- Today's running bootloader is IDF 6.1 with a **16 MB image header**.
- IDF 5.5.5 and 6.1.1 bootloader verify the partition table against `g_rom_flashchip.chip_size` (`components/bootloader_support/src/flash_partitions.c`, `esp_partition_table_verify`). If a partition ends past that size, verification fails and boot aborts (`Failed to verify partition table`).
- I need you to confirm whether `g_rom_flashchip.chip_size` is taken from the **bootloader image header** or from a JEDEC/SFDP probe of the real 32 MB chip. My working assumption (please object if wrong): it follows the header, so flashing table Q/P **without** replacing the bootloader would brick boot until USB download + restore.
- Hence Paso 1 writes `bootloader-idf6.1.1-32MBhdr.bin` in the **same** `write-flash` as the new table. I prefer 6.1.1 over 5.5.5 because the device already runs a 6.1 bootloader (same family, slightly newer patch). The 5.5.5 32 MB-header build is kept as `bootloader-ALT-idf5.5.5-32MBhdr.bin`.
- Related, and already in PLAN-ORCA-v3 as unverified: `CONFIG_BOOTLOADER_CACHE_32BIT_ADDR_QUAD_FLASH` is **off** (experimental, needs `IDF_EXPERIMENTAL_FEATURES`). `spi_flash_mmap` of any range at or above 0x1000000 would fail. That is why every **app** and the **xiaozhi assets** (which `esp_partition_mmap` the used prefix of `assets`) stay below 16 MB. `storage` may live above 16 MB only if it is accessed with `esp_flash` 4-byte-address read/write, not mmap/XIP. Untested on this GigaDevice c8/4019 chip.

PLAN-ORCA-v3 §3.4 default layout (`factory 6M @0x20000`, `ota_0 4M @0x620000`, `ota_1 4M @0xA20000`, `model 1M`, `assets 8M @0xF20000`, `storage ~8.9M @0x1720000`) is **not** what I am proposing: (a) D5 was not triggered, (b) putting `assets` so they *cross or sit near* the 16 MB boundary is exactly the mmap risk, (c) Q preserves the running xiaozhi/assets offsets. Challenge this deviation if you think v3's layout is still better.

---

## 5. Flash and rollback plan (NOT executed) — complete text

The following is the verbatim content of `~/build/ai-buddy-fw/FLASH-AND-ROLLBACK-PLAN-NOT-EXECUTED.md`. Please object to offsets, flags, missing steps, and rollback gaps.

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

---

## 6. Please OBJECT. Be adversarial.

Severity: **B** = blocker before any flash OK is requested; **M** = must fix in the v2 docs; **S** = suggestion. Do not rubber-stamp. If you agree, say so briefly and move to the next item. I want errors, not a rewrite of PLAN-ORCA-v3.

**O1. Offsets and alignment.** Is Q or P misaligned (app start not 0x10000-aligned, table overlapping nvs/bootloader, otadata not 0x2000/two sectors, PHY, SPIFFS, flags)? Any off-by-one in the `dd` rollback slices (`bs=4096 skip=0 count=9` for 0x0–0x9000, `skip=13 count=3` for 0xd000–0x10000, `skip=13 count=2` for otadata)? Is writing a 16,544 B bootloader into a 0x8000 slot with `--flash-mode keep` safe next to a table at 0x8000? Should Paso 1 also flash `phy_init`, or explicitly leave it?

**O2. Bootloader 6.1.1 vs 5.5.5.** Which 32 MB-header bootloader should Paso 1 use, and why? Risk of replacing a 6.1 header-16MB bootloader with 6.1.1 header-32MB? Risk of 5.5.5 bootloader + 6.1.1 app (PLAN-ORCA-v3's original Stage A idea)? Confirm or refute my `g_rom_flashchip.chip_size` / header-size claim with source. Is `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` in the *new* bootloader going to surprise us on the first boot after Paso 1 while otadata still says ota_0/VALID?

**O3. Mixed IDF images under one bootloader.** Can a factory app built with IDF 5.5.5 and an ota_0 app built with IDF 6.1.1 coexist under one bootloader (6.1.1 or 5.5.5)? App-descriptor compatibility, MMU/cache, flash-mode in the app header vs `--flash-mode keep`, SPIRAM/octal PSRAM init done by app vs bootloader. Known breakages?

**O4. Blank otadata.** Paso 2 writes 8 KB of 0xFF to 0xd000. Is it actually true that an erased otadata partition makes the bootloader boot `factory`? Cite `bootloader_utility` / `esp_ota_ops`. Interaction with `APP_ROLLBACK_ENABLE`. After blanking, how do we later boot ota_0 cleanly (otatool switch, `esp_ota_set_boot_partition`, restore the backup otadata)? Any wear or "pending verify" trap if we reboot mid-way?

**O5. Shared NVS and `nvs_ext`.** The running `nvs` @0x9000/16K is preserved and is how Wi-Fi + xiaozhi activation survive Paso 1. Is 16K enough once a launcher also uses the `"wifi"` namespace? Is a second NVS partition (`nvs_ext`, 64K at 0x10000) a sound pattern (two NVS handles, no key clash), or should we enlarge the single `nvs` (which would *move* it or eat the 0x10000 hole and require a data migration)? Namespaces to reserve? Risk of the launcher or a future xiaozhi build formatting the wrong partition? Do **not** ask to dump NVS contents.

**O6. Q vs P.** Which should be the v1 table, and why, given the measured sizes? Is Q's 4,032 KB factory too tight for the *eventual* Spanish launcher + `agent_roster` (B is only the demo, 2.66 MB; B2 is 6.40 MB but on a different board and includes XiaozhiApp)? Is P's 4 MB assets too tight? Is there a Q2 you prefer (e.g. keep xiaozhi/assets where they are, but give factory more than 4 MB by shrinking assets or stealing from storage — knowing assets must stay mmap-able below 16 MB)?

**O7. Rollback gaps.** R2 restores bootloader+old table at 0x0–0x9000 and otadata+phy at 0xd000–0x10000, and leaves the new factory image sitting in 0x410000 (or optionally erases it). After R2, the table again says `ota_1` at 0x410000: is a leftover valid app header in that region dangerous? Does R2 fail to restore enough of the original bootloader if the new 6.1.1 image is shorter than the old 16,544? (`dd` of 0x0–0x9000 is 36,864 B, which covers the whole bootloader slot — confirm.) Should R2 also restore the original table only, and is a 16 MB-header bootloader + already-written `storage` entry a boot-loop if we roll back the bootloader but not the table (or vice versa)? I intend to always write bootloader and table together. Flag any other hole (phy_init, otadata seq, secure-boot, flash encryption — I believe both are off because the table was readable in the clear).

**O8. What must be tested on hardware first?** Ordered, minimal list of flash-gated tests before we consider Paso 3 or any "real" launcher port. I currently think: (1) Paso 1 + confirm xiaozhi still boots and Wi-Fi/activation still work; (2) Paso 2 + confirm factory demo displays/touch on the 1.75C; (3) R1 back to xiaozhi; (4) only then consider Paso 3 es-ES. Challenge the order. Call out SRAM/AFE, 16 MB mmap of assets under the new bootloader, QSPI/round UI, speaker/mic, and cold-boot-to-factory after blank otadata.

---

## 7. Required shape of your reply

1. **Objection table**: id, severity (B/M/S), one-line claim, accepted / rejected / modified + why, and a source citation where it is a boot/otadata/NVS/flash fact.
2. **Corrections** I should apply to the v2 docs (concrete: change this offset, this command, this OK).
3. **Q vs P (or Q2) recommendation** with a one-paragraph reason, tagged VIABLE / RISKY.
4. **Final OK list** for the first flash, in the order Ignacio should approve them.
5. Anything still `[unverified]` after this review.

End with the line: `COUNCIL-R3 READY`.
