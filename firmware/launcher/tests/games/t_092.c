/* ai-buddy 0.9.2 host unit tests (ASan + UBSan):
 * - Universal Physical Approval (#22) JSON parsing, fail-safe encoder, and state machine.
 * - Bidirectional Voice TTS WAV parser bounds & chunk handling.
 * - DM parser tts_ready flag support. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_patio_approval.h"
#include "ab_patio_dm.h"
#include "ab_patio_tts.h"

static void put_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void test_approval_parse_and_encode(void)
{
    const char *valid_json =
        "{\"pending\":[{\"id\":\"apr-092-test\",\"agent_id\":\"codex\","
        "\"action\":\"Deploy preview\",\"summary\":\"Push to staging\","
        "\"risk\":\"high\",\"ttl_sec\":60,\"remaining_sec\":42}],\"history\":[]}";
    ab_patio_approval_t a;
    assert(ab_patio_approval_parse(valid_json, strlen(valid_json), &a));
    assert(a.valid);
    assert(strcmp(a.id, "apr-092-test") == 0);
    assert(strcmp(a.agent_id, "codex") == 0);
    assert(strcmp(a.action, "Deploy preview") == 0);
    assert(strcmp(a.summary, "Push to staging") == 0);
    assert(strcmp(a.risk, "high") == 0);
    assert(a.ttl_sec == 60);
    assert(a.remaining_sec == 42);

    /* Empty pending array must return false. */
    const char *empty_json = "{\"pending\":[],\"history\":[]}";
    assert(!ab_patio_approval_parse(empty_json, strlen(empty_json), &a));
    assert(!a.valid);

    /* remaining_sec == 0 must be rejected (already expired). */
    const char *zero_rem =
        "{\"pending\":[{\"id\":\"apr-zero\",\"agent_id\":\"codex\","
        "\"action\":\"Test\",\"summary\":\"Expired\",\"risk\":\"low\","
        "\"ttl_sec\":60,\"remaining_sec\":0}]}";
    assert(!ab_patio_approval_parse(zero_rem, strlen(zero_rem), &a));

    /* Path traversal / invalid id chars must be rejected. */
    const char *bad_id =
        "{\"pending\":[{\"id\":\"../evil\",\"agent_id\":\"codex\","
        "\"action\":\"Test\",\"summary\":\"Bad\",\"risk\":\"low\","
        "\"ttl_sec\":60,\"remaining_sec\":30}]}";
    assert(!ab_patio_approval_parse(bad_id, strlen(bad_id), &a));

    /* Fail-safe resolve encoder: ONLY physical_touch can approve. */
    char out[96];
    assert(ab_patio_approval_encode_resolve("approve", "physical_touch", out, sizeof(out)));
    assert(strstr(out, "\"decision\":\"approve\"") != NULL);
    assert(strstr(out, "\"source\":\"physical_touch\"") != NULL);

    assert(!ab_patio_approval_encode_resolve("approve", "voice", out, sizeof(out)));
    assert(!ab_patio_approval_encode_resolve("approve", "auto", out, sizeof(out)));
    assert(!ab_patio_approval_encode_resolve("approve", "", out, sizeof(out)));
    assert(!ab_patio_approval_encode_resolve("maybe", "physical_touch", out, sizeof(out)));
    assert(ab_patio_approval_encode_resolve("deny", "physical_touch", out, sizeof(out)));
    assert(ab_patio_approval_encode_resolve("deny", "timeout", out, sizeof(out)));
}

static void test_approval_state_machine(void)
{
    ab_patio_approval_t req;
    memset(&req, 0, sizeof(req));
    req.valid = true;
    snprintf(req.id, sizeof(req.id), "apr-sm-1");
    snprintf(req.agent_id, sizeof(req.agent_id), "grokbot");
    snprintf(req.action, sizeof(req.action), "Run command");
    snprintf(req.summary, sizeof(req.summary), "Safe test");
    snprintf(req.risk, sizeof(req.risk), "medium");
    req.ttl_sec = 60;
    req.remaining_sec = 10;

    ab_approval_sm_t sm;
    ab_approval_sm_init(&sm);
    assert(sm.state == AB_APR_SM_IDLE);
    assert(ab_approval_sm_show(&sm, &req, 1000u));
    assert(sm.state == AB_APR_SM_SHOWING);

    /* Voice MUST NEVER approve. */
    assert(!ab_approval_sm_voice(&sm));
    assert(sm.state == AB_APR_SM_SHOWING);
    assert(sm.voice_rejects == 1u);

    /* Physical touch before deadline approves. */
    assert(ab_approval_sm_remaining_ms(&sm, 5000u) == 6000u);
    assert(ab_approval_sm_touch(&sm, true, 5000u));
    assert(sm.state == AB_APR_SM_APPROVED);

    /* Timeout expires fail-safe and blocks subsequent touch. */
    assert(ab_approval_sm_show(&sm, &req, 20000u));
    assert(!ab_approval_sm_tick(&sm, 25000u));
    assert(sm.state == AB_APR_SM_SHOWING);
    assert(ab_approval_sm_tick(&sm, 30000u));
    assert(sm.state == AB_APR_SM_EXPIRED);
    assert(!ab_approval_sm_touch(&sm, true, 30001u));
    assert(sm.state == AB_APR_SM_EXPIRED);
}

