/* ai-buddy PokePET (sheet 18 entry 9): a virtual pet wearing any agent skin. Pure logic, host tested; no LVGL. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    AB_PP_OK = 0, AB_PP_HUNGRY, AB_PP_TIRED, AB_PP_SAD, AB_PP_HAPPY, AB_PP_SLEEP,
    AB_PP_FULL, AB_PP_ATE, AB_PP_LOVED, AB_PP_PLAYED, AB_PP_MESSY, AB_PP_TIDIED
} ab_pp_mood_t;

typedef struct {
    float food, energy, mood;   /* 0..100 */
    float order;                /* 0.6.0-e: Orden 0..100 (office tidiness): eating and playing mess it up, sleeping/tidying restores */
    bool asleep;
    bool nap;                   /* 0.6.0-d: put to bed by hand (moon); wakes by itself when rested */
    uint32_t t_fed, t_pet, t_play, t_order;   /* ms of the last feed / caress / play / tidy (for short reactions) */
    uint32_t now;
    int skin;                   /* pet index worn */
} ab_pokepet_t;

/* 0.8.8 PokePET v2: per-agent XP and level progression (persisted in nvs_ext as px_<id>, separate from pp_<id>). */
#define AB_PP_XP_PER_LEVEL   100u
#define AB_PP_MAX_LEVEL      50u
#define AB_PP_MAX_XP         ((AB_PP_MAX_LEVEL - 1u) * AB_PP_XP_PER_LEVEL)
#define AB_PP_PET_XP_CD_MS   60000u
#define AB_PP_XP_FEED        3u
#define AB_PP_XP_CARESS      1u
#define AB_PP_XP_PLAY        5u
#define AB_PP_XP_ORDER       3u
#define AB_PP_XP_REST        4u
#define AB_PP_XP_GAME        3u
#define AB_PP_FEED_ALL_CD_SEC 900u   /* 15-minute collective Patio feed cooldown */

typedef struct {
    uint32_t xp;            /* 0..AB_PP_MAX_XP */
    uint32_t last_pet_xp;   /* ms timestamp for 60s caress XP cooldown */
    bool has_pet_xp;
} ab_pp_progress_t;

typedef struct {
    int fed;
    int full;
    int asleep;
    int skipped;
    uint32_t fed_mask;      /* bit i set if pets[i] ate (for i < 32) */
    uint32_t xp_total;
} ab_pp_feed_all_result_t;

void ab_pp_init(ab_pokepet_t *p, int skin);
/* Advance `ms`; `locked` = the lock screen is up, `hour` 0..23 local (-1 unknown, unused since 0.6.0-e). */
void ab_pp_tick(ab_pokepet_t *p, uint32_t ms, bool locked, int hour);
/* Feed at the bowl: false (refused) when full or asleep. */
bool ab_pp_feed(ab_pokepet_t *p);
/* Caress (tap on the pet): wakes nobody, +mood with a 600 ms cooldown. Returns true when it counted. */
bool ab_pp_caress(ab_pokepet_t *p);
/* 0.6.0-d: play with the ball: +mood, costs energy and a little food. Refused (false) asleep or when too tired (<15). */
bool ab_pp_play(ab_pokepet_t *p);
/* 0.6.0-d: the moon button. on=true puts it to bed (always accepted), false wakes it (refused under the lock). */
bool ab_pp_nap(ab_pokepet_t *p, bool on);
/* 0.8.8: tidy the office (Ordenar). Refused (false) when asleep or order >= 95. */
bool ab_pp_tidy(ab_pokepet_t *p);
ab_pp_mood_t ab_pp_mood(const ab_pokepet_t *p);
int ab_pp_pct(float v);

/* 32-bit snapshot for NVS: food, energy, mood (7 bits each) + skin (8 bits). */
uint32_t ab_pp_pack(const ab_pokepet_t *p);
void ab_pp_unpack(ab_pokepet_t *p, uint32_t v);
/* 0.6.0-e: per-agent office snapshot: food, energy, mood, order (7 bits each) + nap. */
uint32_t ab_pp_pack_care(const ab_pokepet_t *p);
void ab_pp_unpack_care(ab_pokepet_t *p, uint32_t v);

/* 0.8.8: XP & levels progression + NVS packing (px_<id>). */
void ab_pp_prog_init(ab_pp_progress_t *pr);
uint32_t ab_pp_level(uint32_t xp);
uint32_t ab_pp_level_xp(uint32_t xp);
uint32_t ab_pp_xp_add(ab_pp_progress_t *pr, uint32_t delta);
uint32_t ab_pp_xp_caress(ab_pp_progress_t *pr, uint32_t now_ms);
uint32_t ab_pp_pack_prog(const ab_pp_progress_t *pr);
void ab_pp_unpack_prog(ab_pp_progress_t *pr, uint32_t v);
/* Safe NVS key builder (max 15 chars + NUL, sanitized, collision-resistant for long ids). */
void ab_pp_key(const char *prefix, const char *id, char *out, size_t out_sz);

/* 0.8.8: Patio collective "Dar comida a todos" with 15-minute cooldown. */
uint32_t ab_pp_feed_all_remaining(uint32_t now_sec, uint32_t last_sec);
ab_pp_feed_all_result_t ab_pp_feed_all(ab_pokepet_t *pets, ab_pp_progress_t *progs, int count,
                                       uint32_t *last_sec, uint32_t now_sec);
#ifdef __cplusplus
}
#endif
