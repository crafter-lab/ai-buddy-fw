/* ai-buddy 0.5.0: unified 16 kHz mono microphone capture service (single owner of ES7210).
 * Publishes 20 ms PCM s16le frames (320 samples = 640 B) to independent PSRAM ring buffers
 * for Modo Escuchar (20 ms continuous) and xiaozhi (60 ms = 3 x 20 ms during voice turns). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_CAP_RATE         16000
#define AB_CAP_FRAME_MS     20
#define AB_CAP_FRAME_SAMPS  320
#define AB_CAP_FRAME_BYTES  (AB_CAP_FRAME_SAMPS * 2)

typedef enum {
    AB_CAP_USER_XIAOZHI  = 0,
    AB_CAP_USER_ESCUCHAR = 1,
    AB_CAP_USER_PATIO    = 2,
    AB_CAP_USER_COUNT    = 3,
} ab_cap_user_t;

/* Acquire/release the microphone for a consumer. Opens ES7210 on 0->1, closes on 1->0. */
bool ab_audio_cap_acquire(ab_cap_user_t user);
void ab_audio_cap_release(ab_cap_user_t user);

/* Read one 20 ms PCM frame (640 B) for `user`, waiting up to `timeout_ms`.
 * Optional `peak_out` receives max |sample| of this frame. Returns false on timeout or release. */
bool ab_audio_cap_read(ab_cap_user_t user, int16_t *pcm_out, uint32_t timeout_ms, int *peak_out);

/* Flush any queued frames for `user` (e.g. when xiaozhi starts listening again after TTS). */
void ab_audio_cap_flush(ab_cap_user_t user);

/* Current smoothed mic level 0..100 (0 when no consumer is active). */
int ab_audio_cap_level(void);

/* Dropped frame counter for diagnostics. */
uint32_t ab_audio_cap_drops(ab_cap_user_t user);

#ifdef __cplusplus
}
#endif
