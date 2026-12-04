/*
 * ai-buddy spike: virtual 466x466 display for QEMU (no real panel/touch in QEMU).
 * SPDX-License-Identifier: CC0-1.0
 */
#pragma once
#include "sdkconfig.h"
#if CONFIG_AB_QEMU
#include <cstdint>
namespace ab_qemu {
constexpr uint16_t W = 466;
constexpr uint16_t H = 466;
/* Print the current framebuffer as FBBEGIN/FB:<base64>/FBEND (RGB565, as received by the panel). */
void dump_fb(const char *name);
/* Number of draw_bitmap calls seen so far (proves the GUI is flushing). */
uint32_t draw_count();
} // namespace ab_qemu
#endif
