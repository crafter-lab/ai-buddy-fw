/* ai-buddy 0.6.2-a: ¿Permitir? card for approval requests from the paired Mac (hub/PROTOCOL.md ask/answer/cancel, sheet "aprobar").
 * Lives on lv_layer_sys above any app and the lock. Tap = allow (answer ok=1); turning the bezel back (counter-clockwise, 24 deg)
 * switches to ¿Denegar? where a tap denies (ok=0); no touch for 60 s = timed out, counted as denied; the Mac can withdraw it
 * (Cancelado). Voice never answers. Project code. */
#pragma once
namespace ai_buddy::ask {
void init();       /* LVGL lock held; polls the hub backend for asks (no-op without one) */
bool visible();
void sim_show(const char *agent, const char *title, const char *body);   /* host sim: show a card as if the Mac sent it */
void sim_cancel();
void sim_deny_mode(bool on);
void sim_finish(int result);   /* 1 allowed, 0 denied, 2 timed out */
}
