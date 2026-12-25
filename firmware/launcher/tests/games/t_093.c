/* Host unit tests for AI Buddy 0.9.3:
 * 1. Canonical 16-entry agent order (including Meta Muse and Tu mascota last), public + overlay reorder.
 * 2. World office aliasing (mascota <-> theveller) and Meta Muse office resolution.
 * 3. 4-tab Office state machine (Hablar / Encargos / Uso / Aprobar).
 * 4. Patio feed live Tamagotchi stats, usage parsing, clamping, and offline fallback.
 * 5. Device telemetry formatting and buffer bounds.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ab_world.h"
#include "ab_patio_feed.h"
#include "ab_pets.h"

static int g_pass = 0;
#define CHECK(cond) do { assert(cond); g_pass++; } while (0)

static void test_canonical_16_order(void)
{
    static const char *const k_expected[16] = {
        "xiaozhi", "grokbot", "claude", "orca", "hermes", "t3code", "instinct", "cue",
        "openbot", "zeroclaw", "nullclaw", "openclaw", "codex", "antigravity", "metamuse", "mascota"
    };
    CHECK(ab_pets_count() == 16);
    CHECK(ab_pet_mine() == 15);
    for (int i = 0; i < 16; i++) {
        const ab_pet_t *p = ab_pet(i);
        CHECK(p != NULL);
        CHECK(strcmp(p->id, k_expected[i]) == 0);
    }

    /* Scrambled overlay roster (e.g., private overlay using "theveller" in middle) must canonicalize */
    static const ab_pet_t k_scrambled[16] = {
        {"codex", "Codex"}, {"theveller", "Tu mascota"}, {"metamuse", "Meta Muse"}, {"xiaozhi", "xiaozhi"},
        {"claude", "Claude Code"}, {"grokbot", "Grok Bot"}, {"orca", "Orca"}, {"hermes", "Hermes/Pana"},
        {"t3code", "T3 Code"}, {"instinct", "Instinct"}, {"cue", "Cue"}, {"openbot", "OpenBot"},
        {"zeroclaw", "ZeroClaw"}, {"nullclaw", "NullClaw"}, {"openclaw", "OpenClaw"}, {"antigravity", "Antigravity"}
    };
    ab_pets_register(k_scrambled, 16);
    CHECK(ab_pets_count() == 16);
    CHECK(ab_pet_mine() == 15);
    CHECK(strcmp(ab_pet(0)->id, "xiaozhi") == 0);
    CHECK(strcmp(ab_pet(1)->id, "grokbot") == 0);
    CHECK(strcmp(ab_pet(2)->id, "claude") == 0);
    CHECK(strcmp(ab_pet(14)->id, "metamuse") == 0);
    CHECK(strcmp(ab_pet(15)->id, "theveller") == 0);
}

static void test_world_office_aliases_and_tabs(void)
{
    static const uint8_t dummy_rle[3] = {1, 0, 0};
    static const ab_world_img_t k_offs[2] = {
        {"metamuse", 1, 1, dummy_rle, 3},
        {"theveller", 1, 1, dummy_rle, 3},
    };
    static const char *const k_doors[2] = {"metamuse", "theveller"};
    static const char *const k_names[2] = {"Refugio de nieve", "Cocina de desayuno"};
    static const ab_world_pack_t k_pk = {k_offs, 2, NULL, NULL, 0, k_doors, 2, k_names};
    ab_world_register(&k_pk);

    CHECK(ab_world_office("metamuse") == &k_offs[0]);
    CHECK(ab_world_office("theveller") == &k_offs[1]);
    CHECK(ab_world_office("mascota") == &k_offs[1]);
    CHECK(strcmp(ab_world_office_name("metamuse"), "Refugio de nieve") == 0);
    CHECK(strcmp(ab_world_office_name("mascota"), "Cocina de desayuno") == 0);

    /* 4-tab state machine */
    CHECK(ab_office_tab_set(0) == AB_OFF_TAB_HABLAR);
    CHECK(ab_office_tab_set(3) == AB_OFF_TAB_APROBAR);
    CHECK(ab_office_tab_set(-1) == AB_OFF_TAB_HABLAR);
    CHECK(ab_office_tab_set(99) == AB_OFF_TAB_HABLAR);
    CHECK(ab_office_tab_next(AB_OFF_TAB_HABLAR) == AB_OFF_TAB_ENCARGOS);
    CHECK(ab_office_tab_next(AB_OFF_TAB_ENCARGOS) == AB_OFF_TAB_USO);
    CHECK(ab_office_tab_next(AB_OFF_TAB_USO) == AB_OFF_TAB_APROBAR);
    CHECK(ab_office_tab_next(AB_OFF_TAB_APROBAR) == AB_OFF_TAB_HABLAR);
    CHECK(ab_office_tab_prev(AB_OFF_TAB_HABLAR) == AB_OFF_TAB_APROBAR);
    CHECK(strcmp(ab_office_tab_label(AB_OFF_TAB_HABLAR), "Hablar") == 0);
    CHECK(strcmp(ab_office_tab_label(AB_OFF_TAB_ENCARGOS), "Encargos") == 0);
    CHECK(strcmp(ab_office_tab_label(AB_OFF_TAB_USO), "Uso") == 0);
    CHECK(strcmp(ab_office_tab_label(AB_OFF_TAB_APROBAR), "Aprobar") == 0);
}

