/* Home ring, agent cards, face selector and request-driven approval modal. */
#pragma once

namespace esp_brookesia::systems::phone { class Phone; }

namespace ai_buddy::ring {

enum Level : int { MAIN = 0, AGENTS = 1, CARD = 2, STYLES = 3
#if AB_V6_FLOW || AB_AGENT_OFFICE
    , FOCUS, DESKTOP, MCP, CLOCKS, GAMES, SOON, OFFICE, HUB, PATIO, POKEPET, CHAT   /* CLOCKS (0.5.9-e): Reloj sub-menu, Reloj + Alarma */
#endif
};   /* STYLES: Caras stop, the face style selector */

#if AB_AGENT_OFFICE
bool office_xiaozhi();
#endif
#if AB_V6_FLOW
/* A pending request enables the Home shortcut. Clearing it also closes the modal. */
void set_approval_pending(bool pending);
#endif

void init(esp_brookesia::systems::phone::Phone *phone);   /* BEFORE lock::init (stacking), after attach_ui, LVGL lock held */
bool visible();
void back();                       /* one level up; on MAIN: nothing */
void open_patio();                 /* 0.6.0-c: tap on the lock Patio page: the full Patio, back returns to the main ring */
void refresh();                    /* repaint the current level (the lock gave the world layer back) */
void home();                       /* main ring, keep the index */
void reset();                      /* main ring, first stop (Ajustes) */
void step(int d);                  /* +1 next, -1 previous, clamped */
void open();                       /* tap */
int  level();
int  index();                      /* index in the current level */
int  count();                      /* stops in the current level */
const char *name();                /* name of the highlighted stop */

/* Present this modal from a pending approval hook, with the LVGL lock held. */
void show_approve();
void hide_approve();
bool approve_visible();

void on_gesture(int dx, int dy, int dt_ms);

} // namespace ai_buddy::ring
