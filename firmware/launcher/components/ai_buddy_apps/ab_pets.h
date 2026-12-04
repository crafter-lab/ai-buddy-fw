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
typedef struct {
    const char *id;                  /* stable id (nvs later) */
    const char *name;                /* shown under the preview */
    const char *rows[AB_PET_N];      /* NULL rows[0] = no art: placeholder */
    const char *keys;                /* palette keys, e.g. "Pph" ('.' is transparent) */
    const uint32_t *rgb;             /* one 0xRRGGBB per key */
} ab_pet_t;

/* Agentes sub-ring: 14 agents then Tu mascota (last stop). */
int ab_pets_count(void);
const ab_pet_t *ab_pet(int idx);
void ab_pets_register(const ab_pet_t *pets, int n);   /* private overlay (constructor), replaces the roster */

/* Renders pet `idx` at `scale` (nearest neighbour) into `dst` (ARGB8888, allocated on first use with `max_px` x `max_px`,
 * PSRAM when available, reused afterwards). Returns false when out of memory. */
bool ab_pet_render(int idx, int scale, int max_px, lv_image_dsc_t *dst);

#ifdef __cplusplus
}
#endif
