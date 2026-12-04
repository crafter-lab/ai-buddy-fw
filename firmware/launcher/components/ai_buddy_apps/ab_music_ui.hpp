#pragma once
namespace ai_buddy::music {
void init();          /* after voice::init(), LVGL lock held */
void open();          /* show the player (ring > Música) */
void hide();          /* close the screen; the music keeps playing */
bool visible();
void toggle();        /* play / pause (BOOT short while visible) */
void on_gesture(int dx, int dy, int dt_ms);   /* also used by the QEMU scenario */
}
