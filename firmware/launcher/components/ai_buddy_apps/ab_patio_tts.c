/* ai-buddy 0.9.2: WAV header parser + ESP32-S3 ES8311 PSRAM TTS speaker playback. */
#include "ab_patio_tts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

bool ab_patio_wav_parse(const uint8_t *buf, size_t len, ab_patio_wav_info_t *out)
{
    if (!out) { return false; }
    memset(out, 0, sizeof(*out));
    if (!buf || len < 44u || len > AB_PATIO_TTS_MAX_BYTES) { return false; }
    if (memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) { return false; }

    bool got_fmt = false;
    bool got_data = false;
    uint16_t audio_fmt = 0;
    size_t pos = 12u;

    while (pos + 8u <= len) {
        const uint8_t *hdr = buf + pos;
        uint32_t csize = rd_u32_le(hdr + 4);
        size_t payload = pos + 8u;
        if (csize > len - payload) {
            if (memcmp(hdr, "data", 4) == 0) {
                /* Tolerate slightly truncated trailing RIFF size by clamping to actual buffer bytes. */
                csize = (uint32_t)(len - payload);
            } else {
                return false;
            }
        }
        if (memcmp(hdr, "fmt ", 4) == 0) {
            if (csize < 16u) { return false; }
            audio_fmt = rd_u16_le(buf + payload + 0);
            out->channels = rd_u16_le(buf + payload + 2);
            out->sample_rate = rd_u32_le(buf + payload + 4);
            out->bits_per_sample = rd_u16_le(buf + payload + 14);
            got_fmt = true;
        } else if (memcmp(hdr, "data", 4) == 0) {
            out->data_offset = payload;
            /* Align to 2-byte s16le sample boundary. */
            out->data_bytes = (size_t)(csize & ~1u);
            got_data = true;
            if (got_fmt) { break; }
        }
        size_t step = (size_t)csize + ((size_t)csize & 1u);
        if (step > len - payload) { break; }
        pos = payload + step;
    }

    if (!got_fmt || !got_data) { return false; }
    if (audio_fmt != 1u || out->channels != 1u || out->bits_per_sample != 16u || out->sample_rate != AB_PATIO_TTS_RATE) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    if (out->data_bytes < 640u || out->data_offset + out->data_bytes > len) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    return true;
}

#if !defined(ESP_PLATFORM) || defined(AB_QEMU) || defined(AB_HOST_PREVIEW)
static ab_patio_tts_status_t s_host_st;
bool ab_patio_tts_busy(void) { return s_host_st.state == AB_PATIO_TTS_PLAYING; }
void ab_patio_tts_stop(void) { s_host_st.state = AB_PATIO_TTS_IDLE; }
void ab_patio_tts_get_status(ab_patio_tts_status_t *out) { if (out) { *out = s_host_st; } }
void ab_patio_tts_set_fetching(const char *msg_id) {
    s_host_st.state = AB_PATIO_TTS_FETCHING;
    snprintf(s_host_st.msg_id, sizeof(s_host_st.msg_id), "%s", msg_id ? msg_id : "");
    s_host_st.error[0] = '\0';
}
void ab_patio_tts_set_error(const char *msg_id, const char *err) {
    s_host_st.state = AB_PATIO_TTS_ERROR;
    snprintf(s_host_st.msg_id, sizeof(s_host_st.msg_id), "%s", msg_id ? msg_id : "");
    snprintf(s_host_st.error, sizeof(s_host_st.error), "%s", err ? err : "TTS error");
}
bool ab_patio_tts_play_wav(uint8_t *psram_wav, size_t len, const char *msg_id) {
    ab_patio_wav_info_t info;
    bool ok = ab_patio_wav_parse(psram_wav, len, &info);
    free(psram_wav);
    if (!ok) { ab_patio_tts_set_error(msg_id, "Bad WAV"); return false; }
    s_host_st.state = AB_PATIO_TTS_IDLE;
    snprintf(s_host_st.msg_id, sizeof(s_host_st.msg_id), "%s", msg_id ? msg_id : "");
    return true;
}
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ab_audio_out.h"
#include "ab_music.h"
#include "ab_sfx.h"
#include "ab_xz.h"

