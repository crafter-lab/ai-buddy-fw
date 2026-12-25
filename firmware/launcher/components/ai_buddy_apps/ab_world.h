/* ai-buddy world: agent offices, the shared patio and PokePET (phase 3 art, 0.6.0-a). Engine only: no artwork lives here.
 * The office and patio pictures (sheet 11 offices_sheet v5) are registered at boot by a PRIVATE overlay (ab_world_register),
 * the same way ab_pets_register brings the agents' pets. Without the overlay every scene falls back to a plain floor. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

/* One picture: RGB565 run-length encoded as [count 1..255][lo][hi] triplets, w*h pixels in total. */
typedef struct { const char *id; uint16_t w, h; const uint8_t *rle; uint32_t len; } ab_world_img_t;
/* A bot standing in the patio: pet id, world x (centre), world y (feet), facing left. */
typedef struct { const char *id; int16_t x, y; uint8_t flip; } ab_world_bot_t;
typedef struct {
    const ab_world_img_t *offices; int n_offices;   /* 120x120 each, id = pet id */
    const ab_world_img_t *patio;                    /* 240x160, without bots */
    const ab_world_bot_t *bots; int n_bots;         /* sheet 11 positions */
    const char *const *doors; int n_doors;          /* door order, left to right */
    const char *const *office_names;                /* per office (same order): «Taller terracota»… may be NULL */
} ab_world_pack_t;

void ab_world_register(const ab_world_pack_t *pack);
const ab_world_pack_t *ab_world_pack(void);         /* NULL without the private overlay */
const ab_world_img_t *ab_world_office(const char *id);
const char *ab_world_office_name(const char *id);   /* NULL when unknown */

/* Decodes into dst (w*h RGB565). False when the data is short or overflows. */
bool ab_world_decode(const ab_world_img_t *img, uint16_t *dst);

#define AB_PATIO_W 240
#define AB_PATIO_H 160
#define AB_PATIO_VIEW 160      /* world px visible across the screen (scale 3, 480 px, centre 466 shown) */
#define AB_PATIO_DOOR_X(i) (5.0f + (i) * 14.6f)
/* Pan for the view that keeps world x `wx` centred, clamped to 0..AB_PATIO_W-AB_PATIO_VIEW. */
int ab_world_pan_for(int wx);
/* Idle wander: a bot's world position at time ms (small loop around its sheet spot, deterministic per bot). */
void ab_world_bot_at(int i, uint32_t ms, int *x, int *y, bool *flip);
/* Bot index under the screen point (sx, sy) for pan ox, or -1. Screen = (world - ox) * 3 - 7. */
int ab_world_hit_bot(int ox, int sx, int sy, uint32_t ms);
/* Door index under the screen point, or -1. */
int ab_world_hit_door(int ox, int sx, int sy);
/* Blit a 24x24 pet (feet at wy, centred on wx) into a 240x160 RGB565 world buffer, with the sheet's soft shadow. */
void ab_world_blit_pet(uint16_t *world, int pet_idx, int wx, int wy, bool flip);
/* 0.9.3: 4 swipe/tap modes inside each Agent Office (Hablar · Encargos · Uso · Aprobar). */
typedef enum {
    AB_OFF_TAB_HABLAR = 0,
    AB_OFF_TAB_ENCARGOS = 1,
    AB_OFF_TAB_USO = 2,
    AB_OFF_TAB_APROBAR = 3,
    AB_OFF_TAB_COUNT = 4,
} ab_office_tab_t;

ab_office_tab_t ab_office_tab_next(ab_office_tab_t cur);
ab_office_tab_t ab_office_tab_prev(ab_office_tab_t cur);
ab_office_tab_t ab_office_tab_set(int idx);
const char *ab_office_tab_label(ab_office_tab_t tab);
#ifdef __cplusplus
}
#endif
