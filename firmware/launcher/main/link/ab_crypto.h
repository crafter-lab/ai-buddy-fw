/* ai-buddy hub link: small portable crypto (SHA-256, HMAC-SHA256, X25519). Own code, no dependencies, so the same file builds
 * on the ESP32-S3 and in host tests. Not constant-time-audited beyond the X25519 ladder (which is branch-free on secrets). */
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; size_t n; } ab_sha256_t;
void ab_sha256_init(ab_sha256_t *c);
void ab_sha256_update(ab_sha256_t *c, const void *d, size_t n);
void ab_sha256_final(ab_sha256_t *c, uint8_t out[32]);
void ab_sha256(const void *d, size_t n, uint8_t out[32]);
/* HMAC over the concatenation of up to 4 parts (NULL parts are skipped). */
void ab_hmac_sha256(const uint8_t *key, size_t klen, const void *p1, size_t n1, const void *p2, size_t n2,
                    const void *p3, size_t n3, const void *p4, size_t n4, uint8_t out[32]);
/* X25519 (RFC 7748). Returns 0, or -1 if the shared secret is all zero. */
int ab_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
void ab_x25519_base(uint8_t pub[32], const uint8_t scalar[32]);
/* Constant-time compare, 0 when equal. */
int ab_ct_neq(const void *a, const void *b, size_t n);
#ifdef __cplusplus
}
#endif
