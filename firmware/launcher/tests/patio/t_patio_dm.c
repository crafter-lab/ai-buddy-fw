#include "ab_patio_dm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ID "46d85e18-471d-467c-b083-9ea0a2dac279"
#define HEAD "{\"agent\":\"claude_code\",\"unread\":1,\"messages\":["
#define MSG(sender, body)                                                                                      \
    "{\"id\":\"" ID "\",\"sender\":\"" sender "\",\"body\":\"" body                                            \
    "\",\"created_at\":\"2026-12-24T15:31:00.000Z\",\"truncated\":false}"
#define END "]}"
static ab_patio_dm_t dm;
static bool parse(const char *s)
{
    bool ok = ab_patio_dm_parse(s, strlen(s), "claude_code", &dm);
    if (!ok) {
        static const ab_patio_dm_t zero;
        assert(!memcmp(&dm, &zero, sizeof dm));
    }
    return ok;
}
int main(void)
{
    assert(parse(HEAD END) && dm.valid && dm.n == 0);
    assert(parse(HEAD MSG("owner", "¿Cómo?") "," MSG("agent", "s\\u00ed \\ud83d\\udc4b") END));
    assert(dm.n == 2 && dm.unread == 1 && dm.msg[0].sender == AB_PATIO_DM_OWNER &&
           dm.msg[1].sender == AB_PATIO_DM_AGENT && !strcmp(dm.msg[0].body, "¿Cómo?") &&
           !strcmp(dm.msg[1].body, "sí 👋"));
    assert(parse(HEAD "],\"future\":{\"x\":[true,false,null,1.2e-3,{}]}}"));
    assert(!parse(HEAD MSG("system", "ok") END));
    assert(!parse(HEAD MSG("agent", "\\ud800") END));
    assert(!parse(HEAD MSG("agent", "\\u0000") END));
    assert(!parse(HEAD MSG("agent", "\xc0\xaf") END));
    assert(!parse(HEAD "{\"body\":\"missing\"}" END));
    assert(!parse(HEAD "],\"agent\":\"claude_code\"}"));
    assert(!parse(HEAD "],\"ok\":false}"));
    assert(!parse(HEAD "],\"future\":[1,]}"));
    assert(!parse(HEAD END "junk"));
    assert(!parse("{\"agent\":\"claude\",\"messages\":[],\"unread\":0}"));
    assert(!parse("{\"agent\":\"claude_code\",\"messages\":[]}"));
    assert(!parse("<html>Login</html>") && !parse("{\"ok\":false}"));
    char json[4000] = HEAD;
    for (int i = 0; i < 7; i++) {
        if (i) {
            strcat(json, ",");
        }
        strcat(json, MSG("agent", "OK"));
        size_t n = strlen(json);
        strcat(json, END);
        assert(parse(json) == (i < 6));
        if (i == 5) {
            assert(dm.n == 6);
        }
        json[n] = 0;
    }
    char body[258];
    memset(body, 'x', 257);
    body[257] = 0;
    snprintf(json, sizeof json, HEAD MSG("owner", "%s") END, body);
    assert(!parse(json));
    body[256] = 0;
    snprintf(json, sizeof json, HEAD MSG("owner", "%s") END, body);
    assert(parse(json) && strlen(dm.msg[0].body) == 256);
    for (size_t n = 0; n < strlen(json); n++) {
        assert(!ab_patio_dm_parse(json, n, "claude_code", &dm));
    }
    assert(!ab_patio_agent_ok("") && !ab_patio_agent_ok("-x") && !ab_patio_agent_ok("X") &&
           !ab_patio_agent_ok("a&b"));
    body[48] = 0;
    assert(!ab_patio_agent_ok(body));
    body[47] = 0;
    assert(ab_patio_agent_ok(body));
    ab_patio_send_t m = {.agent = "claude_code", .client_msg_id = ID, .body = "¿Sí?\"\\\n\r\t\001"};
    assert(ab_patio_dm_encode(&m, json, sizeof json));
    assert(strstr(json, "\"body\":\"¿Sí?\\\"\\\\\\n\\r\\t\\u0001\"") &&
           strstr(json, "\"client_msg_id\":\"" ID "\""));
    assert(!strstr(json, "sender") && !strstr(json, "approve"));
    assert(!ab_patio_dm_encode(&m, json, 8) && !*json);
    memset(m.body, 1, 160);
    m.body[160] = 0;
    assert(ab_patio_dm_encode(&m, json, 1152));
    memset(body, 'a', 161);
    body[161] = 0;
    assert(!ab_patio_body_ok(body));
    assert(!ab_patio_body_ok(" \t\n") && !ab_patio_body_ok("") && !ab_patio_body_ok("\xed\xa0\x80"));
    assert(!ab_patio_body_ok("\xf4\x90\x80\x80") && !ab_patio_body_ok("\xe2\x82"));
    assert(!ab_patio_body_ok(" \xc2\xa0\xe3\x80\x80"));
    assert(ab_patio_body_ok("\xc2\xa0OK"));
    m.body[160] = 'a';
    assert(!ab_patio_dm_encode(&m, json, sizeof json));
    m.body[160] = 0;
    m.client_msg_id[0] = 'g';
    assert(!ab_patio_dm_encode(&m, json, sizeof json));
    strcpy(m.client_msg_id, "123");
    assert(!ab_patio_dm_encode(&m, json, sizeof json));
    assert(ab_patio_dm_ack("{}", 2, 201) && !ab_patio_dm_ack("{}", 2, 200));
    const char *dup = "{\"duplicate\":true}";
    assert(ab_patio_dm_ack(dup, strlen(dup), 200) && !ab_patio_dm_ack(dup, strlen(dup), 409));
    assert(!ab_patio_dm_ack("<html>", 6, 201) && !ab_patio_dm_ack("{\"ok\":false}", 12, 201));
    puts("Patio DM codec: PASS");
}
