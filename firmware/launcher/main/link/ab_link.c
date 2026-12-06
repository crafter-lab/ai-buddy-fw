#include "ab_link.h"
#include "ab_crypto.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { P_IDLE, P_M_WAIT2, P_D_WAIT3, P_M_WAIT4, P_SAS, P_M_WAIT5 };
enum { S_DOWN, S_M_WAIT_HELLO, S_D_WAIT_AUTH, S_M_WAIT_AUTH, S_UP };

static void tohex(char *o, const uint8_t *b, size_t n) { static const char h[] = "0123456789abcdef"; for (size_t i = 0; i < n; i++) { o[2*i] = h[b[i] >> 4]; o[2*i+1] = h[b[i] & 15]; } o[2*n] = 0; }
static int hv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int fromhex(uint8_t *o, const char *s, size_t n)
{
    if (!s || strlen(s) != 2 * n) return -1;
    for (size_t i = 0; i < n; i++) { int a = hv(s[2*i]), b = hv(s[2*i+1]); if (a < 0 || b < 0) return -1; o[i] = (uint8_t)(a << 4 | b); }
    return 0;
}
static void ev(ab_link_t *l, ab_link_ev_t e) { if (l->cb.on_event) l->cb.on_event(l->cb.u, e); }
static void wipe_pair(ab_link_t *l) { l->pend_id[0] = l->pend_name[0] = 0; memset(l->sk, 0, 32); memset(l->h, 0, 32); memset(l->sas, 0, 3); l->pstate = P_IDLE; }
static void drop_session(ab_link_t *l) { memset(l->ks, 0, 32); l->sstate = S_DOWN; l->tx_seq = l->rx_seq = 0; }

/* escaped "k=v" appended to o (cap total). Returns -1 when it does not fit. */
static int put(char *o, size_t cap, const char *k, const char *v)
{
    size_t n = strlen(o);
    int w = snprintf(o + n, cap - n, " %s=", k); if (w < 0 || (size_t)w >= cap - n) return -1; n += w;
    for (const unsigned char *p = (const unsigned char *)v; *p; p++) {
        if (*p <= 0x20 || *p == '%' || *p == '=' || *p == 0x7f) { if (n + 3 >= cap) return -1; snprintf(o + n, 4, "%%%02X", *p); n += 3; }
        else { if (n + 1 >= cap) return -1; o[n++] = (char)*p; o[n] = 0; }
    }
    return 0;
}
static int build(char *o, size_t cap, const char *type, va_list ap)
{
    if (snprintf(o, cap, "@%s", type) >= (int)cap) return -1;
    for (;;) { const char *k = va_arg(ap, const char *); if (!k) break; const char *v = va_arg(ap, const char *); if (put(o, cap, k, v ? v : "")) return -1; }
    return 0;
}
static void raw(ab_link_t *l, const char *type, ...)
{
    char o[AB_LINE_MAX]; va_list ap; va_start(ap, type); int r = build(o, sizeof o, type, ap); va_end(ap);
    if (!r && l->cb.send) l->cb.send(l->cb.u, o);
}
static void tag(const ab_link_t *l, char role, const char *body, size_t n, char out[17])
{
    uint8_t m[32]; ab_hmac_sha256(l->ks, 32, &role, 1, body, n, NULL, 0, NULL, 0, m); tohex(out, m, 8);
}
int ab_link_send(ab_link_t *l, const char *type, ...)
{
    if (l->sstate != S_UP) return -1;
    char o[AB_LINE_MAX], q[12], t[17]; va_list ap; va_start(ap, type); int r = build(o, sizeof o - 24, type, ap); va_end(ap);
    if (r) return -1;
    snprintf(q, sizeof q, "%u", (unsigned)(l->tx_seq + 1));
    if (put(o, sizeof o - 20, "q", q)) return -1;
    tag(l, (char)l->role, o, strlen(o), t);
    size_t n = strlen(o); snprintf(o + n, sizeof o - n, " t=%s", t);
    l->tx_seq++;
    if (l->cb.send) l->cb.send(l->cb.u, o);
    return 0;
}

