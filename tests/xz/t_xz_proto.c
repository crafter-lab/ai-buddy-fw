/* host test for components/ai_buddy_apps/ab_xz_proto.c: cc -I stub -I <cjson> ... (see run.sh) */
#include "ab_xz_proto.h"
#include "cJSON.h"
#include "ab_lockface.h"
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(c, w) do { if (c) printf("ok   %s\n", w); else { printf("FAIL %s (line %d)\n", w, __LINE__); fails++; } } while (0)
#define P(s, m) xz_parse(s, strlen(s), "sess-1", 70, m)
int main(void)
{
    char b[512]; xz_msg_t m; xz_ota_t o;
    xz_hello(b, sizeof b);
    CHECK(strstr(b, "\"transport\":\"websocket\"") && strstr(b, "\"sample_rate\":16000") && strstr(b, "\"frame_duration\":60") && strstr(b, "\"mcp\":true"), "hello: websocket, opus 16 kHz, 60 ms, mcp");
    xz_listen(b, sizeof b, "abc", true);
    CHECK(!strcmp(b, "{\"session_id\":\"abc\",\"type\":\"listen\",\"state\":\"start\",\"mode\":\"auto\"}"), "listen start auto");
    xz_abort(b, sizeof b, "abc"); CHECK(!strcmp(b, "{\"session_id\":\"abc\",\"type\":\"abort\"}"), "abort");
    P("{\"type\":\"hello\",\"transport\":\"websocket\",\"session_id\":\"s-9\",\"audio_params\":{\"format\":\"opus\",\"sample_rate\":24000,\"channels\":1,\"frame_duration\":60}}", &m);
    CHECK(m.type == XZ_MSG_HELLO && !strcmp(m.session_id, "s-9") && m.sample_rate == 24000 && m.frame_ms == 60, "server hello parsed");
    P("{\"type\":\"hello\",\"transport\":\"udp\"}", &m); CHECK(m.type == XZ_MSG_BAD, "non-websocket hello refused");
    P("{\"type\":\"stt\",\"text\":\"¿Qué hora es en Lima?\",\"session_id\":\"s-9\"}", &m); CHECK(m.type == XZ_MSG_STT && !strcmp(m.text, "¿Qué hora es en Lima?"), "stt text (UTF-8)");
    P("{\"type\":\"llm\",\"text\":\"😀\",\"emotion\":\"laughing\"}", &m); CHECK(m.type == XZ_MSG_LLM && xz_emotion_mood(m.emotion) == AB_MOOD_JOY, "llm emotion laughing -> JOY");
    CHECK(xz_emotion_mood("loving") == AB_MOOD_HEART && xz_emotion_mood("sad") == AB_MOOD_TIRED && xz_emotion_mood("weird") == AB_MOOD_HAPPY, "emotion map + default");
    P("{\"type\":\"tts\",\"state\":\"start\"}", &m); CHECK(m.type == XZ_MSG_TTS_START, "tts start");
    P("{\"type\":\"tts\",\"state\":\"sentence_start\",\"text\":\"Son las 9 de la noche.\"}", &m); CHECK(m.type == XZ_MSG_TTS_SENTENCE && !strcmp(m.text, "Son las 9 de la noche."), "tts sentence");
    P("{\"type\":\"tts\",\"state\":\"stop\"}", &m); CHECK(m.type == XZ_MSG_TTS_STOP, "tts stop");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"initialize\",\"id\":1,\"params\":{}}}", &m);
    CHECK(m.type == XZ_MSG_MCP && strstr(m.mcp_reply, "\"id\":1,\"result\":{\"protocolVersion\"") && strstr(m.mcp_reply, "\"session_id\":\"sess-1\""), "mcp initialize answered");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/list\",\"id\":2}}", &m); CHECK(strstr(m.mcp_reply, "self.get_device_status") != NULL, "mcp tools/list");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":3,\"params\":{\"name\":\"self.get_device_status\",\"arguments\":{}}}}", &m);
    CHECK(strstr(m.mcp_reply, "\\\"volume\\\":70") != NULL, "mcp tools/call returns the volume");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}}", &m); CHECK(m.mcp_reply[0] == 0, "mcp notification: no reply");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":4,\"params\":{\"name\":\"self.reboot\"}}}", &m); CHECK(strstr(m.mcp_reply, "-32601") != NULL, "unknown tool refused");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/list\",\"id\":5}}", &m);
    CHECK(strstr(m.mcp_reply, "self.open_app") && strstr(m.mcp_reply, "self.go_home") && strstr(m.mcp_reply, "self.list_apps") && m.mcp_reply[strlen(m.mcp_reply)-1] == '}', "tools/list has open_app, go_home, list_apps (not truncated)");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":6,\"params\":{\"name\":\"self.open_app\",\"arguments\":{\"name\":\"M\u00fasica\"}}}}", &m);
    CHECK(m.action == XZ_ACT_MUSIC && strstr(m.mcp_reply, "\"isError\":false"), "open_app Musica -> MUSIC");
    CHECK(xz_app_action("reproductor") == XZ_ACT_MUSIC && xz_app_action("la m\xC3\xBAsica") == XZ_ACT_MUSIC && xz_app_action("Ajustes") == XZ_ACT_SETTINGS && xz_app_action("reloj") == XZ_ACT_CLOCK && xz_app_action("agentes") == XZ_ACT_AGENTS, "app names es/en, accents");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":7,\"params\":{\"name\":\"self.open_app\",\"arguments\":{\"name\":\"borrar todo\"}}}}", &m);
    CHECK(m.action == XZ_ACT_FAIL && strstr(m.mcp_reply, "\"isError\":true"), "unknown app: no action, FAIL face");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":8,\"params\":{\"name\":\"self.go_home\"}}}", &m);
    CHECK(m.action == XZ_ACT_HOME, "go_home -> HOME");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":9,\"params\":{\"name\":\"self.set_volume\",\"arguments\":{\"level\":40}}}}", &m);
    CHECK(m.action == XZ_ACT_VOLUME && m.value == 40, "set_volume 40");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":10,\"params\":{\"name\":\"self.set_brightness\",\"arguments\":{\"level\":500}}}}", &m);
    CHECK(m.action == XZ_ACT_FAIL && strstr(m.mcp_reply, "\"isError\":true"), "set_brightness out of range refused");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":11,\"params\":{\"name\":\"self.set_mood\",\"arguments\":{\"mood\":\"amor\"}}}}", &m);
    CHECK(m.action == XZ_ACT_MOOD && m.value == AB_MOOD_HEART, "set_mood amor");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":12,\"params\":{\"name\":\"self.lock\"}}}", &m);
    CHECK(m.action == XZ_ACT_LOCK, "lock");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":13,\"params\":{\"name\":\"self.unlock\"}}}", &m);
    CHECK(m.action == XZ_ACT_UNLOCK, "unlock");
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/list\",\"id\":14}}", &m);
    CHECK(strstr(m.mcp_reply, "self.set_mood") && !strcmp(m.mcp_reply + strlen(m.mcp_reply) - 4, "]}}}"), "full tools/list fits");
    { cJSON *j = cJSON_Parse(m.mcp_reply); CHECK(j != NULL, "tools/list reply is valid JSON"); cJSON_Delete(j); }
    P("{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\",\"id\":15,\"params\":{\"name\":\"self.open_app\",\"arguments\":{\"name\":\"x\"}}}}", &m);
    CHECK(m.action == XZ_ACT_FAIL, "refused tool -> FAIL feedback");
    P("not json", &m); CHECK(m.type == XZ_MSG_BAD, "garbage -> BAD");
    P("{\"type\":\"goodbye\",\"session_id\":\"s-9\"}", &m); CHECK(m.type == XZ_MSG_GOODBYE, "goodbye");
    const char *ota = "{\"server_time\":{\"timestamp\":1},\"firmware\":{\"version\":\"2.5.3\",\"url\":\"\"},\"websocket\":{\"url\":\"wss://api.tenclass.net/xiaozhi/v1/\",\"token\":\"tok-123\"},\"mqtt\":{\"endpoint\":\"x\"}}";
    CHECK(xz_parse_ota(ota, strlen(ota), &o) && !strcmp(o.ws_url, "wss://api.tenclass.net/xiaozhi/v1/") && !strcmp(o.ws_token, "tok-123") && !o.activation_code[0], "ota: websocket url/token, activated");
    const char *ota2 = "{\"activation\":{\"code\":\"123456\",\"message\":\"xiaozhi.me\\n123456\"}}";
    CHECK(xz_parse_ota(ota2, strlen(ota2), &o) && !strcmp(o.activation_code, "123456") && !o.ws_url[0], "ota: activation code surfaced");
    xz_ota_body(b, sizeof b, "aa:bb:cc:dd:ee:ff", "u-1", "esp32-s3-touch-amoled-1.75c", "2.5.2");
    CHECK(strstr(b, "\"mac_address\":\"aa:bb:cc:dd:ee:ff\"") && strstr(b, "\"uuid\":\"u-1\"") && strstr(b, "\"name\":\"xiaozhi\""), "ota body");
    printf(fails ? "FAILED %d\n" : "all xz proto tests passed\n", fails);
    return fails != 0;
}
