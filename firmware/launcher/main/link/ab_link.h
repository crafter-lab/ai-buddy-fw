/* ai-buddy hub link (protocol v1, see PROTOCOL.md). One file, both roles: the device (ESP32) and the Mac (used by host tests
 * and the QEMU scenario; the Mac app re-implements the Mac role in Swift and is cross-tested against this file).
 * Transport-agnostic: feed received bytes with ab_link_feed(); outgoing lines go through cb.send (without the '\n'). */
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define AB_LINK_VERSION 1
#define AB_LINE_MAX 256
#define AB_KV_MAX 12
#define AB_SAS_MOD 100  /* each pairing number is 0..99, three of them */

typedef enum { AB_ROLE_DEV = 'D', AB_ROLE_MAC = 'M' } ab_role_t;
typedef struct { const char *k, *v; } ab_kv_t;

typedef enum {
    AB_EV_PAIR_SAS = 1,     /* both: the 3 numbers are ready (Mac shows them, device asks the user to dial them) */
    AB_EV_PAIRED,           /* both: pairing finished, key saved (cb.save was called) */
    AB_EV_PAIR_FAILED,      /* both: wrong numbers, bad commitment or confirmation, or the device was not in pairing mode */
    AB_EV_SESSION_UP,       /* both: mutual authentication done, tagged messages may flow */
    AB_EV_NOT_PAIRED,       /* Mac: the device does not know this Mac */
    AB_EV_AUTH_FAILED,      /* both: wrong key, bad tag or replay; the session was dropped */
} ab_link_ev_t;

typedef struct ab_link ab_link_t;
typedef struct {
    void (*send)(void *u, const char *line);
    void (*random)(void *u, uint8_t *buf, size_t n);
    void (*save)(void *u, const ab_link_t *l);  /* persist l->paired / l->peer_id / l->key (device: NVS; Mac: Keychain) */
    void (*on_event)(void *u, ab_link_ev_t ev);
    void (*on_msg)(void *u, const char *type, const ab_kv_t *kv, int n);  /* authenticated application messages only */
    void *u;
} ab_link_cb_t;

struct ab_link {
    ab_role_t role;
    char my_id[17], my_name[25], fw[25];
    /* pairing store */
    int paired; char peer_id[17]; char peer_name[25]; uint8_t key[32];
    /* pairing in progress */
    int pair_allow, pstate; char pend_id[17], pend_name[25]; uint8_t sk[32], pk[32], ppk[32], nm[16], nd[16], commit[32], h[32]; uint8_t sas[3];
    /* session */
    int sstate; uint8_t sn_m[16], sn_d[16], ks[32]; uint32_t tx_seq, rx_seq;
    /* rx line buffer */
    char rx[AB_LINE_MAX]; size_t rxn; int rx_over;
    ab_link_cb_t cb;
};

void ab_link_init(ab_link_t *l, ab_role_t role, const char *my_id, const char *my_name, const char *fw, const ab_link_cb_t *cb);
void ab_link_feed(ab_link_t *l, const char *data, size_t n);
void ab_link_rx_line(ab_link_t *l, const char *line);
void ab_link_disconnected(ab_link_t *l);  /* drops session and any pairing in progress */
int ab_link_session_up(const ab_link_t *l);

/* Mac: start pairing / start a session with the remembered device. */
void ab_link_mac_pair(ab_link_t *l);
void ab_link_mac_hello(ab_link_t *l);
/* Device: pairing is only accepted while the user is on Ajustes > Emparejar Mac. */
void ab_link_dev_allow_pairing(ab_link_t *l, int on);
/* Device: the user dialled three numbers and tapped. Returns 1 when they matched (paired), 0 otherwise (attempt aborted). */
int ab_link_dev_dial(ab_link_t *l, int a, int b, int c);
void ab_link_unpair(ab_link_t *l);

/* Authenticated send: kv is "k1", v1, "k2", v2, ..., NULL. Returns 0, -1 when no session or line too long. */
int ab_link_send(ab_link_t *l, const char *type, ...);
const char *ab_kv_get(const ab_kv_t *kv, int n, const char *k);
#ifdef __cplusplus
}
#endif