const char *ab_kv_get(const ab_kv_t *kv, int n, const char *k) { for (int i = 0; i < n; i++) if (!strcmp(kv[i].k, k)) return kv[i].v; return NULL; }
static void unesc(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) { if (*r == '%' && hv(r[1]) >= 0 && hv(r[2]) >= 0) { *w++ = (char)(hv(r[1]) << 4 | hv(r[2])); r += 2; } else *w++ = *r; }
    *w = 0;
}
/* splits "@type k=v ..." in place; returns kv count or -1 */
static int parse(char *s, char **type, ab_kv_t *kv)
{
    if (*s != '@') return -1;
    int n = 0; char *save = NULL; char *tok = strtok_r(s + 1, " ", &save);
    if (!tok || !*tok) return -1;
    *type = tok;
    while ((tok = strtok_r(NULL, " ", &save))) {
        char *eq = strchr(tok, '='); if (!eq || n >= AB_KV_MAX) return -1;
        *eq = 0; unesc(eq + 1); kv[n].k = tok; kv[n].v = eq + 1; n++;
    }
    return n;
}

void ab_link_init(ab_link_t *l, ab_role_t role, const char *my_id, const char *my_name, const char *fw, const ab_link_cb_t *cb)
{
    int paired = l->paired; char pid[17], pname[25]; uint8_t key[32];   /* keep a pairing loaded by the caller before init */
    memcpy(pid, l->peer_id, sizeof pid); memcpy(pname, l->peer_name, sizeof pname); memcpy(key, l->key, 32);
    memset(l, 0, sizeof *l);
    l->paired = paired == 1; if (l->paired) { memcpy(l->peer_id, pid, sizeof pid); memcpy(l->peer_name, pname, sizeof pname); memcpy(l->key, key, 32); }
    l->peer_id[16] = 0; l->peer_name[24] = 0;
    l->role = role; l->cb = *cb;
    snprintf(l->my_id, sizeof l->my_id, "%s", my_id); snprintf(l->my_name, sizeof l->my_name, "%s", my_name ? my_name : "");
    snprintf(l->fw, sizeof l->fw, "%s", fw ? fw : "");
}
void ab_link_disconnected(ab_link_t *l) { drop_session(l); wipe_pair(l); l->rxn = 0; l->rx_over = 0; }
int ab_link_session_up(const ab_link_t *l) { return l->sstate == S_UP; }
void ab_link_unpair(ab_link_t *l)
{
    drop_session(l); wipe_pair(l); l->paired = 0; memset(l->key, 0, 32); l->peer_id[0] = l->peer_name[0] = 0;
    if (l->cb.save) l->cb.save(l->cb.u, l);
}

/* ---- pairing ---- */
static void transcript(ab_link_t *l)
{
    const uint8_t *pm = l->role == AB_ROLE_MAC ? l->pk : l->ppk, *pd = l->role == AB_ROLE_MAC ? l->ppk : l->pk;
    ab_sha256_t c; ab_sha256_init(&c); ab_sha256_update(&c, "ab-pair-v1", 10); ab_sha256_update(&c, pm, 32); ab_sha256_update(&c, pd, 32);
    ab_sha256_update(&c, l->nm, 16); ab_sha256_update(&c, l->nd, 16); ab_sha256_final(&c, l->h);
    uint8_t t[32]; ab_hmac_sha256(l->h, 32, "ab-sas", 6, NULL, 0, NULL, 0, NULL, 0, t);
    for (int i = 0; i < 3; i++) l->sas[i] = (uint8_t)(((uint32_t)t[4*i] << 24 | (uint32_t)t[4*i+1] << 16 | (uint32_t)t[4*i+2] << 8 | t[4*i+3]) % AB_SAS_MOD);
}
static int derive_key(ab_link_t *l, uint8_t key[32])
{
    uint8_t z[32]; if (ab_x25519(z, l->sk, l->ppk)) return -1;
    ab_hmac_sha256(z, 32, "ab-key", 6, l->h, 32, NULL, 0, NULL, 0, key); memset(z, 0, 32); return 0;
}
static void commit_of(const uint8_t *pm, const uint8_t *pd, const uint8_t *nd, uint8_t out[32])
{
    ab_sha256_t c; ab_sha256_init(&c); ab_sha256_update(&c, "ab-commit", 9); ab_sha256_update(&c, pm, 32); ab_sha256_update(&c, pd, 32);
    ab_sha256_update(&c, nd, 16); ab_sha256_final(&c, out);
}
static void confirm_of(const uint8_t key[32], const char *who, char out[33]) { uint8_t m[32]; ab_hmac_sha256(key, 32, who, strlen(who), NULL, 0, NULL, 0, NULL, 0, m); tohex(out, m, 16); }
static void newkeys(ab_link_t *l) { l->cb.random(l->cb.u, l->sk, 32); ab_x25519_base(l->pk, l->sk); }
static void pair_fail(ab_link_t *l, const char *why) { raw(l, "pair5", "ok", "0", "why", why, NULL); wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); }

