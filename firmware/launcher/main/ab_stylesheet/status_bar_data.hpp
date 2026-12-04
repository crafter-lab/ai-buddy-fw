/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
/* ai-buddy: derived from Espressif ESP-Brookesia default dark stylesheet (Apache-2.0, see THIRD_PARTY.md).
 * Change vs upstream: bitmap icons and the 21 maison_neue fonts are replaced by procedural icons (ab_icons.h)
 * and four Hanken Grotesk subsets, so none of the upstream font/image arrays are linked. */

#include "systems/phone/widgets/status_bar/esp_brookesia_status_bar.hpp"
#include "ab_icons.h"

namespace esp_brookesia::systems::phone {

constexpr StatusBar::AreaData AB_STYLESHEET_DARK_STATUS_BAR_AREA_DATA(int w_percent, StatusBar::AreaAlign align)
{
    return {
        .size = gui::StyleSize::RECT_PERCENT(w_percent, 100),
        .layout_column_align = align,
        .layout_column_start_offset = 10,
        .layout_column_pad = 3,
    };
}

constexpr StatusBar::Data AB_STYLESHEET_DARK_STATUS_BAR_DATA = {
    .main = {
        .size = gui::StyleSize::RECT_PERCENT(100, 10),
        .size_min = gui::StyleSize::RECT_W_PERCENT(100, 24),
        .size_max = gui::StyleSize::RECT_W_PERCENT(100, 50),
        .background_color = gui::StyleColor::COLOR(0x38393A),
        .text_font = gui::StyleFont::HEIGHT_PERCENT(60),
        .text_color = gui::StyleColor::COLOR(0xFFFFFF),
    },
    .area = {
        .num = 2,
        .data = {
            AB_STYLESHEET_DARK_STATUS_BAR_AREA_DATA(50, StatusBar::AreaAlign::START),
            AB_STYLESHEET_DARK_STATUS_BAR_AREA_DATA(50, StatusBar::AreaAlign::END),
        },
    },
    .icon_common_size = gui::StyleSize::SQUARE_PERCENT(60),
    .battery = {
        .area_index = 1,
        .icon_data = {
            .icon = {
                .image_num = 5,
                .images = {
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_batt[0]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_batt[1]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_batt[2]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_batt[3]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_batt[4]),
                },
            },
        },
    },
    .wifi = {
        .area_index = 1,
        .icon_data = {
            .icon = {
                .image_num = 4,
                .images = {
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_wifi[0]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_wifi[1]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_wifi[2]),
                    gui::StyleImage::IMAGE_RECOLOR_WHITE(&ab_img_wifi[3]),
                },
            },
        },
    },
    .clock = {
        .area_index = 0,
    },
    .flags = {
        .enable_main_size_min = 1,
        .enable_main_size_max = 1,
        .enable_battery_icon = 1,
        .enable_battery_icon_common_size = 1,
        .enable_battery_label = 0,
        .enable_wifi_icon = 1,
        .enable_wifi_icon_common_size = 1,
        .enable_clock = 1,
    },
};

} // namespace esp_brookesia::systems::phone
