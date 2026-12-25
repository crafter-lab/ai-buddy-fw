#include <stdio.h>
/* The Phase C roster scanner remains intentionally tolerant. DM routing uses
 * the strict codec and the static pet map, never a truncated feed field. */
#include "ab_patio_feed.h"
#include <string.h>
#include <ctype.h>

#if defined(ESP_PLATFORM) && defined(AB_PATIO_FEED)
#include "ab_sys_c.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "ab_patio_dm.h"
#include "ab_patio_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "ab_escuchar_abec.h"   /* ab_zeroize */
#include "ab_audio_cap.h"
static const char *TAG = "AbPatio";
static const char *kNvsToken = "patio_tok";
static const char *kNvsOn = "patio_on";
static SemaphoreHandle_t s_mx;
static TaskHandle_t s_task;
static uint32_t s_gen;
static char s_token[65];
static char s_last_agent[AB_PATIO_ID_MAX];
static char s_last_body[AB_PATIO_DM_BODY_TX];
static SemaphoreHandle_t s_v_mx;
static ab_patio_voice_status_t s_v_st;
static volatile int s_v_stop;
static volatile int s_v_cancel;
static volatile int s_v_rec_running;
static uint8_t *s_v_up_buf;
static size_t s_v_up_len;
static char s_v_up_agent[AB_PATIO_ID_MAX];
typedef struct { uint8_t *buf; char agent[AB_PATIO_ID_MAX]; } patio_vrec_arg_t;
static patio_vrec_arg_t s_v_arg;
#endif

/* ------------------------------------------------------------------ scanner */
typedef struct { const char *p, *end; unsigned depth; } scan_t;

static void skip_ws(scan_t *s)
{
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r')) { s->p++; }
}
static bool eat(scan_t *s, char c)
{
    skip_ws(s);
    if (s->p < s->end && *s->p == c) { s->p++; return true; }
    return false;
}
/* Copy a JSON string (already at the opening quote) into out[cap], decoding the simple escapes
 * (\" \\ \/ \n \t \r \b \f); \uXXXX and control bytes become '?'. Truncates safely. False when
 * the string is unterminated (truncated input). */
static bool scan_string(scan_t *s, char *out, size_t cap)
{
    if (cap) { out[0] = 0; }
    skip_ws(s);
    if (s->p >= s->end || *s->p != '"') { return false; }
    s->p++;
    size_t n = 0;
    for (;;) {
        if (s->p >= s->end) { return false; }
        char c = *s->p++;
        if (c == '"') { break; }
        if ((unsigned char)c < 32) { return false; }
        if (c == '\\') {
            if (s->p >= s->end) { return false; }
            char e = *s->p++;
            if (e == 'u') {
                for (int i = 0; i < 4; i++) {
                    if (s->p >= s->end || !isxdigit((unsigned char)*s->p)) { return false; }
                    s->p++;
                }
                c = '?';
            } else if (e == 'n') { c = '\n'; }
            else if (e == 't') { c = '\t'; }
            else if (e == 'r') { c = '\r'; }
            else if (e == 'b') { c = '\b'; }
            else if (e == 'f') { c = '\f'; }
            else if (e == '"' || e == '/' || e == '\\') { c = e; }
            else { return false; }   /* \" \\ \/ and anything else: keep the escaped char */
        }
        if (cap && n + 1 < cap) { out[n++] = c; }
    }
    if (cap) { out[n] = 0; }
    return true;
}
/* Skip any JSON value (structure, string, number, literal), bounded by the input length. */
static bool skip_value(scan_t *s);
static bool skip_container(scan_t *s, char open, char close)
{
    /* *s->p is the opening bracket */
    s->p++;
    if (eat(s, close)) { return true; }
    for (;;) {
        if (open == '{') {
            char key[4];
            if (!scan_string(s, key, sizeof key)) { return false; }
            if (!eat(s, ':')) { return false; }
        }
        if (!skip_value(s)) { return false; }
        if (eat(s, ',')) { continue; }
        return eat(s, close);
    }
}
static bool skip_value(scan_t *s)
{
    skip_ws(s);
    if (s->p >= s->end) { return false; }
    char c = *s->p;
    if (c == '{' || c == '[') {
        if (s->depth >= 8) { return false; }
        s->depth++;
        bool ok = skip_container(s, c, c == '{' ? '}' : ']');
        s->depth--;
        return ok;
    }
    if (c == '"') { char tmp[4]; return scan_string(s, tmp, sizeof tmp); }
    if (c == '-' || (c >= '0' && c <= '9')) {
        if (c == '-') { s->p++; }
        if (s->p == s->end || !isdigit((unsigned char)*s->p)) { return false; }
        if (*s->p++ != '0') {
            while (s->p < s->end && isdigit((unsigned char)*s->p)) { s->p++; }
        }
        if (s->p < s->end && *s->p == '.') {
            s->p++;
            if (s->p == s->end || !isdigit((unsigned char)*s->p)) { return false; }
            while (s->p < s->end && isdigit((unsigned char)*s->p)) { s->p++; }
        }
        if (s->p < s->end && (*s->p == 'e' || *s->p == 'E')) {
            s->p++;
            if (s->p < s->end && (*s->p == '+' || *s->p == '-')) { s->p++; }
            if (s->p == s->end || !isdigit((unsigned char)*s->p)) { return false; }
            while (s->p < s->end && isdigit((unsigned char)*s->p)) { s->p++; }
        }
        return true;
    }
    /* true / false / null */
    const char *lit = c == 't' ? "true" : c == 'f' ? "false" : c == 'n' ? "null" : NULL;
    if (!lit) { return false; }
    size_t n = strlen(lit);
    if ((size_t)(s->end - s->p) < n || memcmp(s->p, lit, n) != 0) { return false; }
    s->p += n;
    return true;
}
/* Integer at the cursor (clamped to int range); false when not a number. */
static bool scan_int(scan_t *s, int *out)
{
    skip_ws(s);
    const char *p = s->p;
    bool neg = false;
    if (p < s->end && *p == '-') { neg = true; p++; }
    if (p >= s->end || *p < '0' || *p > '9') { return false; }
    long v = 0;
    while (p < s->end && *p >= '0' && *p <= '9') {
        if (v < 100000000L) { v = v * 10 + (*p - '0'); }
        p++;
    }
    /* a fractional part (never expected here) is consumed but ignored */
    if (p < s->end && *p == '.') { p++; while (p < s->end && *p >= '0' && *p <= '9') { p++; } }
    if (p < s->end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < s->end && (*p == '+' || *p == '-')) { p++; }
        while (p < s->end && *p >= '0' && *p <= '9') { p++; }
    }
    s->p = p;
    *out = neg ? -(int)v : (int)v;
    return true;
}

