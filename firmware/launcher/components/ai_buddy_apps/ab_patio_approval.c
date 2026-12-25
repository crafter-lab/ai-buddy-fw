/* ai-buddy 0.9.2: Universal Physical Approval (#22) parser & fail-safe state machine. */
#include "ab_patio_approval.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool is_id_char(unsigned char c)
{
    return isalnum(c) || c == '-' || c == '_';
}

bool ab_patio_approval_id_ok(const char *id)
{
    if (!id || !id[0]) { return false; }
    size_t n = 0;
    for (const char *p = id; *p; p++, n++) {
        if (n >= AB_APPROVAL_ID_MAX - 1 || !is_id_char((unsigned char)*p)) {
            return false;
        }
    }
    return n > 0;
}

static const char *skip_ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) { p++; }
    return p;
}

static const char *parse_json_str(const char *p, const char *end, char *out, size_t cap)
{
    if (p >= end || *p != '"') { return NULL; }
    p++;
    size_t n = 0;
    while (p < end && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\') {
            if (p >= end) { return NULL; }
            char esc = *p++;
            switch (esc) {
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                case 'n': c = ' '; break;
                case 'r': c = ' '; break;
                case 't': c = ' '; break;
                case 'u':
                    if (end - p < 4) { return NULL; }
                    p += 4;
                    c = '?';
                    break;
                default: c = (unsigned char)esc; break;
            }
        }
        if (out && cap > 1 && n + 1 < cap) {
            out[n++] = (c < 0x20) ? ' ' : (char)c;
        }
    }
    if (p >= end || *p != '"') { return NULL; }
    if (out && cap > 0) { out[n] = '\0'; }
    return p + 1;
}

