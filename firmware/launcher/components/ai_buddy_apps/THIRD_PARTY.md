# Licencias de terceros (componente ai_buddy_apps)

| Qué | Dónde | Licencia |
|---|---|---|
| Sprite «Pana» (16 estados) y rótulos de estado | `assets/ab_pana_states.c` e ícono `ab_icon_pana_112` (generados con `tools/gen_pana_i8.py` / `gen_assets_v2.py` a partir de `tools/demo_avatar.py` y `tools/make_avatar.py` de https://github.com/eriktaveras/pana-companion @811a695) | MIT (abajo) |
| Hanken Grotesk | `fonts/ab_font_hanken_{14,16,22,30}.c` (convertida con lv_font_conv 1.5.3) | SIL Open Font License 1.1, texto completo en `../../tools/fonts/OFL-HankenGrotesk.txt` |
| Montserrat SemiBold (solo dígitos 0-9, «:» y «-», 150 px, 2 bpp sin comprimir) | `fonts/ab_font_digits_150.c` (lv_font_conv 1.5.2, `tools/gen_fonts.sh`, fuente `tools/fonts/Montserrat-SemiBold.ttf`) | SIL Open Font License 1.1, texto completo en `../../tools/fonts/OFL-Montserrat.txt` |
| Hojas de estilo de Brookesia (colores y geometría, sin imágenes ni fuentes) | `../../main/ab_stylesheet/*.hpp`, derivadas de `brookesia_core` 0.6.0-beta2 `stylesheet/phone/ws_amoled_1_75` | Apache-2.0 (Espressif / Waveshare), ver el aviso más abajo |
| Íconos de apps y de la barra de estado | `ab_icons.c` | propios, dibujados con código (regla «procedural primero») |
| Cara de bloqueo (ojos de robot) | `ab_lockface.c` | propia, reimplementación limpia; idea inspirada en FluxGarage RoboEyes (GPL-3.0), sin leer ni usar su código |
| Íconos pixel-art de Grok Bot, Cue, Instinct, OpenBot, Orca, T3 Code (solo en la build con agentes, `AB_SHOW_AGENTS=1`) | `assets/ab_icons_112.c` | propios del proyecto ai-buddy (dibujados en `gen_assets_v2.py`) |

Los nombres Cue, Instinct, OpenBot, Orca y T3 Code son de sus dueños; aquí solo rotulan accesos.

## MIT License (pana-companion)

Copyright (c) 2026 Pana Companion contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

---

## Waveshare ESP32-S3-Touch-AMOLED-1.75 Brookesia firmware (Apache License 2.0)

Source: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75 , `firmware/brookesia` (commit 5481619, 2026-11-20).
Copyright (c) Waveshare. Licensed under the Apache License, Version 2.0 (the "License"); you may not use these files
except in compliance with the License. You may obtain a copy of the License at http://www.apache.org/licenses/LICENSE-2.0 .
Unless required by applicable law or agreed to in writing, software distributed under the License is distributed on an
"AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.

Used in ai-buddy launcher 0.3.0-base (modified works, changes stated per Apache-2.0 §4(b)):
- `main/main.cpp`: `make_round_display_stylesheet()` adapted (round status bar inset/height, 2x2 launcher grid);
  CHANGED: gesture "back" enabled, stylesheet name.
- `components/ai_buddy_apps/ab_system.cpp` and `ab_settings.cpp`: page set (Wi-Fi, display, sound, about), Wi-Fi
  scan/connect/forget flow and status-bar update approach modelled on `components/Settings` (WlanPage) and
  `components/system_status`; CHANGED: rewritten for the 1.75C (no SD card, no TCA9554), Spanish UI with Hanken Grotesk,
  Wi-Fi list stored in xiaozhi's NVS format (namespace "wifi") instead of Waveshare's "storage" namespace,
  esp_wifi NVS disabled, AXP2101 read-only battery readout.

## Espressif ESP-Brookesia (Apache License 2.0)

`components/brookesia_core` (esp-brookesia 0.6.x) and the default dark stylesheet: Copyright (c) Espressif Systems
(Shanghai) CO LTD, Apache-2.0 (same terms as above).
