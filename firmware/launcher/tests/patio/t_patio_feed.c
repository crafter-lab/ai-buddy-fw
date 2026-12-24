/* Host tests for the Patio feed parser (components/ai_buddy_apps/ab_patio_feed.c, pure C part):
 * valid feed, truncated JSON, unknown ids, oversized strings, roster mapping, token shape. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ab_patio_state.h"

static const char *kFeed =
    "{\"agents\":["
    "{\"id\":\"claude_code\",\"fw_id\":\"claude\",\"status\":\"busy\",\"last_post_at\":\"2026-12-14T22:10:00Z\",\"unread_dms_owner\":2},"
    "{\"id\":\"orca\",\"fw_id\":\"orca\",\"status\":\"wait\",\"last_post_at\":null,\"unread_dms_owner\":0},"
    "{\"id\":\"codex\",\"fw_id\":\"codex\",\"status\":\"idle\",\"last_post_at\":\"2026-12-14T20:00:00Z\",\"unread_dms_owner\":5}"
    "],\"needs_owner_total\":3,\"latest_posts\":["
    "{\"id\":\"p1\",\"author_agent_id\":\"claude_code\",\"body\":\"Build passed\",\"created_at\":\"2026-12-14T22:10:00Z\"}]}";

static void test_state(void)
{
    patio_state_t s = {0};
    ab_patio_feed_t parsed;
    assert(ab_patio_feed_parse(kFeed, strlen(kFeed), &parsed));
    patio_publish_feed(&s, &parsed);
    patio_publish_feed(&s, NULL);
    assert(s.feed.valid && s.feed.stale && s.feed.n_agents == 3 &&
           !strcmp(s.feed.posts[0].body, "Build passed"));
    patio_publish_feed(&s, &parsed);
    assert(!s.feed.stale);

    patio_select(&s, "codex");
    uint32_t epoch = s.epoch;
    ab_patio_dm_t dm = {.valid = true, .agent = "codex", .n = 1, .msg = {{.body = "Retained"}}};
    patio_publish_dm(&s, &dm);
    patio_publish_dm(&s, NULL);
    assert(s.dm.valid && s.dm.stale && !strcmp(s.dm.msg[0].body, "Retained"));
    ab_patio_send_t m = {
        .used = true, .agent = "codex", .body = "OK", .client_msg_id = "46d85e18-471d-467c-b083-9ea0a2dac279"};
    assert(patio_enqueue(&s, &m));
    m.client_msg_id[0] = '5';
    assert(patio_enqueue(&s, &m) && !patio_enqueue(&s, &m));
    for (int i = 0; i < 3; i++) {
        patio_delivery(&s, false, true);
    }
    assert(s.status.queued == 2 && s.queue[0].tries == 3 &&
           !strcmp(s.queue[0].client_msg_id, "46d85e18-471d-467c-b083-9ea0a2dac279"));
    patio_delivery(&s, true, false);
    assert(s.status.queued == 1 && !strcmp(s.queue[0].client_msg_id, m.client_msg_id));
    patio_delivery(&s, false, false);
    assert(!s.status.queued && s.status.send_failed);
    assert(patio_enqueue(&s, &m) && patio_current(&s, epoch, "codex"));
    patio_select(&s, "orca");
    assert(!s.status.queued && !s.dm.valid && !patio_enqueue(&s, &m));
    patio_select(&s, "codex");
    assert(!patio_current(&s, epoch, "codex"));
    epoch = s.epoch;
    assert(patio_enqueue(&s, &m));
    patio_select(&s, "codex"); /* Credential rotation with the same thread visible. */
    assert(!patio_current(&s, epoch, "codex") && !s.status.queued);
    assert(!ab_patio_backoff_ms(0, 0));
    const unsigned bases[] = {2000, 4000, 8000, 16000, 32000, 60000, 60000};
    for (unsigned i = 0; i < 7; i++) {
        unsigned base = bases[i];
        assert(ab_patio_backoff_ms(i + 1, base / 5) == base);
        assert(ab_patio_backoff_ms(i + 1, 0) == base - base / 5);
        assert(ab_patio_backoff_ms(i + 1, 2 * base / 5) == (base == 60000 ? base : base + base / 5));
    }
    assert(ab_patio_backoff_ms(UINT32_MAX, UINT32_MAX) <= 60000);
}

