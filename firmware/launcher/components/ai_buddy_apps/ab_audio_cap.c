#include "ab_audio_cap.h"
#include "ab_xz.h"
#include <string.h>
#include <stdlib.h>

#ifdef AB_QEMU
static volatile uint32_t s_mask;
bool ab_audio_cap_acquire(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT) return false;
    s_mask |= (1u << user);
    return true;
}
void ab_audio_cap_release(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT) return;
    s_mask &= ~(1u << user);
}
bool ab_audio_cap_read(ab_cap_user_t user, int16_t *pcm_out, uint32_t timeout_ms, int *peak_out)
{
    (void)user; (void)timeout_ms;
    if (!pcm_out) return false;
    memset(pcm_out, 0, AB_CAP_FRAME_BYTES);
    if (peak_out) *peak_out = 0;
    return false;
}
void ab_audio_cap_flush(ab_cap_user_t user) { (void)user; }
int ab_audio_cap_level(void) { return 0; }
uint32_t ab_audio_cap_drops(ab_cap_user_t user) { (void)user; return 0; }
#else

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_codec_dev.h"
#include "bsp/esp32_s3_touch_amoled_1_75c.h"

static const char *TAG = "AbCap";

static const int kRingDepth[AB_CAP_USER_COUNT] = { 24, 64, 32 };

typedef struct {
    int16_t *buf;        /* PSRAM: depth * AB_CAP_FRAME_SAMPS */
    int *peaks;          /* PSRAM: depth ints */
    int depth;
    int head;
    int tail;
    int count;
    volatile bool active;
    volatile uint32_t drops;
    SemaphoreHandle_t mx;
    SemaphoreHandle_t sem;
} cap_ring_t;

static cap_ring_t s_rings[AB_CAP_USER_COUNT];
static SemaphoreHandle_t s_mx;
static SemaphoreHandle_t s_closed_sem;
static portMUX_TYPE s_init_mux = portMUX_INITIALIZER_UNLOCKED;
static esp_codec_dev_handle_t s_mic;
static TaskHandle_t s_task;
static volatile bool s_hw_open;
static volatile bool s_hw_want;
static volatile int s_level;
static volatile int s_mute_frames;

static void *ps_calloc(size_t n, size_t sz)
{
    void *p = heap_caps_calloc(n, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : calloc(n, sz);
}

static bool ensure_init(void)
{
    if (!s_mx) {
        SemaphoreHandle_t m = xSemaphoreCreateMutex();
        SemaphoreHandle_t cs = xSemaphoreCreateBinary();
        taskENTER_CRITICAL(&s_init_mux);
        if (!s_mx) { s_mx = m; s_closed_sem = cs; m = NULL; cs = NULL; }
        taskEXIT_CRITICAL(&s_init_mux);
        if (m) vSemaphoreDelete(m);
        if (cs) vSemaphoreDelete(cs);
    }
    return s_mx != NULL && s_closed_sem != NULL;
}

static void ring_push(int idx, const int16_t *pcm, int pk)
{
    cap_ring_t *r = &s_rings[idx];
    if (!r->active || !r->buf || !r->mx) return;
    bool notify = false;
    xSemaphoreTake(r->mx, portMAX_DELAY);
    if (r->active) {
        if (r->count == r->depth) {
            r->tail = (r->tail + 1) % r->depth;
            r->count--;
            r->drops++;
        }
        int slot = r->head;
        r->head = (r->head + 1) % r->depth;
        memcpy(r->buf + (size_t)slot * AB_CAP_FRAME_SAMPS, pcm, AB_CAP_FRAME_BYTES);
        r->peaks[slot] = pk;
        r->count++;
        notify = true;
    }
    xSemaphoreGive(r->mx);
    if (notify && r->sem) xSemaphoreGive(r->sem);
}

static void cap_task(void *arg)
{
    (void)arg;
    int16_t *pcm = (int16_t *)ps_calloc(AB_CAP_FRAME_SAMPS, sizeof(int16_t));
    if (!pcm) {
        ESP_LOGE(TAG, "no memory for capture frame");
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        if (!s_hw_open) {
            s_level = 0;
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
            continue;
        }
        if (!s_hw_want) {
            /* cap_task itself closes s_mic so read() and close() can never race */
            ab_xz_codec_close(s_mic);
            s_hw_open = false;
            s_level = 0;
            ESP_LOGI(TAG, "ES7210 mic closed");
            xSemaphoreGive(s_closed_sem);
            continue;
        }
        if (esp_codec_dev_read(s_mic, pcm, AB_CAP_FRAME_BYTES) != ESP_CODEC_DEV_OK) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (!s_hw_want) continue;
        /* 0.5.2: suppress initial 200 ms ES7210 power-up DC transient */
        if (s_mute_frames > 0) {
            s_mute_frames--;
            memset(pcm, 0, AB_CAP_FRAME_BYTES);
        }
        int pk = 0;
        for (int i = 0; i < AB_CAP_FRAME_SAMPS; i++) {
            int v = pcm[i] < 0 ? -pcm[i] : pcm[i];
            if (v > pk) pk = v;
        }
        int l = pk / 100;
        if (l > 100) l = 100;
        s_level = l > s_level ? l : (s_level * 5 + l) / 6;
        for (int u = 0; u < AB_CAP_USER_COUNT; u++) {
            if (s_rings[u].active) ring_push(u, pcm, pk);
        }
    }
}

bool ab_audio_cap_acquire(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT) return false;
    if (!ensure_init()) return false;
    xSemaphoreTake(s_mx, portMAX_DELAY);

    cap_ring_t *r = &s_rings[user];
    if (!r->buf) {
        r->depth = kRingDepth[user];
        r->buf = (int16_t *)ps_calloc((size_t)r->depth * AB_CAP_FRAME_SAMPS, sizeof(int16_t));
        r->peaks = (int *)ps_calloc((size_t)r->depth, sizeof(int));
        r->mx = xSemaphoreCreateMutex();
        r->sem = xSemaphoreCreateCounting((UBaseType_t)r->depth, 0);
        if (!r->buf || !r->peaks || !r->mx || !r->sem) {
            free(r->buf); r->buf = NULL;
            free(r->peaks); r->peaks = NULL;
            if (r->mx) { vSemaphoreDelete(r->mx); r->mx = NULL; }
            if (r->sem) { vSemaphoreDelete(r->sem); r->sem = NULL; }
            xSemaphoreGive(s_mx);
            return false;
        }
    }

    if (!s_task) {
        if (xTaskCreatePinnedToCoreWithCaps(cap_task, "ab_cap", 4096, NULL, 6, &s_task, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
            s_task = NULL;
            xSemaphoreGive(s_mx);
            return false;
        }
    }

    if (!s_hw_open) {
        if (!s_mic) s_mic = bsp_audio_codec_microphone_init();
        if (!s_mic) {
            ESP_LOGW(TAG, "mic init failed");
            xSemaphoreGive(s_mx);
            return false;
        }
        int ret = ab_xz_codec_open(s_mic, AB_CAP_RATE);
        if (ret != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "mic open failed (%d)", ret);
            xSemaphoreGive(s_mx);
            return false;
        }
        /* 0.5.2: +34.5 dB ES7210 PGA gain (within 37.5 dB spec) + 200 ms startup transient mute */
        esp_codec_dev_set_in_gain(s_mic, 34.5f);
        s_mute_frames = 10;
        s_hw_want = true;
        s_hw_open = true;
        ESP_LOGI(TAG, "ES7210 mic opened (16 kHz mono, 20 ms, gain=34.5 dB)");
    }

    /* Reset & drain sem while inactive so no newly pushed token can be eaten */
    xSemaphoreTake(r->mx, portMAX_DELAY);
    r->active = false;
    r->head = r->tail = r->count = 0;
    r->drops = 0;
    while (xSemaphoreTake(r->sem, 0) == pdTRUE) {}
    r->active = true;
    xSemaphoreGive(r->mx);

    xTaskNotifyGive(s_task);
    xSemaphoreGive(s_mx);
    return true;
}

