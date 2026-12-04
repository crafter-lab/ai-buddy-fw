/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
/* ai-buddy: derived from Espressif ESP-Brookesia default dark stylesheet (Apache-2.0, see THIRD_PARTY.md).
 * Change vs upstream: bitmap icons and the 21 maison_neue fonts are replaced by procedural icons (ab_icons.h)
 * and four Hanken Grotesk subsets, so none of the upstream font/image arrays are linked. */

#include "systems/phone/widgets/navigation_bar/esp_brookesia_navigation_bar.hpp"
#include "ab_icons.h"

namespace esp_brookesia::systems::phone {

constexpr NavigationBar::Data AB_STYLESHEET_DARK_NAVIGATION_BAR_DATA = {
    .main = {
        .size = gui::StyleSize::RECT_PERCENT(100, 15),
        .size_min = gui::StyleSize::RECT_W_PERCENT(100, 36),
        .size_max = gui::StyleSize::RECT_W_PERCENT(100, 60),
        .background_color = gui::StyleColor::COLOR(0x38393A),
    },
    .button = {
        .icon_size = gui::StyleSize::SQUARE_PERCENT(50),
        .icon_images = {
            gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_blank),
            gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_blank),
            gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_blank),
        },
        .navigate_types = {
            base::Manager::NavigateType::BACK,
            base::Manager::NavigateType::HOME,
            base::Manager::NavigateType::RECENTS_SCREEN,
        },
        .active_background_color = gui::StyleColor::COLOR_WITH_OPACITY(0xFFFFFF, LV_OPA_50),
    },
    .visual_flex = {
        .show_animation = {
            .duration_ms = 200,
            .path_type = gui::StyleAnimation::ANIM_PATH_TYPE_EASE_OUT,
        },
        .hide_animation = {
            .duration_ms = 200,
            .path_type = gui::StyleAnimation::ANIM_PATH_TYPE_EASE_IN,
        },
        .hide_timer_period_ms = 2000,
    },
    .flags = {
        .enable_main_size_min = 1,
        .enable_main_size_max = 1,
    },
};

} // namespace esp_brookesia::systems::phone
