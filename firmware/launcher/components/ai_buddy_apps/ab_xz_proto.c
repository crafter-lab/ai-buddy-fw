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

/* ---- voice -> OS: the apps of the main ring that really open (the rest show "pronto") */
static const struct { const char *name; int act; } kApps[] = {
    {"ajustes", XZ_ACT_SETTINGS}, {"settings", XZ_ACT_SETTINGS}, {"configuracion", XZ_ACT_SETTINGS},
    {"reloj", XZ_ACT_CLOCK}, {"clock", XZ_ACT_CLOCK}, {"hora", XZ_ACT_CLOCK},
    {"uso", XZ_ACT_USAGE}, {"usage", XZ_ACT_USAGE}, {"bateria", XZ_ACT_USAGE},
    {"musica", XZ_ACT_MUSIC}, {"music", XZ_ACT_MUSIC}, {"reproductor", XZ_ACT_MUSIC}, {"player", XZ_ACT_MUSIC},
    {"agentes", XZ_ACT_AGENTS}, {"agents", XZ_ACT_AGENTS},
    {"inicio", XZ_ACT_HOME}, {"home", XZ_ACT_HOME}, {"anillo", XZ_ACT_HOME},
};
const char *xz_app_list(void) { return "ajustes, reloj, uso, musica, agentes"; }
int xz_app_action(const char *name)
{
    if (!name) return 0;
    char k[24]; size_t j = 0;
    for (const unsigned char *s = (const unsigned char *)name; *s && j < sizeof k - 1; s++) {
        unsigned char c = *s;
        if (c == 0xC3 && s[1]) {   /* fold the Spanish accents (UTF-8 C3 xx) */
            unsigned char d = *++s;
            c = (d == 0xA1 || d == 0x81) ? 'a' : (d == 0xA9 || d == 0x89) ? 'e' : (d == 0xAD || d == 0x8D) ? 'i' : (d == 0xB3 || d == 0x93) ? 'o' :
                (d == 0xBA || d == 0x9A) ? 'u' : (d == 0xB1 || d == 0x91) ? 'n' : '?';
        } else if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
        if (c == ' ' || c == '_' || c == '-') continue;
        k[j++] = (char)c;
    }
    k[j] = 0;
    if (!strncmp(k, "la", 2) && j > 4) memmove(k, k + 2, j - 1);   /* "la musica" */
    else if (!strncmp(k, "el", 2) && j > 4) memmove(k, k + 2, j - 1);
    for (size_t i = 0; i < sizeof kApps / sizeof kApps[0]; i++) if (!strcmp(k, kApps[i].name)) return kApps[i].act;
    return 0;
}