void ab_link_mac_pair(ab_link_t *l)
{
    if (l->role != AB_ROLE_MAC) return;
    drop_session(l); wipe_pair(l); newkeys(l);
    char pk[65]; tohex(pk, l->pk, 32);
    raw(l, "pair1", "v", "1", "pk", pk, "id", l->my_id, "name", l->my_name, NULL);
    l->pstate = P_M_WAIT2;
}
void ab_link_dev_allow_pairing(ab_link_t *l, int on) { l->pair_allow = on; if (!on && l->pstate != P_IDLE) wipe_pair(l); }
int ab_link_dev_dial(ab_link_t *l, int a, int b, int c)
{
    if (l->role != AB_ROLE_DEV || l->pstate != P_SAS) return 0;
    uint8_t d[3] = {(uint8_t)a, (uint8_t)b, (uint8_t)c};
    if (a < 0 || b < 0 || c < 0 || ab_ct_neq(d, l->sas, 3)) { pair_fail(l, "numbers"); return 0; }
    uint8_t key[32]; if (derive_key(l, key)) { pair_fail(l, "key"); return 0; }
    char p[33]; confirm_of(key, "ab-confirm-d", p);
    memcpy(l->key, key, 32); memset(key, 0, 32); l->paired = 1;
    memcpy(l->peer_id, l->pend_id, sizeof l->peer_id); memcpy(l->peer_name, l->pend_name, sizeof l->peer_name);
    if (l->cb.save) l->cb.save(l->cb.u, l);
    raw(l, "pair5", "ok", "1", "p", p, NULL);
    wipe_pair(l); ev(l, AB_EV_PAIRED);
    return 1;
}
static void on_pair(ab_link_t *l, const char *type, const ab_kv_t *kv, int n)
{
    char hx[65];
    if (l->role == AB_ROLE_DEV) {
        if (!strcmp(type, "pair1")) {
            if (!l->pair_allow) { raw(l, "err", "code", "not_pairing", NULL); return; }
            const char *id = ab_kv_get(kv, n, "id"), *nm = ab_kv_get(kv, n, "name");
            wipe_pair(l);
            if (fromhex(l->ppk, ab_kv_get(kv, n, "pk"), 32) || !id || strlen(id) < 4 || strlen(id) > 16) { raw(l, "err", "code", "bad_pair1", NULL); return; }
            drop_session(l);
            snprintf(l->pend_name, sizeof l->pend_name, "%s", nm ? nm : "Mac");   /* the old pairing stays until this one succeeds */
            snprintf(l->pend_id, sizeof l->pend_id, "%s", id);
            newkeys(l); l->cb.random(l->cb.u, l->nd, 16);
            commit_of(l->ppk, l->pk, l->nd, l->commit);
            char c[65]; tohex(hx, l->pk, 32); tohex(c, l->commit, 32);
            raw(l, "pair2", "pk", hx, "c", c, "id", l->my_id, "fw", l->fw, NULL);
            l->pstate = P_D_WAIT3;
        } else if (!strcmp(type, "pair3") && l->pstate == P_D_WAIT3) {
            if (fromhex(l->nm, ab_kv_get(kv, n, "n"), 16)) { pair_fail(l, "bad_pair3"); return; }
            tohex(hx, l->nd, 16); raw(l, "pair4", "n", hx, NULL);
            transcript(l); l->pstate = P_SAS; ev(l, AB_EV_PAIR_SAS);
        }
        return;
    }
    /* Mac */
    if (!strcmp(type, "pair2") && l->pstate == P_M_WAIT2) {
        const char *id = ab_kv_get(kv, n, "id");
        if (fromhex(l->ppk, ab_kv_get(kv, n, "pk"), 32) || fromhex(l->commit, ab_kv_get(kv, n, "c"), 32) || !id || strlen(id) > 16) { wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); return; }
        snprintf(l->pend_id, sizeof l->pend_id, "%s", id);
        l->cb.random(l->cb.u, l->nm, 16); tohex(hx, l->nm, 16); raw(l, "pair3", "n", hx, NULL);
        l->pstate = P_M_WAIT4;
    } else if (!strcmp(type, "pair4") && l->pstate == P_M_WAIT4) {
        uint8_t c[32];
        if (fromhex(l->nd, ab_kv_get(kv, n, "n"), 16)) { wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); return; }
        commit_of(l->pk, l->ppk, l->nd, c);
        if (ab_ct_neq(c, l->commit, 32)) { wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); return; }
        transcript(l); l->pstate = P_M_WAIT5; ev(l, AB_EV_PAIR_SAS);
    } else if (!strcmp(type, "pair5") && l->pstate == P_M_WAIT5) {
        const char *ok = ab_kv_get(kv, n, "ok"), *p = ab_kv_get(kv, n, "p");
        uint8_t key[32]; char want[33];
        if (!ok || strcmp(ok, "1") || !p || derive_key(l, key)) { wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); return; }
        confirm_of(key, "ab-confirm-d", want);
        if (strlen(p) != 32 || ab_ct_neq(p, want, 32)) { memset(key, 0, 32); wipe_pair(l); ev(l, AB_EV_PAIR_FAILED); return; }
        memcpy(l->key, key, 32); memset(key, 0, 32); l->paired = 1; memcpy(l->peer_id, l->pend_id, sizeof l->peer_id);
        if (l->cb.save) l->cb.save(l->cb.u, l);
        wipe_pair(l); ev(l, AB_EV_PAIRED);
    } else if (!strcmp(type, "pair5") || (!strcmp(type, "err") && l->pstate != P_IDLE)) {
        wipe_pair(l); ev(l, AB_EV_PAIR_FAILED);
    }
}

