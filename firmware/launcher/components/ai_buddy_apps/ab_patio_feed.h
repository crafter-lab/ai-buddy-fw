/* ai-buddy Patio feed (Phase C): compact owner-authenticated read-only feed from the web Patio
 * (GET /api/device/feed). Two layers in one module:
 *  - a pure C parser (bounded, fixed buffers, no dynamic allocation) that maps the web roster
 *    (fw_id / agent id) onto firmware pet ids; host-testable without ESP-IDF;
 *  - an ESP part (HTTPS GET with the device token, ~60 s polling on a low-priority PSRAM task,
 *    Wi-Fi gated) that never blocks the UI. Compiled in only with AB_PATIO_FEED=ON (CMake option,
 *    default OFF, same mechanism as AB_V6_FLOW); with the feature off (or no token, or no feed)
 *    every screen renders exactly as before.
 * Config lives in nvs_ext under its own keys (patio_tok / patio_on), provisioned over the USB
 * serial console ("patio token <64-hex>", "patio clear", "patio status", never echoed). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_PATIO_MAX_AGENTS 20
#define AB_PATIO_MAX_POSTS 5
#define AB_PATIO_FW_MAX 24      /* firmware pet ids and web fw_id values are short */
#define AB_PATIO_ID_MAX 48      /* web ids (slugs or UUIDs), truncated safely */
#define AB_PATIO_TS_MAX 28      /* ISO-8601 timestamps */
#define AB_PATIO_BODY_MAX 81    /* the web endpoint already truncates post bodies to 80 chars */

typedef enum {
    AB_PATIO_ST_UNKNOWN = 0,
    AB_PATIO_ST_IDLE,
    AB_PATIO_ST_BUSY,
    AB_PATIO_ST_WAIT,
} ab_patio_status_t;

typedef struct {
    char fw_id[AB_PATIO_FW_MAX];
    char id[AB_PATIO_ID_MAX];
    ab_patio_status_t status;
    bool has_last_post;
    char last_post_at[AB_PATIO_TS_MAX];
    int unread_dms_owner;
} ab_patio_agent_t;

typedef struct {
    char id[AB_PATIO_ID_MAX];
    char author_agent_id[AB_PATIO_ID_MAX];
    char body[AB_PATIO_BODY_MAX];
    char created_at[AB_PATIO_TS_MAX];
} ab_patio_post_t;

typedef struct {
    bool valid;
    ab_patio_agent_t agents[AB_PATIO_MAX_AGENTS];
    int n_agents;
    int needs_owner_total;
    ab_patio_post_t posts[AB_PATIO_MAX_POSTS];
    int n_posts;
} ab_patio_feed_t;

/* Parse one feed JSON document. Bounded: strings are truncated (never overflow), agents/posts
 * beyond the caps are skipped, truncated or structurally broken input returns false and leaves
 * `out` zeroed. Unknown fields and unknown agents are tolerated. */
bool ab_patio_feed_parse(const char *json, size_t len, ab_patio_feed_t *out);

/* Index of the agent with this web fw_id, or -1. */
int ab_patio_feed_find_fw(const ab_patio_feed_t *f, const char *fw_id);
/* Index of the agent with this web agent id, or -1. */
int ab_patio_feed_find_id(const ab_patio_feed_t *f, const char *id);
/* Firmware pet id -> web roster keys (NULL when the pet is not on the web roster). */
const char *ab_patio_fw_id_for_pet(const char *pet_id);
const char *ab_patio_agent_id_for_pet(const char *pet_id);
/* Index of the feed entry for a firmware pet id (fw_id first, then agent id), or -1. */
int ab_patio_feed_find_pet(const ab_patio_feed_t *f, const char *pet_id);
/* 0xRRGGBB status dot colour: busy green, wait amber, idle muted, unknown dark. */
uint32_t ab_patio_status_rgb(ab_patio_status_t st);
/* A device token is exactly 64 hex chars (32 random bytes, hex encoded by the web Me page). */
bool ab_patio_token_valid(const char *tok);

#ifdef ESP_PLATFORM
/* Endpoint of the production web app; overridable at build time. */
#ifndef AB_PATIO_FEED_URL
#define AB_PATIO_FEED_URL "https://ai-buddy-patio.lovable.app/api/device/feed"
#endif
#define AB_PATIO_POLL_MS 60000

/* Load config from nvs_ext and start the poller task (idempotent). Safe to call when no token
 * is provisioned: the task then just waits, so serial provisioning works without a reboot. */
void ab_patio_feed_init(void);
/* Copy the latest parsed feed into `out`; true when a feed was fetched successfully at least once. */
bool ab_patio_feed_snapshot(ab_patio_feed_t *out);
/* Increments on every successful fetch; 0 = no feed yet. Cheap poll for the UI. */
uint32_t ab_patio_feed_generation(void);
/* Provision (64 hex chars) / clear the device token in nvs_ext and enable polling. Never logged. */
bool ab_patio_feed_set_token(const char *token_hex64);
bool ab_patio_feed_clear_token(void);
bool ab_patio_feed_has_token(void);
/* USB serial commands: "token <64hex>", "clear", "status". Defined for ab_xz.c dbg_task. */
void ab_patio_feed_serial_cmd(const char *arg);
#endif

#ifdef __cplusplus
}
#endif
