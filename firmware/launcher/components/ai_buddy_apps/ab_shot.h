#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { AB_SHOT_SIDE = 466, AB_SHOT_BYTES = 2 * AB_SHOT_SIDE * AB_SHOT_SIDE };
/* Both functions run under the LVGL lock. capture returns a static error or NULL. */
bool ab_shot_pin_visible(void);
bool ab_shot_password_visible(void);
bool ab_shot_activation_visible(void);
const char *ab_shot_capture(uint8_t *pixels);
void ab_shot_emit(const char *name, const uint8_t *pixels);
bool ab_shot_command(const char *line);

#ifdef __cplusplus
}
#endif