/* ---- session ---- */
static void auth_of(const ab_link_t *l, const char *who, char out[33])
{
    uint8_t m[32]; ab_hmac_sha256(l->key, 32, who, strlen(who), l->sn_m, 16, l->sn_d, 16, NULL, 0, m); tohex(out, m, 16);
}
static void session_keys(ab_link_t *l) { ab_hmac_sha256(l->key, 32, "ab-sess", 7, l->sn_m, 16, l->sn_d, 16, NULL, 0, l->ks); l->tx_seq = l->rx_seq = 0; }
void ab_link_mac_hello(ab_link_t *l)
{
    if (l->role != AB_ROLE_MAC || !l->paired) return;
    drop_session(l); l->cb.random(l->cb.u, l->sn_m, 16);
    char hx[33]; tohex(hx, l->sn_m, 16);
    raw(l, "hello", "v", "1", "id", l->my_id, "n", hx, NULL);
    l->sstate = S_M_WAIT_HELLO;
}
static void on_session(ab_link_t *l, const char *type, const ab_kv_t *kv, int n)
{
    char hx[33];
    if (l->role == AB_ROLE_DEV) {
        if (!strcmp(type, "hello")) {
            const char *id = ab_kv_get(kv, n, "id");
            drop_session(l);
            if (!l->paired || !id || strcmp(id, l->peer_id) || fromhex(l->sn_m, ab_kv_get(kv, n, "n"), 16)) {
                raw(l, "hello", "v", "1", "id", l->my_id, "paired", "0", "fw", l->fw, NULL); return;
            }
            l->cb.random(l->cb.u, l->sn_d, 16); tohex(hx, l->sn_d, 16);
            raw(l, "hello", "v", "1", "id", l->my_id, "paired", "1", "n", hx, "fw", l->fw, NULL);
            l->sstate = S_D_WAIT_AUTH;
        } else if (!strcmp(type, "auth") && l->sstate == S_D_WAIT_AUTH) {
            const char *p = ab_kv_get(kv, n, "p"); auth_of(l, "ab-auth-m", hx);
            if (!p || strlen(p) != 32 || ab_ct_neq(p, hx, 32)) { drop_session(l); raw(l, "err", "code", "auth", NULL); ev(l, AB_EV_AUTH_FAILED); return; }
            auth_of(l, "ab-auth-d", hx); raw(l, "auth", "p", hx, NULL);
            session_keys(l); l->sstate = S_UP; ev(l, AB_EV_SESSION_UP);
        }
        return;
    }
    if (!strcmp(type, "hello") && l->sstate == S_M_WAIT_HELLO) {
        const char *pd = ab_kv_get(kv, n, "paired"), *id = ab_kv_get(kv, n, "id");
        if (!pd || strcmp(pd, "1") || !id || strcmp(id, l->peer_id) || fromhex(l->sn_d, ab_kv_get(kv, n, "n"), 16)) { drop_session(l); ev(l, AB_EV_NOT_PAIRED); return; }
        auth_of(l, "ab-auth-m", hx); raw(l, "auth", "p", hx, NULL); l->sstate = S_M_WAIT_AUTH;
    } else if (!strcmp(type, "auth") && l->sstate == S_M_WAIT_AUTH) {
        const char *p = ab_kv_get(kv, n, "p"); auth_of(l, "ab-auth-d", hx);
        if (!p || strlen(p) != 32 || ab_ct_neq(p, hx, 32)) { drop_session(l); ev(l, AB_EV_AUTH_FAILED); return; }
        session_keys(l); l->sstate = S_UP; ev(l, AB_EV_SESSION_UP);
    } else if (!strcmp(type, "err") && l->sstate != S_DOWN && l->sstate != S_UP) {
        drop_session(l); ev(l, AB_EV_AUTH_FAILED);
    }
}

