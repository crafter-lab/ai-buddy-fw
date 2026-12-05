#include "sdkconfig.h"
#if CONFIG_AB_SERIAL_SHOT
#include "ab_shot.h"
#include "lvgl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_rom_crc.h"
#include "mbedtls/base64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t *pixels;
    int rows;
} capture_t;

/* Full-screen invalidation on the partial-render display produces full-width strips.
 * Reject gaps or unexpected geometry before any bytes reach the console. */
static void copy_strip(lv_event_t *event)
{
    capture_t *frame = lv_event_get_user_data(event);
    const lv_area_t *a = lv_event_get_param(event);
    lv_draw_buf_t *buf = lv_display_get_buf_active(lv_event_get_target(event));
    if (a->x1 != 0 || a->x2 != AB_SHOT_SIDE - 1 || frame->rows < 0 ||
        a->y1 != frame->rows || a->y2 < a->y1 || a->y2 >= AB_SHOT_SIDE ||
        buf->header.stride < 2 * AB_SHOT_SIDE) {
        frame->rows = -1;
        return;
    }
    for (int y = a->y1; y <= a->y2; ++y) {
        memcpy(frame->pixels + y * 2 * AB_SHOT_SIDE,
               buf->data + (y - a->y1) * buf->header.stride, 2 * AB_SHOT_SIDE);
    }
    frame->rows = a->y2 + 1;
}

const char *ab_shot_capture(uint8_t *pixels)
{
    if (ab_shot_pin_visible()) return "passkey";
    if (ab_shot_password_visible() || ab_shot_activation_visible()) return "credential";
    lv_display_t *disp = lv_display_get_default();
    if (!disp || lv_display_get_color_format(disp) != LV_COLOR_FORMAT_RGB565 ||
        lv_display_get_render_mode(disp) != LV_DISPLAY_RENDER_MODE_PARTIAL ||
        !lv_display_get_refr_timer(disp)) return "display";

    capture_t frame = { .pixels = pixels };
    lv_display_add_event_cb(disp, copy_strip, LV_EVENT_FLUSH_START, &frame);
    lv_obj_invalidate(lv_screen_active());
    /* Refresh only the display, without stepping animations or running UI timers. */
    lv_display_refr_timer(lv_display_get_refr_timer(disp));
    lv_display_remove_event_cb_with_user_data(disp, copy_strip, &frame);
    if (ab_shot_pin_visible()) return "passkey";
    return frame.rows == AB_SHOT_SIDE ? NULL : "incomplete";
}

void ab_shot_emit(const char *name, const uint8_t *pixels)
{
    uint32_t crc = esp_rom_crc32_le(0, pixels, AB_SHOT_BYTES);
    printf("\nFBBEGIN %s %d %d rgb565le crc32=%08lx\n", name, AB_SHOT_SIDE, AB_SHOT_SIDE, (unsigned long)crc);
    enum { chunk = 378 }; /* multiple of three, 507 characters including FB: */
    unsigned char out[4 * chunk / 3 + 1];
    for (size_t off = 0; off < AB_SHOT_BYTES; off += chunk) {
        size_t count = AB_SHOT_BYTES - off;
        size_t written;
        mbedtls_base64_encode(out, sizeof out, &written, pixels + off, count < chunk ? count : chunk);
        printf("FB:%s\n", out);
        if ((off / chunk) % 32 == 0) vTaskDelay(1);
    }
    printf("FBEND %s\n", name);
}

#ifndef AB_QEMU
#include "bsp/esp32_s3_touch_amoled_1_75c.h"
#include "esp_heap_caps.h"

typedef struct {
    uint8_t *pixels;
    TaskHandle_t reader;
    uint32_t started;
    const char *error;
} request_t;

static void capture_when_ready(lv_timer_t *timer)
{
    request_t *req = lv_timer_get_user_data(timer);
    if (ab_shot_pin_visible()) req->error = "passkey";
    else if (lv_anim_count_running() && lv_tick_elaps(req->started) < 300) return;
    else req->error = ab_shot_capture(req->pixels);
    lv_timer_delete(timer);
    xTaskNotifyGive(req->reader);
}

/* The USB reader is the sole caller. It owns the request until the LVGL task
 * finishes capture, then sends the immutable frame outside the display lock. */
bool ab_shot_command(const char *line)
{
    if (!strncmp(line, "fx ", 3)) line += 3;
    if (strncmp(line, "shot", 4) || (line[4] && line[4] != ' ')) return false;
    const char *name = line + 4;
    while (*name == ' ') ++name;
    if (!*name) name = "shot";
    const char *allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    request_t req = { .reader = xTaskGetCurrentTaskHandle() };
    if (strlen(name) > 64 || name[strspn(name, allowed)]) req.error = "name";
    else if (bsp_display_lock(500) != ESP_OK) req.error = "busy";
    else {
        if (ab_shot_pin_visible()) req.error = "passkey";
        else {
            req.pixels = heap_caps_malloc(AB_SHOT_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            req.started = lv_tick_get();
            if (!req.pixels || !lv_timer_create(capture_when_ready, 10, &req)) req.error = "memory";
        }
        bool scheduled = !req.error;
        bsp_display_unlock();
        if (scheduled) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    if (req.error) printf("SHOTERR %s\n", req.error);
    else ab_shot_emit(name, req.pixels);
    free(req.pixels);
    return true;
}
#endif
#endif
