/* Unit tests for 0.9.1 Agent Chats + Voice Replies pure-C logic. */
#include "ab_patio_dm.h"
#include "ab_patio_feed.h"
#include "ab_patio_state.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_fail++; } \
} while (0)

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static void test_wav_header(void)
{
    uint8_t hdr[44];
    memset(hdr, 0xAA, sizeof hdr);
    ab_patio_wav_write_header(hdr, 320000u, 16000u);
    CHECK(memcmp(hdr, "RIFF", 4) == 0);
    CHECK(rd_le32(hdr + 4) == 320036u);
    CHECK(memcmp(hdr + 8, "WAVEfmt ", 8) == 0);
    CHECK(rd_le32(hdr + 16) == 16u);
    CHECK(rd_le16(hdr + 20) == 1u);
    CHECK(rd_le16(hdr + 22) == 1u);
    CHECK(rd_le32(hdr + 24) == 16000u);
    CHECK(rd_le32(hdr + 28) == 32000u);
    CHECK(rd_le16(hdr + 32) == 2u);
    CHECK(rd_le16(hdr + 34) == 16u);
    CHECK(memcmp(hdr + 36, "data", 4) == 0);
    CHECK(rd_le32(hdr + 40) == 320000u);

    ab_patio_wav_write_header(hdr, 0u, 16000u);
    CHECK(rd_le32(hdr + 4) == 36u);
    CHECK(rd_le32(hdr + 40) == 0u);
    ab_patio_wav_write_header(NULL, 100u, 16000u);
    CHECK(1);
}

static void test_adaptive_polling(void)
{
    CHECK(ab_patio_dm_poll_interval_ms(true) == AB_PATIO_DM_POLL_FAST_MS);
    CHECK(ab_patio_dm_poll_interval_ms(false) == AB_PATIO_DM_POLL_MS);
    CHECK(ab_patio_dm_poll_interval_ms(true) < ab_patio_dm_poll_interval_ms(false));
}

static void test_enriched_dm_parse(void)
{
    const char *json =
        "{\"agent\":\"hermes\",\"unread\":1,\"thinking\":true,\"backend\":\"omniroute\","
        "\"reachable\":true,\"last_error\":null,\"messages\":["
        "{\"id\":\"11111111-1111-4111-8111-111111111111\",\"sender\":\"owner\","
        "\"created_at\":\"2026-12-24T23:00:00Z\",\"body\":\"Hola por voz\",\"truncated\":false,\"via\":\"voice\"},"
        "{\"id\":\"22222222-2222-4222-8222-222222222222\",\"sender\":\"agent\","
        "\"created_at\":\"2026-12-24T23:00:02Z\",\"body\":\"Listo\",\"truncated\":false,\"via\":\"text\"}"
        "]}";
    ab_patio_dm_t dm;
    CHECK(ab_patio_dm_parse(json, strlen(json), "hermes", &dm));
    CHECK(dm.valid);
    CHECK(dm.unread == 1);
    CHECK(dm.thinking == true);
    CHECK(dm.has_reachable == true);
    CHECK(dm.reachable == true);
    CHECK(strcmp(dm.backend, "omniroute") == 0);
    CHECK(dm.last_error[0] == 0);
    CHECK(dm.n == 2);
    CHECK(dm.msg[0].sender == AB_PATIO_DM_OWNER);
    CHECK(dm.msg[0].via_voice == true);
    CHECK(dm.msg[1].sender == AB_PATIO_DM_AGENT);
    CHECK(dm.msg[1].via_voice == false);

    /* Offline backend with last_error string */
    const char *json_err =
        "{\"agent\":\"codex\",\"unread\":0,\"thinking\":false,\"backend\":\"codex_cli\","
        "\"reachable\":false,\"last_error\":\"codex_cli: request timed out\",\"messages\":[]}";
    CHECK(ab_patio_dm_parse(json_err, strlen(json_err), "codex", &dm));
    CHECK(dm.thinking == false);
    CHECK(dm.has_reachable == true);
    CHECK(dm.reachable == false);
    CHECK(strcmp(dm.backend, "codex_cli") == 0);
    CHECK(strcmp(dm.last_error, "codex_cli: request timed out") == 0);

    /* Oversized optional last_error (>=64 B) must not reject the whole DM document */
    const char *json_long_err =
        "{\"agent\":\"codex\",\"unread\":0,\"thinking\":true,\"backend\":\"codex_cli\","
        "\"reachable\":false,\"last_error\":\"01234567890123456789012345678901234567890123456789012345678901234567890123456789\",\"messages\":[]}";
    CHECK(ab_patio_dm_parse(json_long_err, strlen(json_long_err), "codex", &dm));
    CHECK(dm.valid && dm.thinking == true && dm.last_error[0] == 0);

    /* Backwards compatibility without optional fields */
    const char *legacy = "{\"agent\":\"hermes\",\"unread\":0,\"messages\":[]}";
    CHECK(ab_patio_dm_parse(legacy, strlen(legacy), "hermes", &dm));
    CHECK(dm.thinking == false);
    CHECK(dm.has_reachable == false);
    CHECK(dm.backend[0] == 0);
}

