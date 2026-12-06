/* ai-buddy launcher 0.4.0-lock3: the lock screen layer (outside the app launcher, flow sheet v3).
 * Lives on lv_layer_sys(), above Brookesia's screens, status bar and navigation bar. Shown at boot and on a short PWR press.
 *   swipe UP         -> unlock (to the launcher underneath)
 *   tap              -> unlock too (on Cara: a short smile first, then unlock)
 *   swipe LEFT/RIGHT -> next / previous screen: Cara, Reloj analógico, Reloj digital, Uso acumulado (sample data)
 *   BOOT hold        -> Home from anywhere (unlocks)
 *   2 min untouched  -> locks again (fallback while PWR/GPIO3 is unverified on the device)
 * Preferences (Ajustes > Pantalla de bloqueo): default screen, seconds, always-on look (nvs_ext, launcher only). */
#pragma once

namespace esp_brookesia::systems::phone { class Phone; }

namespace ai_buddy::lock {

void init(esp_brookesia::systems::phone::Phone *phone);   /* after phone->begin(), LVGL lock held; shows the lock screen */
void show();                       /* lock now: the default screen */
void show_screen(int screen);      /* lock layer on a given screen (ring: Reloj / Uso open the carousel there) */
void unlock();
void refresh_language();           /* repaint the text of the lock screens after Ajustes > Idioma */
bool locked();
int  screen();                     /* 0 Cara, 1 Reloj analógico, 2 Reloj digital, 3 Uso acumulado */

void on_gesture(int dx, int dy, int dt_ms);   /* also used by the QEMU scenario */
void on_pwr_short();               /* short PWR press (GPIO3): lock + sound, or cycle the clock while locked */
void on_pwr_long();                /* 0.5.7: PWR held 1.5 s -> power menu */
void sim_time(int h, int m, int s);   /* QEMU only: freeze the clock shown on the lock screens (the sheet examples use 11:42) */
void sim_dice(int a, int b);        /* QEMU only: the two dice shown by the Dados step of the side-button cycle */
bool aod_view();                   /* 0.5.7: the cycle is on its AOD step */

} // namespace ai_buddy::lock
