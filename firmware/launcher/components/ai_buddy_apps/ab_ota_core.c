/* Pure-C testable OTA core implementation. */
#include "ab_ota_core.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool parse_u16_part(const char **pp, uint16_t *out)
{
    const char *p = *pp;
    if (*p < '0' || *p > '9') {
        return false;
    }
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') {
        return false;
    }
    uint32_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (uint32_t)(*p - '0');
        if (v > 65535u) {
            return false;
        }
        p++;
    }
    *out = (uint16_t)v;
    *pp = p;
    return true;
}

bool ab_ota_ver_parse(const char *s, ab_ota_ver_t *out)
{
    if (!s || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char *p = s;
    const char *prefix = "ai-buddy-launcher-";
    size_t plen = strlen(prefix);
    if (!strncmp(p, prefix, plen)) {
        p += plen;
    }
    if (*p == 'v' || *p == 'V') {
        p++;
    }
    if (!parse_u16_part(&p, &out->major)) return false;
    if (*p++ != '.') return false;
    if (!parse_u16_part(&p, &out->minor)) return false;
    if (*p++ != '.') return false;
    if (!parse_u16_part(&p, &out->patch)) return false;
    if (*p == '.') {
        p++;
        if (!parse_u16_part(&p, &out->rev)) return false;
    }
    if (*p == '-') {
        out->prerelease = true;
        p++;
        if (!*p) return false;
        while (*p && *p != '+') {
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') {
                return false;
            }
            p++;
        }
    }
    if (*p == '+') {
        p++;
        if (!*p) return false;
        while (*p) {
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') {
                return false;
            }
            p++;
        }
    }
    return *p == '\0';
}

int ab_ota_ver_cmp(const ab_ota_ver_t *a, const ab_ota_ver_t *b)
{
    if (a->major != b->major) return a->major < b->major ? -1 : 1;
    if (a->minor != b->minor) return a->minor < b->minor ? -1 : 1;
    if (a->patch != b->patch) return a->patch < b->patch ? -1 : 1;
    if (a->rev != b->rev) return a->rev < b->rev ? -1 : 1;
    if (a->prerelease != b->prerelease) return a->prerelease ? -1 : 1;
    return 0;
}

bool ab_ota_ver_cmp_str(const char *a, const char *b, int *out_cmp)
{
    ab_ota_ver_t va, vb;
    if (!out_cmp || !ab_ota_ver_parse(a, &va) || !ab_ota_ver_parse(b, &vb)) {
        return false;
    }
    *out_cmp = ab_ota_ver_cmp(&va, &vb);
    return true;
}

bool ab_ota_sha256_valid(const char *hex)
{
    if (!hex) return false;
    size_t n = 0;
    for (; hex[n]; n++) {
        unsigned char c = (unsigned char)hex[n];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
        if (n >= AB_OTA_SHA256_HEX_LEN) {
            return false;
        }
    }
    return n == AB_OTA_SHA256_HEX_LEN;
}

bool ab_ota_sha256_eq(const char *a, const char *b)
{
    if (!ab_ota_sha256_valid(a) || !ab_ota_sha256_valid(b)) {
        return false;
    }
    unsigned char diff = 0;
    for (size_t i = 0; i < AB_OTA_SHA256_HEX_LEN; i++) {
        unsigned char ca = (unsigned char)tolower((unsigned char)a[i]);
        unsigned char cb = (unsigned char)tolower((unsigned char)b[i]);
        diff |= (unsigned char)(ca ^ cb);
    }
    return diff == 0;
}

bool ab_ota_hex_encode(const uint8_t digest[32], char *out, size_t out_sz)
{
    static const char kHex[] = "0123456789abcdef";
    if (!digest || !out || out_sz < AB_OTA_SHA256_HEX_LEN + 1) {
        return false;
    }
    for (int i = 0; i < 32; i++) {
        out[i * 2] = kHex[(digest[i] >> 4) & 0x0f];
        out[i * 2 + 1] = kHex[digest[i] & 0x0f];
    }
    out[64] = '\0';
    return true;
}

static bool parse_dec_range(const char *p, const char *end, unsigned max, unsigned *out)
{
    if (p == end || (end - p > 1 && *p == '0')) {
        return false;
    }
    unsigned n = 0;
    while (p < end) {
        if (*p < '0' || *p > '9') return false;
        n = n * 10u + (unsigned)(*p++ - '0');
        if (n > max) return false;
    }
    *out = n;
    return true;
}

