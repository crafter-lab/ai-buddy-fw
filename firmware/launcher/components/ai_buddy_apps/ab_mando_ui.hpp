/* ai-buddy 0.6.0-d: Mando, the device as a Bluetooth remote for the HY300 projector (BLE HID: keyboard arrows, media keys,
 * mouse). Ring > Desktop > Mando HY300. Backend in main/remote (AB_REMOTE) through ab_remote_hook.h. Project code.
 * Exit: the left-edge back gesture or PWR (a swipe right inside is the projector's Back). */
#pragma once
namespace ai_buddy::mando {
void open();      /* LVGL lock held */
void hide();
bool visible();
}
