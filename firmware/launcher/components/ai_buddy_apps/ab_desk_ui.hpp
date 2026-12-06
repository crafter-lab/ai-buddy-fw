/* ai-buddy 0.5.8: Desktop on the device (vision sheet 09, our own UI). Ring > Desktop > one of 10 stops opens a screen on lv_layer_sys:
 *   0 Sin hub card, 1 Emparejar Mac (3-digit code by bezel/tap, swipe up = QR), 2 Brillo y volumen (DialKit), 4 Tailscale (EXAMPLE data),
 *   3 / 5..9 "Próximamente". There is no Hub yet: nothing here talks to a Mac, every value is local and labelled as an example.
 * Swipe down closes (on the QR it goes back to the code). Project code, no third-party art. */
#pragma once
#include <cstdint>
namespace ai_buddy::desk {
void open(int stop);          /* 0..9, the ring order; LVGL lock held */
void hide();
bool visible();
void on_gesture(int dx, int dy, int dt_ms);
/* QEMU scenario helpers */
void sim_pair(int d0, int d1, int d2, int cur);   /* code digits and the one being turned */
void sim_dial(int mode, int value);               /* 0 brightness / 1 volume, 0..100 */
void sim_qr(bool on);
}
