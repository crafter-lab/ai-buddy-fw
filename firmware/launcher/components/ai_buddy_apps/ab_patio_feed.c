/* ai-buddy Patio feed (Phase C), see ab_patio_feed.h. The parser is pure C with fixed buffers:
 * a small scanner walks the JSON once, copies bounded strings (truncating, never overflowing)
 * and bounds every count. The ESP poller follows the Escuchar store pattern (ab_sys_c.h NVS
 * helpers, esp_http_client, PSRAM-stack task) but over HTTPS with the CA bundle, since the
 * Patio lives on the public web, not the LAN. */
#include "ab_patio_feed.h"
#include <string.h>
#include <ctype.h>

#if defined(ESP_PLATFORM) && defined(AB_PATIO_FEED)
#include "ab_sys_c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "ab_escuchar_abec.h"   /* ab_zeroize */
static const char *TAG = "AbPatio";
static const char *kNvsToken = "patio_tok";
static const char *kNvsOn = "patio_on";
#define AB_PATIO_HTTP_CAP (6u * 1024u)   /* the compact feed is < 4 KB; 6 KB bounds abuse */
static SemaphoreHandle_t s_mx;
static TaskHandle_t s_task;
static uint32_t s_gen; /* accessed with atomic builtins */
static char s_token[65];
static bool s_token_set;
static ab_patio_feed_t s_feed;   /* guarded by s_mx */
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
uint32_t ab_patio_status_rgb(ab_patio_status_t st)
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

/* ------------------------------------------------------------------ ESP poller */
#if defined(ESP_PLATFORM) && defined(AB_PATIO_FEED)
#define AB_PATIO_AUTH_PREFIX "Bearer "

static int http_get_feed(const char *token, char *buf, size_t cap)
{
    if (!token || !buf || cap < 2) { return -1; }
    buf[0] = 0;
    esp_http_client_config_t cfg = {
        .url = AB_PATIO_FEED_URL,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 8000,
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
    };
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h) { return -1; }
    char auth[8 + 64 + 1];   /* "Bearer " + token + NUL; never logged */
    snprintf(auth, sizeof auth, "%s%s", AB_PATIO_AUTH_PREFIX, token);
    esp_err_t header = esp_http_client_set_header(h, "Authorization", auth);
    ab_zeroize(auth, sizeof auth);
    int status = -1;
    if (header == ESP_OK && esp_http_client_open(h, 0) == ESP_OK) {
        if (esp_http_client_fetch_headers(h) >= 0) {
            status = esp_http_client_get_status_code(h);
            size_t got = 0;
            int r;
            while (got + 1 < cap && (r = esp_http_client_read(h, buf + got, (int)(cap - 1 - got))) > 0) {
                got += (size_t)r;
            }
            if (status == 200 && (!esp_http_client_is_complete_data_received(h) || memchr(buf, 0, got))) { status = -1; }
            buf[got] = 0;
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return status;
}

static void poll_once(void)
{
    char token[65] = {0};
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_token_set) { snprintf(token, sizeof token, "%s", s_token); }
    xSemaphoreGive(s_mx);
    if (!token[0]) { return; }
    /* Owned solely by the poller. Keep both large objects off its TLS stack. */
    static ab_patio_feed_t parsed;
    bool valid = false;
    if (ab_sys_wifi_connected()) {
        char *buf = heap_caps_malloc(AB_PATIO_HTTP_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (buf) {
            int status = http_get_feed(token, buf, AB_PATIO_HTTP_CAP);
            valid = status == 200 && ab_patio_feed_parse(buf, strlen(buf), &parsed);
            if (!valid) { ESP_LOGW(TAG, "feed unavailable (http %d)", status); }
            ab_zeroize(buf, AB_PATIO_HTTP_CAP);
            heap_caps_free(buf);
        }
    }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_token_set && !strcmp(token, s_token)) {
        if (valid) { s_feed = parsed; }
        else { memset(&s_feed, 0, sizeof s_feed); }
        __atomic_add_fetch(&s_gen, 1, __ATOMIC_RELEASE);
    }
    xSemaphoreGive(s_mx);
    ab_zeroize(token, sizeof token);
}

static void poll_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(5000));   /* let Wi-Fi settle after boot */
    for (;;) {
        poll_once();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(AB_PATIO_POLL_MS));
    }
}

