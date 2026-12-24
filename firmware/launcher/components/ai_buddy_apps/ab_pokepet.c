/* ai-buddy PokePET core loop (see ab_pokepet.h). Rates per hour of real time, tuned so a day without care ends hungry but
 * never dead: no pet ever dies or leaves. */
#include "ab_pokepet.h"
#include <stdio.h>
#include <string.h>

#define H(ms) ((float)(ms) / 3600000.0f)
static float clamp(float v) { return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v); }

void ab_pp_init(ab_pokepet_t *p, int skin)
{
    p->food = 70.0f; p->energy = 80.0f; p->mood = 70.0f; p->order = 80.0f; p->asleep = false; p->nap = false;
    p->t_fed = p->t_pet = p->t_play = p->t_order = 0; p->now = 1; p->skin = skin;
}

void ab_pp_tick(ab_pokepet_t *p, uint32_t ms, bool locked, int hour)
{
    (void)hour;
    p->asleep = locked || p->nap;
    p->now += ms;
    const float h = H(ms);
    if (p->asleep) {
        p->energy += 40.0f * h;        /* about 2.5 h from empty to full */
        p->food -= 4.0f * h;
        p->order += 15.0f * h;         /* tidies up while it rests */
    } else {
        p->order -= 2.0f * h;
        p->energy -= 8.0f * h;         /* about 12 h awake */
        p->food -= 10.0f * h;          /* hungry (<30) after ~4 h from 70 */
        if (p->food < 30.0f || p->energy < 20.0f) { p->mood -= 12.0f * h; }
        else { p->mood -= 3.0f * h; }
    }
    p->food = clamp(p->food); p->energy = clamp(p->energy); p->mood = clamp(p->mood); p->order = clamp(p->order);
    if (p->nap && p->energy >= 99.0f) { p->nap = false; p->asleep = locked; }   /* rested: up by itself */
}

bool ab_pp_feed(ab_pokepet_t *p)
{
    if (p->asleep || p->food >= 95.0f) { return false; }
    p->food = clamp(p->food + 30.0f);
    p->mood = clamp(p->mood + 5.0f);
    p->order = clamp(p->order - 4.0f);
    p->t_fed = p->now;
    return true;
}

bool ab_pp_caress(ab_pokepet_t *p)
{
    if (p->t_pet && p->now - p->t_pet < 600) { return false; }
    p->mood = clamp(p->mood + (p->asleep ? 2.0f : 8.0f));
    p->t_pet = p->now;
    return true;
}

bool ab_pp_play(ab_pokepet_t *p)
{
    if (p->asleep || p->energy < 15.0f) { return false; }
    p->mood = clamp(p->mood + 12.0f);
    p->energy = clamp(p->energy - 6.0f);
    p->food = clamp(p->food - 3.0f);
    p->order = clamp(p->order - 6.0f);
    p->t_play = p->now;
    return true;
}

bool ab_pp_nap(ab_pokepet_t *p, bool on)
{
    if (on) { p->nap = true; p->asleep = true; return true; }
    if (!p->nap) { return false; }   /* asleep because of the lock: stays asleep */
    p->nap = false; p->asleep = false;
    return true;
}

bool ab_pp_tidy(ab_pokepet_t *p)
{
    if (!p || p->asleep || p->order >= 95.0f) { return false; }
    p->order = clamp(p->order + 35.0f);
    p->mood = clamp(p->mood + 4.0f);
    p->t_order = p->now;
    return true;
}

