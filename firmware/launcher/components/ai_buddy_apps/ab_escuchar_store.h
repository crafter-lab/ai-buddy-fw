/* ai-buddy 0.5.0: LittleFS offline ABEC v1 storage ("storage" 16 MiB, capped at 14 MiB) +
 * RFC1918 LAN-only HMAC-SHA256 HTTP uploader (/v1/escuchar/...).
 * All flash/LittleFS ops run on ab_flash (internal DRAM stack); network I/O runs on a PSRAM-stack task. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_ESC_STORAGE_CAP_BYTES (14u * 1024u * 1024u)   /* 14 MiB cap (~65-70 min @ 32 kb/s) inside 16 MiB storage */

typedef struct {
    bool mounted;
    uint32_t fs_total;
    uint32_t fs_used;
    uint32_t pending_chunks;
    uint32_t synced_chunks;
    uint32_t http_errors;
    bool bridge_set;
    int8_t bridge_health;   /* -1=unset, 0=unreachable/down, 1=bridge /v1/health OK */
    char bridge_url[64];
} ab_esc_store_stats_t;

/* Mounts LittleFS on "storage" (lazy/idempotent) and starts the PSRAM-stack LAN uploader task. */
bool ab_escuchar_store_init(void);

/* Provisions paired LAN bridge URL (must pass ab_escuchar_url_allowed) and HMAC key into nvs_ext.
 * Key is never logged or echoed. */
bool ab_escuchar_store_set_bridge(const char *url, const char *key);
bool ab_escuchar_store_clear_bridge(void);
bool ab_escuchar_store_has_bridge(char *url_out, size_t url_sz);

/* Session lifecycle on LittleFS */
bool ab_escuchar_store_begin_session(const char *session_id, const char *started_at, const char *fw);
void ab_escuchar_store_abort_session(const char *session_id);
bool ab_escuchar_store_write_chunk(const char *session_id, uint32_t seq, const uint8_t *abec, size_t len);
bool ab_escuchar_store_end_session(const char *session_id, const char *reason, int battery,
                                   uint32_t frames_total, uint32_t chunks_total);

/* Trigger an immediate LAN sync attempt (non-blocking). */
void ab_escuchar_store_kick_sync(void);

/* Snapshot current storage & uploader stats. */
void ab_escuchar_store_stats(ab_esc_store_stats_t *out);

/* 0.5.6 Ajustes > Almacenamiento: read-only LittleFS usage breakdown.
 * rec_* = session still being recorded (meta done:false), queue_* = finished sessions waiting for the LAN upload,
 * other_bytes = everything else LittleFS reports as used (metadata, block rounding, foreign files).
 * The scan only reads (opendir/stat/fopen "rb"); it runs on the uploader task with one ab_flash call per session
 * so recording writes interleave. gen increments after every finished scan. */
typedef struct {
    bool mounted;
    uint32_t gen;
    uint32_t fs_total;
    uint32_t fs_used;
    uint32_t rec_bytes;
    uint32_t queue_bytes;
    uint32_t other_bytes;
    uint32_t queue_sessions;
    uint32_t pending_chunks;
} ab_esc_usage_t;

void ab_escuchar_store_request_usage(void);         /* non-blocking: asks the uploader task for a fresh scan */
void ab_escuchar_store_usage(ab_esc_usage_t *out);  /* last finished scan (gen 0 = none yet) */
#ifdef AB_QEMU
void ab_escuchar_store_qemu_usage(uint32_t total, uint32_t used, uint32_t rec, uint32_t queue, uint32_t queue_sessions);
#endif

#ifdef __cplusplus
}
#endif
