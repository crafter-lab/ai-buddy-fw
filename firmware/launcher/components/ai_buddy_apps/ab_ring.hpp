/* ai-buddy launcher 0.4.1-ring: the ring selector (flow sheet v4) = Home. One ring of dots, preview in the middle,
 * name below. Lives on lv_layer_sys() (Brookesia's system screen, above its bars, below the lock layer) and is visible whenever no app is in the foreground (below the lock layer).
 *   turn: drag a finger along the bezel (outer ring), 24 deg per stop; or swipe LEFT/RIGHT in the middle (one stop)
 *   tap: open the highlighted stop       swipe DOWN: back (agent card -> Agentes -> main ring)       BOOT short: back to the main ring
 * The list stops at both ends (no wrap),.
 * Main ring: Ajustes, Reloj, Uso, Caras, Focus, Respiracion, Echo, Pong, Trackpad, Composio, Tailscale, Agentes.
 * Caras sub-ring (face styles): v4 (propio, default), Grok Bot, Mascota propia, then one skin per agent of the Agentes roster (tap = choose, persisted in key face_style).
 * Agentes sub-ring: 14 agents + Musa + Tu mascota, each shown as its 24x24 pet with its own fixed palette (the accent never tints a pet).
 * Spin, Dados and Equipos were removed (v3); Reuniones comes last in the build order. */
#pragma once

namespace esp_brookesia::systems::phone { class Phone; }

namespace ai_buddy::ring {

enum Level : int { MAIN = 0, AGENTS = 1, CARD = 2, STYLES = 3 };   /* STYLES: Caras stop, the face style selector */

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

/* Present this modal from a pending approval hook, with the LVGL lock held. */
void show_approve();
void hide_approve();
bool approve_visible();

void on_gesture(int dx, int dy, int dt_ms);

} // namespace ai_buddy::ring
