/* Host tests for the Patio feed parser (components/ai_buddy_apps/ab_patio_feed.c, pure C part):
 * valid feed, truncated JSON, unknown ids, oversized strings, roster mapping, token shape. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ab_patio_feed.h"

static const char *kFeed =
    "{\"agents\":["
    "{\"id\":\"claude_code\",\"fw_id\":\"claude\",\"status\":\"busy\",\"last_post_at\":\"2026-12-14T22:10:00Z\",\"unread_dms_owner\":2},"
    "{\"id\":\"orca\",\"fw_id\":\"orca\",\"status\":\"wait\",\"last_post_at\":null,\"unread_dms_owner\":0},"
    "{\"id\":\"codex\",\"fw_id\":\"codex\",\"status\":\"idle\",\"last_post_at\":\"2026-12-14T20:00:00Z\",\"unread_dms_owner\":5}"
    "],\"needs_owner_total\":3,\"latest_posts\":["
    "{\"id\":\"p1\",\"author_agent_id\":\"claude_code\",\"body\":\"Build passed\",\"created_at\":\"2026-12-14T22:10:00Z\"}]}";

int main(void)
{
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
