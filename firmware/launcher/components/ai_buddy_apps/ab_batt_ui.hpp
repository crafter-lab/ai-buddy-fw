/* ai-buddy 0.5.8: permanent battery indicator (small icon + %) on the system layer, visible on every screen including the lock
 * screens (dimmed on AOD). Real value from the AXP2101 fuel gauge (read-only, ab_system.cpp battery()); the sim uses a fixed
 * value. Low-battery colour only under 20 % while not charging. Our own drawing, no bitmaps. */
#pragma once
namespace ai_buddy::batt {
void init();                          /* LVGL lock held; call after every other layer_sys UI so it stays on top */
void set(int percent, bool charging); /* percent < 0 = no battery / unknown: hides the indicator */
bool is_low();                        /* < 20 % and not charging */
int percent();                        /* last value, -1 unknown */
void sim_set(int percent, bool charging);   /* QEMU scenarios */
}