static const char *TAG = "AbTts";
static SemaphoreHandle_t s_tts_mx;
static SemaphoreHandle_t s_spk_sem;
static volatile bool s_stop_req;
static volatile bool s_playing;
static ab_patio_tts_status_t s_st;

typedef struct {
    uint8_t *wav;
    size_t data_offset;
    size_t data_bytes;
    char msg_id[AB_PATIO_TTS_MSG_MAX];
} tts_job_t;

static void tts_ensure_init(void)
{
    if (!s_tts_mx) { s_tts_mx = xSemaphoreCreateMutex(); }
    if (!s_spk_sem) {
        s_spk_sem = xSemaphoreCreateBinary();
        if (s_spk_sem) { xSemaphoreGive(s_spk_sem); }
    }
}

bool ab_patio_tts_busy(void)
{
    return __atomic_load_n(&s_playing, __ATOMIC_ACQUIRE);
}

void ab_patio_tts_get_status(ab_patio_tts_status_t *out)
{
    if (!out) { return; }
    tts_ensure_init();
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        *out = s_st;
        xSemaphoreGive(s_tts_mx);
    } else {
        memset(out, 0, sizeof(*out));
    }
}

void ab_patio_tts_set_fetching(const char *msg_id)
{
    tts_ensure_init();
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.state = AB_PATIO_TTS_FETCHING;
        snprintf(s_st.msg_id, sizeof(s_st.msg_id), "%s", msg_id ? msg_id : "");
        s_st.error[0] = '\0';
        xSemaphoreGive(s_tts_mx);
    }
}

void ab_patio_tts_set_error(const char *msg_id, const char *err)
{
    tts_ensure_init();
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.state = AB_PATIO_TTS_ERROR;
        snprintf(s_st.msg_id, sizeof(s_st.msg_id), "%s", msg_id ? msg_id : "");
        snprintf(s_st.error, sizeof(s_st.error), "%s", err ? err : "TTS error");
        xSemaphoreGive(s_tts_mx);
    }
}

void ab_patio_tts_stop(void)
{
    tts_ensure_init();
    __atomic_store_n(&s_stop_req, true, __ATOMIC_RELEASE);
    if (__atomic_load_n(&s_playing, __ATOMIC_ACQUIRE) && s_spk_sem) {
        if (xSemaphoreTake(s_spk_sem, pdMS_TO_TICKS(1100)) == pdTRUE) {
            xSemaphoreGive(s_spk_sem);
        } else {
            return; /* task still owns codec; leave s_playing true so callers do not open */
        }
    }
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_st.state == AB_PATIO_TTS_PLAYING || s_st.state == AB_PATIO_TTS_FETCHING) {
            s_st.state = AB_PATIO_TTS_IDLE;
        }
        xSemaphoreGive(s_tts_mx);
    }
}