void ab_link_rx_line(ab_link_t *l, const char *line)
{
    char b[AB_LINE_MAX]; size_t len = strlen(line);
    if (len == 0 || len >= sizeof b) return;
    memcpy(b, line, len + 1);
    if (len && b[len-1] == '\r') b[--len] = 0;
    /* tagged? "... q=N t=<16 hex>" at the end */
    if (len > 20 && !memcmp(b + len - 19, " t=", 3)) {
        if (l->sstate != S_UP) return;
        char want[17], peer = l->role == AB_ROLE_DEV ? AB_ROLE_MAC : AB_ROLE_DEV;
        tag(l, peer, b, len - 19, want);
        if (ab_ct_neq(want, b + len - 16, 16)) { drop_session(l); ev(l, AB_EV_AUTH_FAILED); return; }
        b[len - 19] = 0;
        char *type; ab_kv_t kv[AB_KV_MAX + 1]; int n = parse(b, &type, kv);
        const char *q = n > 0 && !strcmp(kv[n-1].k, "q") ? kv[n-1].v : NULL;
        if (!q || strtoul(q, NULL, 10) != l->rx_seq + 1) { drop_session(l); ev(l, AB_EV_AUTH_FAILED); return; }
        l->rx_seq++;
        if (!strcmp(type, "ping")) { ab_link_send(l, "pong", NULL); return; }
        if (l->cb.on_msg) l->cb.on_msg(l->cb.u, type, kv, n - 1);
        return;
    }
    char *type; ab_kv_t kv[AB_KV_MAX]; int n = parse(b, &type, kv);
    if (n < 0) return;
    if (!strncmp(type, "pair", 4) || (!strcmp(type, "err") && l->pstate != P_IDLE)) on_pair(l, type, kv, n);
    else if (!strcmp(type, "hello") || !strcmp(type, "auth") || !strcmp(type, "err")) on_session(l, type, kv, n);
    /* anything else untagged is ignored */
}

void ab_link_feed(ab_link_t *l, const char *d, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char c = d[i];
        if (c == '\n') { if (!l->rx_over) { l->rx[l->rxn] = 0; ab_link_rx_line(l, l->rx); } l->rxn = 0; l->rx_over = 0; continue; }
        if (l->rxn + 1 >= sizeof l->rx) { l->rx_over = 1; continue; }
        l->rx[l->rxn++] = c;
    }
}