static const char *skip_json_val(const char *p, const char *end, int depth)
{
    if (depth > 8) { return NULL; }
    p = skip_ws(p, end);
    if (p >= end) { return NULL; }
    if (*p == '"') { return parse_json_str(p, end, NULL, 0); }
    if (*p == '{' || *p == '[') {
        char close = (*p == '{') ? '}' : ']';
        p++;
        while (p < end) {
            p = skip_ws(p, end);
            if (p >= end) { return NULL; }
            if (*p == close) { return p + 1; }
            if (*p == ',' || *p == ':') { p++; continue; }
            p = skip_json_val(p, end, depth + 1);
            if (!p) { return NULL; }
        }
        return NULL;
    }
    while (p < end && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

static const char *parse_u32(const char *p, const char *end, uint32_t *out)
{
    p = skip_ws(p, end);
    if (p >= end || !isdigit((unsigned char)*p)) { return NULL; }
    uint32_t v = 0;
    while (p < end && isdigit((unsigned char)*p)) {
        uint32_t d = (uint32_t)(*p - '0');
        if (v > (UINT32_MAX - d) / 10u) { v = UINT32_MAX; }
        else { v = v * 10u + d; }
        p++;
    }
    if (out) { *out = v; }
    return p;
}

bool ab_patio_approval_parse(const char *json, size_t len, ab_patio_approval_t *out)
{
    if (!out) { return false; }
    memset(out, 0, sizeof(*out));
    if (!json || len == 0 || len > 16384u) { return false; }
    const char *p = json;
    const char *end = json + len;
    p = skip_ws(p, end);
    if (p >= end || *p != '{') { return false; }
    p++;

    bool found_pending = false;
    while (p < end) {
        p = skip_ws(p, end);
        if (p >= end || *p == '}') { break; }
        if (*p == ',') { p++; continue; }
        char key[32] = {0};
        p = parse_json_str(p, end, key, sizeof(key));
        if (!p) { return false; }
        p = skip_ws(p, end);
        if (p >= end || *p != ':') { return false; }
        p = skip_ws(p + 1, end);

        if (!strcmp(key, "pending")) {
            if (p >= end || *p != '[') { return false; }
            p = skip_ws(p + 1, end);
            if (p >= end || *p == ']') { return false; }
            if (*p != '{') { return false; }
            p++;
            found_pending = true;
            while (p < end) {
                p = skip_ws(p, end);
                if (p >= end) { memset(out, 0, sizeof(*out)); return false; }
                if (*p == '}') { p++; break; }
                if (*p == ',') { p++; continue; }
                char fk[32] = {0};
                p = parse_json_str(p, end, fk, sizeof(fk));
                if (!p) { memset(out, 0, sizeof(*out)); return false; }
                p = skip_ws(p, end);
                if (p >= end || *p != ':') { memset(out, 0, sizeof(*out)); return false; }
                p = skip_ws(p + 1, end);
                if (!strcmp(fk, "id")) {
                    p = parse_json_str(p, end, out->id, sizeof(out->id));
                } else if (!strcmp(fk, "agent_id")) {
                    p = parse_json_str(p, end, out->agent_id, sizeof(out->agent_id));
                } else if (!strcmp(fk, "action")) {
                    p = parse_json_str(p, end, out->action, sizeof(out->action));
                } else if (!strcmp(fk, "summary")) {
                    p = parse_json_str(p, end, out->summary, sizeof(out->summary));
                } else if (!strcmp(fk, "risk")) {
                    p = parse_json_str(p, end, out->risk, sizeof(out->risk));
                } else if (!strcmp(fk, "ttl_sec")) {
                    p = parse_u32(p, end, &out->ttl_sec);
                } else if (!strcmp(fk, "remaining_sec")) {
                    p = parse_u32(p, end, &out->remaining_sec);
                } else {
                    p = skip_json_val(p, end, 0);
                }
                if (!p) { memset(out, 0, sizeof(*out)); return false; }
            }
            break;
        } else {
            p = skip_json_val(p, end, 0);
            if (!p) { return false; }
        }
    }

    if (!found_pending || !ab_patio_approval_id_ok(out->id) || out->remaining_sec == 0) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    if (out->ttl_sec < 5u) { out->ttl_sec = 60u; }
    if (out->ttl_sec > 300u) { out->ttl_sec = 300u; }
    if (out->remaining_sec > out->ttl_sec) { out->remaining_sec = out->ttl_sec; }
    if (strcmp(out->risk, "low") && strcmp(out->risk, "medium") && strcmp(out->risk, "high")) {
        snprintf(out->risk, sizeof(out->risk), "medium");
    }
    out->valid = true;
    return true;
}

bool ab_patio_approval_encode_resolve(const char *decision, const char *source, char *out, size_t cap)
{
    if (!decision || !source || !out || cap < 48u) { return false; }
    const bool is_approve = !strcmp(decision, "approve");
    const bool is_deny = !strcmp(decision, "deny");
    if (!is_approve && !is_deny) { return false; }
    /* Fail-safe invariant: ONLY physical_touch can ever encode an approval. */
    if (is_approve && strcmp(source, "physical_touch") != 0) { return false; }
    const char *safe_src = !strcmp(source, "physical_touch") ? "physical_touch"
                         : !strcmp(source, "timeout")        ? "timeout"
                                                             : "device";
    int n = snprintf(out, cap, "{\"decision\":\"%s\",\"source\":\"%s\"}", decision, safe_src);
    return n > 0 && (size_t)n < cap;
}

void ab_approval_sm_init(ab_approval_sm_t *sm)
{
    if (!sm) { return; }
    memset(sm, 0, sizeof(*sm));
    sm->state = AB_APR_SM_IDLE;
}

bool ab_approval_sm_show(ab_approval_sm_t *sm, const ab_patio_approval_t *req, uint32_t now_ms)
{
    if (!sm || !req || !req->valid || !ab_patio_approval_id_ok(req->id) || req->remaining_sec == 0) {
        return false;
    }
    sm->current = *req;
    sm->state = AB_APR_SM_SHOWING;
    sm->shown_ms = now_ms;
    sm->deadline_ms = req->remaining_sec * 1000u;
    return true;
}

bool ab_approval_sm_touch(ab_approval_sm_t *sm, bool approve, uint32_t now_ms)
{
    if (!sm || sm->state != AB_APR_SM_SHOWING) { return false; }
    if ((uint32_t)(now_ms - sm->shown_ms) >= sm->deadline_ms) {
        sm->state = AB_APR_SM_EXPIRED;
        return false;
    }
    sm->state = approve ? AB_APR_SM_APPROVED : AB_APR_SM_DENIED;
    return true;
}

bool ab_approval_sm_voice(ab_approval_sm_t *sm)
{
    if (sm) { sm->voice_rejects++; }
    return false;
}

bool ab_approval_sm_tick(ab_approval_sm_t *sm, uint32_t now_ms)
{
    if (!sm || sm->state != AB_APR_SM_SHOWING) { return false; }
    if ((uint32_t)(now_ms - sm->shown_ms) >= sm->deadline_ms) {
        sm->state = AB_APR_SM_EXPIRED;
        return true;
    }
    return false;
}

uint32_t ab_approval_sm_remaining_ms(const ab_approval_sm_t *sm, uint32_t now_ms)
{
    if (!sm || sm->state != AB_APR_SM_SHOWING) { return 0; }
    uint32_t el = (uint32_t)(now_ms - sm->shown_ms);
    return el >= sm->deadline_ms ? 0u : (sm->deadline_ms - el);
}
