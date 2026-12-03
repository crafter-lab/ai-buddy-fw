/* QEMU harness (compiled only with -DAB_QEMU=1, see scripts/wtq3.sh). QEMU's ESP32-S3 has no model of the CO5300 QSPI panel,
 * CST9217 touch, AXP2101 or Wi-Fi, so only the display/touch front end is replaced; everything above it is the real code.
 * The virtual display mimics the real one: PARTIAL render mode with 466x50 strip buffers, the BSP's even-aligned
 * LV_EVENT_INVALIDATE_AREA rounder, and a separate "panel" framebuffer that only receives flushed strips, so stale-pixel
 * bugs from partial invalidation show up here as they do on the device. */
#pragma once
bool ab_qemu_lock(int ms);
void ab_qemu_unlock();
void ab_qemu_display_start();
void ab_qemu_dump(const char *name);   /* dumps the panel AS IS, then forces a full repaint and reports stale pixels */
void ab_qemu_touch(int x, int y, bool down);
void ab_qemu_tap(int x, int y, int hold_ms = 120);
void ab_qemu_swipe(int x0, int y0, int x1, int y1, int ms = 300);
bool ab_qemu_find_label(const char *text, int *cx, int *cy);   /* first visible label with exactly this text on screen/top layer */
bool ab_qemu_scroll_to_label(const char *text);   /* scroll its scrollable parents so the label is visible */
void ab_scenario_start();
