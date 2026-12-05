# Contribuir

Gracias por mirar. Este repo es firmware para una placa concreta (Waveshare ESP32-S3-Touch-AMOLED-1.75C, 32 MB). Lee antes `docs/ROADMAP.md` (fases y "Reglas del proyecto") y `docs/BUILD.md`.

## Regla de oro: procedural primero, tamaño siempre

> Todo lo que se pueda es código procedural en vez de assets. Lo que quede se optimiza por tamaño.

Qué significa en la práctica:

- **Íconos, caras, relojes y adornos de UI se dibujan con código** (LVGL: `lv_draw_rect`, `lv_draw_arc`, `lv_draw_line`, `lv_draw_triangle`) y no se guardan como PNG ni como arreglos C. Ejemplo: `firmware/launcher/components/ai_buddy_apps/ab_icons.c` (íconos de apps y de la barra de estado) y `ab_lockface.c` (reloj y ojos).
- Si un dibujo se repite mucho, se renderiza una vez a un buffer chico (PSRAM) y se libera al salir de la pantalla. No dejes buffers reservados mientras no se ven.
- **Assets permitidos**: fuentes (con subconjunto de glifos, 4 bpp o menos, sin compresión RLE porque LVGL no la descomprime de forma segura con 2 unidades de dibujo; ver `firmware/launcher/tools/gen_fonts.sh`) y contenido de terceros que no se puede dibujar. Cada asset nuevo se justifica en el PR con su tamaño.
- **Fuentes**: solo los caracteres que la UI usa. No actives tamaños extra de Montserrat de LVGL: el launcher usa 14, 18 y 22 y el resto son subconjuntos de Hanken Grotesk.
- **Código**: `-Os`, aserciones silenciosas, widgets de LVGL solo los usados (ver `firmware/launcher/sdkconfig.defaults`). No pidas dependencias grandes sin medirlas.

## Presupuesto de tamaño por partición

| Partición | Límite duro | Presupuesto |
|---|---|---|
| `factory` (launcher) | 4,128,768 B | **2,621,440 B (2.50 MiB)** |
| `ota_0` (apps de terceros) | 4,128,768 B | 3,686,400 B (3.6 MiB) |
| `assets` | 8 MiB | 4 MiB en total, 256 KiB nuestros |
| `nvs_ext` | 64 KiB | 32 KiB |

La tabla de particiones no se cambia sin una decisión explícita (issue #42).

## Comprobaciones antes de abrir un PR

```sh
scripts/check-size.sh --sources                          # ningún bitmap C nuevo
scripts/check-size.sh firmware/launcher/build/esp-brookesia.bin factory   # tamaño vs presupuesto
```

El gate de pre-flash (`tools/scripts/preflash-gate.sh`) también corre `tools/scripts/heap-guard.py`: lee los logs del simulador y las capturas serie que pases en `HEAP_LOG` (rutas separadas por `:`), y falla si el mínimo de heap interno queda bajo `HEAP_MIN_BYTES` (40960 por defecto). Las capturas serie son privadas: nunca van al repo.

Incluye en el PR el tamaño de la imagen **antes y después** (`idf.py size`, `size-components` o `size-files` dicen de dónde viene).

## Otras reglas

- Toda imagen se prueba en QEMU antes de proponer un flash (`qemu/`). Nada escribe en el aparato sin OK explícito de Ignacio, un paso a la vez.
- Nada de secretos, SSID, registros serie, volcados de flash ni binarios de terceros en el repo (es público, licencia MIT). Corre `gitleaks` antes de cada push.
- Otros productos son solo referencia de uso: no se copia código, arte ni binarios de terceros sin licencia compatible (ver `docs/ROADMAP.md`).
- Commits que mencionan la issue (`refs #N`); sin push forzado.
- Licencias de terceros: cada fuente o componente nuevo se anota en `firmware/launcher/components/ai_buddy_apps/THIRD_PARTY.md`.
