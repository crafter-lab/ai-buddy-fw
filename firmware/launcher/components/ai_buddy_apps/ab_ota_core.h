/* Pure-C testable OTA core: semver, manifest parsing, SHA-256 & URL validation, preflight checks. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_OTA_VER_MAX          32
#define AB_OTA_VARIANT_MAX      24
#define AB_OTA_URL_MAX          1024
#define AB_OTA_NOTES_MAX        128
#define AB_OTA_SHA256_HEX_LEN   64
#define AB_OTA_SLOT_MAX_BYTES   0x3f0000u   /* 4,128,768 B (ota_0 / ota_1 slot size) */
#define AB_OTA_BUDGET_BYTES     2621440u    /* 2.50 MiB project firmware budget */
#define AB_OTA_MIN_BATTERY_PCT  25

#define AB_OTA_GITHUB_MANIFEST_URL     "https://github.com/crafter-lab/ai-buddy-fw/releases/latest/download/manifest.json"

typedef enum {
    AB_OTA_CH_HUB = 0,
    AB_OTA_CH_GITHUB = 1,
} ab_ota_channel_t;

typedef enum {
    AB_OTA_IDLE = 0,
    AB_OTA_CHECKING,
    AB_OTA_UP_TO_DATE,
    AB_OTA_AVAILABLE,
    AB_OTA_DOWNLOADING,
    AB_OTA_VERIFYING,
    AB_OTA_READY_REBOOT,
    AB_OTA_ERROR,
} ab_ota_state_t;

typedef struct {
    uint16_t major;
    uint16_t minor;
    uint16_t patch;
    uint16_t rev;
    bool prerelease;
} ab_ota_ver_t;

typedef struct {
    char version[AB_OTA_VER_MAX];
    char build_variant[AB_OTA_VARIANT_MAX];
    uint32_t size;
    char sha256[AB_OTA_SHA256_HEX_LEN + 1];
    char url[AB_OTA_URL_MAX];
    char notes[AB_OTA_NOTES_MAX];
} ab_ota_manifest_t;

/* Parse semver string (accepts optional "ai-buddy-launcher-" or "v" prefix, 3 or 4 numeric parts). */
bool ab_ota_ver_parse(const char *s, ab_ota_ver_t *out);

/* Compare two parsed versions: -1 if a < b, 0 if a == b, +1 if a > b. */
int ab_ota_ver_cmp(const ab_ota_ver_t *a, const ab_ota_ver_t *b);

/* Compare two version strings. Returns false if either string fails to parse. */
bool ab_ota_ver_cmp_str(const char *a, const char *b, int *out_cmp);

/* True iff hex is exactly 64 ASCII hex chars. */
bool ab_ota_sha256_valid(const char *hex);

/* Constant-time case-insensitive equality for two 64-char SHA-256 hex strings. */
bool ab_ota_sha256_eq(const char *a, const char *b);

/* Encode 32 raw bytes to 64 lowercase hex chars + NUL (out_sz must be >= 65). */
bool ab_ota_hex_encode(const uint8_t digest[32], char *out, size_t out_sz);

/* Validate an OTA download URL:
 * - https:// with valid host & optional port/path is allowed.
 * - http:// is allowed ONLY for private LAN / Tailscale IPv4 or .local / .ts.net hosts.
 * - Rejects whitespace, control chars, credentials (user@host), and lengths >= AB_OTA_URL_MAX. */
bool ab_ota_url_valid(const char *url);

/* Resolve a manifest URL (absolute http/https OR relative "/path...") against base_url.
 * Validates the resulting URL with ab_ota_url_valid(). */
bool ab_ota_resolve_url(const char *base_url, const char *ref_url, char *out, size_t out_sz);

/* True iff url_a and url_b share the exact same scheme, host (case-insensitive), and effective port.
 * Used to guarantee Bearer tokens are NEVER sent to third-party origins or cross-origin redirects. */
bool ab_ota_same_origin(const char *url_a, const char *url_b);

/* Parse an OTA manifest JSON document. Validates required fields:
 * version (valid semver), size (> 0 && <= max_part_bytes), sha256 (64 hex), url (valid or relative). */
bool ab_ota_manifest_parse(const char *json, size_t len, uint32_t max_part_bytes, ab_ota_manifest_t *out);

/* Preflight safety check before starting flash write. Returns true if safe; otherwise writes reason. */
bool ab_ota_can_install(bool wifi_ok, int battery_pct, bool charging,
                        uint32_t image_size, uint32_t part_size,
                        const char *sha256, char *err_out, size_t err_sz);

#ifdef __cplusplus
}
#endif
