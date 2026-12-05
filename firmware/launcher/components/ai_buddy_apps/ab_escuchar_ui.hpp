/* Modo Escuchar UI:
 * - Screen on lv_layer_sys (Start/Stop, live HH:MM:SS, BLE/LAN/chunk status, 6-digit BLE passkey overlay).
 * - Unhideable red dot on lv_layer_top with 1-2 px burn-in drift (visible across lock, AOD, face, ring, apps).
 * - "Estoy grabando" consent banner on lv_layer_top shown automatically when recording starts. */
#pragma once

namespace ai_buddy::escuchar {

void init();
void open();
void hide();
bool visible();
void on_gesture(int dx, int dy, int dt_ms);

} // namespace ai_buddy::escuchar
