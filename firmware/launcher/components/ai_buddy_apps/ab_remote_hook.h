/* ai-buddy 0.6.0-d: hook between the Mando UI (this component) and the projector remote backend (main/remote, built with
 * -DAB_REMOTE=1). main registers the ops at boot; with no ops the Mando app says the remote is not in this build. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { AB_RMT_OFF = 0, AB_RMT_ADV, AB_RMT_CONNECTED, AB_RMT_BUSY /* Bluetooth in use by Escuchar */, AB_RMT_ERROR } ab_rmt_state_t;
typedef struct {
    bool (*start)(void);                          /* bring up BLE HID and advertise (stops nothing that is recording) */
    void (*stop)(void);                           /* stop advertising, drop the target link; the stack stays up */
    void (*teardown)(void);                       /* free the BLE stack (Escuchar calls it before its own init) */
    ab_rmt_state_t (*state)(void);
    int (*gesture)(int mode, int gesture);        /* ab_rc_mode_t + ab_rc_gesture_t -> mapped action; mode -1: gesture is an ab_rc_action_t; 0 = sent */
    int (*mouse)(int dx, int dy, int wheel, uint8_t buttons);
    int (*accel)(int d_px);
    size_t (*target_count)(void);
    const char *(*target_name)(size_t index);
    size_t (*active_target)(void);
    bool (*select_target)(const char *id);
    void (*next_target)(void);
} ab_remote_ops_t;
void ab_remote_set_ops(const ab_remote_ops_t *ops);
const ab_remote_ops_t *ab_remote_ops(void);
#ifdef __cplusplus
}
#endif
