/* Host unit tests for AI Buddy 0.9.4: automatic watch face per agent, canonical order, aliases. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ab_auto_face.h"
#include "ab_pets.h"

static int g_pass = 0;
#define CHECK(cond) do { assert(cond); g_pass++; } while (0)

static const char *const k_ids[16] = {
    "xiaozhi", "grokbot", "claude", "orca", "hermes", "t3code", "instinct", "cue",
    "openbot", "zeroclaw", "nullclaw", "openclaw", "codex", "antigravity", "metamuse", "mascota"
};

static void test_all_16_agents(void)
{
    CHECK(ab_pets_count() == 16);
    for (int i = 0; i < 15; i++) {
        CHECK(ab_auto_face_pet_index(k_ids[i]) == i);
        CHECK(ab_auto_face_style_for_agent(k_ids[i]) == 3 + i);   /* own pixel skin */
    }
    CHECK(ab_auto_face_pet_index("mascota") == 15);
    CHECK(ab_auto_face_style_for_agent("mascota") == AB_AUTO_FACE_MINE);
    CHECK(ab_auto_face_style_for_agent("theveller") == AB_AUTO_FACE_MINE);
    CHECK(ab_auto_face_pet_index("theveller") == 15);
    /* Meta Muse has its own skin, never the mascot fallback */
    CHECK(ab_auto_face_style_for_agent("metamuse") == 3 + 14);
    /* Grok Bot agent uses its roster skin (index 1), distinct from the Grok eyes style (1) */
    CHECK(ab_auto_face_style_for_agent("grokbot") == 4);
}

static void test_unknown_and_scrambled_overlay(void)
{
    CHECK(ab_auto_face_style_for_agent(NULL) == AB_AUTO_FACE_NONE);
    CHECK(ab_auto_face_style_for_agent("") == AB_AUTO_FACE_NONE);
    CHECK(ab_auto_face_style_for_agent("nobody") == AB_AUTO_FACE_NONE);
    CHECK(ab_auto_face_style_for_agent("Mascota") == AB_AUTO_FACE_NONE);   /* ids are case sensitive */

    static const ab_pet_t k_scrambled[16] = {
        {"codex", "Codex"}, {"theveller", "Tu mascota"}, {"metamuse", "Meta Muse"}, {"xiaozhi", "xiaozhi"},
        {"claude", "Claude Code"}, {"grokbot", "Grok Bot"}, {"orca", "Orca"}, {"hermes", "Hermes/Pana"},
        {"t3code", "T3 Code"}, {"instinct", "Instinct"}, {"cue", "Cue"}, {"openbot", "OpenBot"},
        {"zeroclaw", "ZeroClaw"}, {"nullclaw", "NullClaw"}, {"openclaw", "OpenClaw"}, {"antigravity", "Antigravity"}
    };
    ab_pets_register(k_scrambled, 16);
    for (int i = 0; i < 15; i++) { CHECK(ab_auto_face_style_for_agent(k_ids[i]) == 3 + i); }
    CHECK(ab_auto_face_style_for_agent("mascota") == AB_AUTO_FACE_MINE);
    CHECK(ab_auto_face_style_for_agent("theveller") == AB_AUTO_FACE_MINE);
}

int main(void)
{
    test_all_16_agents();
    test_unknown_and_scrambled_overlay();
    printf("t_094: %d checks passed\n", g_pass);
    return 0;
}