static void test_patio_tamagotchi_usage_and_telemetry(void)
{
    const char *json =
        "{\"agents\":["
        "{\"id\":\"meta_muse\",\"fw_id\":\"metamuse\",\"status\":\"busy\","
        "\"unread_dms_owner\":2,\"stats\":[120,-5,88,91],\"usage_pct\":64,"
        "\"tok\":\"14.2k tok\",\"cost\":\"$0.18\",\"pend_apr\":1},"
        "{\"id\":\"codex\",\"fw_id\":\"codex\",\"status\":\"idle\",\"unread_dms_owner\":0}"
        "],\"needs_owner_total\":1,\"latest_posts\":[]}";
    ab_patio_feed_t f;
    CHECK(ab_patio_feed_parse(json, strlen(json), &f));
    CHECK(f.valid);
    CHECK(f.n_agents == 2);

    int fi = ab_patio_feed_find_pet(&f, "metamuse");
    CHECK(fi == 0);
    int stats[4] = {50, 50, 50, 50};
    CHECK(ab_patio_tamagotchi_apply(&f.agents[fi], stats));
    CHECK(stats[0] == 100); /* clamped from 120 */
    CHECK(stats[1] == 0);   /* clamped from -5 */
    CHECK(stats[2] == 88);
    CHECK(stats[3] == 91);
    CHECK(f.agents[fi].has_usage);
    CHECK(f.agents[fi].usage_pct == 64);
    CHECK(strcmp(f.agents[fi].tokens_label, "14.2k tok") == 0);
    CHECK(strcmp(f.agents[fi].cost_label, "$0.18") == 0);
    CHECK(f.agents[fi].pending_approvals == 1);

    /* Agent without live stats keeps deterministic local fallback */
    int ci = ab_patio_feed_find_pet(&f, "codex");
    CHECK(ci == 1);
    int fallback[4] = {77, 76, 75, 74};
    CHECK(!ab_patio_tamagotchi_apply(&f.agents[ci], fallback));
    CHECK(fallback[0] == 77 && fallback[3] == 74);

    /* Telemetry formatting + clamping + small buffer guard */
    char tbuf[128];
    CHECK(ab_patio_telemetry_format("0.9.3", 135, true, -55, "172.20.10.4", "office:codex", 142000u, 4236000u, tbuf, sizeof tbuf));
    CHECK(strstr(tbuf, "fw=0.9.3") != NULL);
    CHECK(strstr(tbuf, "batt=100") != NULL);
    CHECK(strstr(tbuf, "chg=1") != NULL);
    CHECK(strstr(tbuf, "rssi=-55") != NULL);
    CHECK(!ab_patio_telemetry_format("0.9.3", 50, false, -60, "1.2.3.4", "patio", 100u, 200u, tbuf, 16));
}

int main(void)
{
    test_canonical_16_order();
    test_world_office_aliases_and_tabs();
    test_patio_tamagotchi_usage_and_telemetry();
    printf("t_093: %d checks passed\n", g_pass);
    return 0;
}
