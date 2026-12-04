#include "ab_xz_proto.h"
#include "ab_lockface.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static void cpy(char *d, size_t n, const char *s) { if (!n) return; if (!s) s = ""; snprintf(d, n, "%s", s); }
static const char *str(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }

int xz_hello(char *out, size_t n)
{
    return snprintf(out, n, "{\"type\":\"hello\",\"version\":1,\"features\":{\"mcp\":true},\"transport\":\"websocket\","
                    "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60}}");
}
int xz_listen(char *out, size_t n, const char *session, bool start)
{
    if (start) return snprintf(out, n, "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"start\",\"mode\":\"auto\"}", session);
    return snprintf(out, n, "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"stop\"}", session);
}
int xz_abort(char *out, size_t n, const char *session) { return snprintf(out, n, "{\"session_id\":\"%s\",\"type\":\"abort\"}", session); }

int xz_ota_body(char *out, size_t n, const char *mac, const char *uuid, const char *board, const char *version)
{
    cJSON *r = cJSON_CreateObject(), *app = cJSON_CreateObject(), *b = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "version", 2);
    cJSON_AddStringToObject(r, "language", "es-ES");
    cJSON_AddStringToObject(r, "mac_address", mac);
    cJSON_AddStringToObject(r, "uuid", uuid);
    cJSON_AddStringToObject(r, "chip_model_name", "esp32s3");
    cJSON_AddStringToObject(app, "name", "xiaozhi");
    cJSON_AddStringToObject(app, "version", version);
    cJSON_AddItemToObject(r, "application", app);
    cJSON_AddStringToObject(b, "type", board);
    cJSON_AddStringToObject(b, "name", board);
    cJSON_AddItemToObject(r, "board", b);
    char *s = cJSON_PrintUnformatted(r);
    int w = s ? snprintf(out, n, "%s", s) : -1;
    cJSON_free(s); cJSON_Delete(r);
    return w;
}

/* MCP (JSON-RPC 2.0 inside {"type":"mcp","payload":...}): we expose one tool, the speaker volume, and answer the rest. */
static void mcp(const cJSON *payload, const char *session, int volume, xz_msg_t *m)
{
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(payload, "id");
    const char *method = str(payload, "method");
    m->mcp_reply[0] = 0;
    if (!method || !cJSON_IsNumber(id)) return;   /* notifications (no id) need no reply */
    int i = id->valueint;
    char res[300];
    if (!strcmp(method, "initialize"))
        snprintf(res, sizeof res, "\"result\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},"
                 "\"serverInfo\":{\"name\":\"ai-buddy\",\"version\":\"0.4.2\"}}");
    else if (!strcmp(method, "tools/list"))
        snprintf(res, sizeof res, "\"result\":{\"tools\":[{\"name\":\"self.get_device_status\",\"description\":\"Volumen actual del altavoz (0-100)\","
                 "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}]}");
    else if (!strcmp(method, "tools/call")) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(payload, "params");
        const char *name = p ? str(p, "name") : NULL;
        if (name && !strcmp(name, "self.get_device_status"))
            snprintf(res, sizeof res, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"{\\\"audio_speaker\\\":{\\\"volume\\\":%d}}\"}],\"isError\":false}", volume);
        else snprintf(res, sizeof res, "\"error\":{\"code\":-32601,\"message\":\"Unknown tool\"}");
    } else snprintf(res, sizeof res, "\"error\":{\"code\":-32601,\"message\":\"Method not found\"}");
    snprintf(m->mcp_reply, sizeof m->mcp_reply, "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":%d,%s}}", session ? session : "", i, res);
}

