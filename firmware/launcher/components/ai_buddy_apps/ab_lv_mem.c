/* ring (0.4.1): LVGL heap in PSRAM (CONFIG_LV_USE_CUSTOM_MALLOC). With the C library allocator every LVGL object, style and
 * draw task below CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL (4 KB) landed in internal RAM, and the panel driver needs a ~46 KB
 * contiguous internal DMA bounce buffer per flush (draw buffers are in PSRAM). The first ring build ran out of it on the device
 * ("Failed to allocate priv TX buffer"). Nothing LVGL allocates is touched by DMA, so it all goes to PSRAM; internal RAM is
 * only the fallback. */
#include <string.h>
#include "lvgl.h"
#include "esp_heap_caps.h"

#if LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM
#define AB_LV_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes) { LV_UNUSED(mem); LV_UNUSED(bytes); return NULL; }
void lv_mem_remove_pool(lv_mem_pool_t pool) { LV_UNUSED(pool); }

void *lv_malloc_core(size_t size)
{
    void *p = heap_caps_malloc(size, AB_LV_CAPS);
    return p ? p : heap_caps_malloc(size, MALLOC_CAP_8BIT);
}
void *lv_realloc_core(void *p, size_t new_size)
{
    void *q = heap_caps_realloc(p, new_size, AB_LV_CAPS);
    return q ? q : heap_caps_realloc(p, new_size, MALLOC_CAP_8BIT);
}
void lv_free_core(void *p) { heap_caps_free(p); }

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p)
{
    memset(mon_p, 0, sizeof(*mon_p));
    mon_p->total_size = heap_caps_get_total_size(AB_LV_CAPS);
    mon_p->free_size = heap_caps_get_free_size(AB_LV_CAPS);
    mon_p->free_biggest_size = heap_caps_get_largest_free_block(AB_LV_CAPS);
    mon_p->used_pct = mon_p->total_size ? (uint8_t)(100 - (100 * mon_p->free_size) / mon_p->total_size) : 0;
}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
#endif