ab_pp_mood_t ab_pp_mood(const ab_pokepet_t *p)
{
    if (p->asleep) { return AB_PP_SLEEP; }
    if (p->t_pet && p->now - p->t_pet < 1500) { return AB_PP_LOVED; }
    if (p->t_play && p->now - p->t_play < 1500) { return AB_PP_PLAYED; }
    if (p->t_fed && p->now - p->t_fed < 1500) { return AB_PP_ATE; }
    if (p->t_order && p->now - p->t_order < 1500) { return AB_PP_TIDIED; }
    if (p->food < 30.0f) { return AB_PP_HUNGRY; }
    if (p->energy < 20.0f) { return AB_PP_TIRED; }
    if (p->mood < 30.0f) { return AB_PP_SAD; }
    if (p->order < 25.0f) { return AB_PP_MESSY; }
    if (p->food >= 95.0f) { return AB_PP_FULL; }
    if (p->mood >= 80.0f) { return AB_PP_HAPPY; }
    return AB_PP_OK;
}

int ab_pp_pct(float v) { return (int)(clamp(v) + 0.5f); }

uint32_t ab_pp_pack(const ab_pokepet_t *p)
{
    const uint32_t f = (uint32_t)ab_pp_pct(p->food) & 127, e = (uint32_t)ab_pp_pct(p->energy) & 127, m = (uint32_t)ab_pp_pct(p->mood) & 127;
    return f | e << 7 | m << 14 | ((uint32_t)p->skin & 255) << 21 | 1u << 31;
}
void ab_pp_unpack(ab_pokepet_t *p, uint32_t v)
{
    if (!(v >> 31)) { return; }
    p->food = (float)(v & 127); p->energy = (float)(v >> 7 & 127); p->mood = (float)(v >> 14 & 127); p->skin = (int)(v >> 21 & 255);
    p->food = clamp(p->food); p->energy = clamp(p->energy); p->mood = clamp(p->mood);
}

uint32_t ab_pp_pack_care(const ab_pokepet_t *p)
{
    const uint32_t f = (uint32_t)ab_pp_pct(p->food) & 127, e = (uint32_t)ab_pp_pct(p->energy) & 127, m = (uint32_t)ab_pp_pct(p->mood) & 127;
    const uint32_t o = (uint32_t)ab_pp_pct(p->order) & 127;
    return f | e << 7 | m << 14 | o << 21 | (p->nap ? 1u : 0u) << 28 | 1u << 31;
}
void ab_pp_unpack_care(ab_pokepet_t *p, uint32_t v)
{
    if (!(v >> 31)) { return; }
    p->food = clamp((float)(v & 127)); p->energy = clamp((float)(v >> 7 & 127)); p->mood = clamp((float)(v >> 14 & 127));
    p->order = clamp((float)(v >> 21 & 127)); p->nap = (v >> 28 & 1) != 0; p->asleep = p->nap;
}

/* ---- 0.8.8 XP & Levels ---- */
void ab_pp_prog_init(ab_pp_progress_t *pr)
{
    if (!pr) { return; }
    pr->xp = 0; pr->last_pet_xp = 0; pr->has_pet_xp = false;
}

uint32_t ab_pp_level(uint32_t xp)
{
    if (xp > AB_PP_MAX_XP) { xp = AB_PP_MAX_XP; }
    const uint32_t lvl = 1u + xp / AB_PP_XP_PER_LEVEL;
    return lvl > AB_PP_MAX_LEVEL ? AB_PP_MAX_LEVEL : lvl;
}

uint32_t ab_pp_level_xp(uint32_t xp)
{
    if (xp >= AB_PP_MAX_XP) { return AB_PP_XP_PER_LEVEL; }
    return xp % AB_PP_XP_PER_LEVEL;
}

uint32_t ab_pp_xp_add(ab_pp_progress_t *pr, uint32_t delta)
{
    if (!pr || delta == 0) { return 0; }
    const uint32_t before = pr->xp > AB_PP_MAX_XP ? AB_PP_MAX_XP : pr->xp;
    uint32_t after = before + delta;
    if (after < before || after > AB_PP_MAX_XP) { after = AB_PP_MAX_XP; }
    pr->xp = after;
    return after - before;
}