/* ------------------------------------------------------------------ objects */
static void agent_field(scan_t *s, ab_patio_agent_t *a)
{
    char key[32];
    if (!scan_string(s, key, sizeof key) || !eat(s, ':')) { return; }
    if (!strcmp(key, "fw_id")) { skip_ws(s); if (!(s->p < s->end && *s->p == '"')) { skip_value(s); } else { scan_string(s, a->fw_id, sizeof a->fw_id); } }
    else if (!strcmp(key, "id")) { skip_ws(s); if (!(s->p < s->end && *s->p == '"')) { skip_value(s); } else { scan_string(s, a->id, sizeof a->id); } }
    else if (!strcmp(key, "status")) {
        char st[16];
        if (scan_string(s, st, sizeof st)) {
            a->status = !strcmp(st, "busy") ? AB_PATIO_ST_BUSY : !strcmp(st, "wait") ? AB_PATIO_ST_WAIT
                        : !strcmp(st, "idle") ? AB_PATIO_ST_IDLE : AB_PATIO_ST_UNKNOWN;
        }
    } else if (!strcmp(key, "last_post_at")) {
        skip_ws(s);
        if (s->p < s->end && *s->p == 'n') {   /* null */
            if (!skip_value(s)) { return; }
            a->has_last_post = false; a->last_post_at[0] = 0;
        } else if (scan_string(s, a->last_post_at, sizeof a->last_post_at)) {
            a->has_last_post = a->last_post_at[0] != 0;
        }
    } else if (!strcmp(key, "unread_dms_owner")) {
        int v;
        if (scan_int(s, &v)) { a->unread_dms_owner = v < 0 ? 0 : v; }
        else { skip_value(s); }
    } else if (!strcmp(key, "stats")) {
        if (eat(s, '[')) {
            int vals[4] = {0, 0, 0, 0};
            int got = 0;
            while (got < 4) {
                int v = 0;
                if (!scan_int(s, &v)) { break; }
                if (v < 0) { v = 0; }
                if (v > 100) { v = 100; }
                vals[got++] = v;
                if (!eat(s, ',')) { break; }
            }
            while (s->p < s->end && !eat(s, ']')) { if (!skip_value(s)) { break; } eat(s, ','); }
            if (got == 4) {
                a->has_stats = true;
                a->stat_food = (uint8_t)vals[0];
                a->stat_mood = (uint8_t)vals[1];
                a->stat_energy = (uint8_t)vals[2];
                a->stat_order = (uint8_t)vals[3];
            }
        } else { skip_value(s); }
    } else if (!strcmp(key, "usage_pct")) {
        int v;
        if (scan_int(s, &v)) {
            if (v < 0) { v = 0; }
            if (v > 100) { v = 100; }
            a->usage_pct = (uint8_t)v;
            a->has_usage = true;
        } else { skip_value(s); }
    } else if (!strcmp(key, "tok")) {
        skip_ws(s);
        if (s->p < s->end && *s->p == '"') { if (scan_string(s, a->tokens_label, sizeof a->tokens_label)) { a->has_usage = true; } }
        else { skip_value(s); }
    } else if (!strcmp(key, "cost")) {
        skip_ws(s);
        if (s->p < s->end && *s->p == '"') { if (scan_string(s, a->cost_label, sizeof a->cost_label)) { a->has_usage = true; } }
        else { skip_value(s); }
    } else if (!strcmp(key, "pend_apr")) {
        int v;
        if (scan_int(s, &v)) { a->pending_approvals = v < 0 ? 0 : (v > 16 ? 16 : v); }
        else { skip_value(s); }
    } else { skip_value(s); }
}
static void post_field(scan_t *s, ab_patio_post_t *p)
{
    char key[32];
    if (!scan_string(s, key, sizeof key) || !eat(s, ':')) { return; }
    if (!strcmp(key, "id")) { scan_string(s, p->id, sizeof p->id); }
    else if (!strcmp(key, "author_agent_id")) { scan_string(s, p->author_agent_id, sizeof p->author_agent_id); }
    else if (!strcmp(key, "body")) { scan_string(s, p->body, sizeof p->body); }
    else if (!strcmp(key, "created_at")) { scan_string(s, p->created_at, sizeof p->created_at); }
    else { skip_value(s); }
}

bool ab_patio_feed_parse(const char *json, size_t len, ab_patio_feed_t *out)
{
    if (!out) { return false; }
    memset(out, 0, sizeof *out);
    if (!json || !len) { return false; }
    scan_t check = { json, json + len, 0 };
    if (!skip_value(&check)) { return false; }
    skip_ws(&check);
    if (check.p != check.end) { return false; }
    scan_t s = { json, json + len, 0 };
    if (!eat(&s, '{')) { return false; }

    bool ok = true;
    if (eat(&s, '}')) { out->valid = true; return true; }   /* empty object: valid, no agents */
    for (;;) {
        char key[32];
        if (!scan_string(&s, key, sizeof key) || !eat(&s, ':')) { ok = false; break; }
        if (!strcmp(key, "agents")) {
            if (!eat(&s, '[')) { ok = false; break; }
            if (!eat(&s, ']')) {
                for (;;) {
                    ab_patio_agent_t a;
                    memset(&a, 0, sizeof a);
                    if (!eat(&s, '{')) { ok = false; break; }
                    if (!eat(&s, '}')) {
                        for (;;) {
                            agent_field(&s, &a);
                            if (eat(&s, ',')) { continue; }
                            if (eat(&s, '}')) { break; }
                            ok = false; break;
                        }
                        if (!ok) { break; }
                    }
                    if (out->n_agents < AB_PATIO_MAX_AGENTS) { out->agents[out->n_agents++] = a; }
                    if (eat(&s, ',')) { continue; }
                    if (eat(&s, ']')) { break; }
                    ok = false; break;
                }
                if (!ok) { break; }
            }
        } else if (!strcmp(key, "needs_owner_total")) {
            int v;
            if (scan_int(&s, &v)) { out->needs_owner_total = v < 0 ? 0 : v; }
            else if (!skip_value(&s)) { ok = false; break; }
        } else if (!strcmp(key, "latest_posts")) {
            if (!eat(&s, '[')) { ok = false; break; }
            if (!eat(&s, ']')) {
                for (;;) {
                    ab_patio_post_t p;
                    memset(&p, 0, sizeof p);
                    if (!eat(&s, '{')) { ok = false; break; }
                    if (!eat(&s, '}')) {
                        for (;;) {
                            post_field(&s, &p);
                            if (eat(&s, ',')) { continue; }
                            if (eat(&s, '}')) { break; }
                            ok = false; break;
                        }
                        if (!ok) { break; }
                    }
                    if (out->n_posts < AB_PATIO_MAX_POSTS) { out->posts[out->n_posts++] = p; }
                    if (eat(&s, ',')) { continue; }
                    if (eat(&s, ']')) { break; }
                    ok = false; break;
                }
                if (!ok) { break; }
            }
        } else if (!skip_value(&s)) { ok = false; break; }
        if (eat(&s, ',')) { continue; }
        if (eat(&s, '}')) { break; }
        ok = false; break;
    }
    if (!ok) { memset(out, 0, sizeof *out); return false; }
    out->valid = true;
    return true;
}

int ab_patio_feed_find_fw(const ab_patio_feed_t *f, const char *fw_id)
{
    if (!f || !fw_id || !fw_id[0]) { return -1; }
    for (int i = 0; i < f->n_agents; i++) { if (!strcmp(f->agents[i].fw_id, fw_id)) { return i; } }
    return -1;
}
int ab_patio_feed_find_id(const ab_patio_feed_t *f, const char *id)
{
    if (!f || !id || !id[0]) { return -1; }
    for (int i = 0; i < f->n_agents; i++) { if (!strcmp(f->agents[i].id, id)) { return i; } }
    return -1;
}

/* Web roster (agents.fw_id, seeded in the web schema) diverges from firmware pet ids for a few
 * agents; the agent id (sprite key) covers the rest. pet -> {fw_id, agent id}. */
