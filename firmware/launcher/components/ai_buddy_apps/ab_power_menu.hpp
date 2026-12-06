/* ai-buddy 0.5.7: PWR long-press menu (#17). Opens when PWR is held 1.5 s (before the AXP2101's own hardware cut-off, which
 * stays as the emergency path). Three round buttons: Apagar, Reiniciar, Cancelar. Our own UI on lv_layer_sys.
 *   Apagar    -> stops Escuchar (its queue stays on LittleFS), Música and the voice, screen to 0 %, then ESP32-S3 deep sleep
 *                woken by the next PWR press (ext0 on GPIO3, opposite of the learned idle level). No PMU write.
 *   Reiniciar -> the same clean stop, then esp_restart().
 *   Cancelar / BOOT / 8 s untouched -> close. */
#pragma once
namespace ai_buddy::power {
void init();            /* LVGL lock held */
void open();            /* PWR long hold */
void close();
bool visible();
void sim_select(int sel);   /* QEMU scenarios: highlight stop 0 Apagar, 1 Reiniciar, 2 Cancelar */
void choose(int i);     /* 0 Apagar, 1 Reiniciar, 2 Cancelar (touch, and the QEMU scenario) */
}
