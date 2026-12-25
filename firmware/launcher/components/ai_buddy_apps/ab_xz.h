/* xiaozhi voice client inside the launcher (0.4.2-voice). Device -> xiaozhi.me over Wi-Fi (websocket v1, Opus 16 kHz,
 * auto turn-taking), reusing the activation xiaozhi 2.5.2 left in the shared "nvs" partition (board/uuid, websocket/url+token,
 * Device-Id = Wi-Fi MAC). Nothing touches ota_0. The token is a secret: it is never logged or shown.
 * Threads: a control task, a mic/encoder task and a decoder/player task (stacks in PSRAM, no flash writes there); the UI polls
 * events from the LVGL task with ab_xz_poll(). */
#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { AB_XZ_OFF = 0, AB_XZ_CONNECTING, AB_XZ_LISTENING, AB_XZ_THINKING, AB_XZ_SPEAKING } ab_xz_state_t;
typedef enum {
    AB_XZ_OK = 0, AB_XZ_ERR_NO_ACTIVATION,   /* no uuid in nvs: xiaozhi never ran on this board */
    AB_XZ_ERR_NO_WIFI, AB_XZ_ERR_CONNECT, AB_XZ_ERR_HELLO, AB_XZ_ERR_AUDIO, AB_XZ_ERR_ACTIVATE, AB_XZ_ERR_CLOSED, AB_XZ_ERR_MEMORY
} ab_xz_err_t;
typedef enum { AB_XZ_EV_STATE = 0, AB_XZ_EV_USER_TEXT, AB_XZ_EV_BOT_TEXT, AB_XZ_EV_EMOTION, AB_XZ_EV_ERROR, AB_XZ_EV_RETRY } ab_xz_ev_kind_t;   /* RETRY: err = attempt (1..2) */
typedef struct { ab_xz_ev_kind_t kind; int state; int err; char text[160]; } ab_xz_event_t;

void ab_xz_boot_load(void);       /* app_main, internal stack: read nvs (uuid, websocket url/token) once */
bool ab_xz_has_activation(void);
void ab_xz_start(void);           /* open a conversation (no-op if one is open) */
void ab_xz_start_agent(const char *agent_id); /* 0.8.2: talk to xiaozhi or any hub-routed agent via LAN Voice Gateway */
void ab_xz_set_hub_gateway(const char *ws_url); /* 0.8.2: ws://<mac-ip>:7434 pushed over BLE (@voice_gw) */
void ab_xz_tap(void);             /* listening: end my turn now; speaking: interrupt and listen again */
void ab_xz_stop(void);            /* close the conversation */
void ab_xz_debug_hook(void);      /* device: "xz start|stop|tap" over the USB console (bench tests) */
ab_xz_state_t ab_xz_state(void);
int ab_xz_level(void);   /* mic level 0..100, fast attack / slow release; 0 when the mic is off (drives the Escuchando ring) */
bool ab_xz_poll(ab_xz_event_t *ev);
const char *ab_xz_activation_code(void);
void ab_xz_set_volume(int pct);
void *ab_xz_speaker(void);
bool ab_xz_speaker_acquire(uint32_t timeout_ms);
void ab_xz_speaker_release(void);         /* shared speaker codec handle (esp_codec_dev), created once; used by Música when voice is off */
int ab_xz_codec_open(void *dev, int sample_rate);   /* 0.4.9: mutex-guarded esp_codec_dev_open suppressing harmless i2s_channel_disable noise */
int ab_xz_codec_close(void *dev);                   /* 0.5.0: mutex-guarded esp_codec_dev_close */
bool ab_xz_is_speaking(void);                       /* 0.5.0: true while TTS audio is playing (buddy_tts mark) */
typedef void (*ab_xz_tts_cb_t)(bool speaking);
void ab_xz_set_tts_cb(ab_xz_tts_cb_t cb);
int ab_xz_volume(void);  /* 10..100, applied to the speaker (Ajustes > Sonido) */
void ab_xz_apply_volume(void *dev);   /* 0.5.7: write the DAC part of the volume to an open speaker codec (ab_audio_out.h) */
#ifdef AB_QEMU
void ab_xz_sim_state(ab_xz_state_t st);                   /* QEMU scenario: drive the UI without network or audio */
void ab_xz_sim_text(ab_xz_ev_kind_t kind, const char *text);
#endif
#ifdef __cplusplus
}
#endif