typedef struct { const char *pet, *fw, *agent; } map_t;
static const map_t k_map[] = {
    { "xiaozhi", "xiaozhi", "xiaozhi" },       { "claude", "claude", "claude_code" },
    { "grokbot", "grok", "grok_bot" },          { "hermes", "hermes", "hermes_pana" },
    { "cue", "cue", "cue" },                    { "instinct", "instinct", "instinct" },
    { "openbot", "openbot", "openbot" },        { "orca", "orca", "orca" },
    { "t3code", "t3", "t3_code" },              { "zeroclaw", "zeroclaw", "zeroclaw" },
    { "nullclaw", "nullclaw", "nullclaw" },     { "openclaw", "openclaw", "openclaw" },
    { "codex", "codex", "codex" },              { "antigravity", "antigravity", "antigravity" },
    { "metamuse", "metamuse", "meta_muse" },    { "mascota", "mascota", "tu_mascota" },
};
static const map_t *map_for(const char *pet_id)
{
    if (!pet_id) { return NULL; }
    for (size_t i = 0; i < sizeof k_map / sizeof k_map[0]; i++) {
        if (!strcmp(k_map[i].pet, pet_id)) { return &k_map[i]; }
    }
    return NULL;
}
const char *ab_patio_fw_id_for_pet(const char *pet_id)
{
    const map_t *m = map_for(pet_id);
    return m ? m->fw : NULL;
}
const char *ab_patio_agent_id_for_pet(const char *pet_id)
{
    const map_t *m = map_for(pet_id);
    return m ? m->agent : NULL;
}
int ab_patio_feed_find_pet(const ab_patio_feed_t *f, const char *pet_id)
{
    const map_t *m = map_for(pet_id);
    if (!f || !m) { return -1; }
    int i = ab_patio_feed_find_fw(f, m->fw);
    if (i < 0) { i = ab_patio_feed_find_id(f, m->agent); }
    if (i < 0) { i = ab_patio_feed_find_fw(f, m->pet); }   /* fw_id may already be the pet id */
    return i;
}
uint32_t ab_patio_status_rgb(ab_patio_presence_t st)
{
    switch (st) {
    case AB_PATIO_ST_BUSY: return 0x2EE6A6;   /* green */
    case AB_PATIO_ST_WAIT: return 0xFFB020;   /* amber */
    case AB_PATIO_ST_IDLE: return 0x6B7280;   /* muted */
    default: return 0x2A2B30;
    }
}
bool ab_patio_token_valid(const char *tok)
{
    if (!tok || strlen(tok) != 64) { return false; }
    for (int i = 0; i < 64; i++) {
        char c = tok[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) { return false; }
    }
    return true;
}

static int clamp_pct(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

bool ab_patio_tamagotchi_apply(const ab_patio_agent_t *ag, int out_stats[4])
{
    if (!ag || !out_stats || !ag->has_stats) { return false; }
    out_stats[0] = clamp_pct((int)ag->stat_food);
    out_stats[1] = clamp_pct((int)ag->stat_mood);
    out_stats[2] = clamp_pct((int)ag->stat_energy);
    out_stats[3] = clamp_pct((int)ag->stat_order);
    return true;
}

bool ab_patio_telemetry_format(const char *fw, int batt_pct, bool charging, int rssi,
                               const char *ip, const char *app, uint32_t free_ram,
                               uint32_t free_psram, char *out, size_t cap)
{
    if (!out || cap < 32) { return false; }
    int b = clamp_pct(batt_pct);
    int r = rssi < -127 ? -127 : (rssi > 0 ? 0 : rssi);
    int n = snprintf(out, cap,
                     "fw=%s batt=%d chg=%d rssi=%d ip=%s app=%s ram=%u psram=%u",
                     (fw && fw[0]) ? fw : "0.9.3", b, charging ? 1 : 0, r,
                     (ip && ip[0]) ? ip : "-", (app && app[0]) ? app : "launcher",
                     (unsigned)free_ram, (unsigned)free_psram);
    return n > 0 && (size_t)n < cap;
}


uint32_t ab_patio_backoff_ms(unsigned failures, uint32_t random)
{
    if (!failures) {
        return 0;
    }
    uint32_t base = failures >= 6 ? AB_PATIO_BACKOFF_MAX_MS : AB_PATIO_BACKOFF_MIN_MS << (failures - 1);
    uint32_t delay = base - base / 5 + random % (2 * base / 5 + 1);
    return delay > AB_PATIO_BACKOFF_MAX_MS ? AB_PATIO_BACKOFF_MAX_MS : delay;
}

#if defined(ESP_PLATFORM) && defined(AB_PATIO_FEED)
typedef enum { FEED, THREAD, SEND, IDLE } route_t;
typedef struct {
    int64_t due;
    unsigned failures;
} schedule_t;
typedef struct {
    patio_state_t state;
    schedule_t route[IDLE];
    bool fetch;
    int64_t feed_ok;
    /* Worker-only scratch, including the copied request while the mutex is released. */
    union {
        ab_patio_dm_t dm;
        ab_patio_feed_t feed;
    } parsed;
    /* Up to six JSON bytes per control byte, plus agent, UUID and field names. */
    char response[AB_PATIO_HTTP_CAP + 1], payload[6 * (AB_PATIO_DM_BODY_TX - 1) + 160];
    ab_patio_send_t msg;
} worker_t;
_Static_assert(sizeof(worker_t) + sizeof(ab_patio_dm_t) < 24 * 1024, "Patio buffers exceed PSRAM allocation");
static worker_t *w;
static unsigned net_event;
static int64_t s_apr_next_ms;
static const char *kNvsUrl = "patio_url";

static void wake(void)
{
    TaskHandle_t t = __atomic_load_n(&s_task, __ATOMIC_ACQUIRE);
    if (t) {
        xTaskNotifyGive(t);
    }
}
void ab_patio_feed_on_net(bool up)
{
    if (up) { s_apr_next_ms = 0; }
    __atomic_store_n(&net_event, up ? 1 : 2, __ATOMIC_RELEASE);
    wake();
}
static void changed(void) { __atomic_add_fetch(&s_gen, 1, __ATOMIC_RELEASE); }
uint32_t ab_patio_feed_generation(void) { return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE); }

const char *ab_patio_health_name(ab_patio_health_t h)
{
    static const char *const names[] = {"Disabled",   "No token",  "Wi-Fi down",   "Waiting for time",
                                        "Connecting", "Online",    "Stale",        "Retrying",
                                        "Auth error", "TLS error", "Config error", "HTTP error"};
    return (unsigned)h < sizeof names / sizeof *names ? names[h] : "Unknown";
}

