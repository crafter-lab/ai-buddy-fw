/* ai-buddy 0.4.2-voice: talking to the Home agent (xiaozhi) with the face.
 * A transparent layer on lv_layer_sys() above the lock screen; the lock screen's Cara is the face, driven by the voice state:
 *   Conectando -> neutral · Escuchando -> listening eyes · Pensando -> neutral, looking up · Hablando -> the LLM's emotion.
 *   tap: end my turn (listening) / interrupt (speaking) · swipe down: hang up · BOOT hold: Home (hangs up too).
 * Opened by a long press on the Home Cara and by xiaozhi in the Agentes ring. */
#pragma once

namespace ai_buddy::voice {

enum Origin { FROM_LOCK = 0, FROM_RING = 1 };
void init();                     /* after lock::init(), LVGL lock held */
void start(Origin from);         /* opens the conversation with the active voice agent */
void start_agent(Origin from, const char *id, const char *label); /* 0.8.2: select & talk to any of the 16 agents */
void set_agent(const char *id, const char *label);                /* 0.8.2: switch default active voice agent */
void stop();                     /* hang up and close the layer */
bool active();
const char *home_agent();        /* active voice agent id (defaults to "xiaozhi") */
void on_gesture(int dx, int dy, int dt_ms);   /* also used by the QEMU scenario */

} // namespace ai_buddy::voice