uint32_t ab_pp_xp_caress(ab_pp_progress_t *pr, uint32_t now_ms)
{
    if (!pr) { return 0; }
    if (pr->has_pet_xp && (uint32_t)(now_ms - pr->last_pet_xp) < AB_PP_PET_XP_CD_MS) { return 0; }
    pr->has_pet_xp = true;
    pr->last_pet_xp = now_ms;
    return ab_pp_xp_add(pr, AB_PP_XP_CARESS);
}

uint32_t ab_pp_pack_prog(const ab_pp_progress_t *pr)
{
    const uint32_t xp = pr ? (pr->xp > AB_PP_MAX_XP ? AB_PP_MAX_XP : pr->xp) : 0u;
    return (xp & 0xFFFFu) | (1u << 24) | (1u << 31);
}

void ab_pp_unpack_prog(ab_pp_progress_t *pr, uint32_t v)
{
    if (!pr) { return; }
    if (!(v >> 31)) { return; }
    if (((v >> 24) & 0x0Fu) != 1u) { return; }
    uint32_t xp = v & 0xFFFFu;
    if (xp > AB_PP_MAX_XP) { xp = AB_PP_MAX_XP; }
    pr->xp = xp;
}

void ab_pp_key(const char *prefix, const char *id, char *out, size_t out_sz)
{
    if (!out || out_sz == 0) { return; }
    const char *pf = prefix ? prefix : "pp_";
    const char *src = (id && id[0]) ? id : "x";
    char clean[32];
    size_t n = 0;
    for (size_t i = 0; src[i] && n + 1 < sizeof(clean); i++) {
        const char c = src[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        clean[n++] = ok ? c : '_';
    }
    clean[n] = '\0';
    if (n == 0) { clean[0] = 'x'; clean[1] = '\0'; n = 1; }
    const size_t pf_len = strlen(pf);
    const size_t max_id = pf_len < 15 ? (15 - pf_len) : 0;
    if (n <= max_id) {
        snprintf(out, out_sz, "%s%s", pf, clean);
    } else {
        /* FNV-1a 16-bit suffix prevents truncated NVS key collisions for ids > 11 chars */
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++) { h ^= (uint8_t)clean[i]; h *= 16777619u; }
        const size_t keep = max_id > 5 ? (max_id - 5) : 0;
        snprintf(out, out_sz, "%s%.*s_%04x", pf, (int)keep, clean, (unsigned)((h ^ (h >> 16)) & 0xFFFFu));
    }
}

/* ---- 0.8.8 Patio Feed All ---- */
uint32_t ab_pp_feed_all_remaining(uint32_t now_sec, uint32_t last_sec)
{
    if (last_sec == 0 || now_sec < last_sec) { return 0; }
    const uint32_t elapsed = now_sec - last_sec;
    return elapsed >= AB_PP_FEED_ALL_CD_SEC ? 0u : (AB_PP_FEED_ALL_CD_SEC - elapsed);
}

ab_pp_feed_all_result_t ab_pp_feed_all(ab_pokepet_t *pets, ab_pp_progress_t *progs, int count,
                                       uint32_t *last_sec, uint32_t now_sec)
{
    ab_pp_feed_all_result_t res;
    memset(&res, 0, sizeof(res));
    if (!pets || count <= 0) { return res; }
    if (last_sec && ab_pp_feed_all_remaining(now_sec, *last_sec) > 0) { return res; }
    for (int i = 0; i < count; i++) {
        if (pets[i].asleep) {
            res.asleep++;
        } else if (pets[i].food >= 95.0f) {
            res.full++;
        } else if (ab_pp_feed(&pets[i])) {
            res.fed++;
            if (i < 32) { res.fed_mask |= (1u << (unsigned)i); }
            if (progs) { res.xp_total += ab_pp_xp_add(&progs[i], AB_PP_XP_FEED); }
        } else {
            res.skipped++;
        }
    }
    if (res.fed > 0 && last_sec) { *last_sec = now_sec; }
    return res;
}