typedef struct {
    bool tls;
    char host[AB_OTA_URL_MAX];
    unsigned port;
    bool numeric_ipv4;
} parsed_origin_t;

static bool parse_url_origin(const char *url, parsed_origin_t *out)
{
    if (!url || !out) return false;
    size_t ulen = strlen(url);
    if (ulen == 0 || ulen >= AB_OTA_URL_MAX) return false;
    for (size_t i = 0; i < ulen; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20 || c >= 0x7f) return false;
    }
    bool tls = !strncmp(url, "https://", 8);
    if (!tls && strncmp(url, "http://", 7) != 0) {
        return false;
    }
    const char *p = url + (tls ? 8 : 7);
    size_t n = 0, label = 0;
    bool numeric = true;
    while (*p && *p != ':' && *p != '/') {
        if (*p == '@' || *p == '?' || *p == '#') {
            return false; /* reject userinfo or authority confusion */
        }
        char c = *p++;
        if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
        if (c == '.') {
            if (!label || out->host[n - 1] == '-') return false;
            label = 0;
        } else {
            if (c < '0' || c > '9') {
                if (!(c >= 'a' && c <= 'z') && !(label && c == '-')) {
                    return false;
                }
                numeric = false;
            }
            if (++label > 63) return false;
        }
        if (n + 1 >= sizeof(out->host)) return false;
        out->host[n++] = c;
    }
    if (!label || out->host[n - 1] == '-') return false;
    out->host[n] = '\0';

    unsigned port = tls ? 443u : 80u;
    if (*p == ':') {
        const char *start = ++p;
        while (*p && *p != '/') p++;
        if (!parse_dec_range(start, p, 65535u, &port) || port == 0) {
            return false;
        }
    }
    if (*p && *p != '/') {
        return false;
    }

    out->tls = tls;
    out->port = port;
    out->numeric_ipv4 = numeric;
    return true;
}

bool ab_ota_url_valid(const char *url)
{
    parsed_origin_t o;
    if (!parse_url_origin(url, &o)) {
        return false;
    }
    size_t n = strlen(o.host);
    if (!o.numeric_ipv4) {
        if (o.tls) return true;
        return (n > 6 && !strcmp(o.host + n - 6, ".local")) ||
               (n > 7 && !strcmp(o.host + n - 7, ".ts.net"));
    }
    unsigned a[4];
    const char *p = o.host;
    for (int i = 0; i < 4; i++) {
        const char *end = p + strcspn(p, ".");
        if (!parse_dec_range(p, end, 255u, &a[i]) || ((*end == '.') != (i < 3))) {
            return false;
        }
        p = end + 1;
    }
    if (o.tls) return true;
    return a[3] != 0 && a[3] != 255 &&
           (a[0] == 10 ||
            (a[0] == 172 && a[1] >= 16 && a[1] <= 31) ||
            (a[0] == 192 && a[1] == 168) ||
            (a[0] == 100 && a[1] >= 64 && a[1] <= 127));
}

bool ab_ota_resolve_url(const char *base_url, const char *ref_url, char *out, size_t out_sz)
{
    if (!ref_url || !out || out_sz == 0) return false;
    if (ref_url[0] == '/') {
        if (!base_url || ref_url[1] == '/') {
            return false; /* reject protocol-relative //host */
        }
        parsed_origin_t bo;
        if (!parse_url_origin(base_url, &bo)) {
            return false;
        }
        const char *scheme = bo.tls ? "https" : "http";
        bool default_port = (bo.tls && bo.port == 443u) || (!bo.tls && bo.port == 80u);
        int w = default_port
            ? snprintf(out, out_sz, "%s://%s%s", scheme, bo.host, ref_url)
            : snprintf(out, out_sz, "%s://%s:%u%s", scheme, bo.host, bo.port, ref_url);
        if (w < 0 || (size_t)w >= out_sz) {
            out[0] = '\0';
            return false;
        }
        return ab_ota_url_valid(out);
    }
    size_t rlen = strlen(ref_url);
    if (rlen >= out_sz) return false;
    memcpy(out, ref_url, rlen + 1);
    return ab_ota_url_valid(out);
}

bool ab_ota_same_origin(const char *url_a, const char *url_b)
{
    parsed_origin_t a, b;
    if (!parse_url_origin(url_a, &a) || !parse_url_origin(url_b, &b)) {
        return false;
    }
    return a.tls == b.tls && a.port == b.port && strcmp(a.host, b.host) == 0;
}

