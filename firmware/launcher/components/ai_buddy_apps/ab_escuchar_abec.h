/* ai-buddy 0.5.0: Modo Escuchar pure-C protocol helpers (escuchar-if-v1, host-testable).
 * - ABEC v1 binary chunk packer & CRC32 (IEEE 802.3)
 * - Strict RFC1918 LAN-only URL allowlist (blocks internet, DNS, loopback, and xiaozhi.me)
 * - SHA-256 & HMAC-SHA256 for X-AB-Mac ("METHOD\nPATH\n<sha256-hex-lower>")
 * - Session ID formatting ("esc-YYYYMMDDTHHMMSSZ-<4hex>") & Omi BLE packet fragmentation. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_ABEC_HDR_LEN        16
#define AB_ABEC_MAX_FRAMES     250
#define AB_ABEC_MAX_OPUS_BYTES 160
#define AB_ABEC_FRAME_HDR_LEN  6
#define AB_ABEC_MAX_CHUNK_LEN  (AB_ABEC_HDR_LEN + AB_ABEC_MAX_FRAMES * (AB_ABEC_FRAME_HDR_LEN + AB_ABEC_MAX_OPUS_BYTES))

#define AB_ABEC_FLAG_BUDDY_TTS 0x01u

typedef struct {
    uint8_t *buf;        /* caller-owned buffer of size >= AB_ABEC_MAX_CHUNK_LEN */
    size_t cap;
    size_t len;          /* current byte length including 16-byte header */
    uint16_t frame_count;
} ab_abec_builder_t;

void ab_abec_init(ab_abec_builder_t *b, uint8_t *buf, size_t cap);
void ab_abec_reset(ab_abec_builder_t *b);
bool ab_abec_append(ab_abec_builder_t *b, uint16_t packet_number, uint8_t flags, const uint8_t *opus, uint16_t opus_len);
/* Finalizes header (magic, version=1, frame_count, crc32) and returns total byte size, or 0 if empty. */
size_t ab_abec_finalize(ab_abec_builder_t *b);
uint32_t ab_crc32(const uint8_t *data, size_t len);

/* Strict RFC1918 IPv4 LAN-only URL check: accepts ONLY "http://<10.x|172.16-31.x|192.168.x>[:port]".
 * Rejects hostnames, https, paths/queries, loopback, link-local, public IPs, and anything mentioning xiaozhi. */
bool ab_escuchar_url_allowed(const char *url);

/* Lowercase hex SHA-256 (out_hex must hold >= 65 bytes). */
void ab_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);

/* Exact X-AB-Mac header value: HMAC-SHA256(key, "METHOD\nPATH\n<sha256_hex(body)>") in lowercase hex. */
void ab_escuchar_hmac_hex(const uint8_t *key, size_t key_len,
                          const char *method, const char *path,
                          const uint8_t *body, size_t body_len,
                          char out_hex[65]);

/* Strictly decodes 64 hex chars (case-insensitive) into 32 raw bytes. Returns false on any invalid input. */
bool ab_hex_decode_32(const char *hex64, uint8_t out[32]);

/* Volatile zeroization that cannot be eliminated by -Os. */
void ab_zeroize(void *p, size_t n);

/* Formats "esc-YYYYMMDDTHHMMSSZ-<4hex>" into out (size >= 28). Never uses any device/puck ID. */
void ab_escuchar_format_session_id(int year, int mon, int mday, int hour, int min, int sec,
                                   uint16_t rand16, char *out, size_t out_sz);

/* Packs fragment `index` of an Opus frame into Omi BLE notification format [pkt u16 LE][idx u8][payload].
 * Returns total bytes written into `out`, or 0 when `offset >= opus_len` (done). */
size_t ab_escuchar_omi_pack_frag(uint16_t packet_number, uint8_t index,
                                 const uint8_t *opus, size_t opus_len,
                                 size_t *offset_io, size_t max_notify_len,
                                 uint8_t *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
