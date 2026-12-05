/* Host unit tests for escuchar-if-v1 pure-C logic (ABEC v1, CRC32, RFC1918 allowlist, X-AB-Mac HMAC-SHA256, Omi BLE frag). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_escuchar_abec.h"

static uint16_t rd_u16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int main(void)
{
    /* 1. CRC32 standard test vector ("123456789" -> 0xCBF43926) */
    assert(ab_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);

    /* 2. ABEC v1 binary layout */
    uint8_t *buf = (uint8_t *)malloc(AB_ABEC_MAX_CHUNK_LEN);
    assert(buf != NULL);
    ab_abec_builder_t b;
    ab_abec_init(&b, buf, AB_ABEC_MAX_CHUNK_LEN);
    const uint8_t f0[5] = { 0x11, 0x22, 0x33, 0x44, 0x55 };
    const uint8_t f1[3] = { 0xaa, 0xbb, 0xcc };
    assert(ab_abec_append(&b, 42, 0, f0, sizeof f0));
    assert(ab_abec_append(&b, 43, AB_ABEC_FLAG_BUDDY_TTS, f1, sizeof f1));
    assert(!ab_abec_append(&b, 44, 0, f0, 0));     /* empty rejected */
    assert(!ab_abec_append(&b, 44, 0, f0, 161));   /* > 160 B rejected */

    size_t n = ab_abec_finalize(&b);
    assert(n == 16 + (6 + 5) + (6 + 3));
    assert(memcmp(buf, "ABEC", 4) == 0);
    assert(rd_u16(buf + 4) == 1);
    assert(rd_u16(buf + 6) == 2);
    assert(rd_u16(buf + 8) == 0);
    assert(rd_u16(buf + 10) == 0);
    assert(rd_u32(buf + 12) == ab_crc32(buf + 16, n - 16));
    assert(rd_u16(buf + 16) == 42);
    assert(rd_u16(buf + 18) == 5);
    assert(buf[20] == 0 && buf[21] == 0);
    assert(memcmp(buf + 22, f0, 5) == 0);
    assert(rd_u16(buf + 27) == 43);
    assert(rd_u16(buf + 29) == 3);
    assert(buf[31] == AB_ABEC_FLAG_BUDDY_TTS && buf[32] == 0);
    assert(memcmp(buf + 33, f1, 3) == 0);
    free(buf);

    /* 3. Strict RFC1918 LAN-only URL allowlist */
    assert(ab_escuchar_url_allowed("http://192.168.1.50:7420"));
    assert(ab_escuchar_url_allowed("http://10.0.0.2:7420"));
    assert(ab_escuchar_url_allowed("http://172.16.0.1:7420"));
    assert(ab_escuchar_url_allowed("http://172.31.255.254"));
    assert(!ab_escuchar_url_allowed("http://172.15.0.1:7420"));
    assert(!ab_escuchar_url_allowed("http://172.32.0.1:7420"));
    assert(!ab_escuchar_url_allowed("http://127.0.0.1:7420"));
    assert(!ab_escuchar_url_allowed("http://8.8.8.8:7420"));
    assert(!ab_escuchar_url_allowed("https://192.168.1.50:7420"));
    assert(!ab_escuchar_url_allowed("http://xiaozhi.me:7420"));
    assert(!ab_escuchar_url_allowed("http://api.tenclass.net/xiaozhi/ota/"));
    assert(!ab_escuchar_url_allowed("http://192.168.1.50:7420/extra"));
    assert(!ab_escuchar_url_allowed("http://192.168.1.50:0"));
    assert(!ab_escuchar_url_allowed("http://192.168.1.50:70000"));
    assert(!ab_escuchar_url_allowed("http://user@192.168.1.50:7420"));
    assert(!ab_escuchar_url_allowed("http://192.168.1.0:7420"));
    assert(!ab_escuchar_url_allowed("http://192.168.1.255:7420"));

    /* 3b. 64-hex -> 32 raw bytes decoding */
    uint8_t raw32[32];
    assert(ab_hex_decode_32("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", raw32));
    assert(raw32[0] == 0x00 && raw32[15] == 0x0f && raw32[31] == 0x1f);
    assert(!ab_hex_decode_32("short", raw32));
    assert(!ab_hex_decode_32("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", raw32));

    /* 4. SHA-256 & X-AB-Mac HMAC-SHA256 */
    char h[65];
    ab_sha256_hex((const uint8_t *)"", 0, h);
    assert(strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    ab_escuchar_hmac_hex((const uint8_t *)"secret-key", 10, "PUT", "/v1/escuchar/sessions/s1/chunks/0",
                         (const uint8_t *)"abc", 3, h);
    /* Print so test runner cross-checks against Python hmac/hashlib */
    printf("HMAC_CHECK=%s\n", h);

    /* 5. Session ID format */
    char sid[32];
    ab_escuchar_format_session_id(2026, 12, 4, 15, 30, 5, 0x0a3f, sid, sizeof sid);
    assert(strcmp(sid, "esc-20261204T153005Z-0a3f") == 0);

    /* 6. Omi BLE fragmentation */
    uint8_t opus[45];
    for (int i = 0; i < 45; i++) opus[i] = (uint8_t)(i + 1);
    uint8_t out[20];
    size_t off = 0;
    size_t p0 = ab_escuchar_omi_pack_frag(300, 0, opus, sizeof opus, &off, 20, out, sizeof out);
    assert(p0 == 20 && rd_u16(out) == 300 && out[2] == 0 && out[3] == 1 && off == 17);
    size_t p1 = ab_escuchar_omi_pack_frag(300, 1, opus, sizeof opus, &off, 20, out, sizeof out);
    assert(p1 == 20 && rd_u16(out) == 300 && out[2] == 1 && out[3] == 18 && off == 34);
    size_t p2 = ab_escuchar_omi_pack_frag(300, 2, opus, sizeof opus, &off, 20, out, sizeof out);
    assert(p2 == 3 + 11 && rd_u16(out) == 300 && out[2] == 2 && out[3] == 35 && off == 45);
    assert(ab_escuchar_omi_pack_frag(300, 3, opus, sizeof opus, &off, 20, out, sizeof out) == 0);

    printf("ALL ESCUCHAR UNIT TESTS PASSED\n");
    return 0;
}
