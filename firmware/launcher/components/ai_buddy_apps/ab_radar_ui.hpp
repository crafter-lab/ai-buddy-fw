/* ai-buddy 0.8.9: Dragon Radar procedural LVGL 9 overlay (3 modes + zoom + sonar SFX). */
#pragma once

namespace ai_buddy::radar {

void open();
void hide();
bool visible();

} // namespace ai_buddy::radar

#ifdef __cplusplus
extern "C" {
#endif
/* USB serial command hook: "radar wp Name,deg,km;..." or "radar clear". */
void ab_radar_serial_cmd(const char *arg);
#ifdef __cplusplus
}
#endif