void xz_parse(const char *json, size_t len, const char *session, int volume, xz_msg_t *m)
{
    memset(m, 0, sizeof *m);
    cJSON *r = cJSON_ParseWithLength(json, len);
    const char *t = r ? str(r, "type") : NULL;
    if (!t) { m->type = XZ_MSG_BAD; cJSON_Delete(r); return; }
    cpy(m->session_id, sizeof m->session_id, str(r, "session_id"));
    if (!strcmp(t, "hello")) {
        const char *tr = str(r, "transport");
        m->type = tr && !strcmp(tr, "websocket") ? XZ_MSG_HELLO : XZ_MSG_BAD;
        const cJSON *ap = cJSON_GetObjectItemCaseSensitive(r, "audio_params");
        const cJSON *sr = ap ? cJSON_GetObjectItemCaseSensitive(ap, "sample_rate") : NULL, *fd = ap ? cJSON_GetObjectItemCaseSensitive(ap, "frame_duration") : NULL;
        m->sample_rate = cJSON_IsNumber(sr) ? sr->valueint : 0;
        m->frame_ms = cJSON_IsNumber(fd) ? fd->valueint : 0;
    } else if (!strcmp(t, "stt")) { m->type = XZ_MSG_STT; cpy(m->text, sizeof m->text, str(r, "text")); }
    else if (!strcmp(t, "llm")) { m->type = XZ_MSG_LLM; cpy(m->text, sizeof m->text, str(r, "text")); cpy(m->emotion, sizeof m->emotion, str(r, "emotion")); }
    else if (!strcmp(t, "tts")) {
        const char *st = str(r, "state");
        if (st && !strcmp(st, "start")) m->type = XZ_MSG_TTS_START;
        else if (st && !strcmp(st, "stop")) m->type = XZ_MSG_TTS_STOP;
        else if (st && !strcmp(st, "sentence_start")) { m->type = XZ_MSG_TTS_SENTENCE; cpy(m->text, sizeof m->text, str(r, "text")); }
        else m->type = XZ_MSG_OTHER;
    } else if (!strcmp(t, "mcp")) {
        m->type = XZ_MSG_MCP;
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(r, "payload");
        if (cJSON_IsObject(p)) mcp(p, session, volume, m);
    } else if (!strcmp(t, "goodbye")) m->type = XZ_MSG_GOODBYE;
    else m->type = XZ_MSG_OTHER;
    cJSON_Delete(r);
}

bool xz_parse_ota(const char *json, size_t len, xz_ota_t *o)
{
    memset(o, 0, sizeof *o);
    cJSON *r = cJSON_ParseWithLength(json, len);
    if (!r) return false;
    const cJSON *ws = cJSON_GetObjectItemCaseSensitive(r, "websocket");
    if (cJSON_IsObject(ws)) {
        cpy(o->ws_url, sizeof o->ws_url, str(ws, "url"));
        cpy(o->ws_token, sizeof o->ws_token, str(ws, "token"));
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(ws, "version");
        o->ws_version = cJSON_IsNumber(v) ? v->valueint : 0;
    }
    const cJSON *act = cJSON_GetObjectItemCaseSensitive(r, "activation");
    if (cJSON_IsObject(act)) {
        cpy(o->activation_code, sizeof o->activation_code, str(act, "code"));
        cpy(o->activation_msg, sizeof o->activation_msg, str(act, "message"));
    }
    cJSON_Delete(r);
    return true;
}

int xz_emotion_mood(const char *e)
{
    static const struct { const char *name; int mood; } map[] = {
        {"neutral", AB_MOOD_NEUTRAL}, {"happy", AB_MOOD_HAPPY}, {"laughing", AB_MOOD_JOY}, {"funny", AB_MOOD_JOY},
        {"loving", AB_MOOD_HEART}, {"kissy", AB_MOOD_HEART}, {"winking", AB_MOOD_CLOSED_HAPPY}, {"relaxed", AB_MOOD_SOFT},
        {"delicious", AB_MOOD_HAPPY}, {"cool", AB_MOOD_SOFT}, {"confident", AB_MOOD_HAPPY}, {"silly", AB_MOOD_JOY},
        {"surprised", AB_MOOD_SURPRISED}, {"shocked", AB_MOOD_SURPRISED}, {"amazed", AB_MOOD_SURPRISED},
        {"sad", AB_MOOD_TIRED}, {"crying", AB_MOOD_TIRED}, {"sleepy", AB_MOOD_TIRED}, {"embarrassed", AB_MOOD_TIRED},
        {"angry", AB_MOOD_ANGRY}, {"thinking", AB_MOOD_NEUTRAL}, {"confused", AB_MOOD_NEUTRAL},
    };
    if (e) for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) if (!strcmp(e, map[i].name)) return map[i].mood;
    return AB_MOOD_HAPPY;
}
