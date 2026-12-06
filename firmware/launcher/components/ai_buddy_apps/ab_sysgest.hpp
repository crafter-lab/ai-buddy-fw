/* ai-buddy 0.5.9-b: system gestures (#7 Recientes, #8 Home and Atras, software part only; the bootloader safe-exit stays out).
 * Two invisible strips on the system layer, above every app of the launcher:
 *   bottom edge, swipe up      -> Home from anywhere (the BOOT-hold action)
 *   bottom edge, swipe up and hold 0.7 s -> Recientes: jump to the previous app (Musica, Focus, Respiracion, Escuchar)
 *   left edge, swipe right     -> Atras: close the foreground app, or one ring level up
 * Hidden while locked, in the power menu and over the approval modal. xiaozhi and Ajustes are not launcher overlays: see CHANGELOG. */
#pragma once
namespace ai_buddy::sysgest {
enum App : int { APP_NONE = -1, APP_MUSIC = 0, APP_FOCUS, APP_BREATH, APP_ESCUCHAR };
void init();                         /* LVGL lock held, after every other layer_sys UI */
int  recent(int i);                  /* most recent apps, 0 = foreground (App ids), -1 = none */
void sim_swipe_home();               /* what a quick swipe up on the bottom edge does (QEMU scenarios) */
void sim_swipe_recent();
void sim_swipe_back();
}
