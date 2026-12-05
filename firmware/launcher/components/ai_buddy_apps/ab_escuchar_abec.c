#include "ab_escuchar_abec.h"
#include <stdio.h>
#include <string.h>

static void put_u16_le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFFu); p[1] = (uint8_t)(v >> 8); }
static void put_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu); p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu); p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

uint32_t ab_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void ab_abec_init(ab_abec_builder_t *b, uint8_t *buf, size_t cap)
{
    if (!b) return;
    b->buf = buf;
    b->cap = cap;
    ab_abec_reset(b);
}

void ab_abec_reset(ab_abec_builder_t *b)
{
    if (!b) return;
    b->frame_count = 0;
    b->len = (b->buf && b->cap >= AB_ABEC_HDR_LEN) ? AB_ABEC_HDR_LEN : 0;
}

bool ab_abec_append(ab_abec_builder_t *b, uint16_t packet_number, uint8_t flags, const uint8_t *opus, uint16_t opus_len)
{
    if (!b || !b->buf || b->len < AB_ABEC_HDR_LEN) return false;
    if (b->frame_count >= AB_ABEC_MAX_FRAMES) return false;
    if (!opus || opus_len == 0 || opus_len > AB_ABEC_MAX_OPUS_BYTES) return false;
    size_t need = (size_t)AB_ABEC_FRAME_HDR_LEN + opus_len;
    if (b->len + need > b->cap) return false;

    uint8_t *p = b->buf + b->len;
    put_u16_le(p + 0, packet_number);
    put_u16_le(p + 2, opus_len);
    p[4] = (uint8_t)(flags & AB_ABEC_FLAG_BUDDY_TTS);
    p[5] = 0;
    memcpy(p + 6, opus, opus_len);
    b->len += need;
    b->frame_count++;
    return true;
}

size_t ab_abec_finalize(ab_abec_builder_t *b)
{
    if (!b || !b->buf || b->frame_count == 0 || b->len <= AB_ABEC_HDR_LEN) return 0;
    b->buf[0] = 'A'; b->buf[1] = 'B'; b->buf[2] = 'E'; b->buf[3] = 'C';
    put_u16_le(b->buf + 4, 1);                /* version = 1 */
    put_u16_le(b->buf + 6, b->frame_count);   /* frame_count */
    put_u16_le(b->buf + 8, 0);                /* chunk_flags */
    put_u16_le(b->buf + 10, 0);               /* reserved */
    uint32_t crc = ab_crc32(b->buf + AB_ABEC_HDR_LEN, b->len - AB_ABEC_HDR_LEN);
    put_u32_le(b->buf + 12, crc);
    return b->len;
}

/* ---- Strict RFC1918 LAN-only URL allowlist ---- */
static bool parse_u8(const char **pp, uint8_t *out)
{
    const char *p = *pp;
    if (*p < '0' || *p > '9') return false;
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') return false;   /* reject ambiguous octal/leading zeros */
    unsigned v = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (unsigned)(*p - '0');
        if (v > 255u) return false;
        p++; digits++;
    }
    if (digits == 0) return false;
    *pp = p;
    *out = (uint8_t)v;
    return true;
}

bool ab_escuchar_url_allowed(const char *url)
{
    if (!url) return false;
    /* Defense in depth: never allow xiaozhi or whitespace/credentials/paths */
    if (strstr(url, "xiaozhi") != NULL || strstr(url, "XIAOZHI") != NULL) return false;
    if (strncmp(url, "http://", 7) != 0) return false;
    const char *p = url + 7;
    uint8_t a = 0, b = 0, c = 0, d = 0;
    if (!parse_u8(&p, &a) || *p++ != '.') return false;
    if (!parse_u8(&p, &b) || *p++ != '.') return false;
    if (!parse_u8(&p, &c) || *p++ != '.') return false;
    if (!parse_u8(&p, &d)) return false;

    if (*p == ':') {
        p++;
        if (*p < '1' || *p > '9') return false;
        unsigned port = 0;
        while (*p >= '0' && *p <= '9') {
            port = port * 10u + (unsigned)(*p - '0');
            if (port > 65535u) return false;
            p++;
        }
        if (port == 0 || port > 65535u) return false;
    }
    if (*p != '\0') return false;   /* no path, query, fragment, userinfo, or trailing slash */

    /* RFC1918 private IPv4 host addresses only (reject .0 network and .255 broadcast) */
    if (d == 0u || d == 255u) return false;
    if (a == 10u) return true;
    if (a == 172u && b >= 16u && b <= 31u) return true;
    if (a == 192u && b == 168u) return true;
    return false;
}

/* ---- Minimal self-contained FIPS 180-4 SHA-256 + RFC 2104 HMAC-SHA256 ---- */
typedef struct {
    uint32_t state[8];
    uint64_t count;
    uint8_t buf[64];
} sha256_ctx_t;

static const uint32_t kSha256K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t rotr32(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }

static void sha256_transform(sha256_ctx_t *c, const uint8_t blk[64])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
               ((uint32_t)blk[i * 4 + 2] << 8) | (uint32_t)blk[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = c->state[0], b = c->state[1], cv = c->state[2], d = c->state[3];
    uint32_t e = c->state[4], f = c->state[5], g = c->state[6], h = c->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + kSha256K[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & cv) ^ (b & cv);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = cv; cv = b; b = a; a = t1 + t2;
    }
    c->state[0] += a; c->state[1] += b; c->state[2] += cv; c->state[3] += d;
    c->state[4] += e; c->state[5] += f; c->state[6] += g; c->state[7] += h;
}

