/* ai-buddy 0.6.9-a (#26): minimal clean-room QR Code Version 6-L (41x41) encoder for dynamic AB1 pairing payloads.
 * Pure C, zero heap allocation, MIT-clean. Encodes up to 134 bytes of UTF-8/ASCII byte-mode payload. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define AB_QR_SIZE 41

typedef struct {
    uint8_t mod[AB_QR_SIZE][AB_QR_SIZE]; /* 0 = white, 1 = black */
    int valid;
} ab_qr_t;

/* Encodes `data[0..len-1]` (len <= 134) into a 41x41 QR Version 6-L matrix. Returns 1 on success, 0 on error. */
int ab_qr_encode_v6l(const uint8_t *data, size_t len, ab_qr_t *out);

#ifdef __cplusplus
}
#endif
