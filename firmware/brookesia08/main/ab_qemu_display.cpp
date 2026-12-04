/*
 * ai-buddy spike: virtual 466x466 display HAL device for QEMU.
 * Pattern: esp-brookesia service_display test_apps MockDisplayDevice (CC0-1.0).
 * SPDX-License-Identifier: CC0-1.0
 */
#include "ab_qemu_display.hpp"
#if CONFIG_AB_QEMU
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io_interface.h"

#include "brookesia/hal_interface/device.hpp"
#include "brookesia/hal_interface/interfaces/display/backlight.hpp"
#include "brookesia/hal_interface/interfaces/display/panel.hpp"
#include "brookesia/hal_interface/interfaces/display/touch.hpp"
#include "brookesia/lib_utils/plugin.hpp"

using namespace esp_brookesia;

namespace ab_qemu {
namespace {

constexpr const char *GROUP_ID = "ab_qemu_display";
std::mutex g_fb_mutex;
uint16_t *g_fb = nullptr;
std::atomic<uint32_t> g_draws{0};

/* Fake esp_lcd handles: the LVGL adapter wants real handles, but Brookesia routes every flush
 * through PanelIface::draw_bitmap (custom draw callback), so these are never used for pixels. */
esp_err_t p_ok(esp_lcd_panel_t *) { return ESP_OK; }
esp_err_t p_draw(esp_lcd_panel_t *, int, int, int, int, const void *) { return ESP_OK; }
esp_err_t p_draw2d(esp_lcd_panel_t *, int, int, int, int, const void *, size_t, size_t, int, int, int, int) { return ESP_OK; }
esp_err_t p_bb(esp_lcd_panel_t *, bool, bool) { return ESP_OK; }
esp_err_t p_b(esp_lcd_panel_t *, bool) { return ESP_OK; }
esp_err_t p_ii(esp_lcd_panel_t *, int, int) { return ESP_OK; }
esp_err_t p_i(esp_lcd_panel_t *, int) { return ESP_OK; }
esp_lcd_panel_t g_fake_panel = {};
esp_err_t io_rx(esp_lcd_panel_io_t *, int, void *, size_t) { return ESP_OK; }
esp_err_t io_tx(esp_lcd_panel_io_t *, int, const void *, size_t) { return ESP_OK; }
esp_err_t io_del(esp_lcd_panel_io_t *) { return ESP_OK; }
esp_err_t io_cb(esp_lcd_panel_io_t *, const esp_lcd_panel_io_callbacks_t *, void *) { return ESP_OK; }
esp_lcd_panel_io_t g_fake_io = {};
void init_fake_handles()
{
    g_fake_panel.reset = p_ok; g_fake_panel.init = p_ok; g_fake_panel.del = p_ok;
    g_fake_panel.draw_bitmap = p_draw; g_fake_panel.draw_bitmap_2d = p_draw2d;
    g_fake_panel.mirror = p_bb; g_fake_panel.swap_xy = p_b; g_fake_panel.set_gap = p_ii;
    g_fake_panel.invert_color = p_b; g_fake_panel.disp_on_off = p_b; g_fake_panel.disp_sleep = p_b;
    g_fake_panel.set_brightness = p_i;
    g_fake_io.rx_param = io_rx; g_fake_io.tx_param = io_tx; g_fake_io.tx_color = io_tx;
    g_fake_io.del = io_del; g_fake_io.register_event_callbacks = io_cb;
}

/* Single listener slot (the LVGL display source registers one). */
hal::display::PanelIface::EventCallback g_listener = nullptr;
void *g_listener_ctx = nullptr;
bool add_listener(void *, hal::display::PanelIface::EventCallback cb, void *user, uint32_t *id)
{
    g_listener = cb; g_listener_ctx = user; if (id) { *id = 1; } return true;
}
bool remove_listener(void *, uint32_t) { g_listener = nullptr; g_listener_ctx = nullptr; return true; }
int g_dispatch_owner = 0;

class Panel: public hal::display::PanelIface {
public:
    Panel(): hal::display::PanelIface(Info{
        .h_res = W, .v_res = H, .pixel_format = PixelFormat::RGB565, .group_id = GROUP_ID,
    }) {}
    bool draw_bitmap(uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2, const uint8_t *data) override
    {
        if (!data || x2 <= x1 || y2 <= y1 || x2 > W || y2 > H) {
            return false;
        }
        std::lock_guard lock(g_fb_mutex);
        if (!g_fb) {
            g_fb = static_cast<uint16_t *>(heap_caps_calloc(W * H, 2, MALLOC_CAP_SPIRAM));
            if (!g_fb) {
                return false;
            }
        }
        const uint32_t w = x2 - x1;
        const uint16_t *src = reinterpret_cast<const uint16_t *>(data);
        for (uint32_t y = y1; y < y2; ++y) {
            std::memcpy(&g_fb[y * W + x1], &src[(y - y1) * w], w * 2);
        }
        g_draws.fetch_add(1, std::memory_order_relaxed);
        if (g_listener) {
            (void)g_listener(static_cast<uint8_t>(EventType::ColorTransDone), false, g_listener_ctx);
        }
        return true;
    }
    bool get_driver_specific(DriverSpecific &specific) override
    {
        init_fake_handles();
        specific.io_handle = &g_fake_io;
        specific.panel_handle = &g_fake_panel;
        specific.bus_type = BusType::Generic;
        specific.frame_buffer_count = 0;
        specific.draw_x_align_bytes = 1;
        specific.draw_y_align_bytes = 1;
        specific.event_dispatcher = {.ctx = &g_dispatch_owner, .add_listener = add_listener, .remove_listener = remove_listener};
        return true;
    }
};

class Touch: public hal::display::TouchIface {
public:
    Touch(): hal::display::TouchIface(Info{
        .x_max = W, .y_max = H, .max_points = 1, .operation_mode = OperationMode::Polling, .group_id = GROUP_ID,
    }) {}
    /* Real touches never happen in QEMU; the scenario uses Display::inject_touch(). */
    bool read_points(std::vector<Point> &points) override
    {
        points.clear();
        return true;
    }
    bool register_interrupt_handler(InterruptHandler, void *) override
    {
        return true;
    }
};

class Backlight: public hal::display::BacklightIface {
public:
    Backlight(): hal::display::BacklightIface(Info{.group_id = GROUP_ID}) {}
    bool set_brightness(uint8_t p) override { pct_ = p; return true; }
    bool get_brightness(uint8_t &p) override { p = pct_; return true; }
    bool is_light_on_off_supported() override { return true; }
    bool set_light_on_off(bool on) override { on_ = on; return true; }
    bool is_light_on() const override { return on_; }
private:
    uint8_t pct_ = 100;
    bool on_ = true;
};

class VirtualDisplayDevice: public hal::Device {
public:
    static constexpr const char *DEVICE_NAME = "AbQemuDisplay";
    static constexpr const char *PANEL_IFACE = "AbQemuDisplay:Panel";
    static constexpr const char *TOUCH_IFACE = "AbQemuDisplay:Touch";
    static constexpr const char *BACKLIGHT_IFACE = "AbQemuDisplay:Backlight";