static void test_voice_ack_parse(void)
{
    bool thinking = false;
    const char *ok_json = "{\"ok\":true,\"message_id\":\"11111111-1111-4111-8111-111111111111\",\"transcript\":\"hola\",\"thinking\":true}";
    CHECK(ab_patio_voice_ack_parse(ok_json, strlen(ok_json), 201, &thinking));
    CHECK(thinking == true);

    const char *ok_no_think = "{\"ok\":true,\"thinking\":false}";
    CHECK(ab_patio_voice_ack_parse(ok_no_think, strlen(ok_no_think), 201, &thinking));
    CHECK(thinking == false);

    const char *err_json = "{\"ok\":false,\"error\":{\"code\":\"stt_failed\"}}";
    CHECK(!ab_patio_voice_ack_parse(err_json, strlen(err_json), 503, &thinking));
    CHECK(!ab_patio_voice_ack_parse(ok_json, strlen(ok_json), 401, &thinking));
    CHECK(!ab_patio_voice_ack_parse("", 0, 201, &thinking));
    CHECK(!ab_patio_voice_ack_parse("{bad", 4, 201, &thinking));
}

static void test_state_transitions(void)
{
    patio_state_t s;
    memset(&s, 0, sizeof s);
    patio_select(&s, "hermes");
    uint32_t rev0 = s.status.revision;
    ab_patio_send_t msg;
    memset(&msg, 0, sizeof msg);
    msg.used = true;
    strcpy(msg.agent, "hermes");
    strcpy(msg.body, "Ping");
    CHECK(patio_enqueue(&s, &msg));
    CHECK(s.status.queued == 1);
    patio_delivery(&s, false, true);
    CHECK(s.status.queued == 1 && s.queue[0].tries == 1);
    patio_delivery(&s, false, false);
    CHECK(s.status.queued == 0 && s.status.send_failed == true && s.status.sent == false);
    CHECK(patio_enqueue(&s, &msg));
    patio_delivery(&s, true, false);
    CHECK(s.status.queued == 0 && s.status.sent == true && s.status.send_failed == false);

    ab_patio_dm_t dm;
    memset(&dm, 0, sizeof dm);
    dm.valid = true;
    strcpy(dm.agent, "hermes");
    dm.thinking = true;
    patio_publish_dm(&s, &dm);
    CHECK(s.status.revision > rev0);
    CHECK(s.dm.thinking == true);
}

int main(void)
{
    test_wav_header();
    test_adaptive_polling();
    test_enriched_dm_parse();
    test_voice_ack_parse();
    test_state_transitions();
    printf("t_091: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

