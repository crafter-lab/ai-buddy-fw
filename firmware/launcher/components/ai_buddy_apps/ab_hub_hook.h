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
/* 0.6.2-a: an approval request from the Mac (hub/PROTOCOL.md `ask`), short text only. */
typedef struct { char id[17]; char agent[25]; char title[100]; char body[100]; } ab_hub_ask_t;
enum { AB_HUB_ASK_NONE = 0, AB_HUB_ASK_NEW = 1, AB_HUB_ASK_CANCEL = 2 };
/* 0.6.3-a: Mac brightness/volume/mute state pushed via `@ctlstate` (hub/PROTOCOL.md). */
typedef struct { int bright; int vol; int muted; int valid; } ab_hub_ctl_t;
typedef struct {
    void (*pair_mode)(int on);            /* the pairing screen is open (allows pair1, advertises) */
    int (*dial)(int a, int b, int c);     /* the user dialled three numbers and tapped; 1 = paired */
    int (*state)(void);                   /* ab_hub_state_t */
    uint32_t (*pin)(void);                /* Bluetooth PIN while AB_HUB_PIN, else 0 */
    int (*paired)(void);                  /* a Mac is remembered */
    int (*ask_poll)(ab_hub_ask_t *out);   /* 0.6.2-a, UI thread: AB_HUB_ASK_NEW (out filled), AB_HUB_ASK_CANCEL (out->id) or NONE */
    void (*answer)(const char *id, int ok);  /* 0.6.2-a: only from a physical tap on the device; ok 0 = denied / timed out */
    int (*ctl_send)(const char *kind, int val); /* 0.6.3-a: DialKit -> Mac (`bright`/`vol` 0..100, `mute` 0/1); 1 = sent */
    int (*ctl_poll)(ab_hub_ctl_t *out);   /* 0.6.3-a, UI thread: fills *out with latest cached ctlstate; returns 1 if changed */
    int (*ptr_send)(int air, int dx, int dy, int click, int scroll); /* 0.6.4-a/b: Trackpad (@ms) -> Mac */
    int (*pres_send)(const char *action); /* 0.6.4-b: Presentation (@pres a=next|prev|black|esc) -> Mac */
    int (*laser_send)(int on, int dx, int dy); /* 0.6.4-b: Tactile red laser dot (@laser on=1|0 dx=.. dy=..) -> Mac */
} ab_hub_ops_t;
void ab_hub_set_ops(const ab_hub_ops_t *ops);
const ab_hub_ops_t *ab_hub_ops(void);
#ifdef __cplusplus
}
#endif
