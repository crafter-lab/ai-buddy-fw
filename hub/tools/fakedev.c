/* Fake device for host tests: the real ab_link device role on stdin/stdout (one protocol line per line).
 * Control lines on stdin start with '!': "!allow 1", "!dial a b c", "!send type k v k v ...", "!unpair", "!drop".
 * Events and received app messages go to stderr as "EV <name>" / "MSG type k=v ...". Pairing persists in $AB_FAKEDEV_STORE. */
#include "ab_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static ab_link_t L; static const char *store;
static void o_send(void *u, const char *line) { (void)u; printf("%s\n", line); fflush(stdout); }
static void o_rand(void *u, uint8_t *b, size_t n) { (void)u; FILE *f = fopen("/dev/urandom", "rb"); if (!f || fread(b, 1, n, f) != n) abort(); fclose(f); }
static void o_save(void *u, const ab_link_t *l)
{
    (void)u; if (!store) return; FILE *f = fopen(store, "wb"); if (!f) return;
    fprintf(f, "%d %s ", l->paired, l->paired ? l->peer_id : "-"); for (int i = 0; i < 32; i++) fprintf(f, "%02x", l->key[i]); fprintf(f, "\n"); fclose(f);
}
static void o_ev(void *u, ab_link_ev_t e)
{
    (void)u; static const char *n[] = {"", "PAIR_SAS", "PAIRED", "PAIR_FAILED", "SESSION_UP", "NOT_PAIRED", "AUTH_FAILED"};
    if (e == AB_EV_PAIR_SAS) fprintf(stderr, "EV PAIR_SAS %d %d %d\n", L.sas[0], L.sas[1], L.sas[2]); else fprintf(stderr, "EV %s\n", n[e]);
}
static void o_msg(void *u, const char *type, const ab_kv_t *kv, int n)
{
    (void)u; fprintf(stderr, "MSG %s", type); for (int i = 0; i < n; i++) fprintf(stderr, " %s=%s", kv[i].k, kv[i].v); fprintf(stderr, "\n");
}
int main(void)
{
    setvbuf(stderr, NULL, _IOLBF, 0);
    store = getenv("AB_FAKEDEV_STORE");
    if (store) { FILE *f = fopen(store, "rb"); char id[20], hx[70]; int p;
        if (f && fscanf(f, "%d %19s %69s", &p, id, hx) == 3 && p == 1) { L.paired = 1; snprintf(L.peer_id, 17, "%s", id); for (int i = 0; i < 32; i++) sscanf(hx + 2*i, "%2hhx", &L.key[i]); }
        if (f) fclose(f); }
    ab_link_cb_t cb = {o_send, o_rand, o_save, o_ev, o_msg, NULL};
    ab_link_init(&L, AB_ROLE_DEV, "fd0e1a2b", "AI Buddy (fake)", "fakedev", &cb);
    char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        if (line[0] != '!') { ab_link_feed(&L, line, strlen(line)); continue; }
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "!allow ", 7)) ab_link_dev_allow_pairing(&L, atoi(line + 7));
        else if (!strncmp(line, "!dial ", 6)) { int a, b, c; if (sscanf(line + 6, "%d %d %d", &a, &b, &c) == 3) fprintf(stderr, "DIAL %s\n", ab_link_dev_dial(&L, a, b, c) ? "ok" : "fail"); }
        else if (!strcmp(line, "!unpair")) ab_link_unpair(&L);
        else if (!strcmp(line, "!drop")) ab_link_disconnected(&L);
        else if (!strncmp(line, "!send ", 6)) {
            char *a[13] = {0}; int n = 0; char *s = NULL; char *t = strtok_r(line + 6, " ", &s);
            while (t && n < 12) { a[n++] = t; t = strtok_r(NULL, " ", &s); }
            if (n) fprintf(stderr, "SENT %d\n", ab_link_send(&L, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], NULL));
        }
    }
    return 0;
}
