/* ai-buddy: agent pets for the ring selector (v4). A pet is a 24x24 pixel grid with its OWN fixed palette; the UI accent never
 * tints it. The public build only knows the roster names and draws a neutral placeholder; the real pets are registered by a
 * private overlay (ab_pets_register) because they are redraws of third-party brand marks. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "lvgl.h"
#ifdef __cplusplus
extern "C" {
#endif

#define AB_PET_N 24

/* Pet expressions (faces v4, column B). A pet may patch whole rows of its grid per expression; the extras (listening ring,
 * thinking dots, z) are drawn by code in the UI accent. */
typedef enum {
    AB_PEX_REST = 0, AB_PEX_BLINK, AB_PEX_HAPPY, AB_PEX_LISTEN, AB_PEX_THINK, AB_PEX_TALK,
    AB_PEX_SLEEP, AB_PEX_SURPRISE, AB_PEX_SAD, AB_PEX_WINK, AB_PEX_LOVE, AB_PEX_ANGRY, AB_PEX_COUNT,
} ab_pet_expr_t;
typedef struct { uint8_t expr, row; const char *line; } ab_pet_patch_t;   /* line: AB_PET_N keys, replaces rows[row] */

typedef struct {
    const char *id;                  /* stable id (nvs later) */
    const char *name;                /* shown under the preview */
    const char *rows[AB_PET_N];      /* NULL rows[0] = no art: placeholder */
    const char *keys;                /* palette keys, e.g. "Pph" ('.' is transparent) */
    const uint32_t *rgb;             /* one 0xRRGGBB per key */
    const ab_pet_patch_t *patches;   /* optional expression patches (NULL: same art for every expression) */
    int n_patches;
    /* 0.4.8, optional: a finer grid for the full-screen Cara only (launcher and patio keep the 24 grid). hd_n cells per side
     * (e.g. 48), hd_rows[hd_n] with the same palette keys, hd_patches lines of hd_n keys. aura != 0: the Cara draws the soft v4
     * aura around the silhouette. */
    int hd_n;
    const char *const *hd_rows;
    const ab_pet_patch_t *hd_patches;
    int hd_n_patches;
    int aura;
} ab_pet_t;

/* Row `row` of pet `p` for expression `ex` (patched or base); NULL when there is no art. */
const char *ab_pet_row(const ab_pet_t *p, ab_pet_expr_t ex, int row);
/* Same for the fine Cara grid (row < p->hd_n); NULL when the pet has none. */
const char *ab_pet_hd_row(const ab_pet_t *p, ab_pet_expr_t ex, int row);
/* 0xRRGGBB of palette key `k`; false for transparent/unknown keys. */
bool ab_pet_key_rgb(const ab_pet_t *p, char k, uint32_t *rgb);
/* Index of "Tu mascota" (last stop of the Agentes ring). */
int ab_pet_mine(void);

/* Agentes sub-ring: 15 named agents then Tu mascota (last stop). v6 order is in ab_pets.c. */
int ab_pets_count(void);
const ab_pet_t *ab_pet(int idx);
void ab_pets_register(const ab_pet_t *pets, int n);   /* private overlay (constructor), replaces the roster */
int ab_pet_find_id(const char *id);          /* display index, -1 if missing */
/* NVS face_style 3+n is a frozen 0.5.2 id list, not the v6 display index. */
int ab_pet_style_code(int display_idx);      /* 2 mascota, 3+n named, 0 unknown */
int ab_pet_from_style(int face_style);       /* display index for a 3+ code, else -1 */

/* Renders pet `idx` at `scale` (nearest neighbour) into `dst` (ARGB8888, allocated on first use with `max_px` x `max_px`,
 * PSRAM when available, reused afterwards). Returns false when out of memory. */
bool ab_pet_render(int idx, int scale, int max_px, lv_image_dsc_t *dst);

#ifdef __cplusplus
}
#endif
