/* ai-buddy PokePET core loop (see ab_pokepet.h). Rates per hour of real time, tuned so a day without care ends hungry but
 * never dead: no pet ever dies or leaves. */
#include "ab_pokepet.h"

#define H(ms) ((float)(ms) / 3600000.0f)
static float clamp(float v) { return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v); }

void ab_pp_init(ab_pokepet_t *p, int skin)
{
    p->food = 70.0f; p->energy = 80.0f; p->mood = 70.0f; p->order = 80.0f; p->asleep = false; p->nap = false;
    p->t_fed = p->t_pet = p->t_play = 0; p->now = 1; p->skin = skin;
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
    if (!p->nap) { return false; }   /* asleep because of the night or the lock: stays asleep */
    p->nap = false; p->asleep = false;
    return true;
}

ab_pp_mood_t ab_pp_mood(const ab_pokepet_t *p)
{
    if (p->asleep) { return AB_PP_SLEEP; }
    if (p->t_pet && p->now - p->t_pet < 1500) { return AB_PP_LOVED; }
    if (p->t_play && p->now - p->t_play < 1500) { return AB_PP_PLAYED; }
    if (p->t_fed && p->now - p->t_fed < 1500) { return AB_PP_ATE; }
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
