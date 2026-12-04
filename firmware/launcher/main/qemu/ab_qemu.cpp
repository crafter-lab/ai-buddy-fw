#include <cstdio>
#include <cstring>
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lvgl.h"
#include "mbedtls/base64.h"
#include "ab_qemu.h"

static const char *TAG = "QEMU";
static SemaphoreHandle_t s_lv_mx;
static uint16_t *s_panel;      /* what the "panel" shows: only flushed strips land here */
static uint16_t *s_snap;       /* panel copy taken before the forced full repaint */
static const int W = 466, H = 466, STRIP = 50;
static volatile int s_tx, s_ty, s_down;
static uint32_t s_flushed_px;

bool ab_qemu_lock(int ms) { return xSemaphoreTakeRecursive(s_lv_mx, ms < 0 ? portMAX_DELAY : pdMS_TO_TICKS(ms)) == pdTRUE; }
void ab_qemu_unlock() { xSemaphoreGiveRecursive(s_lv_mx); }

/* identical to the Waveshare BSP rounder_event_cb (esp32_s3_touch_amoled_1_75c.c) */
static void rounder_event_cb(lv_event_t *e)
{
    lv_area_t *area = (lv_area_t *)lv_event_get_param(e);
    uint16_t x1 = area->x1, x2 = area->x2, y1 = area->y1, y2 = area->y2;
    area->x1 = (x1 >> 1) << 1;
    area->y1 = (y1 >> 1) << 1;
    area->x2 = ((x2 >> 1) << 1) + 1;
    area->y2 = ((y2 >> 1) << 1) + 1;
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    /* the CO5300 needs even start / odd end; a flush that violates it would be garbled on the device */
    if ((a->x1 & 1) || !(a->x2 & 1) || (a->y1 & 1) || !(a->y2 & 1)) { ESP_LOGW(TAG, "AB_UNALIGNED_FLUSH %d,%d..%d,%d", (int)a->x1, (int)a->y1, (int)a->x2, (int)a->y2); }
    const int w = a->x2 - a->x1 + 1;
    for (int y = a->y1; y <= a->y2; y++) {
        if (y < 0 || y >= H) { continue; }
        memcpy(&s_panel[y * W + a->x1], px + (size_t)(y - a->y1) * w * 2, (size_t)w * 2);
    }
    s_flushed_px += (uint32_t)w * (a->y2 - a->y1 + 1);
    lv_display_flush_ready(d);
}
static void touch_cb(lv_indev_t *, lv_indev_data_t *data)
{
    data->point.x = s_tx; data->point.y = s_ty;
    data->state = s_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static uint32_t tick_cb() { return (uint32_t)(esp_timer_get_time() / 1000); }

static void lv_task(void *)
{
    for (;;) {
        ab_qemu_lock(-1);
        uint32_t d = lv_timer_handler();
        ab_qemu_unlock();
        vTaskDelay(pdMS_TO_TICKS(d < 5 ? 5 : (d > 30 ? 30 : d)));
    }
}

static void emit(const char *name, const uint16_t *fb)
{
    size_t n = (size_t)W * H * 2;
    printf("\nFBBEGIN %s %d %d\n", name, W, H);
    const size_t chunk = 1440;           /* multiple of 3 */
    static unsigned char out[2048];
    for (size_t off = 0; off < n; off += chunk) {
        size_t l = (n - off) < chunk ? (n - off) : chunk, ol = 0;
        mbedtls_base64_encode(out, sizeof(out), &ol, (const unsigned char *)fb + off, l);
        out[ol] = 0;
        printf("FB:%s\n", out);
        if ((off / chunk) % 32 == 0) vTaskDelay(1);
    }
    printf("FBEND %s\n", name);
}

void ab_qemu_dump(const char *name)
{
    ab_qemu_lock(-1);
    s_flushed_px = 0;
    lv_refr_now(nullptr);                       /* only what is dirty: the panel as the device would show it */
    memcpy(s_snap, s_panel, (size_t)W * H * 2);
    emit(name, s_snap);
    lv_obj_invalidate(lv_screen_active());      /* forced full repaint = ground truth */
    lv_refr_now(nullptr);
    int diff = 0, minx = W, maxx = -1, miny = H, maxy = -1;
    for (int i = 0; i < W * H; i++) {
        if (s_snap[i] != s_panel[i]) { diff++; int x = i % W, y = i / W; if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y; }
    }
    printf("AB_PARTIAL_CHECK %s stale_px=%d bbox=%d,%d..%d,%d\n", name, diff, minx, miny, maxx, maxy);
    if (diff) { char n2[64]; snprintf(n2, sizeof(n2), "%s~full", name); emit(n2, s_panel); }
    ab_qemu_unlock();
}

void ab_qemu_touch(int x, int y, bool down) { s_tx = x; s_ty = y; s_down = down; }
void ab_qemu_tap(int x, int y, int hold_ms)
{
    ab_qemu_touch(x, y, true); vTaskDelay(pdMS_TO_TICKS(hold_ms)); ab_qemu_touch(x, y, false); vTaskDelay(pdMS_TO_TICKS(400));
}
void ab_qemu_swipe(int x0, int y0, int x1, int y1, int ms)
{
    const int steps = 12;
    ab_qemu_touch(x0, y0, true); vTaskDelay(pdMS_TO_TICKS(120));
    for (int i = 1; i <= steps; i++) { ab_qemu_touch(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, true); vTaskDelay(pdMS_TO_TICKS(ms / steps)); }
    ab_qemu_touch(x1, y1, false); vTaskDelay(pdMS_TO_TICKS(500));
}

void ab_qemu_display_start()
{
    s_lv_mx = xSemaphoreCreateRecursiveMutex();
    s_panel = (uint16_t *)heap_caps_calloc(1, (size_t)W * H * 2, MALLOC_CAP_SPIRAM);
    s_snap = (uint16_t *)heap_caps_calloc(1, (size_t)W * H * 2, MALLOC_CAP_SPIRAM);
    uint8_t *b1 = (uint8_t *)heap_caps_malloc((size_t)W * STRIP * 2, MALLOC_CAP_SPIRAM);
    uint8_t *b2 = (uint8_t *)heap_caps_malloc((size_t)W * STRIP * 2, MALLOC_CAP_SPIRAM);
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, b1, b2, (uint32_t)W * STRIP * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);   /* same as the device: buffer_height = 50 */
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_add_event_cb(d, rounder_event_cb, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_cb);
    lv_indev_set_display(in, d);
    xTaskCreate(lv_task, "qemu_lv", 40960, nullptr, 5, nullptr);
    ESP_LOGW(TAG, "virtual display %dx%d RGB565 PARTIAL(%d rows)+rounder + scripted touch (QEMU harness)", W, H, STRIP);
}

