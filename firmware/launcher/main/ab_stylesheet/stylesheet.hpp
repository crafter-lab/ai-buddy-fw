/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
/* ai-buddy: derived from Espressif ESP-Brookesia default dark stylesheet (Apache-2.0, see THIRD_PARTY.md).
 * Change vs upstream: bitmap icons and the 21 maison_neue fonts are replaced by procedural icons (ab_icons.h)
 * and four Hanken Grotesk subsets, so none of the upstream font/image arrays are linked. */

#include "systems/phone/esp_brookesia_phone.hpp"
#include "core_data.hpp"
#include "app_launcher_data.hpp"
#include "recents_screen_data.hpp"
#include "gesture_data.hpp"
#include "navigation_bar_data.hpp"
#include "status_bar_data.hpp"

namespace esp_brookesia::systems::phone {

constexpr Display::Data AB_STYLESHEET_DARK_DISPLAY_DATA = {
    .status_bar = {
        .data = AB_STYLESHEET_DARK_STATUS_BAR_DATA,
        .visual_mode = StatusBar::VisualMode::SHOW_FIXED,
    },
    .navigation_bar = {
        .data = AB_STYLESHEET_DARK_NAVIGATION_BAR_DATA,
        .visual_mode = NavigationBar::VisualMode::HIDE,
    },
    .app_launcher = {
        .data = AB_STYLESHEET_DARK_APP_LAUNCHER_DATA,
        .default_image = gui::StyleImage::IMAGE(&ab_img_blank),
    },
    .recents_screen = {
        .data = AB_STYLESHEET_DARK_RECENTS_SCREEN_DATA,
        .status_bar_visual_mode = StatusBar::VisualMode::HIDE,
        .navigation_bar_visual_mode = NavigationBar::VisualMode::HIDE,
    },
    .flags = {
        .enable_status_bar = 1,
        .enable_navigation_bar = 1,
        .enable_app_launcher_flex_size = 1,
        .enable_recents_screen = 1,
        .enable_recents_screen_flex_size = 1,
    },
};

constexpr Manager::Data AB_STYLESHEET_DARK_MANAGER_DATA = {
    .gesture = AB_STYLESHEET_DARK_GESTURE_DATA,
    .gesture_mask_indicator_trigger_time_ms = 0,
    .recents_screen = {
        .drag_snapshot_y_step = 10,
        .drag_snapshot_y_threshold = 50,
        .drag_snapshot_angle_threshold = 60,
        .delete_snapshot_y_threshold = 50,
    },
    .flags = {
        .enable_gesture = 1,
        .enable_gesture_navigation_back = 0,
        .enable_recents_screen_snapshot_drag = 1,
        .enable_recents_screen_hide_when_no_snapshot = 1,
    },
};

constexpr Stylesheet AB_STYLESHEET_DARK = {
    .core = AB_STYLESHEET_DARK_CORE_DATA,
    .display = AB_STYLESHEET_DARK_DISPLAY_DATA,
    .manager = AB_STYLESHEET_DARK_MANAGER_DATA,
};

} // namespace esp_brookesia::systems::phone


