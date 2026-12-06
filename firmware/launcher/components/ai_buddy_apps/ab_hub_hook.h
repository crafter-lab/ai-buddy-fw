/* ai-buddy 0.6.1: hook between the Desktop UI (Ajustes/Desktop > Emparejar Mac) and the hub link backend
 * (main/link/ab_hub_dev.c, only with AB_HUB_LINK). With no backend registered (host sim, AB_HUB_LINK off) the pairing
 * screen stays the local 0..9 example. Keys never pass through here. */
#pragma once
#include <stdint.h>
#define AB_HUB_SAS_MOD 100  /* same as AB_SAS_MOD in main/link/ab_link.h */
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    AB_HUB_OFF = 0,   /* not listening */
    AB_HUB_WAIT,      /* advertising "AI Buddy", waiting for the Mac */
    AB_HUB_PIN,       /* the Mac asked for Bluetooth bonding: the 6-digit PIN is on screen */
    AB_HUB_LINKED,    /* the Mac is connected over an encrypted link */
    AB_HUB_SAS,       /* the Mac started pairing: dial the 3 numbers the Mac shows */
    AB_HUB_PAIRED,    /* pairing done, key saved in NVS */
    AB_HUB_FAILED,    /* wrong numbers or a bad message: start over from the Mac */
    AB_HUB_SESSION,   /* authenticated session with the paired Mac */
    AB_HUB_DROPPED,   /* the Mac's link dropped before pairing finished (PIN not typed in time, or the Mac left) */
} ab_hub_state_t;
typedef struct {
    void (*pair_mode)(int on);            /* the pairing screen is open (allows pair1, advertises) */
    int (*dial)(int a, int b, int c);     /* the user dialled three numbers and tapped; 1 = paired */
    int (*state)(void);                   /* ab_hub_state_t */
    uint32_t (*pin)(void);                /* Bluetooth PIN while AB_HUB_PIN, else 0 */
    int (*paired)(void);                  /* a Mac is remembered */
} ab_hub_ops_t;
void ab_hub_set_ops(const ab_hub_ops_t *ops);
const ab_hub_ops_t *ab_hub_ops(void);
#ifdef __cplusplus
}
#endif
