/* xiaozhi.me client, protocol part (websocket protocol v1 as spoken by xiaozhi-esp32 2.5.2, MIT, 78/xiaozhi-esp32).
 * Pure C over cJSON, no ESP-IDF calls, so it is host-tested (tests/xz/). The transport, audio and UI are in ab_xz.c. */
#pragma once
#include <stddef.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XZ_MSG_OTHER = 0, XZ_MSG_HELLO, XZ_MSG_STT, XZ_MSG_LLM, XZ_MSG_TTS_START, XZ_MSG_TTS_SENTENCE, XZ_MSG_TTS_STOP,
    XZ_MSG_MCP, XZ_MSG_GOODBYE, XZ_MSG_BAD
} xz_msg_type_t;

typedef struct {
    xz_msg_type_t type;
    char session_id[48];
    int sample_rate, frame_ms;          /* HELLO (0 when absent) */
    char text[192];                     /* STT, TTS_SENTENCE, LLM (emoji) */
    char emotion[20];                   /* LLM */
    char mcp_reply[3328];               /* MCP: complete reply line to send back ("" = nothing to send) */
    int action;                         /* MCP tools/call that drives the OS: XZ_ACT_* (0 = none) */
    int value;                          /* its argument (volume / brightness 10..100, mood AB_MOOD_*) */
} xz_msg_t;

/* Voice -> OS actions (0.4.4). Voice is untrusted: navigation and reading only (no delete, flash, send or new network). */
enum { XZ_ACT_NONE = 0, XZ_ACT_HOME, XZ_ACT_SETTINGS, XZ_ACT_CLOCK, XZ_ACT_USAGE, XZ_ACT_MUSIC, XZ_ACT_AGENTS,
       XZ_ACT_LOCK, XZ_ACT_UNLOCK, XZ_ACT_VOLUME, XZ_ACT_BRIGHTNESS, XZ_ACT_MOOD, XZ_ACT_FAIL };   /* FAIL: a tool call was refused (face feedback) */   /* VOLUME..MOOD run at once, the rest when it finishes talking */
const char *xz_app_list(void);              /* "ajustes, reloj, uso, musica, agentes" */
int xz_app_action(const char *name);        /* app name (es/en, accents and case ignored) -> XZ_ACT_*, 0 = unknown */

typedef struct {
    char ws_url[160];
    char ws_token[160];                 /* secret: never logged */
    int ws_version;
    char activation_code[16];           /* non-empty: the device must be activated on xiaozhi.me first */
    char activation_msg[96];
} xz_ota_t;

/* client -> server */
int xz_hello(char *out, size_t n);                                    /* opus 16 kHz mono, 60 ms frames, mcp on */
int xz_listen(char *out, size_t n, const char *session, bool start);  /* auto mode (server VAD stops the turn) */
int xz_abort(char *out, size_t n, const char *session);
/* OTA / activation check body (POST) */
int xz_ota_body(char *out, size_t n, const char *mac, const char *uuid, const char *board, const char *version);

/* server -> client. `session` is the current session id (for MCP replies). */
void xz_parse(const char *json, size_t len, const char *session, int volume, xz_msg_t *m);
bool xz_parse_ota(const char *json, size_t len, xz_ota_t *o);

/* face mapping for the LLM emotion names xiaozhi.me sends ("happy", "laughing", "thinking", ...) */
int xz_emotion_mood(const char *emotion);   /* returns an ab_mood_t value */
#ifdef __cplusplus
}
#endif
