/* Strict device DM codec. No heap allocations or unbounded recursion. */
#include "ab_patio_dm.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static bool digit(char c) { return c >= '0' && c <= '9'; }
static int hex(char c)
{
    if (digit(c)) {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}
static bool uuid(const char *s)
{
    if (strlen(s) != 36) {
        return false;
    }
    for (int i = 0; i < 36; i++) {
        if ((i == 8 || i == 13 || i == 18 || i == 23) ? s[i] != '-' : hex(s[i]) < 0) {
            return false;
        }
    }
    return true;
}
bool ab_patio_agent_ok(const char *s)
{
    if (!s || !*s) {
        return false;
    }
    for (size_t i = 0; s[i]; i++) {
        if (i >= AB_PATIO_ID_MAX - 1 ||
            !(digit(s[i]) || (s[i] >= 'a' && s[i] <= 'z') || (i && (s[i] == '_' || s[i] == '-')))) {
            return false;
        }
    }
    return true;
}

/* Reject overlong encodings, surrogates and code points above U+10FFFF. */
static bool utf8(const char *s, size_t n)
{
    const unsigned char *p = (const unsigned char *)s, *end = p + n;
    while (p < end) {
        unsigned c = *p++;
        if (!c) {
            return false;
        }
        if (c < 128) {
            continue;
        }
        if (c < 194 || c > 244) {
            return false;
        }
        int extra = c < 224 ? 1 : c < 240 ? 2 : 3;
        if (end - p < extra || (c == 224 && *p < 160) || (c == 237 && *p >= 160) || (c == 240 && *p < 144) ||
            (c == 244 && *p >= 144)) {
            return false;
        }
        while (extra--) {
            if ((*p++ & 192) != 128) {
                return false;
            }
        }
    }
    return true;
}
bool ab_patio_body_ok(const char *s)
{
    if (!s) {
        return false;
    }
    size_t n = strlen(s);
    if (n >= AB_PATIO_DM_BODY_TX || !utf8(s, n)) {
        return false;
    }
    /* Unicode White_Space, including non-breaking and ideographic spaces.
     * The UTF-8 check above guarantees every continuation byte is present. */
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p == ' ' || (*p >= 9 && *p <= 13)) {
            p++;
        } else if (*p == 0xc2 && (p[1] == 0x85 || p[1] == 0xa0)) {
            p += 2;
        } else if ((*p == 0xe1 && p[1] == 0x9a && p[2] == 0x80) ||
                   (*p == 0xe2 && p[1] == 0x80 &&
                    (p[2] <= 0x8a || p[2] == 0xa8 || p[2] == 0xa9 || p[2] == 0xaf)) ||
                   (*p == 0xe2 && p[1] == 0x81 && p[2] == 0x9f) ||
                   (*p == 0xe3 && p[1] == 0x80 && p[2] == 0x80)) {
            p += 3;
        } else {
            return true;
        }
    }
    return false;
}
bool ab_patio_dm_encode(const ab_patio_send_t *m, char *out, size_t cap)
{
    if (!out || !cap) {
        return false;
    }
    *out = 0;
    if (!m || !memchr(m->body, 0, sizeof m->body) || !memchr(m->client_msg_id, 0, sizeof m->client_msg_id) ||
        !ab_patio_agent_ok(m->agent) || !uuid(m->client_msg_id) || !ab_patio_body_ok(m->body)) {
        return false;
    }
    int n = snprintf(out, cap, "{\"agent\":\"%s\",\"client_msg_id\":\"%s\",\"body\":\"", m->agent,
                     m->client_msg_id);
    if (n < 0 || (size_t)n >= cap) {
        goto fail;
    }
    for (const unsigned char *p = (const unsigned char *)m->body; *p; p++) {
        char buf[7] = {(char)*p, 0};
        if (*p == '"' || *p == '\\') {
            buf[0] = '\\';
            buf[1] = (char)*p;
        } else if (*p == '\n') {
            strcpy(buf, "\\n");
        } else if (*p == '\r') {
            strcpy(buf, "\\r");
        } else if (*p == '\t') {
            strcpy(buf, "\\t");
        } else if (*p < 32) {
            snprintf(buf, sizeof buf, "\\u%04X", (unsigned)*p);
        }
        if (n + strlen(buf) >= cap) {
            goto fail;
        }
        memcpy(out + n, buf, strlen(buf));
        n += (int)strlen(buf);
    }
    if ((size_t)n + 3 > cap) {
        goto fail;
    }
    strcpy(out + n, "\"}");
    return true;
fail:
    *out = 0;
    return false;
}