static lv_obj_t *find_label(lv_obj_t *o, const char *text)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return nullptr; }
    if (lv_obj_check_type(o, &lv_label_class) && strcmp(lv_label_get_text(o), text) == 0) { return o; }
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *f = find_label(lv_obj_get_child(o, i), text);
        if (f) { return f; }
    }
    return nullptr;
}
bool ab_qemu_find_label(const char *text, int *cx, int *cy)
{
    ab_qemu_lock(-1);
    lv_obj_t *l = find_label(lv_screen_active(), text);
    if (!l) { l = find_label(lv_layer_top(), text); }
    if (!l) { l = find_label(lv_layer_sys(), text); }
    bool ok = l != nullptr;
    if (ok) { lv_area_t a; lv_obj_get_coords(l, &a); *cx = (a.x1 + a.x2) / 2; *cy = (a.y1 + a.y2) / 2; }
    ab_qemu_unlock();
    printf("AB_FIND %s found=%d x=%d y=%d\n", text, ok, ok ? *cx : 0, ok ? *cy : 0);
    return ok;
}

bool ab_qemu_scroll_to_label(const char *text)
{
    ab_qemu_lock(-1);
    lv_obj_t *l = find_label(lv_screen_active(), text);
    if (l) { lv_obj_scroll_to_view_recursive(l, LV_ANIM_OFF); lv_refr_now(nullptr); }
    ab_qemu_unlock();
    return l != nullptr;
}
