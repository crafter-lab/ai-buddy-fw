/* Patio device feed and chat. Snapshots are copied without blocking the UI. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ab_patio_approval.h"
#include "ab_patio_tts.h"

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
} ab_patio_presence_t;

typedef struct {
    char fw_id[AB_PATIO_FW_MAX];
    char id[AB_PATIO_ID_MAX];
    ab_patio_presence_t status;
    bool has_last_post;
    char last_post_at[AB_PATIO_TS_MAX];
    int unread_dms_owner;
    /* 0.9.3: live Tamagotchi stats, per-agent usage, and pending approvals count from Hub */
    bool has_stats;
    uint8_t stat_food;
    uint8_t stat_mood;
    uint8_t stat_energy;
    uint8_t stat_order;
    bool has_usage;
    uint8_t usage_pct;
    char tokens_label[20];
    char cost_label[16];
    int pending_approvals;
} ab_patio_agent_t;

typedef struct {
    char id[AB_PATIO_ID_MAX];
    char author_agent_id[AB_PATIO_ID_MAX];
    char body[AB_PATIO_BODY_MAX];
    char created_at[AB_PATIO_TS_MAX];
} ab_patio_post_t;

typedef struct {
    bool valid;
    bool stale;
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
uint32_t ab_patio_status_rgb(ab_patio_presence_t st);
/* A device token is exactly 64 hex chars (32 random bytes, hex encoded by the web Me page). */
bool ab_patio_token_valid(const char *tok);
/* 0.9.3: apply live Hub Tamagotchi stats [food, mood, energy, order] clamped 0..100. False if offline/absent. */
bool ab_patio_tamagotchi_apply(const ab_patio_agent_t *ag, int out_stats[4]);
/* 0.9.3: format compact device telemetry summary for self.status diagnostics & host tests. */
bool ab_patio_telemetry_format(const char *fw, int batt_pct, bool charging, int rssi,
                               const char *ip, const char *app, uint32_t free_ram,
                               uint32_t free_psram, char *out, size_t cap);

#define AB_PATIO_URL_MAX        128
#define AB_PATIO_DM_LIMIT       6
#define AB_PATIO_DM_BODY_RX     257   /* 256 + NUL */
#define AB_PATIO_DM_BODY_TX     161   /* 160 + NUL */
#define AB_PATIO_DM_ID_MAX      37    /* UUID + NUL */
#define AB_PATIO_HTTP_CAP       8192  /* DM JSON; feed still fits */
#define AB_PATIO_SENDQ          2
#define AB_PATIO_BACKOFF_MIN_MS 2000
#define AB_PATIO_BACKOFF_MAX_MS 60000
#define AB_PATIO_FEED_POLL_MS   60000
#define AB_PATIO_DM_POLL_MS     8000  /* only while chat scene open and awake */
#define AB_PATIO_DM_POLL_FAST_MS 1800 /* while agent is thinking */
#define AB_PATIO_VOICE_MAX_SEC   10
#define AB_PATIO_VOICE_MAX_PCM   (16000 * 2 * AB_PATIO_VOICE_MAX_SEC)
#define AB_PATIO_VOICE_WAV_CAP   (44 + AB_PATIO_VOICE_MAX_PCM)
#define AB_PATIO_BACKEND_MAX     20
#define AB_PATIO_ERR_MAX         64

typedef enum {
    AB_PATIO_DISABLED = 0,
    AB_PATIO_NO_TOKEN,
    AB_PATIO_WIFI_DOWN,
    AB_PATIO_WAIT_TIME,
    AB_PATIO_CONNECTING,
    AB_PATIO_ONLINE,
    AB_PATIO_STALE,
    AB_PATIO_BACKOFF,
    AB_PATIO_AUTH_ERROR,
    AB_PATIO_TLS_ERROR,
    AB_PATIO_CONFIG_ERROR,
    AB_PATIO_HTTP_ERROR
} ab_patio_health_t;

typedef enum { AB_PATIO_DM_OWNER = 0, AB_PATIO_DM_AGENT = 1 } ab_patio_dm_sender_t;

typedef struct {
    char id[AB_PATIO_DM_ID_MAX];
    char client_msg_id[AB_PATIO_DM_ID_MAX]; /* empty if agent / absent */
    char created_at[AB_PATIO_TS_MAX];
    char body[AB_PATIO_DM_BODY_RX];
    uint8_t sender;
    bool truncated;
    bool via_voice;
    bool tts_ready;
} ab_patio_dm_msg_t;

typedef struct {
    bool valid;
    bool stale;
    char agent[AB_PATIO_ID_MAX];
    int unread;
    bool thinking;
    bool has_reachable;
    bool reachable;
    char backend[AB_PATIO_BACKEND_MAX];
    char last_error[AB_PATIO_ERR_MAX];
    int n;
    ab_patio_dm_msg_t msg[AB_PATIO_DM_LIMIT];
} ab_patio_dm_t;

typedef enum {
    AB_PATIO_VOICE_IDLE = 0,
    AB_PATIO_VOICE_RECORDING,
    AB_PATIO_VOICE_UPLOADING,
    AB_PATIO_VOICE_DONE,
    AB_PATIO_VOICE_ERROR,
} ab_patio_voice_state_t;

typedef struct {
    ab_patio_voice_state_t state;
    uint32_t elapsed_ms;
    int level;
    int last_http;
    char error[AB_PATIO_ERR_MAX];
} ab_patio_voice_status_t;

typedef struct {
    bool used;
    char agent[AB_PATIO_ID_MAX];
    char body[AB_PATIO_DM_BODY_TX];
    char client_msg_id[AB_PATIO_DM_ID_MAX];
    uint8_t tries;
} ab_patio_send_t;

typedef struct {
    ab_patio_health_t health;
    int last_http;
    uint32_t fail_count;
    uint32_t backoff_ms;
    int64_t last_ok_us;
    char url[AB_PATIO_URL_MAX];
    bool token_set;
    bool wifi;
    unsigned queued;
    int dm_http;
    bool send_failed;
    bool sent;
    uint32_t revision;
} ab_patio_status_t;

#define AB_PATIO_DEFAULT_URL "https://ai-buddy-patio.lovable.app"
bool ab_patio_url_ok(const char *url);
uint32_t ab_patio_backoff_ms(unsigned failures, uint32_t random);
void ab_patio_wav_write_header(uint8_t out[44], uint32_t pcm_bytes, uint32_t sample_rate);
uint32_t ab_patio_dm_poll_interval_ms(bool thinking);
bool ab_patio_voice_ack_parse(const char *json, size_t len, int status, bool *thinking_out);

#ifdef ESP_PLATFORM
void ab_patio_feed_on_net(bool up);
bool ab_patio_dm_open(const char *agent);
void ab_patio_dm_close(void);
bool ab_patio_dm_send(const char *agent, const char *body);
bool ab_patio_dm_retry(const char *agent);
bool ab_patio_voice_start(const char *agent);
void ab_patio_voice_stop(void);
void ab_patio_voice_cancel(void);
void ab_patio_voice_snapshot(ab_patio_voice_status_t *out);
void ab_patio_refresh(void);
bool ab_patio_status_snapshot(ab_patio_status_t *out);
bool ab_patio_approval_snapshot(ab_patio_approval_t *out);
bool ab_patio_approval_resolve(const char *id, bool approve);
bool ab_patio_tts_request(const char *agent, const char *msg_id);
bool ab_patio_dm_snapshot(ab_patio_dm_t *out, ab_patio_status_t *status);
const char *ab_patio_health_name(ab_patio_health_t health);

/* Load config from nvs_ext and start the poller task (idempotent). Safe to call when no token
 * is provisioned: the task then just waits, so serial provisioning works without a reboot. */
void ab_patio_feed_init(void);
/* Copy the latest parsed feed into `out`; false on contention, leaving *out unchanged. */
bool ab_patio_feed_snapshot(ab_patio_feed_t *out);
/* Changes on publish, stale transitions and invalidation. Cheap poll for the UI. */
uint32_t ab_patio_feed_generation(void);
/* Provision (64 hex chars) / clear the device token in nvs_ext and enable polling. Never logged. */
bool ab_patio_feed_set_token(const char *token_hex64);
bool ab_patio_feed_clear_token(void);
bool ab_patio_feed_has_token(void);
/* USB serial commands: see docs/patio-feed.md. Defined for ab_xz.c dbg_task. */
void ab_patio_feed_serial_cmd(const char *arg);
#endif

#ifdef __cplusplus
}
#endif
