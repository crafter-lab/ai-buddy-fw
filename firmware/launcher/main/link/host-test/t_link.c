/* Host tests for ab_link: device and Mac role wired back to back through in-memory queues. */
#include "../ab_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char q[64][AB_LINE_MAX + 2]; int n; } queue_t;
typedef struct { const char *name; queue_t *out; int ev[16]; int nev; char msg[16][AB_LINE_MAX]; int nmsg; int saves; uint32_t rnd; ab_link_t *self; } side_t;
static int fails;
#define CHECK(c, what) do { if (c) printf("ok   %s\n", what); else { printf("FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

static void s_send(void *u, const char *line) { side_t *s = u; snprintf(s->out->q[s->out->n++], AB_LINE_MAX + 2, "%s\n", line); }
static void s_rand(void *u, uint8_t *b, size_t n) { side_t *s = u; for (size_t i = 0; i < n; i++) { s->rnd = s->rnd * 1103515245u + 12345u; b[i] = (uint8_t)(s->rnd >> 16); } }
static void s_save(void *u, const ab_link_t *l) { side_t *s = u; (void)l; s->saves++; }
static void s_ev(void *u, ab_link_ev_t e) { side_t *s = u; s->ev[s->nev++] = e; }
static void s_msg(void *u, const char *type, const ab_kv_t *kv, int n)
{
    side_t *s = u; char *o = s->msg[s->nmsg++]; snprintf(o, AB_LINE_MAX, "%s", type);
    for (int i = 0; i < n; i++) { size_t k = strlen(o); snprintf(o + k, AB_LINE_MAX - k, "|%s=%s", kv[i].k, kv[i].v); }
}
static int has_ev(side_t *s, int e) { for (int i = 0; i < s->nev; i++) if (s->ev[i] == e) return 1; return 0; }

static queue_t to_dev, to_mac; static ab_link_t dev, mac; static side_t sd, sm;
/* deliver everything; optional tamper hook on the way to the device/mac */
static char *(*tamper)(char *line, int to_device);
static void pump(void)
{
    for (int guard = 0; guard < 50 && (to_dev.n || to_mac.n); guard++) {
        queue_t a = to_dev, b = to_mac; to_dev.n = to_mac.n = 0;
        for (int i = 0; i < a.n; i++) { char *x = tamper ? tamper(a.q[i], 1) : a.q[i]; if (x) { size_t L = strlen(x); for (size_t k = 0; k < L; k += 7) ab_link_feed(&dev, x + k, L - k < 7 ? L - k : 7); } }
        for (int i = 0; i < b.n; i++) { char *x = tamper ? tamper(b.q[i], 0) : b.q[i]; if (x) ab_link_feed(&mac, x, strlen(x)); }
    }
}
static void setup(int keep)
{
    ab_link_t kd = dev, km = mac;
    memset(&to_dev, 0, sizeof to_dev); memset(&to_mac, 0, sizeof to_mac);
    memset(&sd, 0, sizeof sd); memset(&sm, 0, sizeof sm);
    sd.name = "dev"; sd.out = &to_mac; sd.rnd = 7; sm.name = "mac"; sm.out = &to_dev; sm.rnd = 99;
    ab_link_cb_t cd = {s_send, s_rand, s_save, s_ev, s_msg, &sd}, cm = {s_send, s_rand, s_save, s_ev, s_msg, &sm};
    if (!keep) { memset(&dev, 0, sizeof dev); memset(&mac, 0, sizeof mac); } else { dev = kd; mac = km; }
    ab_link_init(&dev, AB_ROLE_DEV, "ab12cd34", "AI Buddy", "0.4.2-hub", &cd);
    ab_link_init(&mac, AB_ROLE_MAC, "mac0a1b2", "MacBook Air", NULL, &cm);
    tamper = NULL;
}
static void pair_ok(void)
{
    ab_link_dev_allow_pairing(&dev, 1); ab_link_mac_pair(&mac); pump();
    ab_link_dev_dial(&dev, mac.sas[0], mac.sas[1], mac.sas[2]); pump(); ab_link_dev_allow_pairing(&dev, 0);
}

