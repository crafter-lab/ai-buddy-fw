/* ai-buddy 0.6.0-b: Dados (two dice) as a Juegos app (Ignacio t417u: moved out of the lock cycle). Project code.
 * Ring > Juegos > Dados opens it on lv_layer_sys. Tap: roll. Swipe down, the left-edge back or PWR: close. */
#pragma once
namespace ai_buddy::dice {
void open();      /* LVGL lock held */
void hide();
bool visible();
}