static void sha256_init(sha256_ctx_t *c)
{
    c->state[0] = 0x6a09e667u; c->state[1] = 0xbb67ae85u; c->state[2] = 0x3c6ef372u; c->state[3] = 0xa54ff53au;
    c->state[4] = 0x510e527fu; c->state[5] = 0x9b05688cu; c->state[6] = 0x1f83d9abu; c->state[7] = 0x5be0cd19u;
    c->count = 0;
}

static void sha256_update(sha256_ctx_t *c, const uint8_t *data, size_t len)
{
    size_t idx = (size_t)(c->count & 63u);
    c->count += len;
    if (idx && idx + len >= 64) {
        memcpy(c->buf + idx, data, 64 - idx);
        sha256_transform(c, c->buf);
        data += (64 - idx);
        len -= (64 - idx);
        idx = 0;
    }
    while (len >= 64) {
        sha256_transform(c, data);
        data += 64;
        len -= 64;
    }
    if (len > 0) memcpy(c->buf + idx, data, len);
}

static void sha256_final(sha256_ctx_t *c, uint8_t out[32])
{
    uint64_t bits = c->count * 8u;
    size_t idx = (size_t)(c->count & 63u);
    c->buf[idx++] = 0x80u;
    if (idx > 56) {
        memset(c->buf + idx, 0, 64 - idx);
        sha256_transform(c, c->buf);
        idx = 0;
    }
    memset(c->buf + idx, 0, 56 - idx);
    for (int i = 0; i < 8; i++) c->buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_transform(c, c->buf);
    for (int i = 0; i < 8; i++) {
        out[i * 4 + 0] = (uint8_t)(c->state[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(c->state[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(c->state[i] >> 8);
        out[i * 4 + 3] = (uint8_t)(c->state[i] & 0xFFu);
    }
}

static void bytes_to_hex(const uint8_t *in, size_t n, char *out)
{
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = hx[in[i] >> 4];
        out[i * 2 + 1] = hx[in[i] & 0x0Fu];
    }
    out[n * 2] = '\0';
}

void ab_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])
{
    sha256_ctx_t ctx;
    uint8_t dig[32];
    sha256_init(&ctx);
    if (data && len) sha256_update(&ctx, data, len);
    sha256_final(&ctx, dig);
    bytes_to_hex(dig, 32, out_hex);
}

void ab_zeroize(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--) *v++ = 0;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ab_hex_decode_32(const char *hex64, uint8_t out[32])
{
    if (!hex64 || !out || strlen(hex64) != 64) return false;
    for (int i = 0; i < 32; i++) {
        int hi = hex_nibble(hex64[i * 2]);
        int lo = hex_nibble(hex64[i * 2 + 1]);
        if (hi < 0 || lo < 0) { ab_zeroize(out, 32); return false; }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

void ab_escuchar_hmac_hex(const uint8_t *key, size_t key_len,
                          const char *method, const char *path,
                          const uint8_t *body, size_t body_len,
                          char out_hex[65])
{
    char body_hex[65];
    ab_sha256_hex(body, body_len, body_hex);

    uint8_t kblk[64];
    memset(kblk, 0, sizeof kblk);
    if (key && key_len > 64) {
        sha256_ctx_t kc;
        sha256_init(&kc);
        sha256_update(&kc, key, key_len);
        sha256_final(&kc, kblk);
        ab_zeroize(&kc, sizeof kc);
    } else if (key && key_len > 0) {
        memcpy(kblk, key, key_len);
    }

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) { ipad[i] = kblk[i] ^ 0x36u; opad[i] = kblk[i] ^ 0x5cu; }

    sha256_ctx_t inner;
    uint8_t inner_dig[32];
    sha256_init(&inner);
    sha256_update(&inner, ipad, 64);
    if (method) sha256_update(&inner, (const uint8_t *)method, strlen(method));
    sha256_update(&inner, (const uint8_t *)"\n", 1);
    if (path) sha256_update(&inner, (const uint8_t *)path, strlen(path));
    sha256_update(&inner, (const uint8_t *)"\n", 1);
    sha256_update(&inner, (const uint8_t *)body_hex, 64);
    sha256_final(&inner, inner_dig);

    sha256_ctx_t outer;
    uint8_t mac[32];
    sha256_init(&outer);
    sha256_update(&outer, opad, 64);
    sha256_update(&outer, inner_dig, 32);
    sha256_final(&outer, mac);

    bytes_to_hex(mac, 32, out_hex);
    ab_zeroize(kblk, sizeof kblk);
    ab_zeroize(ipad, sizeof ipad);
    ab_zeroize(opad, sizeof opad);
    ab_zeroize(&inner, sizeof inner);
    ab_zeroize(&outer, sizeof outer);
    ab_zeroize(inner_dig, sizeof inner_dig);
}

void ab_escuchar_format_session_id(int year, int mon, int mday, int hour, int min, int sec,
                                   uint16_t rand16, char *out, size_t out_sz)
{
    if (!out || out_sz < 28) return;
    snprintf(out, out_sz, "esc-%04d%02d%02dT%02d%02d%02dZ-%04x",
             year, mon, mday, hour, min, sec, (unsigned)rand16);
}

size_t ab_escuchar_omi_pack_frag(uint16_t packet_number, uint8_t index,
                                 const uint8_t *opus, size_t opus_len,
                                 size_t *offset_io, size_t max_notify_len,
                                 uint8_t *out, size_t out_cap)
{
    if (!opus || !offset_io || !out || max_notify_len < 4 || out_cap < 4) return 0;
    size_t off = *offset_io;
    if (off >= opus_len) return 0;
    size_t lim = max_notify_len < out_cap ? max_notify_len : out_cap;
    size_t take = opus_len - off;
    if (take > lim - 3) take = lim - 3;
    put_u16_le(out + 0, packet_number);
    out[2] = index;
    memcpy(out + 3, opus + off, take);
    *offset_io = off + take;
    return 3 + take;
}
