/* ai-buddy PokePET (sheet 18 entry 9): a virtual pet wearing any agent skin. Pure logic, host tested; no LVGL. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { AB_PP_OK = 0, AB_PP_HUNGRY, AB_PP_TIRED, AB_PP_SAD, AB_PP_HAPPY, AB_PP_SLEEP, AB_PP_FULL, AB_PP_ATE, AB_PP_LOVED, AB_PP_PLAYED, AB_PP_MESSY } ab_pp_mood_t;
typedef struct {
    float food, energy, mood;   /* 0..100 */
    float order;                /* 0.6.0-e: Orden 0..100 (office tidiness): eating and playing mess it up, sleeping tidies */
    bool asleep;
    bool nap;                   /* 0.6.0-d: put to bed by hand (moon); wakes by itself when rested */
    uint32_t t_fed, t_pet, t_play;   /* ms of the last feed / caress / play (for the short reactions) */
    uint32_t now;
    int skin;                   /* pet index worn */
} ab_pokepet_t;

void ab_pp_init(ab_pokepet_t *p, int skin);
/* Advance `ms`; `locked` = the lock screen is up, `hour` 0..23 local (-1 unknown, unused since 0.6.0-e).
 * Asleep = put to bed (moon) or under the lock. 0.6.0-e: the night no longer forces sleep (it made every action refuse at night). */
void ab_pp_tick(ab_pokepet_t *p, uint32_t ms, bool locked, int hour);
/* Feed at the bowl: false (refused) when full or asleep. */
bool ab_pp_feed(ab_pokepet_t *p);
/* Caress (tap on the pet): wakes nobody, +mood with a 600 ms cooldown. Returns true when it counted. */
bool ab_pp_caress(ab_pokepet_t *p);
/* 0.6.0-d: play with the ball: +mood, costs energy and a little food. Refused (false) asleep or when too tired (<15). */
bool ab_pp_play(ab_pokepet_t *p);
/* 0.6.0-d: the moon button. on=true puts it to bed (always accepted), false wakes it (refused at night / under the lock). */
bool ab_pp_nap(ab_pokepet_t *p, bool on);
ab_pp_mood_t ab_pp_mood(const ab_pokepet_t *p);
int ab_pp_pct(float v);
/* 32-bit snapshot for NVS: food, energy, mood (7 bits each) + skin (8 bits). */
uint32_t ab_pp_pack(const ab_pokepet_t *p);
void ab_pp_unpack(ab_pokepet_t *p, uint32_t v);
/* 0.6.0-e: per-agent office snapshot: food, energy, mood, order (7 bits each) + nap. */
uint32_t ab_pp_pack_care(const ab_pokepet_t *p);
void ab_pp_unpack_care(ab_pokepet_t *p, uint32_t v);
#ifdef __cplusplus
}
#endif