/* MCP (JSON-RPC 2.0 inside {"type":"mcp","payload":...}): we expose one tool, the speaker volume, and answer the rest. */
static void mcp(const cJSON *payload, const char *session, int volume, xz_msg_t *m)
{
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(payload, "id");
    const char *method = str(payload, "method");
    m->mcp_reply[0] = 0;
    if (!method || !cJSON_IsNumber(id)) return;   /* notifications (no id) need no reply */
    int i = id->valueint;
    static char res[3072];   /* ws task only; static: the websocket task stack is small */
    enum { RES_N = sizeof res };
    if (!strcmp(method, "initialize"))
        snprintf(res, RES_N, "\"result\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},"
                 "\"serverInfo\":{\"name\":\"ai-buddy\",\"version\":\"0.4.5\"}}");
    else if (!strcmp(method, "tools/list"))
        snprintf(res, RES_N, "\"result\":{\"tools\":["
                 "{\"name\":\"self.get_device_status\",\"description\":\"Lee el volumen actual del altavoz (0 a 100). Ej: que volumen tienes.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}" ","
                 "{\"name\":\"self.list_apps\",\"description\":\"Dice que apps del AI buddy se pueden abrir por voz. Ej: que apps tienes, que puedes abrir.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}" ","
                 "{\"name\":\"self.open_app\",\"description\":\"Abre una app del AI buddy en la pantalla. Usala cuando pidan abrir o mostrar algo. Ej: abre el reproductor, pon musica, abre ajustes, muestra la hora, muestra la bateria, abre agentes. La app se abre cuando terminas de hablar: responde corto (por ejemplo: listo, lo abro).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"description\":\"musica = reproductor, reloj = hora, uso = bateria y memoria\",\"enum\":[\"ajustes\",\"reloj\",\"uso\",\"musica\",\"agentes\"]}},\"required\":[\"name\"]}}" ","
                 "{\"name\":\"self.go_home\",\"description\":\"Vuelve al inicio, el anillo de apps. Ej: ve al inicio, vuelve al menu.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}" ","
                 "{\"name\":\"self.lock\",\"description\":\"Bloquea la pantalla y muestra la cara. Ej: bloquea, modo reposo.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}" ","
                 "{\"name\":\"self.unlock\",\"description\":\"Desbloquea y va al inicio. Ej: desbloquea, abre el menu.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}" ","
                 "{\"name\":\"self.set_volume\",\"description\":\"Cambia el volumen del altavoz de 10 a 100. Ej: sube el volumen (actual + 20), baja el volumen (actual - 20), volumen al 50.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"level\":{\"type\":\"integer\",\"minimum\":10,\"maximum\":100}},\"required\":[\"level\"]}}" ","
                 "{\"name\":\"self.set_brightness\",\"description\":\"Cambia el brillo de la pantalla de 10 a 100. Ej: brillo al maximo (100), baja el brillo (30), brillo al 60.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"level\":{\"type\":\"integer\",\"minimum\":10,\"maximum\":100}},\"required\":[\"level\"]}}" ","
                 "{\"name\":\"self.set_mood\",\"description\":\"Cambia la expresion de la cara. Ej: pon cara feliz, haz cara de amor, ponte triste.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"mood\":{\"type\":\"string\",\"enum\":[\"feliz\",\"risa\",\"amor\",\"sorpresa\",\"triste\",\"enojo\",\"neutral\"]}},\"required\":[\"mood\"]}}"
                 "]}");
    else if (!strcmp(method, "tools/call")) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(payload, "params");
        const char *name = p ? str(p, "name") : NULL;
        if (name && !strcmp(name, "self.get_device_status"))
            snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"{\\\"audio_speaker\\\":{\\\"volume\\\":%d}}\"}],\"isError\":false}", volume);
        else if (name && (!strcmp(name, "self.lock") || !strcmp(name, "self.unlock"))) {
            m->action = name[5] == 'l' ? XZ_ACT_LOCK : XZ_ACT_UNLOCK;
            snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo, al terminar de hablar.\"}],\"isError\":false}");
        } else if (name && (!strcmp(name, "self.set_volume") || !strcmp(name, "self.set_brightness"))) {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(p, "arguments");
            const cJSON *l = a ? cJSON_GetObjectItemCaseSensitive(a, "level") : NULL;
            int v = cJSON_IsNumber(l) ? l->valueint : -1;
            if (v < 0 || v > 100) snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Nivel invalido (10 a 100).\"}],\"isError\":true}");
            else {
                if (v < 10) v = 10;
                m->action = name[9] == 'v' ? XZ_ACT_VOLUME : XZ_ACT_BRIGHTNESS; m->value = v;
                snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo: %d.\"}],\"isError\":false}", v);
            }
        } else if (name && !strcmp(name, "self.set_mood")) {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(p, "arguments");
            const char *md = a ? str(a, "mood") : NULL;
            static const struct { const char *n; int m; } kM[] = {{"feliz", AB_MOOD_HAPPY}, {"risa", AB_MOOD_JOY}, {"amor", AB_MOOD_HEART}, {"sorpresa", AB_MOOD_SURPRISED},
                {"triste", AB_MOOD_TIRED}, {"enojo", AB_MOOD_ANGRY}, {"neutral", AB_MOOD_NEUTRAL}};
            int mo = -1; for (size_t k = 0; md && k < sizeof kM / sizeof kM[0]; k++) if (!strcmp(md, kM[k].n)) mo = kM[k].m;
            if (mo < 0) snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Expresion desconocida.\"}],\"isError\":true}");
            else { m->action = XZ_ACT_MOOD; m->value = mo; snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo.\"}],\"isError\":false}"); }
        }
        else if (name && !strcmp(name, "self.list_apps"))
            snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Apps: %s. Inicio = anillo.\"}],\"isError\":false}", xz_app_list());
        else if (name && !strcmp(name, "self.go_home")) {
            m->action = XZ_ACT_HOME;
            snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo, vuelvo al inicio.\"}],\"isError\":false}");
        } else if (name && !strcmp(name, "self.open_app")) {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(p, "arguments");
            int act = xz_app_action(a ? str(a, "name") : NULL);
            if (act && act != XZ_ACT_HOME) { m->action = act; snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo, la abro al terminar de hablar.\"}],\"isError\":false}"); }
            else if (act == XZ_ACT_HOME) { m->action = act; snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"Listo, vuelvo al inicio.\"}],\"isError\":false}"); }
            else snprintf(res, RES_N, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"No existe esa app. Disponibles: %s.\"}],\"isError\":true}", xz_app_list());
        }
        else snprintf(res, RES_N, "\"error\":{\"code\":-32601,\"message\":\"Unknown tool\"}");
    } else snprintf(res, RES_N, "\"error\":{\"code\":-32601,\"message\":\"Method not found\"}");
    if (!strcmp(method, "tools/call") && !m->action && strstr(res, "\"isError\":true")) m->action = XZ_ACT_FAIL;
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
