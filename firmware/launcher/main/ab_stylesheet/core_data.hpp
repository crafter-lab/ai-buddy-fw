/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
/* ai-buddy: derived from Espressif ESP-Brookesia default dark stylesheet (Apache-2.0, see THIRD_PARTY.md).
 * Change vs upstream: bitmap icons and the 21 maison_neue fonts are replaced by procedural icons (ab_icons.h)
 * and four Hanken Grotesk subsets, so none of the upstream font/image arrays are linked. */

#include "systems/base/esp_brookesia_base_context.hpp"
#include "ab_icons.h"

LV_FONT_DECLARE(ab_font_hanken_14)
LV_FONT_DECLARE(ab_font_hanken_16)
LV_FONT_DECLARE(ab_font_hanken_22)
LV_FONT_DECLARE(ab_font_hanken_30)

namespace esp_brookesia::systems::phone {

constexpr uint32_t AB_STYLESHEET_DARK_CORE_DISPLAY_BG_COLOR = 0x1A1A1A;

constexpr base::Display::Data AB_STYLESHEET_DARK_CORE_DISPLAY_DATA = {
    .background = {
        .color = gui::StyleColor::COLOR(AB_STYLESHEET_DARK_CORE_DISPLAY_BG_COLOR),
        .wallpaper_image_resource = NULL,
    },
    .text = {
        .default_fonts_num = 21,
        .default_fonts = {
            gui::StyleFont::CUSTOM_SIZE(8, &ab_font_hanken_14),
            gui::StyleFont::CUSTOM_SIZE(10, &ab_font_hanken_14),
            gui::StyleFont::CUSTOM_SIZE(12, &ab_font_hanken_14),
            gui::StyleFont::CUSTOM_SIZE(14, &ab_font_hanken_14),
            gui::StyleFont::CUSTOM_SIZE(16, &ab_font_hanken_16),
            gui::StyleFont::CUSTOM_SIZE(18, &ab_font_hanken_16),
            gui::StyleFont::CUSTOM_SIZE(20, &ab_font_hanken_16),
            gui::StyleFont::CUSTOM_SIZE(22, &ab_font_hanken_22),
            gui::StyleFont::CUSTOM_SIZE(24, &ab_font_hanken_22),
            gui::StyleFont::CUSTOM_SIZE(26, &ab_font_hanken_22),
            gui::StyleFont::CUSTOM_SIZE(28, &ab_font_hanken_22),
            gui::StyleFont::CUSTOM_SIZE(30, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(32, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(34, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(36, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(38, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(40, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(42, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(44, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(46, &ab_font_hanken_30),
            gui::StyleFont::CUSTOM_SIZE(48, &ab_font_hanken_30),
        },
    },
    .container = {
        .styles = {
            { .outline_width = 1, .outline_color = gui::StyleColor::COLOR(0xeb3b5a), },
            { .outline_width = 2, .outline_color = gui::StyleColor::COLOR(0xfa8231), },
            { .outline_width = 1, .outline_color = gui::StyleColor::COLOR(0xf7b731), },
            { .outline_width = 2, .outline_color = gui::StyleColor::COLOR(0x20bf6b), },
            { .outline_width = 1, .outline_color = gui::StyleColor::COLOR(0x0fb9b1), },
            { .outline_width = 2, .outline_color = gui::StyleColor::COLOR(0x2d98da), },
        },
    },
};

constexpr base::Manager::Data AB_STYLESHEET_DARK_CORE_MANAGER_DATA = {
    .app = {
        .max_running_num = 3,
    },
    .flags = {
        .enable_app_save_snapshot = 1,
    },
};

constexpr const char *AB_STYLESHEET_DARK_CORE_INFO_DATA_NAME = "Default Dark";

constexpr base::Context::Data AB_STYLESHEET_DARK_CORE_DATA = {
    .name = AB_STYLESHEET_DARK_CORE_INFO_DATA_NAME,
    .screen_size = gui::StyleSize::RECT_PERCENT(100, 100),
    .display = AB_STYLESHEET_DARK_CORE_DISPLAY_DATA,
    .manager = AB_STYLESHEET_DARK_CORE_MANAGER_DATA,
};

} // namespace esp_brookesia::systems::phone
