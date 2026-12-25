/* ai-buddy 0.9.2: PSRAM-buffered 16 kHz mono WAV TTS playback on ES8311 speaker.
 * Pure C11 WAV validator (host-testable) + ESP32-S3 single-speaker playback task. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_PATIO_TTS_MAX_BYTES (512u * 1024u)
#define AB_PATIO_TTS_RATE      16000u
#define AB_PATIO_TTS_MSG_MAX   40

typedef struct {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample;
    size_t data_offset;
    size_t data_bytes;
} ab_patio_wav_info_t;

typedef enum {
    AB_PATIO_TTS_IDLE = 0,
    AB_PATIO_TTS_FETCHING,
    AB_PATIO_TTS_PLAYING,
    AB_PATIO_TTS_ERROR,
} ab_patio_tts_state_t;

typedef struct {
    ab_patio_tts_state_t state;
    char msg_id[AB_PATIO_TTS_MSG_MAX];
    char error[48];
} ab_patio_tts_status_t;

/* Strict RIFF/WAVE PCM16 16 kHz mono header parser & bounds validator (host-testable). */
bool ab_patio_wav_parse(const uint8_t *buf, size_t len, ab_patio_wav_info_t *out);

/* Single-speaker guard queried by ab_sfx.c and mic capture. */
bool ab_patio_tts_busy(void);
void ab_patio_tts_stop(void);
void ab_patio_tts_get_status(ab_patio_tts_status_t *out);
void ab_patio_tts_set_fetching(const char *msg_id);
void ab_patio_tts_set_error(const char *msg_id, const char *err);

/* Takes ownership of psram_wav (must be heap-allocated; freed on completion or error). */
bool ab_patio_tts_play_wav(uint8_t *psram_wav, size_t len, const char *msg_id);

#ifdef __cplusplus
}
#endif
