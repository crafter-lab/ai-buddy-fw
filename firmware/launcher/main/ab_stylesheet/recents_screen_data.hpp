/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
/* ai-buddy: derived from Espressif ESP-Brookesia default dark stylesheet (Apache-2.0, see THIRD_PARTY.md).
 * Change vs upstream: bitmap icons and the 21 maison_neue fonts are replaced by procedural icons (ab_icons.h)
 * and four Hanken Grotesk subsets, so none of the upstream font/image arrays are linked. */

#include "systems/phone/widgets/recents_screen/esp_brookesia_recents_screen.hpp"
#include "ab_icons.h"

namespace esp_brookesia::systems::phone {

constexpr RecentsScreenSnapshot::Data AB_STYLESHEET_DARK_RECENTS_SCREEN_SNAPSHOT_DATA = {
    .main_size = gui::StyleSize::RECT_PERCENT(40, 47),
    .title = {
        .main_size = gui::StyleSize::RECT_W_PERCENT(40, 16),
        .main_layout_column_pad = 10,
        .icon_size = gui::StyleSize::SQUARE_PERCENT(100),
        .text_font = gui::StyleFont::HEIGHT_PERCENT(80),
        .text_color = gui::StyleColor::COLOR(0xFFFFFF),
    },
    .image = {
        .main_size = gui::StyleSize::RECT_PERCENT(40, 40),
        .radius = 20,
    },
    .flags = {
        .enable_all_main_size_refer_screen = 1,
    },
};

constexpr RecentsScreen::Data AB_STYLESHEET_DARK_RECENTS_SCREEN_DATA = {
    .main = {
        .y_start = 0,
        .size = gui::StyleSize::RECT_PERCENT(100, 100),
        .layout_row_pad = 10,
        .layout_top_pad = 10,
        .layout_bottom_pad = 10,
        .background_color = gui::StyleColor::COLOR(0x1A1A1A),
    },
    .memory = {
        .main_size = gui::StyleSize::RECT_W_PERCENT(100, 16),
        .main_layout_x_right_offset = 10,
        .label_text_font = gui::StyleFont::HEIGHT_PERCENT(100),
        .label_text_color = gui::StyleColor::COLOR(0xFFFFFF),
        .label_unit_text = "KB",
    },
    .snapshot_table = {
        .main_size = gui::StyleSize::RECT_PERCENT(100, 100),
        .main_layout_column_pad = 20,
        .snapshot = AB_STYLESHEET_DARK_RECENTS_SCREEN_SNAPSHOT_DATA,
    },
    .trash_icon = {
        .default_size = gui::StyleSize::SQUARE(48),
        .press_size = gui::StyleSize::SQUARE(43),
        .image = gui::StyleImage::IMAGE(&ab_img_blank),
    },
    .flags = {
        .enable_memory = 1,
        .enable_table_height_flex = 1,
        .enable_table_snapshot_use_icon_image = 0,
        .enable_table_scroll_anim = 0,
    },
};

} // namespace esp_brookesia::systems::phone