    static VirtualDisplayDevice &get_instance()
    {
        static VirtualDisplayDevice instance;
        return instance;
    }

private:
    VirtualDisplayDevice(): hal::Device(std::string(DEVICE_NAME)) {}
    bool probe() override { return true; }
    std::vector<hal::InterfaceSpec> get_interface_specs() const override
    {
        return {
            {hal::display::PanelIface::NAME, PANEL_IFACE},
            {hal::display::TouchIface::NAME, TOUCH_IFACE},
            {hal::display::BacklightIface::NAME, BACKLIGHT_IFACE},
        };
    }
    bool on_init() override
    {
        panel_ = std::make_shared<Panel>();
        touch_ = std::make_shared<Touch>();
        backlight_ = std::make_shared<Backlight>();
        interfaces_.emplace(PANEL_IFACE, panel_);
        interfaces_.emplace(TOUCH_IFACE, touch_);
        interfaces_.emplace(BACKLIGHT_IFACE, backlight_);
        return true;
    }
    void on_deinit() override
    {
        interfaces_.erase(BACKLIGHT_IFACE);
        interfaces_.erase(TOUCH_IFACE);
        interfaces_.erase(PANEL_IFACE);
        panel_.reset();
        touch_.reset();
        backlight_.reset();
    }
    std::shared_ptr<Panel> panel_;
    std::shared_ptr<Touch> touch_;
    std::shared_ptr<Backlight> backlight_;
};

BROOKESIA_PLUGIN_REGISTER_SINGLETON_WITH_SYMBOL(
    hal::Device, VirtualDisplayDevice, VirtualDisplayDevice::DEVICE_NAME, VirtualDisplayDevice::get_instance(),
    ab_qemu_display_device_symbol
);

} // namespace

uint32_t draw_count()
{
    return g_draws.load(std::memory_order_relaxed);
}

void dump_fb(const char *name)
{
    std::lock_guard lock(g_fb_mutex);
    if (!g_fb) {
        printf("\nFBMISSING %s\n", name);
        return;
    }
    const size_t n = static_cast<size_t>(W) * H * 2;
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(g_fb);
    printf("\nFBBEGIN %s %d %d\n", name, W, H);
    constexpr size_t CHUNK = 1440; /* multiple of 3 */
    static unsigned char out[2048];
    for (size_t off = 0; off < n; off += CHUNK) {
        const size_t l = (n - off) < CHUNK ? (n - off) : CHUNK;
        size_t ol = 0;
        mbedtls_base64_encode(out, sizeof(out), &ol, bytes + off, l);
        out[ol] = 0;
        printf("FB:%s\n", out);
        if ((off / CHUNK) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    printf("FBEND %s\n", name);
}

} // namespace ab_qemu
#endif
