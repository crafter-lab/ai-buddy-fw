/* ai-buddy 0.5.8: Desktop on the device (vision sheet 09, our own UI). Ring > Desktop > one of 10 stops opens a screen on lv_layer_sys:
 *   0 Sin hub card, 1 Emparejar Mac (3-digit code by bezel/tap, swipe up = QR), 2 Brillo y volumen (DialKit), 4 Tailscale (EXAMPLE data),
 *   0.5.9-d: 3 Trackpad / Puntero, 5 Terminal, 6 Lector, 7 Chat, 8 Home Automation, 9 Entornos IA as example screens (sheet 09). There is no Hub yet: nothing here talks to a Mac, every value is local and labelled as an example.
 * Swipe down closes (on the QR it goes back to the code). Project code, no third-party art. */
#pragma once
#include <cstdint>
namespace ai_buddy::desk {
void open(int stop);          /* 0..9, the ring order; LVGL lock held */
void hide();
bool visible();
bool gyro_nav_allowed();      /* 0.8.0: true on dial/scroll screens where flat gyro turn maps to rotate() */
void step(int d);             /* 0.8.0: +1 / -1 step from gyro with tick sound */
void on_gesture(int dx, int dy, int dt_ms);
/* QEMU scenario helpers */
void sim_hub(int st, unsigned pin);   /* host sim: fake hub backend in link state st with this Bluetooth PIN */
void sim_pair(int d0, int d1, int d2, int cur);   /* code digits and the one being turned */
void sim_dial(int mode, int value);               /* 0 brightness / 1 volume, 0..100 */
void sim_qr(bool on);
void sim_screen(int scr);   /* 0.5.9-d: 6 Trackpad, 7 Puntero, 8 Terminal, 9 Lector, 10 Chat, 11 Chat confirmar, 12 Home Automation, 13 accion sensible, 14 Entornos IA, 15 sin tailnet */
}