/* ---- Minimal bounded JSON parser for flat OTA manifest object ---- */

typedef struct {
    const char *s;
    size_t len;
    size_t pos;
} jcur_t;

static void j_ws(jcur_t *c)
{
    while (c->pos < c->len) {
        char ch = c->s[c->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') c->pos++;
        else break;
    }
}

static bool j_str(jcur_t *c, char *out, size_t out_sz)
{
    j_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '"') return false;
    c->pos++;
    size_t w = 0;
    while (c->pos < c->len) {
        char ch = c->s[c->pos++];
        if (ch == '"') {
            if (out && out_sz > 0) out[w] = '\0';
            return true;
        }
        if ((unsigned char)ch < 0x20) return false;
        if (ch == '\\') {
            if (c->pos >= c->len) return false;
            char esc = c->s[c->pos++];
            switch (esc) {
            case '"': case '\\': case '/': ch = esc; break;
            case 'n': ch = '\n'; break;
            case 'r': ch = '\r'; break;
            case 't': ch = '\t'; break;
            case 'b': ch = '\b'; break;
            case 'f': ch = '\f'; break;
            case 'u':
                if (c->pos + 4 > c->len) return false;
                for (int i = 0; i < 4; i++) {
                    if (!isxdigit((unsigned char)c->s[c->pos + (size_t)i])) return false;
                }
                c->pos += 4;
                ch = '?';
                break;
            default:
                return false;
            }
        }
        if (out && out_sz > 0 && w + 1 < out_sz) {
            out[w++] = ch;
        }
    }
    return false;
}

static bool j_u32(jcur_t *c, uint32_t *out)
{
    j_ws(c);
    if (c->pos >= c->len) return false;
    char ch = c->s[c->pos];
    if (ch < '0' || ch > '9') return false;
    if (ch == '0' && c->pos + 1 < c->len && c->s[c->pos + 1] >= '0' && c->s[c->pos + 1] <= '9') {
        return false;
    }
    uint64_t v = 0;
    while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') {
        v = v * 10u + (uint64_t)(c->s[c->pos++] - '0');
        if (v > 0xffffffffu) return false;
    }
    *out = (uint32_t)v;
    return true;
}

static bool j_skip(jcur_t *c, int depth)
{
    if (depth > 8) return false;
    j_ws(c);
    if (c->pos >= c->len) return false;
    char ch = c->s[c->pos];
    if (ch == '"') {
        return j_str(c, NULL, 0);
    }
    if (ch == '{') {
        c->pos++;
        j_ws(c);
        if (c->pos < c->len && c->s[c->pos] == '}') { c->pos++; return true; }
        for (;;) {
            if (!j_str(c, NULL, 0)) return false;
            j_ws(c);
            if (c->pos >= c->len || c->s[c->pos++] != ':') return false;
            if (!j_skip(c, depth + 1)) return false;
            j_ws(c);
            if (c->pos >= c->len) return false;
            if (c->s[c->pos] == ',') { c->pos++; continue; }
            if (c->s[c->pos] == '}') { c->pos++; return true; }
            return false;
        }
    }
    if (ch == '[') {
        c->pos++;
        j_ws(c);
        if (c->pos < c->len && c->s[c->pos] == ']') { c->pos++; return true; }
        for (;;) {
            if (!j_skip(c, depth + 1)) return false;
            j_ws(c);
            if (c->pos >= c->len) return false;
            if (c->s[c->pos] == ',') { c->pos++; continue; }
            if (c->s[c->pos] == ']') { c->pos++; return true; }
            return false;
        }
    }
    if (c->len - c->pos >= 4 && !memcmp(c->s + c->pos, "true", 4)) { c->pos += 4; return true; }
    if (c->len - c->pos >= 5 && !memcmp(c->s + c->pos, "false", 5)) { c->pos += 5; return true; }
    if (c->len - c->pos >= 4 && !memcmp(c->s + c->pos, "null", 4)) { c->pos += 4; return true; }
    if (ch == '-' || (ch >= '0' && ch <= '9')) {
        if (ch == '-') c->pos++;
        if (c->pos >= c->len || c->s[c->pos] < '0' || c->s[c->pos] > '9') return false;
        while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        if (c->pos < c->len && c->s[c->pos] == '.') {
            c->pos++;
            if (c->pos >= c->len || c->s[c->pos] < '0' || c->s[c->pos] > '9') return false;
            while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        }
        if (c->pos < c->len && (c->s[c->pos] == 'e' || c->s[c->pos] == 'E')) {
            c->pos++;
            if (c->pos < c->len && (c->s[c->pos] == '+' || c->s[c->pos] == '-')) c->pos++;
            if (c->pos >= c->len || c->s[c->pos] < '0' || c->s[c->pos] > '9') return false;
            while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        }
        return true;
    }
    return false;
}

