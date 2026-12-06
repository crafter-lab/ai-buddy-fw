/* ai-buddy 0.5.7: Focus + Respiración (#66), replaces the "Próximamente" stub in ring > Focus. Our own UI on lv_layer_sys.
 * Focus: 1..60 min (default 25) with - / +, Empezar; countdown ring; tap = pause / resume; done -> confirm sound.
 * Respiración: pattern 4-7-8 / Caja 4-4-4-4 / Coherencia 5-5, 1..5 min, Prepárate 3-2-1, guided circle (Inhala / Mantén /
 * Exhala) with a soft tick on each phase, summary "Bien hecho" (time, breaths). No pulse sensor, nothing invented.
 * Swipe down closes (a running Focus keeps counting and reopens itself when it ends). BOOT short = pause / resume. */
#pragma once
#include <cstdint>
namespace ai_buddy::focus {
enum Mode : int { FOCUS = 0, BREATH = 1 };
void init();                  /* LVGL lock held */
void open(int mode);
void hide();
bool visible();
int  mode();                  /* 0.5.9-b: FOCUS or BREATH, the one last opened */
void on_boot();               /* BOOT short while visible */
void on_gesture(int dx, int dy, int dt_ms);
/* QEMU scenario helpers */
void sim_minutes(int m);      /* Focus: set the duration on the set-up page */
void sim_start();             /* Empezar */
void sim_skip(uint32_t ms);   /* jump the running clock forward */
void sim_pattern(int p);      /* Respiración: 0 4-7-8, 1 Caja, 2 Coherencia */
}
