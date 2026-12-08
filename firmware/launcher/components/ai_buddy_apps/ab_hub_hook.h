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
/* 0.6.5-a: Tailscale (@net), AI Environments (@env), and remote Config/Alarm/Focus/Context sync. */
typedef struct { int valid; int ts_on; int peers; int tot; char host[28]; char ip[24]; } ab_hub_net_t;
typedef struct { int valid; int mac_st; int box_st; int mar_st; int cua_st; } ab_hub_env_t; /* 0=off 1=standby 2=online */
enum {
    AB_SYNC_CFG   = 1u << 0,
    AB_SYNC_ALARM = 1u << 1,
    AB_SYNC_FOCUS = 1u << 2,
    AB_SYNC_FACE  = 1u << 3,
    AB_SYNC_PUSH  = 1u << 4,
};
typedef struct {
    uint32_t mask;
    int bright, vol, sfx, lang_en, gyro, gnav, aod;
    int al_hh, al_mm, al_on, al_days;
    int fc_min, fc_on;
    char face_mode[16];
} ab_hub_sync_t;
/* 0.6.6-a: Terminal 32x16 (#84) and Reader/Browser (#33) live mailboxes. */
typedef struct { int valid; int n; char hdr[30]; char lines[14][34]; } ab_hub_term_t;
typedef struct { int valid; int page; int total; int nlinks; char title[36]; char body[160]; char links[3][24]; } ab_hub_read_t;
/* 0.6.7-a / 0.7.1: Chat/Beeper (#32, #54) with real Read Mode and Casa (#85) live mailboxes. */
typedef struct { int valid; int sent; int read_only; int idx; int tot; char from[28]; char msg[68]; char draft[68]; } ab_hub_chat_t;
typedef struct { int valid; int n; char name[3][26]; int on[3]; int sens[3]; } ab_hub_home_t;
/* 0.6.8-a: Real Usage (#86) & live active agents mailbox (0 keys/tokens on device). */
typedef struct {
    int valid; int tot_pct; int active_n;
    char tot_tok[16]; char tot_cost[16];
    int a_pct[8]; int a_share[8]; int a_st[8];
    char a_tok[8][12]; char a_cost[8][12];
} ab_hub_uso_t;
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
    int (*net_poll)(ab_hub_net_t *out);   /* 0.6.5-a: Tailscale (@net) snapshot; returns 1 if changed */
    int (*net_req)(void);                 /* 0.6.5-a: ask Mac to refresh Tailscale status (@net_req) */
    int (*env_poll)(ab_hub_env_t *out);   /* 0.6.5-a: AI Environments (@env) snapshot; returns 1 if changed */
    int (*env_sel_send)(const char *id);  /* 0.6.5-a: notify Mac of selected AI env (@env_sel) */
    int (*sync_poll)(ab_hub_sync_t *out); /* 0.6.5-a, UI thread: polls pending @cfg_set/@alarm_set/@focus/@face/push */
    void (*cfg_report)(int b, int v, int sfx, int lang_en, int gyro, int gnav, int aod, int su_kb, int st_kb);
    void (*alarm_report)(int hh, int mm, int on, int days_mask);
    void (*focus_report)(int mins, int active);
    int (*term_poll)(ab_hub_term_t *out); /* 0.6.6-a: Terminal 32x16 snapshot; returns 1 if changed */
    int (*term_cmd)(const char *id);      /* 0.6.6-a: trigger Terminal command preset (@tcmd id=..) */
    int (*read_poll)(ab_hub_read_t *out); /* 0.6.6-a: Reader page + links snapshot; returns 1 if changed */
    int (*read_req)(const char *u);       /* 0.6.6-a: request URL or bookmark (@rreq u=..) */
    int (*read_nav)(int page_0, int link_1); /* 0.6.6-a: @rpage p=.. (page_0 >= 0) or @rlink n=.. (link_1 >= 1) */
    int (*chat_poll)(ab_hub_chat_t *out); /* 0.6.7-a: Chat/Beeper snapshot; returns 1 if changed */
    int (*chat_act)(int send, const char *draft); /* 0.6.7-a: send=0 -> @creq, send=1 -> @csend (physical tap only) */
    int (*home_poll)(ab_hub_home_t *out); /* 0.6.7-a: Casa/HA snapshot; returns 1 if changed */
    int (*home_act)(int req, int idx, int ok); /* 0.6.7-a: req=1 -> @hreq, else @hact i=idx ok=ok */
    int (*uso_poll)(ab_hub_uso_t *out);   /* 0.6.8-a: Usage & live agents snapshot; returns 1 if changed */
    int (*uso_req)(void);                 /* 0.6.8-a: request live usage refresh (@uso_req) */
    int (*qr_payload)(char *out, int cap); /* 0.6.9-a (#26): dynamic AB1:<id>:<pk64>:<nonce32> QR string */
    uint16_t (*agent_mask)(void);         /* 0.7.2: live bitmask of active agents on Mac (@ag_mask) */
    int (*voice_poll)(char *url_out, int url_cap, char *ag_id, int id_cap, char *ag_name, int nm_cap); /* 0.8.2: @voice_gw + @voice_ag */
} ab_hub_ops_t;
void ab_hub_set_ops(const ab_hub_ops_t *ops);
const ab_hub_ops_t *ab_hub_ops(void);
#ifdef __cplusplus
}
#endif