bool ab_ota_manifest_parse(const char *json, size_t len, uint32_t max_part_bytes, ab_ota_manifest_t *out)
{
    if (!json || !out || len == 0 || max_part_bytes == 0) return false;
    memset(out, 0, sizeof(*out));

    jcur_t c = { json, len, 0 };
    j_ws(&c);
    if (c.pos >= c.len || c.s[c.pos++] != '{') return false;
    j_ws(&c);
    if (c.pos >= c.len || c.s[c.pos] == '}') return false;

    bool has_ver = false, has_size = false, has_sha = false, has_url = false;
    for (;;) {
        char key[32];
        if (!j_str(&c, key, sizeof(key))) goto fail;
        j_ws(&c);
        if (c.pos >= c.len || c.s[c.pos++] != ':') goto fail;

        if (!strcmp(key, "version")) {
            if (!j_str(&c, out->version, sizeof(out->version))) goto fail;
            has_ver = true;
        } else if (!strcmp(key, "build_variant")) {
            if (!j_str(&c, out->build_variant, sizeof(out->build_variant))) goto fail;
        } else if (!strcmp(key, "size")) {
            if (!j_u32(&c, &out->size)) goto fail;
            has_size = true;
        } else if (!strcmp(key, "sha256")) {
            if (!j_str(&c, out->sha256, sizeof(out->sha256))) goto fail;
            has_sha = true;
        } else if (!strcmp(key, "url")) {
            if (!j_str(&c, out->url, sizeof(out->url))) goto fail;
            has_url = true;
        } else if (!strcmp(key, "notes")) {
            if (!j_str(&c, out->notes, sizeof(out->notes))) goto fail;
        } else {
            if (!j_skip(&c, 0)) goto fail;
        }

        j_ws(&c);
        if (c.pos >= c.len) goto fail;
        if (c.s[c.pos] == ',') { c.pos++; continue; }
        if (c.s[c.pos] == '}') { c.pos++; break; }
        goto fail;
    }
    j_ws(&c);
    if (c.pos != c.len) goto fail;

    if (!has_ver || !has_size || !has_sha || !has_url) goto fail;

    ab_ota_ver_t v;
    if (!ab_ota_ver_parse(out->version, &v)) goto fail;
    if (out->size == 0 || out->size > max_part_bytes || out->size > AB_OTA_SLOT_MAX_BYTES) goto fail;
    if (!ab_ota_sha256_valid(out->sha256)) goto fail;
    for (size_t i = 0; i < AB_OTA_SHA256_HEX_LEN; i++) {
        out->sha256[i] = (char)tolower((unsigned char)out->sha256[i]);
    }
    if (out->url[0] == '/') {
        if (out->url[1] == '/' || out->url[1] == '\0') goto fail;
    } else if (!ab_ota_url_valid(out->url)) {
        goto fail;
    }
    return true;

fail:
    memset(out, 0, sizeof(*out));
    return false;
}

bool ab_ota_can_install(bool wifi_ok, int battery_pct, bool charging,
                        uint32_t image_size, uint32_t part_size,
                        const char *sha256, char *err_out, size_t err_sz)
{
    if (err_out && err_sz > 0) err_out[0] = '\0';
    if (!wifi_ok) {
        if (err_out && err_sz) snprintf(err_out, err_sz, "Sin Wi-Fi");
        return false;
    }
    if (!charging && battery_pct < AB_OTA_MIN_BATTERY_PCT) {
        if (err_out && err_sz) snprintf(err_out, err_sz, "Bateria < %d%% o desconocida (USB)", AB_OTA_MIN_BATTERY_PCT);
        return false;
    }
    if (image_size == 0 || image_size > part_size || image_size > AB_OTA_SLOT_MAX_BYTES) {
        if (err_out && err_sz) snprintf(err_out, err_sz, "Tamano fuera de particion");
        return false;
    }
    if (!ab_ota_sha256_valid(sha256)) {
        if (err_out && err_sz) snprintf(err_out, err_sz, "SHA-256 invalido");
        return false;
    }
    return true;
}