void ab_audio_cap_release(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT || !s_mx) return;
    xSemaphoreTake(s_mx, portMAX_DELAY);

    cap_ring_t *r = &s_rings[user];
    if (r->mx) {
        xSemaphoreTake(r->mx, portMAX_DELAY);
        r->active = false;
        r->head = r->tail = r->count = 0;
        xSemaphoreGive(r->mx);
    }
    if (r->sem) xSemaphoreGive(r->sem);

    bool any = false;
    for (int u = 0; u < AB_CAP_USER_COUNT; u++) {
        if (s_rings[u].active) { any = true; break; }
    }
    if (!any && s_hw_open) {
        while (xSemaphoreTake(s_closed_sem, 0) == pdTRUE) {}
        s_hw_want = false;
        xTaskNotifyGive(s_task);
        /* Wait for cap_task to finish its in-flight read() and close s_mic cleanly */
        xSemaphoreTake(s_closed_sem, pdMS_TO_TICKS(500));
    }

    xSemaphoreGive(s_mx);
}

bool ab_audio_cap_read(ab_cap_user_t user, int16_t *pcm_out, uint32_t timeout_ms, int *peak_out)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT || !pcm_out) return false;
    cap_ring_t *r = &s_rings[user];
    if (!r->sem || !r->buf || !r->mx) return false;
    if (xSemaphoreTake(r->sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) return false;

    bool got = false;
    int pk = 0;
    xSemaphoreTake(r->mx, portMAX_DELAY);
    if (r->active && r->count > 0) {
        int slot = r->tail;
        r->tail = (r->tail + 1) % r->depth;
        r->count--;
        memcpy(pcm_out, r->buf + (size_t)slot * AB_CAP_FRAME_SAMPS, AB_CAP_FRAME_BYTES);
        pk = r->peaks[slot];
        got = true;
    }
    xSemaphoreGive(r->mx);
    if (got && peak_out) *peak_out = pk;
    return got;
}

void ab_audio_cap_flush(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT) return;
    cap_ring_t *r = &s_rings[user];
    if (!r->sem || !r->mx) return;
    xSemaphoreTake(r->mx, portMAX_DELAY);
    r->head = r->tail = r->count = 0;
    while (xSemaphoreTake(r->sem, 0) == pdTRUE) {}
    xSemaphoreGive(r->mx);
}

int ab_audio_cap_level(void) { return s_hw_open ? s_level : 0; }
uint32_t ab_audio_cap_drops(ab_cap_user_t user)
{
    if (user < 0 || user >= AB_CAP_USER_COUNT) return 0;
    return s_rings[user].drops;
}
#endif