void ab_patio_feed_init(void)
{
    if (!s_mx) { s_mx = xSemaphoreCreateMutex(); }
    if (!s_mx) { return; }
    char tok[66] = {0};
    char on[4] = {0};
    bool have = ab_sys_ext_get_str(kNvsToken, tok, sizeof tok) && ab_patio_token_valid(tok);
    bool enabled = ab_sys_ext_get_str(kNvsOn, on, sizeof on) && on[0] == '1';
    if (have && enabled) {
        char low[65];
        for (int i = 0; i < 64; i++) {   /* the web token is lowercase hex; hex is case-insensitive there */
            char c = tok[i];
            low[i] = (c >= 'A' && c <= 'F') ? (char)(c + 32) : c;
        }
        low[64] = 0;
        xSemaphoreTake(s_mx, portMAX_DELAY);
        snprintf(s_token, sizeof s_token, "%s", low);
        memset(&s_feed, 0, sizeof s_feed);
        __atomic_add_fetch(&s_gen, 1, __ATOMIC_RELEASE);
        s_token_set = true;
        xSemaphoreGive(s_mx);
        ab_zeroize(low, sizeof low);
        ESP_LOGI(TAG, "device token configured (polling every %d s)", AB_PATIO_POLL_MS / 1000);
    } else {
        ESP_LOGI(TAG, "patio feed idle (no token or disabled)");
    }
    ab_zeroize(tok, sizeof tok);
    if (!s_task) {
        if (xTaskCreatePinnedToCoreWithCaps(poll_task, "patio_net", 12288, NULL, 1, &s_task, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
            ESP_LOGW(TAG, "poll task create failed");
            s_task = NULL;
        }
    }
}

bool ab_patio_feed_snapshot(ab_patio_feed_t *out)
{
    if (!out) { return false; }
    memset(out, 0, sizeof *out);
    if (!s_mx) { return false; }
    if (!xSemaphoreTake(s_mx, 0)) { return false; }
    *out = s_feed;
    bool ok = true; /* Includes an invalidated snapshot. */
    xSemaphoreGive(s_mx);
    return ok;
}
uint32_t ab_patio_feed_generation(void) { return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE); }

bool ab_patio_feed_set_token(const char *token_hex64)
{
    if (!ab_patio_token_valid(token_hex64)) {
        ESP_LOGW(TAG, "rejected device token (must be 64 hex chars)");
        return false;
    }
    char low[65];
    for (int i = 0; i < 64; i++) {
        char c = token_hex64[i];
        low[i] = (c >= 'A' && c <= 'F') ? (char)(c + 32) : c;
    }
    low[64] = 0;
    if (!ab_sys_ext_set_str(kNvsToken, low) || !ab_sys_ext_set_str(kNvsOn, "1")) {
        ESP_LOGW(TAG, "failed saving patio config to nvs_ext");
        ab_zeroize(low, sizeof low);
        return false;
    }
    if (!s_mx) { s_mx = xSemaphoreCreateMutex(); }
    if (s_mx) {
        xSemaphoreTake(s_mx, portMAX_DELAY);
        snprintf(s_token, sizeof s_token, "%s", low);
        memset(&s_feed, 0, sizeof s_feed);
        __atomic_add_fetch(&s_gen, 1, __ATOMIC_RELEASE);
        s_token_set = true;
        xSemaphoreGive(s_mx);
    }
    ab_zeroize(low, sizeof low);
    ESP_LOGI(TAG, "patio device token provisioned (polling enabled)");
    if (s_task) { xTaskNotifyGive(s_task); }
    return true;
}
bool ab_patio_feed_clear_token(void)
{
    bool disabled = ab_sys_ext_set_str(kNvsOn, "0");
    bool erased = ab_sys_ext_erase(kNvsToken);
    if (s_mx) {
        xSemaphoreTake(s_mx, portMAX_DELAY);
        ab_zeroize(s_token, sizeof s_token);
        memset(&s_feed, 0, sizeof s_feed);
        __atomic_add_fetch(&s_gen, 1, __ATOMIC_RELEASE);
        s_token_set = false;
        xSemaphoreGive(s_mx);
    }
    ESP_LOGI(TAG, "patio clear: %s", disabled && erased ? "ok" : "NVS write failed");
    return disabled && erased;
}
bool ab_patio_feed_has_token(void)
{
    if (!s_mx) { return false; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool ok = s_token_set;
    xSemaphoreGive(s_mx);
    return ok;
}

void ab_patio_feed_serial_cmd(const char *arg)
{
    if (!arg || !arg[0]) { return; }
    /* "token <64hex>" provisions; the caller scrubs the console line right after (ab_xz.c). */
    if (!strncmp(arg, "token ", 6)) {
        const char *p = arg + 6;
        while (*p == ' ') { p++; }
        char tok[80];
        size_t n = 0;
        while (p[n] && p[n] != ' ' && p[n] != '\t' && n < sizeof tok - 1) { tok[n] = p[n]; n++; }
        tok[n] = 0;
        bool ok = ab_patio_feed_set_token(tok);
        ab_zeroize(tok, sizeof tok);
        ESP_LOGI(TAG, "patio token provision: %s", ok ? "ok" : "rejected (usage: patio token <64 hex chars>)");
    } else if (!strcmp(arg, "clear")) {
        ab_patio_feed_clear_token();
    } else if (!strcmp(arg, "status")) {
        ESP_LOGI(TAG, "patio: token=%s gen=%u", ab_patio_feed_has_token() ? "set" : "unset", (unsigned)ab_patio_feed_generation());
    } else {
        ESP_LOGW(TAG, "usage: patio token <64hex> | patio clear | patio status");
    }
}
#endif /* ESP_PLATFORM && AB_PATIO_FEED */
