/* ai-buddy 0.5.9-b (#11/#18): idle policy of the screen, pure C so a host test can drive it.
 * Vision sheet 04 "Estados de energia": 15 s without touch/turn -> dim (~15 % of the user's brightness); a further idle time -> OFF
 * (panel dark, the device keeps running: no light sleep); USB-C connected pauses the dimming and the shut-off ("Pausa USB");
 * a short PWR press or a touch wakes. Voice, Escuchar and the power menu keep the screen awake. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define AB_EN_DIM_MS 15000u      /* sheet 04: "baja a ~15 % tras 15 s" */
#define AB_EN_OFF_MS 45000u      /* OFF 30 s after the dimming started (idle 45 s) */
#define AB_EN_DIM_PCT 15
typedef enum { AB_EN_ACTIVE = 0, AB_EN_DIM = 1, AB_EN_OFF = 2 } ab_en_state_t;
/* usb: external power present (pause); keep: something needs the screen (voice, recording, power menu) */
ab_en_state_t ab_en_decide(uint32_t idle_ms, int usb, int keep);
/* backlight percent for a state given the user's brightness setting (10..100) */
int ab_en_backlight(ab_en_state_t st, int user_pct);
#ifdef __cplusplus
}
#endif