static void tts_play_task(void *arg)
{
    tts_job_t *job = (tts_job_t *)arg;
    esp_codec_dev_handle_t spk = (esp_codec_dev_handle_t)ab_xz_speaker();
    bool codec_open = false;

    if (spk && ab_xz_state() == AB_XZ_OFF) {
        ab_music_yield_to_voice();
        ab_sfx_stop();
        if (!__atomic_load_n(&s_stop_req, __ATOMIC_ACQUIRE) &&
            ab_xz_state() == AB_XZ_OFF && !ab_music_playing() && !ab_music_speaker_busy()) {
            if (ab_xz_speaker_acquire(1100)) {
                if (ab_xz_codec_open(spk, AB_PATIO_TTS_RATE) == ESP_CODEC_DEV_OK) {
                codec_open = true;
                ab_xz_apply_volume(spk);
                uint32_t vgen = ab_aout_vol_gen();
                ab_aout_t aout;
                ab_aout_reset(&aout);
                int16_t chunk[320]; /* 20 ms @ 16 kHz mono */
                const uint8_t *pcm = job->wav + job->data_offset;
                size_t rem = job->data_bytes;
                size_t off = 0;

                while (rem >= 2u && !__atomic_load_n(&s_stop_req, __ATOMIC_ACQUIRE) &&
                       ab_xz_state() == AB_XZ_OFF && !ab_music_playing() && !ab_music_speaker_busy()) {
                    size_t take = rem > sizeof(chunk) ? sizeof(chunk) : (rem & ~1u);
                    if (take == 0) { break; }
                    memcpy(chunk, pcm + off, take);
                    int samps = (int)(take / 2u);
                    if (ab_aout_vol_gen() != vgen) {
                        vgen = ab_aout_vol_gen();
                        ab_xz_apply_volume(spk);
                    }
                    ab_aout_process(&aout, chunk, samps);
                    if (__atomic_load_n(&s_stop_req, __ATOMIC_ACQUIRE)) {
                        ab_aout_fade_out(chunk, samps);
                    }
                    if (ab_xz_state() != AB_XZ_OFF || ab_music_playing() || ab_music_speaker_busy()) { break; }
                    esp_codec_dev_write(spk, chunk, (int)take);
                    off += take;
                    rem -= take;
                }
                } else {
                    ESP_LOGW(TAG, "speaker open failed");
                    ab_xz_codec_close(spk);
                    ab_xz_speaker_release();
                }
            }
        }
    }

    if (codec_open && spk) {
        ab_xz_codec_close(spk);
        ab_xz_speaker_release();
    }
    free(job->wav);
    free(job);
    __atomic_store_n(&s_playing, false, __ATOMIC_RELEASE);
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_st.state == AB_PATIO_TTS_PLAYING) { s_st.state = AB_PATIO_TTS_IDLE; }
        xSemaphoreGive(s_tts_mx);
    }
    if (s_spk_sem) { xSemaphoreGive(s_spk_sem); }
    vTaskDelete(NULL);
}

bool ab_patio_tts_play_wav(uint8_t *psram_wav, size_t len, const char *msg_id)
{
    if (!psram_wav) { return false; }
    ab_patio_wav_info_t info;
    if (!ab_patio_wav_parse(psram_wav, len, &info)) {
        free(psram_wav);
        ab_patio_tts_set_error(msg_id, "Invalid WAV");
        return false;
    }
    tts_ensure_init();
    ab_patio_tts_stop();
    if (!s_spk_sem || xSemaphoreTake(s_spk_sem, pdMS_TO_TICKS(350)) != pdTRUE) {
        free(psram_wav);
        ab_patio_tts_set_error(msg_id, "Speaker busy");
        return false;
    }
    tts_job_t *job = (tts_job_t *)calloc(1, sizeof(*job));
    if (!job) {
        xSemaphoreGive(s_spk_sem);
        free(psram_wav);
        ab_patio_tts_set_error(msg_id, "No mem");
        return false;
    }
    job->wav = psram_wav;
    job->data_offset = info.data_offset;
    job->data_bytes = info.data_bytes;
    snprintf(job->msg_id, sizeof(job->msg_id), "%s", msg_id ? msg_id : "");

    __atomic_store_n(&s_stop_req, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_playing, true, __ATOMIC_RELEASE);
    if (s_tts_mx && xSemaphoreTake(s_tts_mx, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.state = AB_PATIO_TTS_PLAYING;
        snprintf(s_st.msg_id, sizeof(s_st.msg_id), "%s", job->msg_id);
        s_st.error[0] = '\0';
        xSemaphoreGive(s_tts_mx);
    }

    if (xTaskCreateWithCaps(tts_play_task, "ab_tts", 4096, job, 5, NULL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        __atomic_store_n(&s_playing, false, __ATOMIC_RELEASE);
        xSemaphoreGive(s_spk_sem);
        free(job->wav);
        free(job);
        ab_patio_tts_set_error(msg_id, "Task failed");
        return false;
    }
    return true;
}
#endif