static int request(route_t route, const char *origin, const char *token, const char *agent)
{
    char url[AB_PATIO_URL_MAX + 96], auth[80];
    if (route == THREAD) {
        snprintf(url, sizeof url, "%s/api/device/dm?agent=%s&limit=6", origin, agent);
    } else {
        snprintf(url, sizeof url, "%s/api/device/%s", origin, route == FEED ? "feed" : "dm");
    }
    int len = 0;
    if (route == SEND) {
        if (!ab_patio_dm_encode(&w->msg, w->payload, sizeof w->payload)) {
            return -1;
        }
        len = strlen(w->payload);
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .method = route == SEND ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .timeout_ms = 8000,
        .disable_auto_redirect = true,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = !strncmp(origin, "https://", 8) ? esp_crt_bundle_attach : NULL,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) {
        return -1;
    }
    int status = -1;
    snprintf(auth, sizeof auth, "Bearer %s", token);
    bool headers = esp_http_client_set_header(h, "Authorization", auth) == ESP_OK &&
                   esp_http_client_set_header(h, "Accept", "application/json") == ESP_OK &&
                   esp_http_client_set_header(h, "Accept-Encoding", "identity") == ESP_OK &&
                   (!len || esp_http_client_set_header(h, "Content-Type", "application/json") == ESP_OK);
    ab_zeroize(auth, sizeof auth);
    if (headers && esp_http_client_open(h, len) == ESP_OK &&
        (!len || esp_http_client_write(h, w->payload, len) == len) && esp_http_client_fetch_headers(h) >= 0) {
        status = esp_http_client_get_status_code(h);
        if (status == 200 || status == 201) {
            size_t got = 0;
            /* fetch_headers can already have buffered the entire body. Drain it
             * even when IDF reports completion, with one byte to detect overflow. */
            while (got < sizeof w->response) {
                int n = esp_http_client_read(h, w->response + got, sizeof w->response - got);
                if (n <= 0) {
                    break;
                }
                got += n;
            }
            if (got > AB_PATIO_HTTP_CAP || !esp_http_client_is_complete_data_received(h) ||
                memchr(w->response, 0, got)) {
                status = -1;
                got = 0;
            }
            w->response[got] = 0;
        }
    }
    if (status < 0) {
        int error = 0, flags = 0;
        if (esp_http_client_get_and_clear_last_tls_error(h, &error, &flags) == ESP_OK && (error || flags)) {
            status = -2;
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}


/* 0.9.2: Universal Physical Approval (#22) + TTS fetch state (outside worker_t to preserve static assert). */
static SemaphoreHandle_t s_apr_mx;
static ab_patio_approval_t s_apr_cur;
static bool s_apr_resolve_pending;
static char s_apr_resolve_id[AB_APPROVAL_ID_MAX];
static bool s_apr_resolve_approve;
static char s_apr_dismissed_id[AB_APPROVAL_ID_MAX];

static bool s_tts_req_pending;
static char s_tts_req_agent[AB_PATIO_ID_MAX];
static char s_tts_req_msg_id[AB_PATIO_TTS_MSG_MAX];

static void apr_ensure_mx(void)
{
    if (!s_apr_mx) { s_apr_mx = xSemaphoreCreateMutex(); }
}

static int http_json_exchange(const char *url, esp_http_client_method_t method, const char *token,
                              const char *post_body, char *out, size_t out_cap)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = 8000,
        .disable_auto_redirect = true,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
        .crt_bundle_attach = !strncmp(url, "https://", 8) ? esp_crt_bundle_attach : NULL,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) { return -1; }
    char auth[80];
    snprintf(auth, sizeof auth, "Bearer %s", token);
    bool ok = esp_http_client_set_header(h, "Authorization", auth) == ESP_OK &&
              esp_http_client_set_header(h, "Accept", "application/json") == ESP_OK &&
              esp_http_client_set_header(h, "Accept-Encoding", "identity") == ESP_OK;
    if (ok && post_body) {
        ok = esp_http_client_set_header(h, "Content-Type", "application/json") == ESP_OK;
    }
    if (ok) {
        (void)esp_http_client_set_header(h, "X-AB-FW", "0.9.3");
        int batt_pct = 0; bool batt_chg = false;
        if (ab_sys_battery(&batt_pct, &batt_chg)) {
            char nb[12];
            snprintf(nb, sizeof nb, "%d", clamp_pct(batt_pct));
            (void)esp_http_client_set_header(h, "X-AB-BATT", nb);
            (void)esp_http_client_set_header(h, "X-AB-CHG", batt_chg ? "1" : "0");
        }
        char mem_b[16];
        snprintf(mem_b, sizeof mem_b, "%u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        (void)esp_http_client_set_header(h, "X-AB-RAM", mem_b);
        snprintf(mem_b, sizeof mem_b, "%u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        (void)esp_http_client_set_header(h, "X-AB-PSRAM", mem_b);
    }
    ab_zeroize(auth, sizeof auth);
    int status = -1;
    size_t body_len = post_body ? strlen(post_body) : 0;
    if (ok && esp_http_client_open(h, (int)body_len) == ESP_OK) {
        bool wr = true;
        if (body_len > 0) {
            wr = esp_http_client_write(h, post_body, (int)body_len) == (int)body_len;
        }
        if (wr && esp_http_client_fetch_headers(h) >= 0) {
            status = esp_http_client_get_status_code(h);
            size_t total = 0;
            while (out && out_cap > 1 && total < out_cap - 1) {
                int r = esp_http_client_read(h, out + total, (int)(out_cap - 1 - total));
                if (r <= 0) { break; }
                total += (size_t)r;
            }
            if (out && out_cap > 0) { out[total] = 0; }
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}

static int http_tts_fetch(const char *origin, const char *token, const char *agent, const char *msg_id,
                          uint8_t **wav_out, size_t *len_out)
{
    *wav_out = NULL;
    *len_out = 0;
    char url[AB_PATIO_URL_MAX + 128];
    if (msg_id && msg_id[0]) {
        snprintf(url, sizeof url, "%s/api/device/dm/tts?agent=%s&msg_id=%s", origin, agent, msg_id);
    } else {
        snprintf(url, sizeof url, "%s/api/device/dm/tts?agent=%s", origin, agent);
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 18000,
        .disable_auto_redirect = true,
        .buffer_size = 2048,
        .buffer_size_tx = 512,
        .crt_bundle_attach = !strncmp(origin, "https://", 8) ? esp_crt_bundle_attach : NULL,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) { return -1; }
    char auth[80];
    snprintf(auth, sizeof auth, "Bearer %s", token);
    bool ok = esp_http_client_set_header(h, "Authorization", auth) == ESP_OK &&
              esp_http_client_set_header(h, "Accept", "audio/wav") == ESP_OK &&
              esp_http_client_set_header(h, "Accept-Encoding", "identity") == ESP_OK;
    ab_zeroize(auth, sizeof auth);
    int status = -1;
    if (ok && esp_http_client_open(h, 0) == ESP_OK) {
        int64_t clen = esp_http_client_fetch_headers(h);
        status = esp_http_client_get_status_code(h);
        if (status == 200) {
            size_t cap = (clen > 44 && (size_t)clen <= AB_PATIO_TTS_MAX_BYTES) ? (size_t)clen : AB_PATIO_TTS_MAX_BYTES;
            uint8_t *buf = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (buf) {
                size_t got = 0;
                bool overflow = false;
                while (got < cap) {
                    int r = esp_http_client_read(h, (char *)buf + got, (int)(cap - got));
                    if (r < 0) { got = 0; break; }
                    if (r == 0) { break; }
                    got += (size_t)r;
                }
                if (got == cap && clen < 0) {
                    char extra[4];
                    if (esp_http_client_read(h, extra, sizeof extra) > 0) { overflow = true; }
                }
                if (got >= 44u && !overflow) {
                    *wav_out = buf;
                    *len_out = got;
                } else {
                    free(buf);
                    status = -3;
                }
            } else {
                status = -4;
            }
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}

static int voice_upload_request(const char *origin, const char *token, const char *agent,
                                const uint8_t *wav, size_t wav_len)
{
    char url[AB_PATIO_URL_MAX + 96], auth[80];
    snprintf(url, sizeof url, "%s/api/device/dm/voice?agent=%s", origin, agent);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 20000,
        .disable_auto_redirect = true,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = !strncmp(origin, "https://", 8) ? esp_crt_bundle_attach : NULL,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) {
        return -1;
    }
    int status = -1;
    snprintf(auth, sizeof auth, "Bearer %s", token);
    bool headers = esp_http_client_set_header(h, "Authorization", auth) == ESP_OK &&
                   esp_http_client_set_header(h, "Accept", "application/json") == ESP_OK &&
                   esp_http_client_set_header(h, "Accept-Encoding", "identity") == ESP_OK &&
                   esp_http_client_set_header(h, "Content-Type", "audio/wav") == ESP_OK;
    ab_zeroize(auth, sizeof auth);
    if (headers && esp_http_client_open(h, (int)wav_len) == ESP_OK) {
        size_t sent = 0;
        bool write_ok = true;
        while (sent < wav_len) {
            size_t chunk = wav_len - sent;
            if (chunk > 4096) { chunk = 4096; }
            int wr = esp_http_client_write(h, (const char *)(wav + sent), (int)chunk);
            if (wr <= 0) {
                write_ok = false;
                break;
            }
            sent += (size_t)wr;
        }
        if (write_ok && esp_http_client_fetch_headers(h) >= 0) {
            status = esp_http_client_get_status_code(h);
            size_t got = 0;
            while (got < sizeof w->response - 1) {
                int n = esp_http_client_read(h, w->response + got, sizeof w->response - 1 - got);
                if (n <= 0) { break; }
                got += (size_t)n;
            }
            w->response[got] = 0;
        }
    }
    if (status < 0) {
        int error = 0, flags = 0;
        if (esp_http_client_get_and_clear_last_tls_error(h, &error, &flags) == ESP_OK && (error || flags)) {
            status = -2;
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}

static void stale(void)
{
    bool newly_stale = w->state.feed.valid && !w->state.feed.stale;
    patio_publish_feed(&w->state, NULL);
    if (newly_stale) {
        changed();
    }
    patio_publish_dm(&w->state, NULL);
}

/* Separate deadlines keep an unavailable DM endpoint from starving the feed.
 * A one-shot serial fetch never enables periodic chat polling. */
static route_t choose(int64_t now, int64_t *wait)
{
    patio_state_t *s = &w->state;
    ab_patio_status_t *st = &s->status;
    unsigned event = __atomic_exchange_n(&net_event, 0, __ATOMIC_ACQ_REL);
    if (event) {
        st->wifi = event == 1;
        if (st->wifi) {
            for (int i = 0; i < IDLE; i++) {
                w->route[i].due = 0;
            }
        } else {
            stale();
        }
    }
    *wait = AB_PATIO_FEED_POLL_MS;
    if (!st->token_set) {
        st->health = AB_PATIO_NO_TOKEN;
        return IDLE;
    }
    if (st->health == AB_PATIO_AUTH_ERROR || st->health == AB_PATIO_CONFIG_ERROR) {
        return IDLE;
    }
    if (!st->wifi) {
        st->health = AB_PATIO_WIFI_DOWN;
        return IDLE;
    }
    if (!strncmp(st->url, "https://", 8) && !ab_sys_time_synced()) {
        stale();
        st->health = AB_PATIO_WAIT_TIME;
        *wait = 1000;
        return IDLE;
    }
    bool chat = s->visible && !ab_energy_is_sleeping();
    if (s->visible && !chat) {
        *wait = 1000;
    }
    bool enabled[] = {true, w->fetch || (chat && st->dm_http != 404), st->queued != 0};
    for (int i = SEND; i >= FEED; i--) {
        if (!enabled[i]) {
            continue;
        }
        int64_t left = w->route[i].due - now;
        if (left <= 0) {
            if (i == THREAD) {
                w->fetch = false;
            }
            return (route_t)i;
        }
        if (left < *wait) {
            *wait = left;
        }
    }
    return IDLE;
}

static void finish(route_t r, int code, bool ok)
{
    patio_state_t *s = &w->state;
    ab_patio_status_t *st = &s->status;
    schedule_t *job = &w->route[r];
    int64_t now = esp_timer_get_time() / 1000;
    bool auth = code == 401 || code == 403;
    bool retry = !ok && (code < 0 || code >= 500 || code == 408 || code == 429 || code == 200 || code == 201);
    st->last_http = code;
    if (r != FEED) {
        st->dm_http = code;
    }
    if (r == FEED) {
        patio_publish_feed(s, ok ? &w->parsed.feed : NULL);
        if (ok) {
            w->feed_ok = now;
        }
        changed();
    } else if (r == THREAD) {
        patio_publish_dm(s, ok ? &w->parsed.dm : NULL);
    } else {
        patio_delivery(s, ok, retry);
        if (ok) {
            w->fetch = true;
            w->route[THREAD].due = 0;
        } else {
            patio_publish_dm(s, NULL);
        }
    }
    if (ok) {
        job->failures = 0;
        job->due = now + (r == FEED ? AB_PATIO_FEED_POLL_MS : r == THREAD ? ab_patio_dm_poll_interval_ms(s->dm.thinking) : 0);
        st->last_ok_us = esp_timer_get_time();
        st->health = (s->dm.stale || s->feed.stale) ? AB_PATIO_STALE : AB_PATIO_ONLINE;
        if (r == FEED && s->visible && st->dm_http && !s->dm.valid) {
            st->health = st->dm_http < 0 ? AB_PATIO_BACKOFF : AB_PATIO_HTTP_ERROR;
        }
    } else if (auth) {
        stale();
        st->health = AB_PATIO_AUTH_ERROR;
    } else {
        if (job->failures < UINT32_MAX) {
            job->failures++;
        }
        job->due = now + ab_patio_backoff_ms(job->failures, esp_random());
        st->health = code == -2 ? AB_PATIO_TLS_ERROR : code < 0 ? AB_PATIO_BACKOFF : AB_PATIO_HTTP_ERROR;
    }
    st->fail_count = job->failures;
    st->backoff_ms = ok || auth ? 0 : (uint32_t)(job->due - now);
}

static void poll_task(void *arg)
{
    (void)arg;
    patio_state_t *s = &w->state;
    for (;;) {
        char origin[AB_PATIO_URL_MAX], agent[AB_PATIO_ID_MAX], token[65];
        int64_t wait;
        uint8_t *vbuf = NULL;
        size_t vlen = 0;
        char vagent[AB_PATIO_ID_MAX] = {0};
        if (s_v_mx) {
            xSemaphoreTake(s_v_mx, portMAX_DELAY);
            if (s_v_up_buf) {
                vbuf = s_v_up_buf;
                vlen = s_v_up_len;
                strcpy(vagent, s_v_up_agent);
                s_v_up_buf = NULL;
                s_v_up_len = 0;
            }
            xSemaphoreGive(s_v_mx);
        }
        if (vbuf) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            bool can_up = s->status.token_set && s->status.wifi && s->status.url[0];
            strcpy(origin, s->status.url);
            strcpy(token, s_token);
            xSemaphoreGive(s_mx);
            int vcode = -1;
            bool vok = false;
            bool vthink = false;
            if (can_up) {
                vcode = voice_upload_request(origin, token, vagent, vbuf, vlen);
                vok = ab_patio_voice_ack_parse(w->response, strlen(w->response), vcode, &vthink);
                ab_zeroize(w->response, sizeof w->response);
            }
            ab_zeroize(token, sizeof token);
            free(vbuf);
            xSemaphoreTake(s_v_mx, portMAX_DELAY);
            s_v_st.last_http = vcode;
            if (vok) {
                s_v_st.state = AB_PATIO_VOICE_DONE;
                s_v_st.error[0] = 0;
            } else {
                s_v_st.state = AB_PATIO_VOICE_ERROR;
                snprintf(s_v_st.error, sizeof s_v_st.error, "%s",
                         !can_up ? "Offline" : vcode == 401 ? "Auth error" : vcode == 503 ? "STT offline" : "Upload failed");
            }
            xSemaphoreGive(s_v_mx);
            if (vok) {
                xSemaphoreTake(s_mx, portMAX_DELAY);
                if (!strcmp(s->dm.agent, vagent)) {
                    s->dm.thinking = vthink;
                    s->status.revision++;
                }
                w->fetch = true;
                w->route[THREAD].due = 0;
                xSemaphoreGive(s_mx);
            }
            continue;
        }
        /* 0.9.2: 1) Pending approval resolution (highest priority) */
        apr_ensure_mx();
        bool do_apr_res = false;
        char res_id[AB_APPROVAL_ID_MAX] = {0};
        bool res_app = false;
        bool do_tts = false;
        char tts_ag[AB_PATIO_ID_MAX] = {0};
        char tts_mid[AB_PATIO_TTS_MSG_MAX] = {0};
        if (s_apr_mx && xSemaphoreTake(s_apr_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
            if (s_apr_resolve_pending) {
                do_apr_res = true;
                snprintf(res_id, sizeof res_id, "%s", s_apr_resolve_id);
                res_app = s_apr_resolve_approve;
                s_apr_resolve_pending = false;
            } else if (s_tts_req_pending) {
                do_tts = true;
                snprintf(tts_ag, sizeof tts_ag, "%s", s_tts_req_agent);
                snprintf(tts_mid, sizeof tts_mid, "%s", s_tts_req_msg_id);
                s_tts_req_pending = false;
            }
            xSemaphoreGive(s_apr_mx);
        }
        if (do_apr_res) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            bool can_net = s->status.token_set && s->status.wifi && s->status.url[0];
            strcpy(origin, s->status.url);
            strcpy(token, s_token);
            xSemaphoreGive(s_mx);
            if (can_net && ab_patio_approval_id_ok(res_id)) {
                char aurl[AB_PATIO_URL_MAX + 96];
                char payload[96];
                char resp[256] = {0};
                snprintf(aurl, sizeof aurl, "%s/api/device/approvals/%s/resolve", origin, res_id);
                if (ab_patio_approval_encode_resolve(res_app ? "approve" : "deny", "physical_touch", payload, sizeof payload)) {
                    (void)http_json_exchange(aurl, HTTP_METHOD_POST, token, payload, resp, sizeof resp);
                }
            }
            ab_zeroize(token, sizeof token);
            continue;
        }
        if (do_tts) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            bool can_net = s->status.token_set && s->status.wifi && s->status.url[0];
            strcpy(origin, s->status.url);
            strcpy(token, s_token);
            xSemaphoreGive(s_mx);
            if (can_net) {
                ab_patio_tts_set_fetching(tts_mid);
                uint8_t *wav = NULL;
                size_t wlen = 0;
                int tcode = http_tts_fetch(origin, token, tts_ag, tts_mid, &wav, &wlen);
                if (tcode == 200 && wav) {
                    (void)ab_patio_tts_play_wav(wav, wlen, tts_mid);
                } else {
                    if (wav) { free(wav); }
                    ab_patio_tts_set_error(tts_mid, tcode == 404 ? "No TTS" : "TTS failed");
                }
            } else {
                ab_patio_tts_set_error(tts_mid, "Offline");
            }
            ab_zeroize(token, sizeof token);
            continue;
        }
        /* 0.9.2: 2) Lightweight approval polling when online and awake */
        {
            int64_t now_ms = esp_timer_get_time() / 1000;
            bool poll_apr = false;
            xSemaphoreTake(s_mx, portMAX_DELAY);
            bool can_net = s->status.token_set && s->status.wifi && s->status.url[0] &&
                           s->status.health != AB_PATIO_AUTH_ERROR && s->status.health != AB_PATIO_CONFIG_ERROR;
            if (can_net && now_ms >= s_apr_next_ms) {
                poll_apr = true;
                s_apr_next_ms = now_ms + AB_APPROVAL_POLL_MS;
                strcpy(origin, s->status.url);
                strcpy(token, s_token);
            }
            xSemaphoreGive(s_mx);
            if (poll_apr) {
                char aurl[AB_PATIO_URL_MAX + 40];
                snprintf(aurl, sizeof aurl, "%s/api/device/approvals", origin);
                int acode = http_json_exchange(aurl, HTTP_METHOD_GET, token, NULL, w->response, sizeof w->response);
                ab_patio_approval_t parsed;
                bool has_apr = (acode == 200) && ab_patio_approval_parse(w->response, strlen(w->response), &parsed);
                ab_zeroize(w->response, sizeof w->response);
                ab_zeroize(token, sizeof token);
                if (s_apr_mx && xSemaphoreTake(s_apr_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
                    if (has_apr && strcmp(parsed.id, s_apr_dismissed_id) != 0) {
                        s_apr_cur = parsed;
                    } else if (!has_apr) {
                        memset(&s_apr_cur, 0, sizeof s_apr_cur);
                    }
                    xSemaphoreGive(s_apr_mx);
                }
            }
        }
        xSemaphoreTake(s_mx, portMAX_DELAY);
        route_t r = choose(esp_timer_get_time() / 1000, &wait);
        if (r == IDLE) {
            xSemaphoreGive(s_mx);
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait) + 1);
            continue;
        }
        uint32_t epoch = s->epoch;
        strcpy(origin, s->status.url);
        strcpy(agent, s->dm.agent);
        strcpy(token, s_token);
        if (r == SEND) {
            w->msg = s->queue[0];
        }
        s->status.health = AB_PATIO_CONNECTING;
        xSemaphoreGive(s_mx);

        int code = request(r, origin, token, agent);
        ab_zeroize(token, sizeof token);
        size_t n = strlen(w->response);
        bool ok = r == SEND
                      ? ab_patio_dm_ack(w->response, n, code)
                      : code == 200 && (r == FEED ? ab_patio_feed_parse(w->response, n, &w->parsed.feed)
                                                  : ab_patio_dm_parse(w->response, n, agent, &w->parsed.dm));
        ab_zeroize(w->response, sizeof w->response);
        ab_zeroize(w->payload, sizeof w->payload);
        ab_zeroize(&w->msg, sizeof w->msg);
        xSemaphoreTake(s_mx, portMAX_DELAY);
        if (patio_current(s, epoch, agent)) {
            finish(r, code, ok);
        }
        xSemaphoreGive(s_mx);
        ab_zeroize(&w->parsed, sizeof w->parsed);
    }
}

static void normalize(char *url)
{
    size_t n = strlen(url);
    if (n && url[n - 1] == '/') {
        url[n - 1] = 0;
    }
}
static void configure(const char *token, const char *origin)
{
    patio_state_t *s = &w->state;
    char agent[AB_PATIO_ID_MAX];
    strcpy(agent, s->visible ? s->dm.agent : "");
    uint32_t revision = s->status.revision;
    memset(&s->status, 0, sizeof s->status);
    s->status.revision = revision;
    patio_select(s, agent);
    memset(&s->feed, 0, sizeof s->feed);
    memset(w->route, 0, sizeof w->route);
    w->fetch = false;
    w->feed_ok = 0;
    if (token) {
        ab_zeroize(s_token, sizeof s_token);
        for (int i = 0; token[i]; i++) {
            s_token[i] = (char)tolower((unsigned char)token[i]);
        }
    }
    if (ab_patio_url_ok(origin)) {
        strcpy(s->status.url, origin);
        normalize(s->status.url);
    }
    s->status.token_set = s_token[0] != 0;
    s->status.wifi = ab_sys_wifi_connected();
    s->status.health = !s->status.url[0] ? AB_PATIO_CONFIG_ERROR
                       : s_token[0]      ? AB_PATIO_CONNECTING
                                         : AB_PATIO_NO_TOKEN;
    changed();
}

void ab_patio_feed_init(void)
{
    if (s_mx) {
        return;
    }
    w = heap_caps_calloc(1, sizeof *w, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!w) {
        return;
    }
    s_mx = xSemaphoreCreateMutex();
    s_v_mx = xSemaphoreCreateMutex();
    if (!s_mx) {
        heap_caps_free(w);
        w = NULL;
        return;
    }
    char tok[66] = {0}, on[4] = {0}, url[AB_PATIO_URL_MAX] = {0};
    bool have = ab_sys_ext_get_str(kNvsOn, on, sizeof on) && on[0] == '1' &&
                ab_sys_ext_get_str(kNvsToken, tok, sizeof tok) && ab_patio_token_valid(tok);
    ab_sys_ext_get_str(kNvsUrl, url, sizeof url);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    configure(have ? tok : "", url[0] ? url : AB_PATIO_DEFAULT_URL);
    xSemaphoreGive(s_mx);
    ab_zeroize(tok, sizeof tok);
    TaskHandle_t task = NULL;
    if (xTaskCreatePinnedToCoreWithCaps(poll_task, "patio_net", 12288, NULL, 1, &task, 0, MALLOC_CAP_SPIRAM) ==
        pdPASS) {
        __atomic_store_n(&s_task, task, __ATOMIC_RELEASE);
    } else {
        xSemaphoreTake(s_mx, portMAX_DELAY);
        w->state.status.health = AB_PATIO_DISABLED;
        xSemaphoreGive(s_mx);
        ESP_LOGE(TAG, "poll task create failed");
    }
}

bool ab_patio_feed_snapshot(ab_patio_feed_t *out)
{
    if (!out || !s_mx || !xSemaphoreTake(s_mx, 0)) {
        return false;
    }
    *out = w->state.feed;
    xSemaphoreGive(s_mx);
    return true;
}
bool ab_patio_dm_snapshot(ab_patio_dm_t *out, ab_patio_status_t *status)
{
    if (!out || !status || !s_mx || !xSemaphoreTake(s_mx, 0)) {
        return false;
    }
    *out = w->state.dm;
    *status = w->state.status;
    xSemaphoreGive(s_mx);
    return true;
}
bool ab_patio_feed_has_token(void)
{
    if (!s_mx) {
        return false;
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool have = w->state.status.token_set;
    xSemaphoreGive(s_mx);
    return have;
}
bool ab_patio_feed_set_token(const char *token)
{
    if (!s_mx || !ab_patio_token_valid(token) || !ab_sys_ext_set_str(kNvsToken, token) ||
        !ab_sys_ext_set_str(kNvsOn, "1")) {
        return false;
    }
    char url[AB_PATIO_URL_MAX];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    strcpy(url, w->state.status.url);
    configure(token, url);
    xSemaphoreGive(s_mx);
    wake();
    return true;
}
static bool set_url(const char *url)
{
    if (!strcmp(url, "reset")) {
        url = AB_PATIO_DEFAULT_URL;
    }
    if (!ab_patio_url_ok(url) || !ab_sys_ext_set_str(kNvsUrl, url)) {
        return false;
    }
    if (!strncmp(url, "http://", 7)) {
        ESP_LOGW(TAG, "HTTP exposes the bearer token and messages on the LAN");
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    configure(NULL, url);
    xSemaphoreGive(s_mx);
    wake();
    return true;
}
bool ab_patio_feed_clear_token(void)
{
    if (!s_mx) {
        return false;
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    configure("", AB_PATIO_DEFAULT_URL);
    xSemaphoreGive(s_mx);
    wake();
    bool off = ab_sys_ext_set_str(kNvsOn, "0");
    bool erased = ab_sys_ext_erase(kNvsToken);
    return ab_sys_ext_erase(kNvsUrl) && off && erased;
}

static void select_agent(const char *agent)
{
    if (strcmp(agent, w->state.dm.agent)) {
        patio_select(&w->state, agent);
        w->route[THREAD] = (schedule_t){0};
        w->route[SEND] = (schedule_t){0};
    }
    w->route[THREAD].due = 0;
    w->fetch = false;
}
bool ab_patio_dm_open(const char *agent)
{
    if (!ab_patio_agent_ok(agent) || !s_mx) {
        return false;
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    select_agent(agent);
    w->state.visible = true;
    xSemaphoreGive(s_mx);
    wake();
    return true;
}
void ab_patio_dm_close(void)
{
    if (!s_mx) {
        return;
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    w->state.visible = false;
    xSemaphoreGive(s_mx);
    wake();
}
void ab_patio_refresh(void)
{
    if (!s_mx) {
        return;
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    w->route[FEED].due = w->route[THREAD].due = 0;
    w->fetch = w->state.dm.agent[0] != 0;
    xSemaphoreGive(s_mx);
    wake();
}

static bool submit(const char *agent, const char *body, bool serial)
{
    if (!s_mx || !ab_patio_agent_ok(agent) || (body && !ab_patio_body_ok(body))) {
        return false;
    }
    ab_patio_send_t m = {.used = true};
    if (body) {
        uint8_t id[16];
        esp_fill_random(id, sizeof id);
        id[6] = (id[6] & 15) | 64;
        id[8] = (id[8] & 63) | 128;
        char *p = m.client_msg_id;
        for (int i = 0; i < 16; i++) {
            if (i == 4 || i == 6 || i == 8 || i == 10) {
                *p++ = '-';
            }
            snprintf(p, 3, "%02x", id[i]);
            p += 2;
        }
        strcpy(m.agent, agent);
        strcpy(m.body, body);
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    patio_state_t *s = &w->state;
    bool ok = __atomic_load_n(&s_task, __ATOMIC_ACQUIRE) && s->status.token_set &&
              s->status.health != AB_PATIO_AUTH_ERROR && s->status.health != AB_PATIO_CONFIG_ERROR &&
              (!strcmp(agent, s->dm.agent) || (serial && !s->visible));
    if (ok) {
        if (serial) {
            select_agent(agent);
        }
        if (body) {
            ok = patio_enqueue(s, &m);
        } else {
            w->fetch = true;
        }
    }
    xSemaphoreGive(s_mx);
    ab_zeroize(&m, sizeof m);
    if (ok) {
        wake();
    }
    return ok;
}
bool ab_patio_dm_send(const char *agent, const char *body)
{
    if (!body || !ab_patio_agent_ok(agent) || !ab_patio_body_ok(body)) {
        return false;
    }
    if (s_mx) {
        xSemaphoreTake(s_mx, portMAX_DELAY);
        snprintf(s_last_agent, sizeof s_last_agent, "%s", agent);
        snprintf(s_last_body, sizeof s_last_body, "%s", body);
        xSemaphoreGive(s_mx);
    }
    return submit(agent, body, false);
}

bool ab_patio_dm_retry(const char *agent)
{
    if (!s_mx || !ab_patio_agent_ok(agent)) {
        return false;
    }
    char body[AB_PATIO_DM_BODY_TX] = {0};
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool have = !strcmp(s_last_agent, agent) && s_last_body[0];
    if (have) {
        snprintf(body, sizeof body, "%s", s_last_body);
    }
    xSemaphoreGive(s_mx);
    return have && submit(agent, body, false);
}

static void patio_vrec_task(void *arg)
{
    patio_vrec_arg_t *a = (patio_vrec_arg_t *)arg;
    uint8_t *buf = a->buf;
    char agent[AB_PATIO_ID_MAX];
    snprintf(agent, sizeof agent, "%s", a->agent);
    int16_t frame[AB_CAP_FRAME_SAMPS];
    size_t pcm_bytes = 0;
    ab_audio_cap_flush(AB_CAP_USER_PATIO);
    while (!__atomic_load_n(&s_v_stop, __ATOMIC_ACQUIRE) &&
           !__atomic_load_n(&s_v_cancel, __ATOMIC_ACQUIRE) &&
           pcm_bytes + AB_CAP_FRAME_BYTES <= AB_PATIO_VOICE_MAX_PCM) {
        int peak = 0;
        if (ab_audio_cap_read(AB_CAP_USER_PATIO, frame, 50, &peak)) {
            memcpy(buf + 44 + pcm_bytes, frame, AB_CAP_FRAME_BYTES);
            pcm_bytes += AB_CAP_FRAME_BYTES;
            xSemaphoreTake(s_v_mx, portMAX_DELAY);
            s_v_st.elapsed_ms = (uint32_t)(pcm_bytes / 32u);
            s_v_st.level = ab_audio_cap_level();
            xSemaphoreGive(s_v_mx);
        }
    }
    ab_audio_cap_release(AB_CAP_USER_PATIO);
    if (__atomic_load_n(&s_v_cancel, __ATOMIC_ACQUIRE)) {
        free(buf);
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        memset(&s_v_st, 0, sizeof s_v_st);
        s_v_st.state = AB_PATIO_VOICE_IDLE;
        xSemaphoreGive(s_v_mx);
    } else if (pcm_bytes < 3200u) {
        free(buf);
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        s_v_st.state = AB_PATIO_VOICE_ERROR;
        snprintf(s_v_st.error, sizeof s_v_st.error, "Audio too short");
        xSemaphoreGive(s_v_mx);
    } else {
        ab_patio_wav_write_header(buf, (uint32_t)pcm_bytes, AB_CAP_RATE);
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        if (s_v_up_buf) { free(s_v_up_buf); }
        s_v_up_buf = buf;
        s_v_up_len = 44u + pcm_bytes;
        snprintf(s_v_up_agent, sizeof s_v_up_agent, "%s", agent);
        s_v_st.state = AB_PATIO_VOICE_UPLOADING;
        s_v_st.level = 0;
        xSemaphoreGive(s_v_mx);
        wake();
    }
    __atomic_store_n(&s_v_rec_running, 0, __ATOMIC_RELEASE);
    vTaskDelete(NULL);
}

bool ab_patio_voice_start(const char *agent)
{
    ab_patio_tts_stop();
    if (!s_v_mx || !ab_patio_agent_ok(agent)) {
        return false;
    }
    if (__atomic_load_n(&s_v_rec_running, __ATOMIC_ACQUIRE)) {
        return false;
    }
    xSemaphoreTake(s_v_mx, portMAX_DELAY);
    bool busy = s_v_up_buf != NULL || s_v_st.state == AB_PATIO_VOICE_UPLOADING;
    xSemaphoreGive(s_v_mx);
    if (busy) {
        return false;
    }
    /* Strictly PSRAM: never fall back to internal DRAM for 320 KB WAV buffer. */
    uint8_t *buf = (uint8_t *)heap_caps_malloc(AB_PATIO_VOICE_WAV_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        s_v_st.state = AB_PATIO_VOICE_ERROR;
        snprintf(s_v_st.error, sizeof s_v_st.error, "Low PSRAM");
        xSemaphoreGive(s_v_mx);
        return false;
    }
    if (!ab_audio_cap_acquire(AB_CAP_USER_PATIO)) {
        free(buf);
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        s_v_st.state = AB_PATIO_VOICE_ERROR;
        snprintf(s_v_st.error, sizeof s_v_st.error, "Mic busy");
        xSemaphoreGive(s_v_mx);
        return false;
    }
    __atomic_store_n(&s_v_stop, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&s_v_cancel, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&s_v_rec_running, 1, __ATOMIC_RELEASE);
    s_v_arg.buf = buf;
    snprintf(s_v_arg.agent, sizeof s_v_arg.agent, "%s", agent);
    xSemaphoreTake(s_v_mx, portMAX_DELAY);
    memset(&s_v_st, 0, sizeof s_v_st);
    s_v_st.state = AB_PATIO_VOICE_RECORDING;
    xSemaphoreGive(s_v_mx);
    TaskHandle_t t = NULL;
    if (xTaskCreatePinnedToCoreWithCaps(patio_vrec_task, "patio_vrec", 4096, &s_v_arg, 2, &t, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        ab_audio_cap_release(AB_CAP_USER_PATIO);
        free(buf);
        __atomic_store_n(&s_v_rec_running, 0, __ATOMIC_RELEASE);
        xSemaphoreTake(s_v_mx, portMAX_DELAY);
        s_v_st.state = AB_PATIO_VOICE_ERROR;
        snprintf(s_v_st.error, sizeof s_v_st.error, "Rec task fail");
        xSemaphoreGive(s_v_mx);
        return false;
    }
    return true;
}

void ab_patio_voice_stop(void) { __atomic_store_n(&s_v_stop, 1, __ATOMIC_RELEASE); }
void ab_patio_voice_cancel(void) { __atomic_store_n(&s_v_cancel, 1, __ATOMIC_RELEASE); }

void ab_patio_voice_snapshot(ab_patio_voice_status_t *out)
{
    if (!out) { return; }
    memset(out, 0, sizeof *out);
    if (!s_v_mx) { return; }
    xSemaphoreTake(s_v_mx, portMAX_DELAY);
    *out = s_v_st;
    xSemaphoreGive(s_v_mx);
}

void ab_patio_feed_serial_cmd(const char *arg)
{
    if (!s_mx || !arg) {
        return;
    }
    bool ok = false;
    if (!strcmp(arg, "url") || !strcmp(arg, "status")) {
        char agent[AB_PATIO_ID_MAX];
        xSemaphoreTake(s_mx, portMAX_DELAY);
        ab_patio_status_t st = w->state.status;
        strcpy(agent, w->state.dm.agent);
        int age = w->feed_ok ? (int)((esp_timer_get_time() / 1000 - w->feed_ok) / 1000) : -1;
        int count = w->state.dm.n;
        bool old = w->state.feed.stale;
        xSemaphoreGive(s_mx);
        ESP_LOGI(TAG, "url=%s", st.url);
        if (!strcmp(arg, "status")) {
            ESP_LOGI(TAG,
                     "health=%s token=%s wifi=%d http=%d feed_age=%ds stale=%d agent=%s messages=%d dm_http=%d "
                     "queue=%u backoff=%ums",
                     ab_patio_health_name(st.health), st.token_set ? "set" : "unset", st.wifi, st.last_http,
                     age, old, agent, count, st.dm_http, st.queued, (unsigned)st.backoff_ms);
        }
        return;
    } else if (!strncmp(arg, "url ", 4)) {
        ok = set_url(arg + 4);
    } else if (!strncmp(arg, "token ", 6)) {
        ok = ab_patio_feed_set_token(arg + 6);
    } else if (!strcmp(arg, "clear")) {
        ok = ab_patio_feed_clear_token();
    } else if (!strcmp(arg, "poll")) {
        ab_patio_refresh();
        ok = true;
    } else if (!strncmp(arg, "dm ", 3)) {
        const char *start = arg + 3;
        size_t n = strcspn(start, " ");
        char agent[AB_PATIO_ID_MAX];
        if (n < sizeof agent) {
            memcpy(agent, start, n);
            agent[n] = 0;
            ok = submit(agent, start[n] ? start + n + 1 : NULL, true);
        }
    } else {
        ESP_LOGW(TAG,
                 "usage: patio url [origin|reset] | token <64hex> | status | poll | dm <agent> [msg] | clear");
        return;
    }
    ESP_LOGI(TAG, "patio command: %s", ok ? "ok" : "rejected");
}

bool ab_patio_status_snapshot(ab_patio_status_t *out)
{
    if (!out || !s_mx || !w) { return false; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    *out = w->state.status;
    xSemaphoreGive(s_mx);
    return true;
}

bool ab_patio_approval_snapshot(ab_patio_approval_t *out)
{
    if (!out) { return false; }
    memset(out, 0, sizeof *out);
    apr_ensure_mx();
    if (!s_apr_mx || xSemaphoreTake(s_apr_mx, pdMS_TO_TICKS(20)) != pdTRUE) { return false; }
    *out = s_apr_cur;
    xSemaphoreGive(s_apr_mx);
    return out->valid;
}

bool ab_patio_approval_resolve(const char *id, bool approve)
{
    if (!ab_patio_approval_id_ok(id)) { return false; }
    apr_ensure_mx();
    if (!s_apr_mx || xSemaphoreTake(s_apr_mx, pdMS_TO_TICKS(50)) != pdTRUE) { return false; }
    snprintf(s_apr_resolve_id, sizeof s_apr_resolve_id, "%s", id);
    snprintf(s_apr_dismissed_id, sizeof s_apr_dismissed_id, "%s", id);
    s_apr_resolve_approve = approve;
    s_apr_resolve_pending = true;
    memset(&s_apr_cur, 0, sizeof s_apr_cur);
    xSemaphoreGive(s_apr_mx);
    wake();
    return true;
}

bool ab_patio_tts_request(const char *agent, const char *msg_id)
{
    if (!ab_patio_agent_ok(agent)) { return false; }
    apr_ensure_mx();
    if (!s_apr_mx || xSemaphoreTake(s_apr_mx, pdMS_TO_TICKS(50)) != pdTRUE) { return false; }
    snprintf(s_tts_req_agent, sizeof s_tts_req_agent, "%s", agent);
    snprintf(s_tts_req_msg_id, sizeof s_tts_req_msg_id, "%s", msg_id ? msg_id : "");
    s_tts_req_pending = true;
    xSemaphoreGive(s_apr_mx);
    wake();
    return true;
}

#endif