static char *flip_tag(char *line, int to_device) { if (to_device && strstr(line, "@usage")) { char *t = strstr(line, " t="); t[4] ^= 1; } return line; }
static char saved[AB_LINE_MAX + 2]; static int replay_on;
static char *replay(char *line, int to_device) { if (to_device && strstr(line, "@usage")) { if (!saved[0]) strcpy(saved, line); else if (replay_on) return saved; } return line; }
static uint8_t evil_pk[32];
static char *mitm_pk(char *line, int to_device)  /* swaps the device key on the way to the Mac */
{
    (void)to_device;
    if (!strncmp(line, "@pair2 pk=", 10)) { for (int i = 0; i < 64; i++) line[10 + i] = "0123456789abcdef"[(i * 7 + 3) & 15]; (void)evil_pk; }
    return line;
}

int main(void)
{
    /* 1. pairing refused unless the device is on Emparejar Mac */
    setup(0); ab_link_mac_pair(&mac); pump();
    CHECK(has_ev(&sm, AB_EV_PAIR_FAILED) && !dev.paired, "pairing refused when the device is not in pairing mode");

    /* 2. pairing: both sides show the same 3 numbers, dialling them pairs both */
    setup(0); ab_link_dev_allow_pairing(&dev, 1); ab_link_mac_pair(&mac); pump();
    CHECK(has_ev(&sd, AB_EV_PAIR_SAS) && has_ev(&sm, AB_EV_PAIR_SAS), "both sides reach the 3-number step");
    CHECK(!memcmp(dev.sas, mac.sas, 3) && dev.sas[0] < AB_SAS_MOD && dev.sas[1] < AB_SAS_MOD && dev.sas[2] < AB_SAS_MOD, "same numbers on both, each 0..99");
    printf("     numbers %d %d %d\n", mac.sas[0], mac.sas[1], mac.sas[2]);
    int r = ab_link_dev_dial(&dev, mac.sas[0], mac.sas[1], mac.sas[2]); pump();
    CHECK(r == 1 && dev.paired && mac.paired && !memcmp(dev.key, mac.key, 32), "dialling the numbers pairs both with the same key");
    CHECK(!strcmp(dev.peer_id, "mac0a1b2") && !strcmp(mac.peer_id, "ab12cd34") && !strcmp(dev.peer_name, "MacBook Air"), "peer ids and names stored");
    CHECK(sd.saves == 1 && sm.saves == 1, "each side persisted once");

    /* 3. session + messages both ways, with escaping */
    ab_link_dev_allow_pairing(&dev, 0); setup(1); ab_link_mac_hello(&mac); pump();
    CHECK(ab_link_session_up(&dev) && ab_link_session_up(&mac), "session up after hello/auth (after a restart, key kept)");
    ab_link_send(&mac, "ask", "id", "7", "kind", "approve", "title", "Claude Code: ¿Ejecutar «rm -rf build»? 100% = ok", NULL);
    ab_link_send(&dev, "answer", "id", "7", "ok", "1", NULL);
    ab_link_send(&dev, "ctl", "k", "bright", "v", "40", NULL);
    ab_link_send(&mac, "ping", NULL);
    pump();
    CHECK(sd.nmsg == 1 && !strcmp(sd.msg[0], "ask|id=7|kind=approve|title=Claude Code: ¿Ejecutar «rm -rf build»? 100% = ok"), "device got the ask with spaces, = and % intact");
    CHECK(sm.nmsg == 3 && !strcmp(sm.msg[0], "answer|id=7|ok=1") && !strcmp(sm.msg[1], "ctl|k=bright|v=40") && !strcmp(sm.msg[2], "pong"), "Mac got answer, ctl and the auto pong");

    /* 4. tampering and replay drop the session */
    setup(1); ab_link_mac_hello(&mac); pump(); tamper = flip_tag; ab_link_send(&mac, "usage", "a", "claude", "p", "42", NULL); pump();
    CHECK(sd.nmsg == 0 && !ab_link_session_up(&dev) && has_ev(&sd, AB_EV_AUTH_FAILED), "flipped tag bit rejected, session dropped");
    setup(1); ab_link_mac_hello(&mac); pump(); saved[0] = 0; replay_on = 0; tamper = replay;
    ab_link_send(&mac, "usage", "a", "claude", "p", "42", NULL); pump(); replay_on = 1; ab_link_send(&mac, "usage", "a", "claude", "p", "43", NULL); pump();
    CHECK(sd.nmsg == 1 && has_ev(&sd, AB_EV_AUTH_FAILED), "replayed line rejected");
    setup(1); tamper = NULL; ab_link_send(&mac, "usage", "a", "x", NULL); pump();
    CHECK(sd.nmsg == 0, "nothing goes through without a session");
    setup(1); pump(); { const char *forged = "@ask id=1 kind=approve title=x\n"; ab_link_mac_hello(&mac); pump(); ab_link_feed(&dev, forged, strlen(forged)); }
    CHECK(sd.nmsg == 0, "untagged app message ignored even with a session up");

    /* 5. wrong numbers abort and keep the previous pairing */
    setup(1); uint8_t oldkey[32]; memcpy(oldkey, dev.key, 32);
    ab_link_dev_allow_pairing(&dev, 1); ab_link_mac_pair(&mac); pump();
    r = ab_link_dev_dial(&dev, (mac.sas[0] + 1) % AB_SAS_MOD, mac.sas[1], mac.sas[2]); pump();
    CHECK(r == 0 && has_ev(&sd, AB_EV_PAIR_FAILED) && has_ev(&sm, AB_EV_PAIR_FAILED), "wrong numbers fail on both sides");
    CHECK(dev.paired && !memcmp(dev.key, oldkey, 32), "device keeps its previous pairing after a failed attempt");
    r = ab_link_dev_dial(&dev, mac.sas[0], mac.sas[1], mac.sas[2]);
    CHECK(r == 0, "no second try in the same attempt");

    /* 6. a swapped device key (MITM) breaks the commitment or the numbers */
    setup(0); ab_link_dev_allow_pairing(&dev, 1); tamper = mitm_pk; ab_link_mac_pair(&mac); pump();
    CHECK(has_ev(&sm, AB_EV_PAIR_FAILED) && !mac.paired, "Mac rejects a device key that does not match the commitment");

    /* 7. a stranger Mac gets paired=0 */
    setup(0); pair_ok(); { ab_link_t keep = dev; setup(0); dev = keep; dev.cb.u = &sd; }
    mac.paired = 1; memset(mac.key, 1, 32); strcpy(mac.peer_id, "ab12cd34"); strcpy(mac.my_id, "evil0000"); ab_link_mac_hello(&mac); pump();
    CHECK(has_ev(&sm, AB_EV_NOT_PAIRED) && !ab_link_session_up(&dev), "unknown Mac is told paired=0");
    /* right id, wrong key */
    { ab_link_t keep = dev; setup(0); dev = keep; dev.cb.u = &sd; }
    mac.paired = 1; memset(mac.key, 1, 32); strcpy(mac.peer_id, "ab12cd34"); strcpy(mac.my_id, "mac0a1b2"); ab_link_mac_hello(&mac); pump();
    CHECK(has_ev(&sd, AB_EV_AUTH_FAILED) && !ab_link_session_up(&dev) && !ab_link_session_up(&mac), "right Mac id with a wrong key fails auth");

    /* 8. oversize line ignored, framing recovers */
    setup(0); pair_ok(); setup(1); { char big[600]; memset(big, 'x', sizeof big); big[599] = '\n'; ab_link_feed(&dev, big, sizeof big); } ab_link_mac_hello(&mac); pump();
    CHECK(ab_link_session_up(&dev), "oversize line dropped, next line parsed");
    CHECK(ab_link_send(&mac, "x", "t", "this value is way too long to fit in one line because the cap is two hundred and fifty six bytes, so it must be refused by the sender instead of being cut off silently and arriving broken on the other side of the link ok", NULL) == -1, "sender refuses lines over 256 bytes");

    printf(fails ? "FAILED %d\n" : "all link tests passed\n", fails);
    return fails != 0;
}