typedef struct {
    const char *p, *end;
} reader;
static char peek(reader *r) { return r->p < r->end ? *r->p : 0; }
static void ws(reader *r)
{
    while (peek(r) && strchr(" \r\n\t", peek(r))) {
        r->p++;
    }
}
static bool take(reader *r, char c)
{
    ws(r);
    if (peek(r) != c) {
        return false;
    }
    r->p++;
    return true;
}
static bool literal(reader *r, const char *s)
{
    ws(r);
    size_t n = strlen(s);
    if ((size_t)(r->end - r->p) < n || memcmp(r->p, s, n)) {
        return false;
    }
    r->p += n;
    return true;
}
static bool unit(reader *r, unsigned *v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex(peek(r));
        if (h < 0) {
            return false;
        }
        *v = *v * 16 + h;
        r->p++;
    }
    return true;
}
static bool string(reader *r, char *dst, size_t cap)
{
    if (!take(r, '"')) {
        return false;
    }
    size_t n = 0;
    while (r->p < r->end) {
        unsigned char c = *r->p++;
        if (c == '"') {
            if (dst) {
                dst[n] = 0;
            }
            return true;
        }
        if (c < 32) {
            return false;
        }
        unsigned char bytes[4] = {c};
        size_t count = 1;
        if (c == '\\') {
            if (r->p == r->end) {
                return false;
            }
            char esc = *r->p++;
            if (esc == 'u') {
                unsigned v;
                if (!unit(r, &v) || !v) {
                    return false;
                }
                if (v >= 0xd800 && v <= 0xdbff) {
                    unsigned low;
                    if (r->end - r->p < 2 || memcmp(r->p, "\\u", 2)) {
                        return false;
                    }
                    r->p += 2;
                    if (!unit(r, &low) || low < 0xdc00 || low > 0xdfff) {
                        return false;
                    }
                    v = 0x10000 + ((v - 0xd800) << 10) + (low - 0xdc00);
                } else if (v >= 0xdc00 && v <= 0xdfff) {
                    return false;
                }
                count = v < 128 ? 1 : v < 2048 ? 2 : v < 65536 ? 3 : 4;
                for (size_t i = count - 1; i; i--) {
                    bytes[i] = 128 | (v & 63);
                    v >>= 6;
                }
                bytes[0] = v | (count == 1 ? 0 : count == 2 ? 192 : count == 3 ? 224 : 240);
            } else {
                const char *escapes = "\"\\/bfnrt", *at = strchr(escapes, esc);
                if (!at) {
                    return false;
                }
                bytes[0] = "\"\\/\b\f\n\r\t"[at - escapes];
            }
        }
        if (dst) {
            if (n + count >= cap) {
                return false;
            }
            memcpy(dst + n, bytes, count);
            n += count;
        }
    }
    return false;
}
static bool digits(reader *r)
{
    if (!digit(peek(r))) {
        return false;
    }
    while (digit(peek(r))) {
        r->p++;
    }
    return true;
}
static bool skip(reader *r, unsigned depth)
{
    if (depth >= 8) {
        return false;
    }
    ws(r);
    char c = peek(r);
    if (c == '"') {
        return string(r, NULL, 0);
    }
    if (c == '[' || c == '{') {
        r->p++;
        char end = c == '[' ? ']' : '}';
        if (take(r, end)) {
            return true;
        }
        do {
            if (c == '{' && (!string(r, NULL, 0) || !take(r, ':'))) {
                return false;
            }
            if (!skip(r, depth + 1)) {
                return false;
            }
        } while (take(r, ','));
        return take(r, end);
    }
    if (literal(r, "true") || literal(r, "false") || literal(r, "null")) {
        return true;
    }
    if (peek(r) == '-') {
        r->p++;
    }
    if (peek(r) == '0') {
        r->p++;
    } else if (!digits(r)) {
        return false;
    }
    if (peek(r) == '.') {
        r->p++;
        if (!digits(r)) {
            return false;
        }
    }
    if (peek(r) == 'e' || peek(r) == 'E') {
        r->p++;
        if (peek(r) == '+' || peek(r) == '-') {
            r->p++;
        }
        if (!digits(r)) {
            return false;
        }
    }
    return true;
}
static bool key(reader *r, char *name, size_t cap)
{
    reader start = *r;
    if (!string(r, name, cap)) {
        /* A long extension key cannot match any protocol field. */
        *r = start;
        *name = 0;
        if (!string(r, NULL, 0)) {
            return false;
        }
    }
    return take(r, ':');
}
static bool message(reader *r, ab_patio_dm_msg_t *m)
{
    if (!take(r, '{')) {
        return false;
    }
    unsigned seen = 0;
    do {
        char k[20];
        unsigned bit = 0;
        if (!key(r, k, sizeof k)) {
            return false;
        }
        if (!strcmp(k, "id")) {
            bit = 1;
            if (!string(r, m->id, sizeof m->id) || !uuid(m->id)) {
                return false;
            }
        } else if (!strcmp(k, "sender")) {
            char sender[6];
            bit = 2;
            if (!string(r, sender, sizeof sender)) {
                return false;
            }
            if (!strcmp(sender, "agent")) {
                m->sender = AB_PATIO_DM_AGENT;
            } else if (strcmp(sender, "owner")) {
                return false;
            }
        } else if (!strcmp(k, "created_at")) {
            bit = 4;
            if (!string(r, m->created_at, sizeof m->created_at) || !m->created_at[0]) {
                return false;
            }
        } else if (!strcmp(k, "body")) {
            bit = 8;
            if (!string(r, m->body, sizeof m->body) || !m->body[0]) {
                return false;
            }
        } else if (!strcmp(k, "truncated")) {
            bit = 16;
            m->truncated = literal(r, "true");
            if (!m->truncated && !literal(r, "false")) {
                return false;
            }
        } else if (!strcmp(k, "client_msg_id")) {
            bit = 32;
            if (!literal(r, "null") &&
                (!string(r, m->client_msg_id, sizeof m->client_msg_id) || !uuid(m->client_msg_id))) {
                return false;
            }
        } else if (!strcmp(k, "via")) {
            char via[12];
            bit = 64;
            if (!string(r, via, sizeof via)) {
                return false;
            }
            m->via_voice = !strcmp(via, "voice");
        } else if (!strcmp(k, "tts_ready")) {
            bit = 128;
            m->tts_ready = literal(r, "true");
            if (!m->tts_ready && !literal(r, "false")) {
                return false;
            }
        } else if (!skip(r, 0)) {
            return false;
        }
        if (seen & bit) {
            return false;
        }
        seen |= bit;
    } while (take(r, ','));
    return take(r, '}') && (seen & 31) == 31;
}
/* GET threads and POST acknowledgements share envelope/error validation. */
static bool document(reader *r, ab_patio_dm_t *dm, int status)
{
    if (!take(r, '{')) {
        return false;
    }
    unsigned seen = 0;
    bool duplicate = false;
    if (!take(r, '}')) {
        do {
            char k[20];
            unsigned bit = 0;
            if (!key(r, k, sizeof k)) {
                return false;
            }
            if (!strcmp(k, "error")) {
                return false;
            }
            if (!strcmp(k, "ok")) {
                bit = 8;
                if (!literal(r, "true")) {
                    return false;
                }
            } else if (dm && !strcmp(k, "agent")) {
                bit = 1;
                if (!string(r, dm->agent, sizeof dm->agent)) {
                    return false;
                }
            } else if (dm && !strcmp(k, "unread")) {
                bit = 2;
                ws(r);
                if (!digit(peek(r))) {
                    return false;
                }
                if (peek(r) == '0') {
                    r->p++;
                } else {
                    while (digit(peek(r))) {
                        int d = *r->p++ - '0';
                        if (dm->unread > (INT_MAX - d) / 10) {
                            return false;
                        }
                        dm->unread = dm->unread * 10 + d;
                    }
                }
            } else if (dm && !strcmp(k, "messages")) {
                bit = 4;
                if (!take(r, '[')) {
                    return false;
                }
                if (!take(r, ']')) {
                    do {
                        if (dm->n >= AB_PATIO_DM_LIMIT || !message(r, &dm->msg[dm->n++])) {
                            return false;
                        }
                    } while (take(r, ','));
                    if (!take(r, ']')) {
                        return false;
                    }
                }
            } else if (!dm && !strcmp(k, "duplicate")) {
                bit = 16;
                duplicate = literal(r, "true");
                if (!duplicate && !literal(r, "false")) {
                    return false;
                }
            } else if (dm && !strcmp(k, "thinking")) {
                bit = 32;
                dm->thinking = literal(r, "true");
                if (!dm->thinking && !literal(r, "false")) {
                    return false;
                }
            } else if (dm && !strcmp(k, "reachable")) {
                bit = 64;
                dm->has_reachable = true;
                dm->reachable = literal(r, "true");
                if (!dm->reachable && !literal(r, "false")) {
                    return false;
                }
            } else if (dm && !strcmp(k, "backend")) {
                bit = 128;
                reader snap = *r;
                if (!literal(r, "null") && !string(r, dm->backend, sizeof dm->backend)) {
                    *r = snap;
                    dm->backend[0] = 0;
                    if (!string(r, NULL, 0)) { return false; }
                }
            } else if (dm && !strcmp(k, "last_error")) {
                bit = 256;
                reader snap = *r;
                if (!literal(r, "null") && !string(r, dm->last_error, sizeof dm->last_error)) {
                    *r = snap;
                    dm->last_error[0] = 0;
                    if (!string(r, NULL, 0)) { return false; }
                }
            } else if (!skip(r, 0)) {
                return false;
            }
            if (seen & bit) {
                return false;
            }
            seen |= bit;
        } while (take(r, ','));
        if (!take(r, '}')) {
            return false;
        }
    }
    ws(r);
    return r->p == r->end && (dm ? (seen & 7) == 7 : (status == 201 ? !duplicate : status == 200 && duplicate));
}
bool ab_patio_dm_parse(const char *json, size_t len, const char *agent, ab_patio_dm_t *out)
{
    if (!out) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (!json || len > AB_PATIO_HTTP_CAP || !utf8(json, len) || !ab_patio_agent_ok(agent)) {
        return false;
    }
    reader r = {json, json + len};
    if (!document(&r, out, 0) || strcmp(agent, out->agent)) {
        memset(out, 0, sizeof *out);
        return false;
    }
    out->valid = true;
    return true;
}
bool ab_patio_dm_ack(const char *json, size_t len, int status)
{
    if (!json || len > AB_PATIO_HTTP_CAP || !utf8(json, len)) {
        return false;
    }
    reader r = {json, json + len};
    return (!len && status == 201) || document(&r, NULL, status);
}