static void test_wav_parser_bounds(void)
{
    /* Standard 44-byte header + 1600 bytes (50 ms) of 16 kHz mono PCM16. */
    uint8_t wav[44 + 1600];
    memset(wav, 0, sizeof(wav));
    memcpy(wav, "RIFF", 4);
    put_u32_le(wav + 4, (uint32_t)(sizeof(wav) - 8));
    memcpy(wav + 8, "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4);
    put_u32_le(wav + 16, 16);
    put_u16_le(wav + 20, 1);     /* PCM */
    put_u16_le(wav + 22, 1);     /* mono */
    put_u32_le(wav + 24, 16000); /* 16 kHz */
    put_u32_le(wav + 28, 32000); /* byte rate */
    put_u16_le(wav + 32, 2);     /* block align */
    put_u16_le(wav + 34, 16);    /* 16-bit */
    memcpy(wav + 36, "data", 4);
    put_u32_le(wav + 40, 1600);

    ab_patio_wav_info_t info;
    assert(ab_patio_wav_parse(wav, sizeof(wav), &info));
    assert(info.sample_rate == 16000);
    assert(info.channels == 1);
    assert(info.bits_per_sample == 16);
    assert(info.data_offset == 44);
    assert(info.data_bytes == 1600);

    /* WAV with an extra LIST chunk before data (ffmpeg style). */
    uint8_t wav2[44 + 16 + 1600];
    memset(wav2, 0, sizeof(wav2));
    memcpy(wav2, wav, 36);
    memcpy(wav2 + 36, "LIST", 4);
    put_u32_le(wav2 + 40, 8);
    memcpy(wav2 + 44, "INFOtest", 8);
    memcpy(wav2 + 52, "data", 4);
    put_u32_le(wav2 + 56, 1600);
    assert(ab_patio_wav_parse(wav2, sizeof(wav2), &info));
    assert(info.data_offset == 60);
    assert(info.data_bytes == 1600);

    /* Stereo rejected. */
    put_u16_le(wav + 22, 2);
    assert(!ab_patio_wav_parse(wav, sizeof(wav), &info));
    put_u16_le(wav + 22, 1);

    /* Wrong sample rate rejected. */
    put_u32_le(wav + 24, 44100);
    assert(!ab_patio_wav_parse(wav, sizeof(wav), &info));
    put_u32_le(wav + 24, 16000);

    /* Truncated header rejected. */
    assert(!ab_patio_wav_parse(wav, 30, &info));
}

static void test_dm_tts_ready_parse(void)
{
    const char *dm_json =
        "{\"agent\":\"codex\",\"unread\":1,\"thinking\":false,"
        "\"backend\":\"codex\",\"reachable\":true,"
        "\"messages\":[{\"id\":\"11111111-2222-4333-8444-555555555555\","
        "\"sender\":\"agent\",\"created_at\":\"2026-12-25T18:00:00Z\","
        "\"body\":\"Listo para la demo.\",\"truncated\":false,"
        "\"client_msg_id\":null,\"via\":\"text\",\"tts_ready\":true}]}";
    ab_patio_dm_t dm;
    assert(ab_patio_dm_parse(dm_json, strlen(dm_json), "codex", &dm));
    assert(dm.n == 1);
    assert(dm.msg[0].sender == AB_PATIO_DM_AGENT);
    assert(dm.msg[0].tts_ready == true);
}

int main(void)
{
    test_approval_parse_and_encode();
    test_approval_state_machine();
    test_wav_parser_bounds();
    test_dm_tts_ready_parse();
    printf("t_092: all 0.9.2 approval + TTS + DM tests passed\n");
    return 0;
}
