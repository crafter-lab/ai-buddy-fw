/* ai-buddy 0.6.1: hub link v1, device role, over the Escuchar Nordic UART (hub/PROTOCOL.md).
 * Lines that start with '@' on NUS RX go to ab_link; everything else stays Escuchar's JSON. Pairing is accepted only
 * while Desktop > Emparejar Mac is open. The key K is kept in NVS (namespace "ab_hub") and never logged. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_mac.h"
#include "nvs.h"
#include "ab_link.h"
#include "ab_hub_hook.h"
#include "ab_escuchar_ble.h"
#include "ab_remote_hook.h"
#include "ab_sys_c.h"
#include "ab_imu.h"

static const char *TAG = "AbHub";
static ab_link_t s_l;
static SemaphoreHandle_t s_mx;
static volatile int s_ev = AB_HUB_OFF;   /* sticky link outcome shown on the pairing screen */
static int s_mode, s_we_enabled;
/* 0.6.2-a: approval asks from the Mac, handed to the UI thread through a small mailbox (spinlock, no LVGL here) */
static portMUX_TYPE s_ask_mux = portMUX_INITIALIZER_UNLOCKED;
static ab_hub_ask_t s_ask_box; static volatile int s_ask_flag;
/* 0.6.3-a: Mac brightness/volume/mute state received via @ctlstate (protected by s_ask_mux) */
static ab_hub_ctl_t s_ctl_box = {72, 44, 0, 0};
static volatile int s_ctl_dirty;
/* 0.6.5-a: Tailscale (@net), AI Envs (@env), and remote Config/Alarm/Focus/Context sync */
static ab_hub_net_t s_net_box;
static volatile int s_net_dirty;
static ab_hub_env_t s_env_box = {0, 2, 0, 1, 0};
static volatile int s_env_dirty;
static ab_hub_sync_t s_sync_box;
/* 0.6.6-a .. 0.6.8-a: live Tunnel/Usage mailboxes in PSRAM (keeps internal SRAM floor > 45 KB) */
typedef struct {
    ab_hub_term_t term;
    ab_hub_read_t read;
    ab_hub_chat_t chat;
    ab_hub_home_t home;
    ab_hub_uso_t  uso;
    char voice_gw_url[96];
    char voice_ag_id[24];
    char voice_ag_name[32];
} hub_ps_boxes_t;
static hub_ps_boxes_t *s_pb;
#define s_term_box (s_pb->term)
#define s_read_box (s_pb->read)
#define s_chat_box (s_pb->chat)
#define s_home_box (s_pb->home)
#define s_uso_box  (s_pb->uso)
static volatile int s_term_dirty;
static volatile int s_read_dirty;
static volatile int s_chat_dirty;
static volatile int s_home_dirty;
static volatile int s_uso_dirty;
static volatile int s_voice_dirty;
static volatile uint16_t s_agent_mask; /* 0.7.2: live active agents bitmask from Mac (@ag_mask) */
static volatile int s_need_state;   /* send @state / @bat soon (session just came up) */

typedef struct { uint8_t paired; char peer_id[17]; char peer_name[25]; uint8_t key[32]; } hub_store_t;