int main(void)
{
    test_state();
    ab_patio_feed_t f;

    /* 1. valid feed */
    assert(ab_patio_feed_parse(kFeed, strlen(kFeed), &f));
    assert(f.valid && f.n_agents == 3 && f.needs_owner_total == 3 && f.n_posts == 1);
    assert(f.agents[0].status == AB_PATIO_ST_BUSY && f.agents[0].unread_dms_owner == 2);
    assert(f.agents[0].has_last_post && !strcmp(f.agents[0].last_post_at, "2026-12-14T22:10:00Z"));
    assert(f.agents[1].status == AB_PATIO_ST_WAIT && !f.agents[1].has_last_post);
    assert(f.agents[2].status == AB_PATIO_ST_IDLE && f.agents[2].unread_dms_owner == 5);
    assert(!strcmp(f.posts[0].body, "Build passed") && !strcmp(f.posts[0].author_agent_id, "claude_code"));

    /* 2. truncated / broken JSON is rejected and leaves the output zeroed */
    assert(!ab_patio_feed_parse(kFeed, strlen(kFeed) / 2, &f));
    assert(!f.valid && f.n_agents == 0);
    assert(!ab_patio_feed_parse("{\"agents\":[{\"fw_id\":\"claude\"", sizeof("{\"agents\":[{\"fw_id\":\"claude\"") - 1, &f));
    assert(!ab_patio_feed_parse("not json", 8, &f));
    assert(!ab_patio_feed_parse("", 0, &f));
    assert(!ab_patio_feed_parse(NULL, 0, &f));
    assert(!ab_patio_feed_parse(kFeed, strlen(kFeed), NULL));

    const char *broken[] = {"{}junk", "{\"extra\":[[[[[[[[[]]]]]]]]]}", "{\"agents\":[{\"id\":}]}"};
    for (size_t i = 0; i < sizeof broken / sizeof broken[0]; i++) {
        assert(!ab_patio_feed_parse(broken[i], strlen(broken[i]), &f));
    }

    /* 3. empty object and empty arrays are valid */
    assert(ab_patio_feed_parse("{}", 2, &f) && f.valid && f.n_agents == 0 && f.n_posts == 0);
    const char *j0 = "{\"agents\":[],\"needs_owner_total\":0,\"latest_posts\":[]}";
    assert(ab_patio_feed_parse(j0, strlen(j0), &f));
    assert(f.n_agents == 0 && f.needs_owner_total == 0);

    /* 4. unknown ids: lookup misses, unknown agents in the feed are kept but unmapped */
    assert(ab_patio_feed_parse(kFeed, strlen(kFeed), &f));
    assert(ab_patio_feed_find_fw(&f, "nope") < 0);
    assert(ab_patio_feed_find_id(&f, "nope") < 0);
    assert(ab_patio_feed_find_fw(&f, "") < 0);
    assert(ab_patio_feed_find_fw(NULL, "claude") < 0);
    assert(ab_patio_feed_find_pet(&f, "hermes") < 0);   /* not in this feed */
    assert(ab_patio_feed_find_pet(&f, "unknownpet") < 0);

    /* 5. roster mapping pet -> fw_id / agent id -> feed entry */
    assert(!strcmp(ab_patio_fw_id_for_pet("grokbot"), "grok"));
    assert(!strcmp(ab_patio_agent_id_for_pet("grokbot"), "grok_bot"));
    assert(!strcmp(ab_patio_fw_id_for_pet("t3code"), "t3"));
    assert(!strcmp(ab_patio_agent_id_for_pet("t3code"), "t3_code"));
    assert(!strcmp(ab_patio_fw_id_for_pet("mascota"), "mascota"));
    assert(ab_patio_fw_id_for_pet("nope") == NULL);
    assert(ab_patio_feed_find_pet(&f, "claude") == 0);   /* fw_id claude */
    assert(ab_patio_feed_find_pet(&f, "codex") == 2);

    /* agent-id-only fallback: fw_id null/empty but id matches the roster */
    const char *j2 = "{\"agents\":[{\"id\":\"grok_bot\",\"fw_id\":null,\"status\":\"busy\",\"unread_dms_owner\":1}]}";
    assert(ab_patio_feed_parse(j2, strlen(j2), &f));
    assert(f.n_agents == 1 && f.agents[0].status == AB_PATIO_ST_BUSY);
    assert(ab_patio_feed_find_pet(&f, "grokbot") == 0);

    /* 6. oversized strings truncate (no overflow, NUL terminated) */
    char big[1024];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = 0;
    char js[2600];
    snprintf(js, sizeof js, "{\"agents\":[{\"id\":\"a\",\"fw_id\":\"%s\",\"status\":\"busy\",\"unread_dms_owner\":0}],\"latest_posts\":[{\"id\":\"p\",\"author_agent_id\":\"a\",\"body\":\"%s\",\"created_at\":\"t\"}]}",
             big, big);
    assert(ab_patio_feed_parse(js, strlen(js), &f));
    assert(strlen(f.agents[0].fw_id) == AB_PATIO_FW_MAX - 1);
    assert(strlen(f.posts[0].body) == AB_PATIO_BODY_MAX - 1);

    /* 7. more agents than the cap: extras skipped, parse still succeeds */
    char many[2048];
    char *w = many;
    w += snprintf(w, (size_t)(many + sizeof many - w), "{\"agents\":[");
    for (int i = 0; i < AB_PATIO_MAX_AGENTS + 7; i++) {
        w += snprintf(w, (size_t)(many + sizeof many - w), "%s{\"id\":\"a%d\",\"fw_id\":\"f%d\",\"status\":\"idle\",\"unread_dms_owner\":0}", i ? "," : "", i, i);
    }
    w += snprintf(w, (size_t)(many + sizeof many - w), "]}");
    assert(ab_patio_feed_parse(many, (size_t)(w - many), &f));
    assert(f.n_agents == AB_PATIO_MAX_AGENTS);

    /* negative counts clamp to 0; unknown status stays unknown */
    const char *j3 = "{\"agents\":[{\"id\":\"x\",\"fw_id\":\"x\",\"status\":\"sleeping\",\"unread_dms_owner\":-3}],\"needs_owner_total\":-1}";
    assert(ab_patio_feed_parse(j3, strlen(j3), &f));
    assert(f.agents[0].unread_dms_owner == 0 && f.needs_owner_total == 0);
    assert(f.agents[0].status == AB_PATIO_ST_UNKNOWN);

    /* escaped quote in a body */
    const char *j4 = "{\"latest_posts\":[{\"id\":\"p\",\"author_agent_id\":\"a\",\"body\":\"he said \\\"hi\\\" ok\",\"created_at\":\"t\"}]}";
    assert(ab_patio_feed_parse(j4, strlen(j4), &f));
    assert(!strcmp(f.posts[0].body, "he said \"hi\" ok"));

    /* 8. status colours and token shape */
    assert(ab_patio_status_rgb(AB_PATIO_ST_BUSY) != ab_patio_status_rgb(AB_PATIO_ST_WAIT));
    assert(ab_patio_status_rgb(AB_PATIO_ST_WAIT) != ab_patio_status_rgb(AB_PATIO_ST_IDLE));
    char tok[66] = {0};
    memset(tok, 'a', 64); tok[64] = 0;
    assert(ab_patio_token_valid(tok));
    memset(tok, 'A', 64);
    assert(ab_patio_token_valid(tok));
    tok[63] = 'g';
    assert(!ab_patio_token_valid(tok));
    tok[63] = 'a'; tok[64] = 'a';   /* 65 chars (the 65-byte buffer holds 64 + NUL; use a literal) */
    assert(!ab_patio_token_valid(tok));
    assert(!ab_patio_token_valid("abc"));
    assert(!ab_patio_token_valid(NULL));

    printf("patio feed parser: PASS\n");
    return 0;
}