static void wr_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFFu); p[1] = (uint8_t)(v >> 8); }
static void wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void ab_patio_wav_write_header(uint8_t out[44], uint32_t pcm_bytes, uint32_t sample_rate)
{
    if (!out) { return; }
    uint32_t byte_rate = sample_rate * 2u;
    memcpy(out + 0, "RIFF", 4);
    wr_le32(out + 4, pcm_bytes + 36u);
    memcpy(out + 8, "WAVEfmt ", 8);
    wr_le32(out + 16, 16u);
    wr_le16(out + 20, 1u);   /* PCM */
    wr_le16(out + 22, 1u);   /* mono */
    wr_le32(out + 24, sample_rate);
    wr_le32(out + 28, byte_rate);
    wr_le16(out + 32, 2u);   /* block align */
    wr_le16(out + 34, 16u);  /* bits per sample */
    memcpy(out + 36, "data", 4);
    wr_le32(out + 40, pcm_bytes);
}

uint32_t ab_patio_dm_poll_interval_ms(bool thinking)
{
    return thinking ? AB_PATIO_DM_POLL_FAST_MS : AB_PATIO_DM_POLL_MS;
}

bool ab_patio_voice_ack_parse(const char *json, size_t len, int status, bool *thinking_out)
{
    if (thinking_out) { *thinking_out = false; }
    if (status != 201 || !json || !len || len > AB_PATIO_HTTP_CAP || !utf8(json, len)) {
        return false;
    }
    reader r = {json, json + len};
    if (!take(&r, '{')) { return false; }
    bool ok_seen = false;
    bool thinking = false;
    if (!take(&r, '}')) {
        do {
            char k[20];
            if (!key(&r, k, sizeof k)) { return false; }
            if (!strcmp(k, "error")) { return false; }
            if (!strcmp(k, "ok")) {
                if (!literal(&r, "true")) { return false; }
                ok_seen = true;
            } else if (!strcmp(k, "thinking")) {
                thinking = literal(&r, "true");
                if (!thinking && !literal(&r, "false")) { return false; }
            } else if (!skip(&r, 0)) {
                return false;
            }
        } while (take(&r, ','));
        if (!take(&r, '}')) { return false; }
    }
    ws(&r);
    if (r.p != r.end || !ok_seen) { return false; }
    if (thinking_out) { *thinking_out = thinking; }
    return true;
}
