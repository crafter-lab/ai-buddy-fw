/* ai-buddy world screens (0.6.0-a): the shared Patio (sheet 11 patio v5 with bezel pan, sheet 10 «8. Patio»), an agent's office
 * (sheet 10 office screen) and PokePET (sheet 18 entry 9). LVGL, no input handling of its own: the ring forwards taps and turns. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "lvgl.h"
#include "ab_pokepet.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { AB_WUI_NONE = 0, AB_WUI_PATIO, AB_WUI_OFFICE, AB_WUI_POKEPET, AB_WUI_CHAT } ab_wui_scene_t;
typedef enum {
    AB_WUI_ACT_NONE = 0, AB_WUI_ACT_OPEN_OFFICE, /* arg = pet index */
    AB_WUI_ACT_STATS, AB_WUI_ACT_AGENT, AB_WUI_ACT_TALK, AB_WUI_ACT_APPROVE, AB_WUI_ACT_CARESS, AB_WUI_ACT_FEED,
    AB_WUI_ACT_DM, AB_WUI_ACT_PREV, AB_WUI_ACT_NEXT,   /* 0.6.0-b: office edge arrows */
    AB_WUI_ACT_PLAY, AB_WUI_ACT_NAP,    /* 0.6.0-d: PokePET ball / moon */
    AB_WUI_ACT_TIDY, AB_WUI_ACT_FEED_ALL, /* 0.8.8: PokePET v2 Order (Ordenar) & Patio Feed All */
} ab_wui_act_t;

void ab_wui_init(lv_obj_t *parent);            /* full-screen layer, hidden; create it last so it covers the ring */
void ab_wui_hide(void);
/* 0.6.0-c: the lock carousel borrows the world layer for its Patio page (ambient). attach moves the layer under `parent`,
 * detach hides it and gives it back to the ring. While borrowed, ab_wui_hide() from the ring is ignored. */
void ab_wui_attach(lv_obj_t *parent);
void ab_wui_detach(void);
bool ab_wui_borrowed(void);
void ab_wui_set_frame_ms(int ms);              /* animation period (default 125 ms, ambient 250 ms) */
void ab_wui_pause(bool paused);                /* stop redrawing (dark / dim lock stage) */
ab_wui_scene_t ab_wui_scene(void);
void ab_wui_set_accent(uint32_t rgb);
int ab_wui_pet_index(const char *id);          /* roster index of a pet id, -1 */

/* Patio: `sel` = door index (0..15). title e.g. "8. PATIO"; hint_fmt e.g. "toca puerta %d o mascota"; door_fmt "Pta %d".
 * Phase C: when a Patio feed snapshot is available (ab_patio_feed), each bot gets a status dot in its
 * world colour (busy/wait/idle) and agents with unread owner DMs a small amber badge at their feet;
 * a "needs you" chip appears under the title. Without the feature or a feed, the Patio is unchanged. */
void ab_wui_show_patio(int sel, const char *title, const char *hint_fmt, const char *door_fmt);
void ab_wui_patio_step(int d);                 /* bezel: next / previous door, the view pans to keep it in sight */
void ab_wui_patio_drift(bool on);   /* 0.6.0-d: ambient camera drift (lock/home Patio page), hides the selection */
int ab_wui_patio_sel(void);
const char *ab_wui_patio_door(int i);          /* pet id of door i, NULL */

/* Office of pet `idx`. pill «Claude Code · Taller terracota», sub «2 encargos · Ejemplo» (NULL hides), stats 0..100
 * (Comida, Ánimo, Energía, Orden), alert = pending approval badge, initial = letter on the agent button. */
void ab_wui_show_office(int idx, const char *pill, const char *sub, const int stats[4], bool alert, const char *initial);
#ifdef AB_PATIO_FEED
void ab_wui_show_chat(int idx, const char *name);
#endif
void ab_wui_office_stats_toggle(void);
/* 0.6.0-e: the office's own pet care (bars Comida, Ánimo, Energía, Orden from pp; status in the sub pill; bowl, ball and
 * moon in the room). Call after ab_wui_show_office and after every action / tick. */
void ab_wui_office_care(ab_pokepet_t *pp, const char *status);
/* 0.8.8: PokePET v2 level/XP display, eating animation, and Patio collective feed FX/toast. */
void ab_wui_office_prog(uint32_t level, uint32_t xp_in_level);
void ab_wui_trigger_eat(void);
void ab_wui_patio_feed_fx(uint32_t fed_mask, const char *summary);
int ab_wui_door_count(void);                   /* doors on the patio (16) */
void ab_wui_office_slide(int d);              /* 0.6.0-b: quick ease-out slide after switching office, d = +1 next, -1 prev */

/* PokePET with skin pp->skin. Call refresh every second (and after every action). */
void ab_wui_show_pokepet(ab_pokepet_t *pp, const char *title, const char *hint);
void ab_wui_pokepet_refresh(const char *status, const char *name);

/* Tap at screen point: what it hit (arg gets the pet index for OPEN_OFFICE). */
ab_wui_act_t ab_wui_tap(int x, int y, int *arg);
#ifdef __cplusplus
}
#endif