/* 0.6.1-b: one debug line per pairing step. Only the message type and the result, never keys, numbers, PINs or ids. */
static void log_type(const char *dir, const char *line, const char *extra)
{
    char ty[16]; size_t n = 0;
    for (const char *p = line; *p && *p != ' ' && n < sizeof ty - 1; p++) { ty[n++] = *p; }
    ty[n] = 0;
    ESP_LOGI(TAG, "link %s %s%s%s", dir, ty, extra ? " " : "", extra ? extra : "");
}
static void cb_send(void *u, const char *line)
{
    (void)u;
    const bool ok = ab_escuchar_ble_send_ctrl(line);
    log_type("tx", line, ok ? "(notified)" : "(NOT sent: link not encrypted or Mac not subscribed)");
}
static void cb_rand(void *u, uint8_t *b, size_t n) { (void)u; esp_fill_random(b, n); }
static void cb_save(void *u, const ab_link_t *l)
{
    (void)u;
    hub_store_t st = {0};
    st.paired = (uint8_t)l->paired;
    memcpy(st.peer_id, l->peer_id, sizeof st.peer_id); memcpy(st.peer_name, l->peer_name, sizeof st.peer_name);
    memcpy(st.key, l->key, sizeof st.key);
    nvs_handle_t h;
    if (nvs_open("ab_hub", NVS_READWRITE, &h) == ESP_OK) {
        esp_err_t e = nvs_set_blob(h, "pair", &st, sizeof st);
        if (e == ESP_OK) e = nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "pairing %s (%s)", st.paired ? "saved" : "cleared", e == ESP_OK ? "ok" : esp_err_to_name(e));
    }
    memset(&st, 0, sizeof st);
}
static void cb_event(void *u, ab_link_ev_t ev)
{
    (void)u;
    switch (ev) {
    case AB_EV_PAIR_SAS: s_ev = AB_HUB_SAS; ESP_LOGI(TAG, "pairing: step 3 numbers ready (pair3 received, pair4 sent), waiting for the dial"); break;
    case AB_EV_PAIRED: s_ev = AB_HUB_PAIRED; ESP_LOGI(TAG, "pairing: step 5 paired (numbers matched, key derived, pair5 sent)"); break;
    case AB_EV_PAIR_FAILED: s_ev = AB_HUB_FAILED; ESP_LOGW(TAG, "pairing: failed (wrong numbers or bad message)"); break;
    case AB_EV_SESSION_UP:
        s_ev = AB_HUB_SESSION;
        s_need_state = 1;
        portENTER_CRITICAL(&s_ask_mux);
        s_sync_box.mask |= AB_SYNC_PUSH;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "session up");
        break;
    case AB_EV_AUTH_FAILED: s_ev = AB_HUB_LINKED; ESP_LOGW(TAG, "session: auth failed"); break;
    default: break;
    }
}
static void copy_kv(char *dst, size_t cap, const ab_kv_t *kv, int n, const char *k)
{
    const char *v = ab_kv_get(kv, n, k);
    snprintf(dst, cap, "%s", v ? v : "");
}
static void cb_msg(void *u, const char *type, const ab_kv_t *kv, int n)
{
    (void)u;
    if (!strcmp(type, "ask")) {   /* 0.6.2-a: Aprobar overlay; the Mac never acts without an authenticated answer ok=1 */
        ab_hub_ask_t a; memset(&a, 0, sizeof a);
        copy_kv(a.id, sizeof a.id, kv, n, "id"); copy_kv(a.agent, sizeof a.agent, kv, n, "a");
        copy_kv(a.title, sizeof a.title, kv, n, "title"); copy_kv(a.body, sizeof a.body, kv, n, "body");
        if (!a.id[0]) { return; }
        portENTER_CRITICAL(&s_ask_mux); s_ask_box = a; s_ask_flag = AB_HUB_ASK_NEW; portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "ask received (approval card shown)");
        return;
    }
    if (!strcmp(type, "cancel")) {
        ab_hub_ask_t a; memset(&a, 0, sizeof a);
        copy_kv(a.id, sizeof a.id, kv, n, "id");
        portENTER_CRITICAL(&s_ask_mux); s_ask_box = a; s_ask_flag = AB_HUB_ASK_CANCEL; portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "ask cancelled by the Mac");
        return;
    }
    if (!strcmp(type, "ctlstate")) {   /* 0.6.3-a: DialKit state sync from Mac (bright, vol, mute) */
        const char *sb = ab_kv_get(kv, n, "bright"); if (!sb) { sb = ab_kv_get(kv, n, "b"); }
        const char *sv = ab_kv_get(kv, n, "vol");    if (!sv) { sv = ab_kv_get(kv, n, "v"); }
        const char *sm = ab_kv_get(kv, n, "mute");   if (!sm) { sm = ab_kv_get(kv, n, "m"); }
        portENTER_CRITICAL(&s_ask_mux);
        if (sb) { int v = atoi(sb); s_ctl_box.bright = v < 0 ? 0 : v > 100 ? 100 : v; }
        if (sv) { int v = atoi(sv); s_ctl_box.vol = v < 0 ? 0 : v > 100 ? 100 : v; }
        if (sm) { s_ctl_box.muted = atoi(sm) ? 1 : 0; }
        s_ctl_box.valid = 1;
        s_ctl_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "ctlstate rx bright=%d vol=%d mute=%d", s_ctl_box.bright, s_ctl_box.vol, s_ctl_box.muted);
        return;
    }
    if (!strcmp(type, "net")) {   /* 0.6.5-a: Tailscale status summary from Mac (#83) */
        const char *ts = ab_kv_get(kv, n, "ts");
        const char *pr = ab_kv_get(kv, n, "peers");
        const char *tt = ab_kv_get(kv, n, "tot");
        portENTER_CRITICAL(&s_ask_mux);
        s_net_box.valid = 1;
        s_net_box.ts_on = (ts && !strcmp(ts, "on")) ? 1 : 0;
        s_net_box.peers = pr ? atoi(pr) : 0;
        s_net_box.tot = tt ? atoi(tt) : s_net_box.peers;
        copy_kv(s_net_box.host, sizeof s_net_box.host, kv, n, "host");
        copy_kv(s_net_box.ip, sizeof s_net_box.ip, kv, n, "ip");
        s_net_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "net rx ts=%d peers=%d/%d", s_net_box.ts_on, s_net_box.peers, s_net_box.tot);
        return;
    }
    if (!strcmp(type, "env")) {   /* 0.6.5-a: AI Environments status summary from Mac (#24) */
        const char *sm = ab_kv_get(kv, n, "mac");
        const char *sb = ab_kv_get(kv, n, "box");
        const char *sr = ab_kv_get(kv, n, "mar");
        const char *sc = ab_kv_get(kv, n, "cua");
        portENTER_CRITICAL(&s_ask_mux);
        s_env_box.valid = 1;
        s_env_box.mac_st = (sm && !strcmp(sm, "on")) ? 2 : (sm && !strcmp(sm, "st")) ? 1 : 0;
        s_env_box.box_st = (sb && !strcmp(sb, "on")) ? 2 : (sb && !strcmp(sb, "st")) ? 1 : 0;
        s_env_box.mar_st = (sr && !strcmp(sr, "on")) ? 2 : (sr && !strcmp(sr, "st")) ? 1 : 0;
        s_env_box.cua_st = (sc && !strcmp(sc, "on")) ? 2 : (sc && !strcmp(sc, "st")) ? 1 : 0;
        s_env_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "env rx mac=%d box=%d mar=%d cua=%d", s_env_box.mac_st, s_env_box.box_st, s_env_box.mar_st, s_env_box.cua_st);
        return;
    }
    if (!strcmp(type, "face")) {   /* 0.6.5-a: Context Layer face mood from Mac (#73) */
        portENTER_CRITICAL(&s_ask_mux);
        copy_kv(s_sync_box.face_mode, sizeof s_sync_box.face_mode, kv, n, "m");
        s_sync_box.mask |= AB_SYNC_FACE;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "face rx m=%s", s_sync_box.face_mode);
        return;
    }
    if (!strcmp(type, "cfg_set")) {   /* 0.6.5-a: Remote device settings from Mac */
        const char *sb = ab_kv_get(kv, n, "b"), *sv = ab_kv_get(kv, n, "v");
        const char *ss = ab_kv_get(kv, n, "sfx"), *sl = ab_kv_get(kv, n, "lang");
        const char *sg = ab_kv_get(kv, n, "gyro"), *sn = ab_kv_get(kv, n, "gnav"), *sa = ab_kv_get(kv, n, "aod");
        portENTER_CRITICAL(&s_ask_mux);
        s_sync_box.bright = sb ? atoi(sb) : -1;
        s_sync_box.vol = sv ? atoi(sv) : -1;
        s_sync_box.sfx = ss ? (atoi(ss) ? 1 : 0) : -1;
        s_sync_box.lang_en = sl ? (!strcmp(sl, "EN") ? 1 : 0) : -1;
        s_sync_box.gyro = sg ? (atoi(sg) ? 1 : 0) : -1;
        s_sync_box.gnav = sn ? (atoi(sn) ? 1 : 0) : -1;
        s_sync_box.aod = sa ? (atoi(sa) ? 1 : 0) : -1;
        s_sync_box.mask |= AB_SYNC_CFG;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "cfg_set rx b=%d v=%d", s_sync_box.bright, s_sync_box.vol);
        return;
    }
    if (!strcmp(type, "alarm_set")) {   /* 0.6.5-a: Remote local alarm (#71) */
        const char *hm = ab_kv_get(kv, n, "hm"), *on = ab_kv_get(kv, n, "on"), *days = ab_kv_get(kv, n, "days");
        int hh = -1, mm = -1, dm = 0;
        if (hm && strlen(hm) == 5 && hm[2] == ':') { hh = atoi(hm); mm = atoi(hm + 3); }
        if (days && days[0]) {
            if (strchr(days, 'D') || strchr(days, 'd')) dm |= (1 << 0);
            if (strchr(days, 'L') || strchr(days, 'l')) dm |= (1 << 1);
            if (strchr(days, 'M')) dm |= (1 << 2);
            if (strchr(days, 'X') || strchr(days, 'x')) dm |= (1 << 3);
            if (strchr(days, 'J') || strchr(days, 'j')) dm |= (1 << 4);
            if (strchr(days, 'V') || strchr(days, 'v')) dm |= (1 << 5);
            if (strchr(days, 'S') || strchr(days, 's')) dm |= (1 << 6);
        }
        portENTER_CRITICAL(&s_ask_mux);
        s_sync_box.al_hh = hh; s_sync_box.al_mm = mm;
        s_sync_box.al_on = on ? (atoi(on) ? 1 : 0) : 0;
        s_sync_box.al_days = dm;
        s_sync_box.mask |= AB_SYNC_ALARM;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "alarm_set rx %02d:%02d on=%d", hh, mm, s_sync_box.al_on);
        return;
    }
    if (!strcmp(type, "focus")) {   /* 0.6.5-a: Remote Focus timer (#66) */
        const char *sm = ab_kv_get(kv, n, "m"), *on = ab_kv_get(kv, n, "on");
        portENTER_CRITICAL(&s_ask_mux);
        s_sync_box.fc_min = sm ? atoi(sm) : 25;
        s_sync_box.fc_on = on ? (atoi(on) ? 1 : 0) : 0;
        s_sync_box.mask |= AB_SYNC_FOCUS;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "focus rx m=%d on=%d", s_sync_box.fc_min, s_sync_box.fc_on);
        return;
    }
    if (!strcmp(type, "term_c")) {   /* 0.6.6-a: Terminal clear + header (#84) */
        portENTER_CRITICAL(&s_ask_mux);
        memset(&s_term_box, 0, sizeof s_term_box);
        s_term_box.valid = 1;
        copy_kv(s_term_box.hdr, sizeof s_term_box.hdr, kv, n, "h");
        s_term_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "term_l")) {   /* 0.6.6-a: Terminal line i=0..13 t=... */
        const char *si = ab_kv_get(kv, n, "i");
        const int idx = si ? atoi(si) : -1;
        if (idx >= 0 && idx < 14) {
            portENTER_CRITICAL(&s_ask_mux);
            s_term_box.valid = 1;
            copy_kv(s_term_box.lines[idx], sizeof s_term_box.lines[idx], kv, n, "t");
            if (idx + 1 > s_term_box.n) { s_term_box.n = idx + 1; }
            s_term_dirty = 1;
            portEXIT_CRITICAL(&s_ask_mux);
        }
        return;
    }
    if (!strcmp(type, "read_h")) {   /* 0.6.6-a: Reader header p=1..n n=total t=title l=links (#33) */
        const char *sp = ab_kv_get(kv, n, "p"), *sn = ab_kv_get(kv, n, "n"), *sl = ab_kv_get(kv, n, "l");
        portENTER_CRITICAL(&s_ask_mux);
        s_read_box.valid = 1;
        s_read_box.page = sp ? atoi(sp) : 1;
        s_read_box.total = sn ? atoi(sn) : 1;
        if (s_read_box.total < 1) { s_read_box.total = 1; }
        s_read_box.nlinks = sl ? atoi(sl) : 0;
        if (s_read_box.nlinks > 3) { s_read_box.nlinks = 3; }
        copy_kv(s_read_box.title, sizeof s_read_box.title, kv, n, "t");
        s_read_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "read_b")) {   /* 0.6.6-a: Reader body text */
        portENTER_CRITICAL(&s_ask_mux);
        s_read_box.valid = 1;
        copy_kv(s_read_box.body, sizeof s_read_box.body, kv, n, "b");
        s_read_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "read_k")) {   /* 0.6.6-a: Reader clickable numbered link i=1..3 t=label */
        const char *si = ab_kv_get(kv, n, "i");
        const int idx = si ? atoi(si) - 1 : -1;
        if (idx >= 0 && idx < 3) {
            portENTER_CRITICAL(&s_ask_mux);
            copy_kv(s_read_box.links[idx], sizeof s_read_box.links[idx], kv, n, "t");
            if (idx + 1 > s_read_box.nlinks) { s_read_box.nlinks = idx + 1; }
            s_read_dirty = 1;
            portEXIT_CRITICAL(&s_ask_mux);
        }
        return;
    }
    if (!strcmp(type, "chat_m")) {   /* 0.6.7-a / 0.7.1: Chat/Beeper thread + Read Mode f=from m=msg d=draft st=sent|idle ro=1|0 i=idx n=tot */
        const char *st = ab_kv_get(kv, n, "st"), *ro = ab_kv_get(kv, n, "ro"), *si = ab_kv_get(kv, n, "i"), *sn = ab_kv_get(kv, n, "n");
        portENTER_CRITICAL(&s_ask_mux);
        s_chat_box.valid = 1;
        s_chat_box.sent = (st && !strcmp(st, "sent")) ? 1 : 0;
        s_chat_box.read_only = ro ? (atoi(ro) ? 1 : 0) : 1;
        s_chat_box.idx = si ? atoi(si) : 0;
        s_chat_box.tot = sn ? atoi(sn) : 0;
        copy_kv(s_chat_box.from, sizeof s_chat_box.from, kv, n, "f");
        copy_kv(s_chat_box.msg, sizeof s_chat_box.msg, kv, n, "m");
        copy_kv(s_chat_box.draft, sizeof s_chat_box.draft, kv, n, "d");
        s_chat_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "home_e")) {   /* 0.6.7-a / 0.7.3: Casa entity i=0..2 n=name on=0|1 s=0|1 cnt=0..3 */
        const char *si = ab_kv_get(kv, n, "i"), *son = ab_kv_get(kv, n, "on"), *ss = ab_kv_get(kv, n, "s"), *scnt = ab_kv_get(kv, n, "cnt");
        const int idx = si ? atoi(si) : -1;
        portENTER_CRITICAL(&s_ask_mux);
        s_home_box.valid = 1;
        if (scnt && atoi(scnt) == 0) {
            s_home_box.n = 0;
        } else if (idx >= 0 && idx < 3) {
            copy_kv(s_home_box.name[idx], sizeof s_home_box.name[idx], kv, n, "n");
            s_home_box.on[idx] = son ? (atoi(son) ? 1 : 0) : 0;
            s_home_box.sens[idx] = ss ? (atoi(ss) ? 1 : 0) : 0;
            if (scnt) { s_home_box.n = atoi(scnt); if (s_home_box.n > 3) s_home_box.n = 3; }
            else if (idx + 1 > s_home_box.n) { s_home_box.n = idx + 1; }
        }
        s_home_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "usage_tot")) {   /* 0.6.8-a: Live usage total p=0..100 tok=.. cost=.. act=.. */
        const char *sp = ab_kv_get(kv, n, "p"), *sa = ab_kv_get(kv, n, "act");
        portENTER_CRITICAL(&s_ask_mux);
        s_uso_box.valid = 1;
        s_uso_box.tot_pct = sp ? atoi(sp) : 0;
        if (s_uso_box.tot_pct < 0) s_uso_box.tot_pct = 0;
        if (s_uso_box.tot_pct > 100) s_uso_box.tot_pct = 100;
        s_uso_box.active_n = sa ? atoi(sa) : 0;
        copy_kv(s_uso_box.tot_tok, sizeof s_uso_box.tot_tok, kv, n, "tok");
        copy_kv(s_uso_box.tot_cost, sizeof s_uso_box.tot_cost, kv, n, "cost");
        s_uso_dirty = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        return;
    }
    if (!strcmp(type, "usage_a")) {   /* 0.6.8-a: Per-agent live usage i=0..7 p=.. tok=.. cost=.. sh=.. st=0|1|2 */
        const char *si = ab_kv_get(kv, n, "i"), *sp = ab_kv_get(kv, n, "p"), *sh = ab_kv_get(kv, n, "sh"), *st = ab_kv_get(kv, n, "st");
        const int idx = si ? atoi(si) : -1;
        if (idx >= 0 && idx < 8) {
            portENTER_CRITICAL(&s_ask_mux);
            s_uso_box.valid = 1;
            int pv = sp ? atoi(sp) : 0;
            if (pv < 0) pv = 0;
            if (pv > 100) pv = 100;
            s_uso_box.a_pct[idx] = pv;
            s_uso_box.a_share[idx] = sh ? atoi(sh) : 0;
            s_uso_box.a_st[idx] = st ? atoi(st) : 0;
            copy_kv(s_uso_box.a_tok[idx], sizeof s_uso_box.a_tok[idx], kv, n, "tok");
            copy_kv(s_uso_box.a_cost[idx], sizeof s_uso_box.a_cost[idx], kv, n, "cost");
            s_uso_dirty = 1;
            portEXIT_CRITICAL(&s_ask_mux);
        }
        return;
    }
    if (!strcmp(type, "ag_mask")) {   /* 0.7.2: Active agents bitmask m=<4hex> */
        const char *m = ab_kv_get(kv, n, "m");
        if (m && m[0]) {
            s_agent_mask = (uint16_t)strtoul(m, NULL, 16);
        }
        return;
    }
    if (!strcmp(type, "voice_gw")) {   /* 0.8.2: Mac LAN Voice Gateway url=ws://<ip>:7434 */
        if (s_pb) {
            portENTER_CRITICAL(&s_ask_mux);
            copy_kv(s_pb->voice_gw_url, sizeof s_pb->voice_gw_url, kv, n, "url");
            s_voice_dirty = 1;
            portEXIT_CRITICAL(&s_ask_mux);
        }
        return;
    }
    if (!strcmp(type, "voice_ag")) {   /* 0.8.2: Active voice agent id=<fw_id> n=<display> */
        if (s_pb) {
            portENTER_CRITICAL(&s_ask_mux);
            copy_kv(s_pb->voice_ag_id, sizeof s_pb->voice_ag_id, kv, n, "id");
            copy_kv(s_pb->voice_ag_name, sizeof s_pb->voice_ag_name, kv, n, "n");
            s_voice_dirty = 1;
            portEXIT_CRITICAL(&s_ask_mux);
        }
        return;
    }
    if (!strcmp(type, "rc")) {   /* Control from the Mac: k = up..play_pause, power, optional t = target id */
        static const char *const kKeys[] = {"up", "down", "left", "right", "ok", "back", "home", "menu", "vol_up", "vol_down", "mute", "play_pause", "power"};
        const char *k = ab_kv_get(kv, n, "k");
        const char *t = ab_kv_get(kv, n, "t");
        for (int i = 0; k && i < (int)(sizeof kKeys / sizeof kKeys[0]); i++) {
            if (!strcmp(k, kKeys[i])) {
                const ab_remote_ops_t *ro = ab_remote_ops();
                if (ro && t && ro->select_target) { ro->select_target(t); }
                int sent = (ro && ro->gesture && ro->state && ro->state() == AB_RMT_CONNECTED) ? (ro->gesture(-1, i + 1) == 0) : 0;
                ESP_LOGI(TAG, "rc %s -> %s", k, sent ? "target" : "no target link");
                break;
            }
        }
    }
}
static void on_rx(const char *line)
{
    log_type("rx", line, !strncmp(line, "@pair1", 6) ? (s_mode ? "(pairing screen open: accepted)" : "(REFUSED: pairing screen is not open)") : NULL);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_rx_line(&s_l, line);
    xSemaphoreGive(s_mx);
}
static void on_conn(bool up)
{
    if (up) { return; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_disconnected(&s_l);
    xSemaphoreGive(s_mx);
    const int was = s_ev;
    if (was == AB_HUB_SESSION) { s_ev = AB_HUB_OFF; }
    else if (was != AB_HUB_PAIRED) { s_ev = s_mode ? AB_HUB_DROPPED : AB_HUB_OFF; }   /* pairing screen open and no result yet: say the Mac left */
    ESP_LOGI(TAG, "hub link: Mac disconnected (state was %d, now %d)", was, (int)s_ev);
}

static void op_pair_mode(int on)
{
    on = on ? 1 : 0;
    if (on == s_mode) { return; }
    s_mode = on;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    ab_link_dev_allow_pairing(&s_l, on);
    xSemaphoreGive(s_mx);
    if (on) {
        s_ev = AB_HUB_OFF;
        if (!ab_escuchar_ble_is_enabled()) { ab_escuchar_ble_set_enabled(true); s_we_enabled = 1; }
        const bool ok = ab_escuchar_ble_start();
        ESP_LOGI(TAG, "pairing screen open, BLE %s", ok ? "advertising" : "unavailable");
    } else {
        ab_esc_ble_status_t st; ab_escuchar_ble_status(&st);
        if (!ab_link_session_up(&s_l) && !st.audio_subscribed) { ab_escuchar_ble_stop(); }
        if (s_we_enabled) { ab_escuchar_ble_set_enabled(false); s_we_enabled = 0; }
        ESP_LOGI(TAG, "pairing screen closed");
    }
}
static int op_dial(int a, int b, int c)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int ok = ab_link_dev_dial(&s_l, a, b, c);
    xSemaphoreGive(s_mx);
    ESP_LOGI(TAG, "dial: %s", ok ? "numbers match, key saved" : "numbers do NOT match (or no pairing in progress)");
    if (!ok) { s_ev = AB_HUB_FAILED; }
    return ok;
}
static int op_state(void)
{
    const int ev = s_ev;
    if (ev == AB_HUB_SAS || ev == AB_HUB_PAIRED || ev == AB_HUB_FAILED || ev == AB_HUB_SESSION) { return ev; }
    ab_esc_ble_status_t st; ab_escuchar_ble_status(&st);
    if (ev == AB_HUB_DROPPED && !st.connected) { return ev; }   /* sticky until the Mac connects again */
    if (st.passkey_active) { return AB_HUB_PIN; }
    if (st.connected && st.encrypted) { return AB_HUB_LINKED; }
    if (st.advertising || st.connected) { return AB_HUB_WAIT; }
    return AB_HUB_OFF;
}
static uint32_t op_pin(void) { ab_esc_ble_status_t st; ab_escuchar_ble_status(&st); return st.passkey_active ? st.passkey : 0; }
static int op_paired(void) { return s_l.paired; }
static int op_ask_poll(ab_hub_ask_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int f = s_ask_flag;
    if (f && out) { *out = s_ask_box; }
    s_ask_flag = AB_HUB_ASK_NONE;
    portEXIT_CRITICAL(&s_ask_mux);
    return f;
}
static void op_answer(const char *id, int ok)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_send(&s_l, "answer", "id", id, "ok", ok ? "1" : "0", NULL);
    xSemaphoreGive(s_mx);
    ESP_LOGI(TAG, "answer %s %s", ok ? "allow" : "deny", r == 0 ? "sent" : "NOT sent (no session)");
}
static int op_ctl_send(const char *kind, int val)
{
    if (!kind || !kind[0]) { return 0; }
    if (!strcmp(kind, "mute")) { val = val ? 1 : 0; }
    else { val = val < 0 ? 0 : val > 100 ? 100 : val; }
    char vs[8]; snprintf(vs, sizeof vs, "%d", val);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "ctl", "k", kind, "v", vs, NULL) : -1;
    xSemaphoreGive(s_mx);
    if (r == 0) {
        portENTER_CRITICAL(&s_ask_mux);
        if (!strcmp(kind, "bright")) { s_ctl_box.bright = val; }
        else if (!strcmp(kind, "vol")) { s_ctl_box.vol = val; }
        else if (!strcmp(kind, "mute")) { s_ctl_box.muted = val; }
        s_ctl_box.valid = 1;
        portEXIT_CRITICAL(&s_ask_mux);
        ESP_LOGI(TAG, "ctl tx %s=%d ok", kind, val);
        return 1;
    }
    ESP_LOGI(TAG, "ctl tx %s=%d skipped (no session)", kind, val);
    return 0;
}
static int op_ctl_poll(ab_hub_ctl_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int d = s_ctl_dirty;
    if (out) { *out = s_ctl_box; }
    s_ctl_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return d;
}
/* 0.6.4-a: Trackpad (@ms) & Air Pointer (@tilt) packets -> Mac PointerDriver (#27). */
static int op_ptr_send(int air, int dx, int dy, int click, int scroll)
{
    if (!dx && !dy && !click && !scroll) { return 0; }
    char sdx[8], sdy[8], sc[4], ssc[8];
    snprintf(sdx, sizeof sdx, "%d", dx);
    snprintf(sdy, sizeof sdy, "%d", dy);
    snprintf(sc, sizeof sc, "%d", click);
    snprintf(ssc, sizeof ssc, "%d", scroll);
    const char *ty = air ? "tilt" : "ms";
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int r = -1;
    if (ab_link_session_up(&s_l)) {
        if (click) {
            r = ab_link_send(&s_l, ty, "c", sc, NULL);
        } else if (scroll) {
            r = ab_link_send(&s_l, ty, "sc", ssc, NULL);
        } else {
            r = ab_link_send(&s_l, ty, "dx", sdx, "dy", sdy, NULL);
        }
    }
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
/* 0.6.4-b: Presentation slide control (@pres a=next|prev|black|esc) -> Mac. */
static int op_pres_send(const char *action)
{
    if (!action || !action[0]) { return 0; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "pres", "a", action, NULL) : -1;
    xSemaphoreGive(s_mx);
    if (r == 0) { ESP_LOGI(TAG, "pres tx a=%s", action); }
    return r == 0 ? 1 : 0;
}
/* 0.6.4-b: Tactile red laser pointer overlay (@laser on=1|0 dx=.. dy=..) -> Mac. */
static int op_laser_send(int on, int dx, int dy)
{
    char sdx[8], sdy[8];
    snprintf(sdx, sizeof sdx, "%d", dx);
    snprintf(sdy, sizeof sdy, "%d", dy);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int r = -1;
    if (ab_link_session_up(&s_l)) {
        if (on) { r = ab_link_send(&s_l, "laser", "on", "1", "dx", sdx, "dy", sdy, NULL); }
        else { r = ab_link_send(&s_l, "laser", "on", "0", NULL); }
    }
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
/* 0.6.5-a: Tailscale (@net), AI Envs (@env), and Config/Alarm/Focus sync ops. */
static int op_net_poll(ab_hub_net_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int d = s_net_dirty;
    if (out) { *out = s_net_box; }
    s_net_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return d;
}
static int op_net_req(void)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "net_req", "q", "1", NULL) : -1;
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_env_poll(ab_hub_env_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int d = s_env_dirty;
    if (out) { *out = s_env_box; }
    s_env_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return d;
}
static int op_env_sel_send(const char *id)
{
    if (!id || !id[0]) { return 0; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "env_sel", "id", id, NULL) : -1;
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_sync_poll(ab_hub_sync_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const uint32_t m = s_sync_box.mask;
    if (m && out) { *out = s_sync_box; }
    s_sync_box.mask = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return m != 0 ? 1 : 0;
}
static void op_cfg_report(int b, int v, int sfx, int lang_en, int gyro, int gnav, int aod, int su_kb, int st_kb)
{
    char sb[8], sv[8], ssu[12], sst[12];
    snprintf(sb, sizeof sb, "%d", b);
    snprintf(sv, sizeof sv, "%d", v);
    snprintf(ssu, sizeof ssu, "%d", su_kb);
    snprintf(sst, sizeof sst, "%d", st_kb);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (ab_link_session_up(&s_l)) {
        ab_link_send(&s_l, "cfg_state", "b", sb, "v", sv, "sfx", sfx ? "1" : "0",
                     "lang", lang_en ? "EN" : "ES", "gyro", gyro ? "1" : "0",
                     "gnav", gnav ? "1" : "0", "aod", aod ? "1" : "0",
                     "su", ssu, "st", sst, NULL);
    }
    xSemaphoreGive(s_mx);
}
static void op_alarm_report(int hh, int mm, int on, int days_mask)
{
    char hm[8], ds[16];
    snprintf(hm, sizeof hm, "%02d:%02d", hh % 24, mm % 60);
    size_t n = 0;
    static const char kD[7] = {'D', 'L', 'M', 'X', 'J', 'V', 'S'};
    for (int i = 1; i <= 7; i++) {
        const int bit = i % 7;
        if (days_mask & (1 << bit)) {
            if (n && n < sizeof ds - 2) { ds[n++] = ','; }
            if (n < sizeof ds - 1) { ds[n++] = kD[bit]; }
        }
    }
    ds[n] = 0;
    if (!ds[0]) { snprintf(ds, sizeof ds, "L,M,X,J,V"); }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (ab_link_session_up(&s_l)) {
        ab_link_send(&s_l, "alarm_state", "hm", hm, "on", on ? "1" : "0", "days", ds, NULL);
    }
    xSemaphoreGive(s_mx);
}
static void op_focus_report(int mins, int active)
{
    char sm[8]; snprintf(sm, sizeof sm, "%d", mins);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (ab_link_session_up(&s_l)) {
        ab_link_send(&s_l, "focus", "m", sm, "on", active ? "1" : "0", NULL);
    }
    xSemaphoreGive(s_mx);
}
/* 0.6.6-a: Terminal 32x16 & Reader/Browser ops. */
static int op_term_poll(ab_hub_term_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int d = s_term_dirty;
    if (out) { *out = s_term_box; }
    s_term_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return d;
}
static int op_term_cmd(const char *id)
{
    if (!id || !id[0]) { return 0; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "tcmd", "id", id, NULL) : -1;
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_read_poll(ab_hub_read_t *out)
{
    portENTER_CRITICAL(&s_ask_mux);
    const int d = s_read_dirty;
    if (out) { *out = s_read_box; }
    s_read_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return d;
}
static int op_read_req(const char *u)
{
    if (!u || !u[0]) { return 0; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "rreq", "u", u, NULL) : -1;
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_read_nav(int page_0, int link_1)
{
    char num[16];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int r = -1;
    if (ab_link_session_up(&s_l)) {
        if (link_1 >= 1) {
            snprintf(num, sizeof num, "%d", link_1);
            r = ab_link_send(&s_l, "rlink", "n", num, NULL);
        } else if (page_0 >= 0) {
            snprintf(num, sizeof num, "%d", page_0);
            r = ab_link_send(&s_l, "rpage", "p", num, NULL);
        }
    }
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_chat_poll(ab_hub_chat_t *out)
{
    int dirty = 0;
    portENTER_CRITICAL(&s_ask_mux);
    if (out) { *out = s_chat_box; }
    dirty = s_chat_dirty; s_chat_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return dirty;
}
static int op_chat_act(int send, const char *draft)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int r = -1;
    if (ab_link_session_up(&s_l)) {
        if (send == 1) { r = ab_link_send(&s_l, "csend", "d", draft ? draft : "", NULL); }
        else if (send == 2 || send == -2) { r = ab_link_send(&s_l, "cnav", "d", send > 0 ? "1" : "-1", NULL); }
        else { r = ab_link_send(&s_l, "creq", "q", "1", NULL); }
    }
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_home_poll(ab_hub_home_t *out)
{
    int dirty = 0;
    portENTER_CRITICAL(&s_ask_mux);
    if (out) { *out = s_home_box; }
    dirty = s_home_dirty; s_home_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return dirty;
}
static int op_home_act(int req, int idx, int ok)
{
    char num[16];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int r = -1;
    if (ab_link_session_up(&s_l)) {
        if (req) {
            r = ab_link_send(&s_l, "hreq", "q", "1", NULL);
        } else if (idx >= 0 && idx < 3) {
            snprintf(num, sizeof num, "%d", idx);
            r = ab_link_send(&s_l, "hact", "i", num, "ok", ok ? "1" : "0", NULL);
        }
    }
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_uso_poll(ab_hub_uso_t *out)
{
    int dirty = 0;
    portENTER_CRITICAL(&s_ask_mux);
    if (out) { *out = s_uso_box; }
    dirty = s_uso_dirty; s_uso_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return dirty;
}
static int op_uso_req(void)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int r = ab_link_session_up(&s_l) ? ab_link_send(&s_l, "uso_req", "q", "1", NULL) : -1;
    xSemaphoreGive(s_mx);
    return r == 0 ? 1 : 0;
}
static int op_qr_payload(char *out, int cap)
{
    if (!out || cap < 120) { return 0; }
    static const char kHex[] = "0123456789abcdef";
    uint8_t pk[32], nonce[16];
    esp_fill_random(pk, sizeof pk);
    esp_fill_random(nonce, sizeof nonce);
    char pk_hex[65], n_hex[33];
    for (int i = 0; i < 32; i++) { pk_hex[2 * i] = kHex[pk[i] >> 4]; pk_hex[2 * i + 1] = kHex[pk[i] & 15]; }
    pk_hex[64] = 0;
    for (int i = 0; i < 16; i++) { n_hex[2 * i] = kHex[nonce[i] >> 4]; n_hex[2 * i + 1] = kHex[nonce[i] & 15]; }
    n_hex[32] = 0;
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const int n = snprintf(out, (size_t)cap, "AB1:%s:%s:%s", s_l.my_id[0] ? s_l.my_id : "ab000000000000", pk_hex, n_hex);
    xSemaphoreGive(s_mx);
    return (n > 0 && n < cap) ? n : 0;
}
static uint16_t op_agent_mask(void) { return s_agent_mask; }
static int op_voice_poll(char *url_out, int url_cap, char *ag_id, int id_cap, char *ag_name, int nm_cap)
{
    if (!s_voice_dirty || !s_pb) { return 0; }
    portENTER_CRITICAL(&s_ask_mux);
    if (url_out && url_cap > 0) { snprintf(url_out, (size_t)url_cap, "%s", s_pb->voice_gw_url); }
    if (ag_id && id_cap > 0) { snprintf(ag_id, (size_t)id_cap, "%s", s_pb->voice_ag_id); }
    if (ag_name && nm_cap > 0) { snprintf(ag_name, (size_t)nm_cap, "%s", s_pb->voice_ag_name); }
    s_voice_dirty = 0;
    portEXIT_CRITICAL(&s_ask_mux);
    return 1;
}
static void send_state(void)
{
    int p = -1; bool chg = false;
    if (!ab_sys_battery(&p, &chg)) { p = -1; }
    char ps[8]; snprintf(ps, sizeof ps, "%d", p);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (ab_link_session_up(&s_l)) { ab_link_send(&s_l, "bat", "p", ps, "chg", chg ? "1" : "0", NULL); }
    xSemaphoreGive(s_mx);
}
/* 0.6.2-a / 0.6.4-a: keeps paired hub reachable, reports battery every 60 s, and watches IMU flip-to-mute (@flip). */
static void hub_task(void *arg)
{
    (void)arg;
    int ticks = 0; /* 200 ms ticks */
    float up_sign = 0.0f;
    int flip_down = 0, down_cnt = 0, up_cnt = 0;
    vTaskDelay(pdMS_TO_TICKS(6000));   /* let the UI and Wi-Fi settle after boot */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(200)); ticks++;
        /* Flip-to-mute detector: skips I2C polling while screen is dark/off to extend battery life (0.7.0). */
        if (!ab_energy_is_sleeping() && ab_imu_ok() && ab_link_session_up(&s_l)) {
            float ax = 0, ay = 0, az = 0;
            if (ab_imu_read(&ax, &ay, &az, NULL, NULL, NULL)) {
                const float xy = sqrtf(ax * ax + ay * ay);
                if (up_sign == 0.0f && fabsf(az) > 0.80f && xy < 0.35f) {
                    up_sign = (az >= 0.0f) ? 1.0f : -1.0f;
                } else if (up_sign != 0.0f) {
                    const float z = az * up_sign;
                    if (!flip_down && z < -0.78f && xy < 0.45f) {
                        if (++down_cnt >= 3) {
                            flip_down = 1; down_cnt = 0; up_cnt = 0;
                            xSemaphoreTake(s_mx, portMAX_DELAY);
                            if (ab_link_session_up(&s_l)) { ab_link_send(&s_l, "flip", "down", "1", NULL); }
                            xSemaphoreGive(s_mx);
                            ESP_LOGI(TAG, "flip: face-down -> mute sent");
                        }
                    } else if (flip_down && z > 0.50f) {
                        if (++up_cnt >= 2) {
                            flip_down = 0; up_cnt = 0; down_cnt = 0;
                            xSemaphoreTake(s_mx, portMAX_DELAY);
                            if (ab_link_session_up(&s_l)) { ab_link_send(&s_l, "flip", "down", "0", NULL); }
                            xSemaphoreGive(s_mx);
                            ESP_LOGI(TAG, "flip: face-up -> unmute sent");
                        }
                    } else {
                        down_cnt = 0; up_cnt = 0;
                    }
                }
            }
        } else {
            flip_down = 0; down_cnt = 0; up_cnt = 0;
        }
        if ((ticks % 5) != 0) { continue; } /* 1 Hz housekeeping below */
        const int sec = ticks / 5;
        if (s_need_state || (sec % 60) == 0) { s_need_state = 0; send_state(); }
        if ((sec % 5) != 0 || !s_l.paired || s_mode) { continue; }
        ab_esc_ble_status_t st; ab_escuchar_ble_status(&st);
        if (st.connected || st.advertising || !ab_escuchar_ble_is_enabled()) { continue; }
        const ab_remote_ops_t *ro = ab_remote_ops();
        const ab_rmt_state_t rs = (ro && ro->state) ? ro->state() : AB_RMT_OFF;
        if (rs == AB_RMT_ADV || rs == AB_RMT_CONNECTED) { continue; }   /* Mando in use */
        ESP_LOGI(TAG, "paired Mac not connected: advertising so it can reconnect");
        ab_escuchar_ble_start();
    }
}

void ab_hub_register(void)
{
    static const ab_hub_ops_t kOps = {
        op_pair_mode, op_dial, op_state, op_pin, op_paired,
        op_ask_poll, op_answer, op_ctl_send, op_ctl_poll, op_ptr_send,
        op_pres_send, op_laser_send,
        op_net_poll, op_net_req, op_env_poll, op_env_sel_send,
        op_sync_poll, op_cfg_report, op_alarm_report, op_focus_report,
        op_term_poll, op_term_cmd, op_read_poll, op_read_req, op_read_nav,
        op_chat_poll, op_chat_act, op_home_poll, op_home_act,
        op_uso_poll, op_uso_req, op_qr_payload, op_agent_mask, op_voice_poll
    };
    s_mx = xSemaphoreCreateMutex();
    s_pb = (hub_ps_boxes_t *)heap_caps_calloc(1, sizeof(hub_ps_boxes_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t mac[6] = {0}; esp_read_mac(mac, ESP_MAC_BT);
    char id[17]; snprintf(id, sizeof id, "ab%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    const ab_link_cb_t cb = { cb_send, cb_rand, cb_save, cb_event, cb_msg, NULL };
    ab_link_init(&s_l, AB_ROLE_DEV, id, "AI Buddy", "0.8.2", &cb);
    hub_store_t st; size_t n = sizeof st; nvs_handle_t h;
    if (nvs_open("ab_hub", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, "pair", &st, &n) == ESP_OK && n == sizeof st && st.paired) {
            s_l.paired = 1;
            memcpy(s_l.peer_id, st.peer_id, sizeof s_l.peer_id); s_l.peer_id[16] = 0;
            memcpy(s_l.peer_name, st.peer_name, sizeof s_l.peer_name); s_l.peer_name[24] = 0;
            memcpy(s_l.key, st.key, sizeof s_l.key);
        }
        nvs_close(h);
    }
    memset(&st, 0, sizeof st);
    ab_escuchar_ble_set_hub(on_rx, on_conn);
    ab_hub_set_ops(&kOps);
    /* 0.6.2-a heap floor: hub_task never accesses NVS/flash directly (BLE init goes through ab_flash), so its stack lives in PSRAM. */
    xTaskCreatePinnedToCoreWithCaps(hub_task, "ab_hub", 4096, NULL, 3, NULL, 0, MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "hub link v%d ready (%s)", AB_LINK_VERSION, s_l.paired ? "paired" : "not paired");
}
