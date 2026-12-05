/* ai-buddy launcher 0.5.3: one shared ring selector (flow v6) = Home. Same widget for the main launcher and every submenu.
 * Lives on lv_layer_sys() (Brookesia's system screen, above its bars, below the lock layer) and is visible whenever no app
 * is in the foreground. Aprobar is an overlay on the same layer, not a ring entry.
 *   turn: bezel drag 24 deg/stop, swipe LEFT/RIGHT, or gyroscope while lying flat (Ajustes > Giroscopio)
 *   tap: open the highlighted stop       swipe DOWN: back       BOOT short on Home / xiaozhi office: talk
 * The list stops at both ends (no wrap). */
#pragma once

namespace esp_brookesia::systems::phone { class Phone; }

namespace ai_buddy::ring {

enum Level : int {
    MAIN = 0, AGENTS = 1, CARD = 2, STYLES = 3,
    FOCUS = 4, DESKTOP = 5, MCP = 6, GAMES = 7,
    SOON = 8, OFFICE = 9, HUB = 10
};

void init(esp_brookesia::systems::phone::Phone *phone);   /* BEFORE lock::init (stacking), after attach_ui, LVGL lock held */
bool visible();
void back();                       /* one level up; on MAIN: nothing */
void home();                       /* main ring, keep the index */
void reset();                      /* main ring, first stop (Ajustes) */
void step(int d);                  /* +1 next, -1 previous, clamped */
void open();                       /* tap */
int  level();
int  index();                      /* index in the current level */
int  count();                      /* stops in the current level */
const char *name();                /* name of the highlighted stop */
bool office_xiaozhi();             /* OFFICE of the Home agent: BOOT short talks */
void show_approve();               /* physical-confirm overlay (not a ring stop) */
void hide_approve();
bool approve_visible();

void on_gesture(int dx, int dy, int dt_ms);

} // namespace ai_buddy::ring
