/* host tests: PokePET loop + world engine (decode, pan, hit test, blit) with a tiny fake pack. Run: make -C tools/world-test */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ab_pokepet.h"
#include "ab_world.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
int main(void)
{
    ab_pokepet_t p; ab_pp_init(&p, 3);
    CHECK(ab_pp_mood(&p) == AB_PP_OK);
    ab_pp_tick(&p, 4 * 3600000u + 60000, false, 12);
    CHECK(p.food < 30.0f); CHECK(ab_pp_mood(&p) == AB_PP_HUNGRY);
    CHECK(ab_pp_feed(&p)); CHECK(ab_pp_mood(&p) == AB_PP_ATE);
    ab_pp_tick(&p, 2000, false, 12);
    CHECK(ab_pp_feed(&p)); CHECK(ab_pp_feed(&p)); ab_pp_tick(&p, 10, false, 12);
    CHECK(!ab_pp_feed(&p) || p.food <= 100.0f);
    p.food = 96; CHECK(!ab_pp_feed(&p));
    float m = p.mood; CHECK(ab_pp_caress(&p)); CHECK(p.mood > m); CHECK(!ab_pp_caress(&p));
    ab_pp_tick(&p, 700, false, 12); CHECK(ab_pp_caress(&p));
    ab_pp_tick(&p, 1000, true, 12); CHECK(p.asleep); CHECK(ab_pp_mood(&p) == AB_PP_SLEEP); CHECK(!ab_pp_feed(&p));
    ab_pp_tick(&p, 1000, false, 2); CHECK(!p.asleep); CHECK(ab_pp_feed(&p) || p.food >= 95.0f);   /* 0.6.0-e: night does not force sleep */
    ab_pp_tick(&p, 1000, false, 9); CHECK(!p.asleep);
    p.energy = 5; ab_pp_tick(&p, 3 * 3600000u, true, 9); CHECK(p.energy > 99.0f);
    for (int i = 0; i < 100; i++) { ab_pp_tick(&p, 3600000u, false, 12); }
    CHECK(p.food >= 0 && p.mood >= 0 && p.energy >= 0);
    ab_pokepet_t q; ab_pp_init(&q, 0); p.food = 42; p.energy = 77; p.mood = 13; p.skin = 14;
    ab_pp_unpack(&q, ab_pp_pack(&p)); CHECK(ab_pp_pct(q.food) == 42 && ab_pp_pct(q.energy) == 77 && ab_pp_pct(q.mood) == 13 && q.skin == 14);
    ab_pp_unpack(&q, 0x12345); CHECK(q.skin == 14);
    /* 0.6.0-d: play and nap */
    ab_pokepet_t r; ab_pp_init(&r, 0); ab_pp_tick(&r, 1000, false, 12);
    { float m = r.mood, e = r.energy; CHECK(ab_pp_play(&r) && r.mood > m && r.energy < e && ab_pp_mood(&r) == AB_PP_PLAYED); }
    r.energy = 10; CHECK(!ab_pp_play(&r));
    CHECK(ab_pp_nap(&r, true) && r.asleep && ab_pp_mood(&r) == AB_PP_SLEEP && !ab_pp_play(&r) && !ab_pp_feed(&r));
    ab_pp_tick(&r, 3 * 3600000u, false, 12); CHECK(!r.nap && !r.asleep && r.energy > 99.0f);   /* rested: wakes by itself */
    ab_pp_nap(&r, true); CHECK(ab_pp_nap(&r, false) && !r.asleep);
    ab_pp_tick(&r, 1000, true, 12); CHECK(r.asleep && !ab_pp_nap(&r, false));   /* under the lock it stays asleep */
    {   /* 0.6.0-e: office care: Orden drops with play/feed, recovers asleep; per-agent snapshot round trip with nap */
        ab_pokepet_t o; ab_pp_init(&o, 0); ab_pp_tick(&o, 1000, false, 3);
        float or0 = o.order; CHECK(ab_pp_play(&o) && o.order < or0);
        o.food = 40; or0 = o.order; CHECK(ab_pp_feed(&o) && o.order < or0);
        o.order = 20; ab_pp_tick(&o, 2000, false, 12); CHECK(ab_pp_mood(&o) == AB_PP_MESSY);
        ab_pp_nap(&o, true); ab_pp_tick(&o, 3600000u, false, 12); CHECK(o.order > 30.0f);
        ab_pokepet_t c; ab_pp_init(&c, 0); o.food = 42; o.energy = 77; o.mood = 13; o.order = 66;
        ab_pp_unpack_care(&c, ab_pp_pack_care(&o)); CHECK(ab_pp_pct(c.food) == 42 && ab_pp_pct(c.energy) == 77 && ab_pp_pct(c.mood) == 13 && ab_pp_pct(c.order) == 66 && c.nap == o.nap);
        ab_pp_unpack_care(&c, 0x123); CHECK(ab_pp_pct(c.order) == 66);
    }

    /* world: no pack */
    CHECK(ab_world_office("claude") == NULL); CHECK(ab_world_hit_door(0, 100, 150) == -1);
    static const uint8_t rle4[] = {3, 0x34, 0x12, 1, 0xFF, 0xFF};
    static const ab_world_img_t img = {"t", 2, 2, rle4, sizeof(rle4)};
    uint16_t px[4]; CHECK(ab_world_decode(&img, px)); CHECK(px[0] == 0x1234 && px[2] == 0x1234 && px[3] == 0xFFFF);
    static const uint8_t rle_bad[] = {5, 0, 0};
    static const ab_world_img_t bad = {"b", 2, 2, rle_bad, sizeof(rle_bad)}; CHECK(!ab_world_decode(&bad, px));
    static const ab_world_img_t shrt = {"s", 2, 2, rle4, 3}; CHECK(!ab_world_decode(&shrt, px));
    CHECK(ab_world_pan_for(0) == 0); CHECK(ab_world_pan_for(239) == 80); CHECK(ab_world_pan_for(120) == 40);
    static const ab_world_bot_t bots[] = {{"a", 100, 100, 0}, {"b", 200, 120, 1}};
    static const char *const doors[] = {"a", "b"};
    static const ab_world_img_t offs[] = {{"a", 2, 2, rle4, sizeof(rle4)}, {"b", 2, 2, rle4, sizeof(rle4)}};
    static const char *const names[] = {"Sala A", "Sala B"};
    static const ab_world_pack_t pk = {offs, 2, &img, bots, 2, doors, 2, names};
    ab_world_register(&pk);
    CHECK(ab_world_office("b") == &offs[1]); CHECK(!strcmp(ab_world_office_name("a"), "Sala A"));
    int x, y; bool f; ab_world_bot_at(0, 0, &x, &y, &f); CHECK(x == 100 && y == 100 && !f);
    for (uint32_t t = 0; t < 30000; t += 333) { ab_world_bot_at(1, t, &x, &y, &f); CHECK(abs(x - 200) <= 6 && abs(y - 120) <= 2); }
    /* bot 0 at ox 40 on screen: x (100-40)*3-7 = 173, body y (100*3-7)-30 = 263 */
    CHECK(ab_world_hit_bot(40, 173, 263, 0) == 0); CHECK(ab_world_hit_bot(40, 400, 50, 0) == -1);
    /* door 1 x0 = 19.6 -> (19-0)*3-7 = 50; y band 95..161 */
    CHECK(ab_world_hit_door(0, 60, 130) == 1); CHECK(ab_world_hit_door(0, 60, 200) == -1); CHECK(ab_world_hit_door(0, 15, 130) == 0);
    static uint16_t w[AB_PATIO_W * AB_PATIO_H]; for (int i = 0; i < AB_PATIO_W * AB_PATIO_H; i++) { w[i] = 0xFFFF; }
    ab_world_blit_pet(w, 0, 50, 50, false);
    int changed = 0; for (int i = 0; i < AB_PATIO_W * AB_PATIO_H; i++) { changed += w[i] != 0xFFFF; } CHECK(changed > 20);
    CHECK(w[51 * AB_PATIO_W + 50] != 0xFFFF);   /* shadow under the feet */
    ab_world_blit_pet(w, 0, -30, 300, true);    /* off-world: no crash */
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
