/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include "bsp/esp-bsp.h"
#ifndef AB_QEMU
#include "bsp/touch.h"
#endif
#include "esp_brookesia.hpp"
#include "boost/thread.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "Main"
#include "esp_lib_utils.h"
#include "esp_log.h"
#include "ab_system.hpp"
#include "ab_lockscreen.hpp"
#include "ab_music_ui.hpp"
#include "ab_focus_ui.hpp"
#include "ab_batt_ui.hpp"
#include "ab_energy.hpp"
#include "ab_alarm_ui.hpp"
#include "ab_sysgest.hpp"
#include "ab_escuchar.h"
#include "ab_escuchar_ui.hpp"
#include "ab_xz.h"
#include "ab_voice.hpp"
#include "ab_ring.hpp"
#include "ab_ota.h"
#ifdef AB_PATIO_FEED
#include "ab_patio_feed.h"
#endif
#ifdef AB_QEMU
#include "qemu/ab_qemu.h"
#endif
#include "ab_icons.h"
#include "ab_stylesheet/stylesheet.hpp"
#include <string.h>
#include "esp_app_desc.h"
#ifndef AB_QEMU
#include "esp_pm.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

using namespace esp_brookesia;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems::phone;

constexpr bool EXAMPLE_SHOW_MEM_INFO = false;

/* Round 466x466 stylesheet, adapted from Waveshare ESP32-S3-Touch-AMOLED-1.75 firmware/brookesia main.cpp
 * (make_round_display_stylesheet, Apache-2.0): status bar widgets inside the visible chord, 2x2 launcher grid
 * of 112 px icons. ai-buddy changes: gesture "back" from the left edge enabled. */
constexpr int ROUND_STATUS_BAR_HEIGHT = 80;
constexpr int ROUND_STATUS_BAR_CONTENT_INSET = 126;
static Stylesheet make_round_display_stylesheet()
{
    Stylesheet stylesheet = AB_STYLESHEET_DARK;
    stylesheet.core.name = "466 Round Dark (ai-buddy)";
    auto &status_bar = stylesheet.display.status_bar.data;
    status_bar.main.size = StyleSize::RECT_W_PERCENT(100, ROUND_STATUS_BAR_HEIGHT);
    status_bar.main.background_color = StyleColor::COLOR(0x1A1A1A);
    status_bar.main.text_font = StyleFont::SIZE(18);
    status_bar.flags.enable_main_size_min = 0;
    status_bar.flags.enable_main_size_max = 0;
    status_bar.flags.enable_battery_label = 1;
    status_bar.icon_common_size = StyleSize::SQUARE(24);
    for (int i = 0; i < status_bar.area.num; ++i) {
        status_bar.area.data[i].layout_column_start_offset = ROUND_STATUS_BAR_CONTENT_INSET;
        status_bar.area.data[i].layout_column_pad = 4;
    }
    auto &launcher = stylesheet.display.app_launcher.data;
    launcher.table.size = StyleSize::RECT(360, 300);
    launcher.icon.main.size = StyleSize::SQUARE(140);
    launcher.icon.image.default_size = StyleSize::SQUARE(112);
    launcher.icon.image.press_size = StyleSize::SQUARE(100);
    stylesheet.manager.flags.enable_gesture = 1;
    stylesheet.manager.flags.enable_gesture_navigation_back = 1;
    return stylesheet;
}
constexpr uint32_t LVGL_TASK_STACK_SIZE = 40 * 1024;

#ifndef AB_QEMU
/* CO5300 QSPI panel requires even start and odd end coordinates on every flushed area (same as Waveshare BSP rounder). */
static void ab_co5300_rounder_cb(lv_event_t *e)
{
    lv_area_t *area = (lv_area_t *)lv_event_get_param(e);
    area->x1 &= ~1;
    area->y1 &= ~1;
    area->x2 |= 1;
    area->y2 |= 1;
}
#endif

#ifdef AB_HUB_LINK
extern "C" void ab_hub_register(void);     /* link/ab_hub_dev.c: hub link v1, device role (Desktop > Emparejar Mac) */
#endif
#ifdef AB_REMOTE
extern "C" void ab_remote_register(void);   /* remote/ab_remote_esp.c: Mando backend (BLE HID for the HY300) */
#endif
extern "C" void app_main(void)
{
    /* 0.5.5: CONFIG_LOG_DEFAULT_LEVEL is WARN. Only main and ai_buddy_apps are compiled with INFO (LOG_LOCAL_LEVEL),
       so raising the runtime level keeps their telemetry and changes nothing for code built at WARN. */
    esp_log_level_set("*", ESP_LOG_INFO);
#if !defined(AB_QEMU) && defined(CONFIG_PM_ENABLE)
    /* 0.7.0 battery optimization: DFS 240 MHz active <-> 80 MHz idle (APB stays 80 MHz for Octal PSRAM, QSPI and BLE; light sleep off to keep USB-JTAG/BLE instant). */
    const esp_pm_config_t pm_cfg = {
        .max_freq_mhz = 240,
        .min_freq_mhz = 80,
        .light_sleep_enable = false,
    };
    esp_pm_configure(&pm_cfg);
#endif
    const char *ver = esp_app_get_description()->version;   /* "ai-buddy-launcher-X.Y.Z": print the real version, not a literal */
    const char *num = strstr(ver, "launcher-");   /* 0.5.9: strrchr('-') cut "0.5.9-a" down to "a" */
    ESP_UTILS_LOGI("ai-buddy launcher %s (factory): anillo + Agentes + xiaozhi por voz dentro del launcher (nada en ota_0)", num ? num + 9 : ver);

#ifdef AB_QEMU
    /* QEMU harness: virtual 466x466 partial-render display + scripted touch instead of the CO5300/CST9217 BSP */
    ab_qemu_display_start();
    LvLock::registerCallbacks([](int timeout_ms) {
        bool ret = ab_qemu_lock(timeout_ms);
        ESP_UTILS_CHECK_FALSE_RETURN(ret, false, "Lock failed (timeout_ms: %d)", timeout_ms);
        return true;
    }, []() {
        ab_qemu_unlock();
        return true;
    });
#else
    /* Brookesia screen creation exceeds the adapter's 8 KB default on this board. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
    esp_lv_adapter_config_t lv_adapter_config = ESP_LV_ADAPTER_DEFAULT_CONFIG();
#pragma GCC diagnostic pop
    lv_adapter_config.task_stack_size = LVGL_TASK_STACK_SIZE;
    lv_adapter_config.stack_in_psram = true;

    bsp_display_cfg_t display_config = {};
    display_config.lv_adapter_cfg = lv_adapter_config;
    display_config.rotation = ESP_LV_ADAPTER_ROTATE_0;
    display_config.tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE;
    display_config.touch_flags.mirror_x = 1;
    display_config.touch_flags.mirror_y = 1;

    /* 0.6.2-a: 2x16-row double draw buffers in internal DMA SRAM (29.8 KB fixed at boot; saves 7.5 KB internal DMA
     * vs 20 rows so NimBLE reconnect-advertising startup transient min stays >= 40 KB floor while keeping CO5300 2-px alignment). */
    constexpr uint16_t AB_DRAW_BUF_ROWS = 16;
    static_assert(AB_DRAW_BUF_ROWS >= 12 && (AB_DRAW_BUF_ROWS % 2) == 0, "even rows >= 12 to stay in DMA DRAM and match CO5300 alignment");
    ESP_UTILS_CHECK_ERROR_EXIT(esp_lv_adapter_init(&lv_adapter_config), "Init LVGL adapter failed");
    const bsp_display_config_t panel_bus_cfg = {
        .max_transfer_sz = BSP_LCD_H_RES * AB_DRAW_BUF_ROWS * BSP_LCD_BITS_PER_PIXEL / 8,
    };
    esp_lcd_panel_handle_t panel_handle = nullptr;
    esp_lcd_panel_io_handle_t io_handle = nullptr;
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_new(&panel_bus_cfg, &panel_handle, &io_handle), "Init display panel failed");

    esp_lv_adapter_display_config_t disp_cfg = {};
    disp_cfg.panel = panel_handle;
    disp_cfg.panel_io = io_handle;
    disp_cfg.profile.interface = ESP_LV_ADAPTER_PANEL_IF_OTHER;
    disp_cfg.profile.rotation = display_config.rotation;
    disp_cfg.profile.hor_res = BSP_LCD_H_RES;
    disp_cfg.profile.ver_res = BSP_LCD_V_RES;
    disp_cfg.profile.buffer_height = AB_DRAW_BUF_ROWS;
    disp_cfg.profile.use_psram = false;
    disp_cfg.profile.enable_ppa_accel = false;
    disp_cfg.profile.require_double_buffer = true;
    disp_cfg.tear_avoid_mode = display_config.tear_avoid_mode;
    disp_cfg.te_sync = ESP_LV_ADAPTER_TE_SYNC_DISABLED();

    lv_display_t *disp = esp_lv_adapter_register_display(&disp_cfg);
    ESP_UTILS_CHECK_NULL_EXIT(disp, "Register LVGL display failed");
    lv_display_add_event_cb(disp, ab_co5300_rounder_cb, LV_EVENT_INVALIDATE_AREA, nullptr);

    esp_lcd_touch_handle_t tp = nullptr;
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_touch_new(&display_config, &tp), "Init touch failed");
    const esp_lv_adapter_touch_config_t touch_cfg = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, tp);
    ESP_UTILS_CHECK_NULL_EXIT(esp_lv_adapter_register_touch(&touch_cfg), "Register touch failed");

    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_brightness_init(), "Init display brightness failed");
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_backlight_on(), "Turn on display backlight failed");
    ai_buddy::energy::set_panel(panel_handle);
    ESP_UTILS_CHECK_ERROR_EXIT(esp_lv_adapter_start(), "Start LVGL adapter failed");

    /* Configure GUI lock */
    LvLock::registerCallbacks([](int timeout_ms) {
        esp_err_t ret = bsp_display_lock(timeout_ms);
        ESP_UTILS_CHECK_FALSE_RETURN(ret == ESP_OK, false, "Lock failed (timeout_ms: %d)", timeout_ms);

        return true;
    }, []() {
        bsp_display_unlock();
        return true;
    });
#endif

    /* Create a phone object */
    Phone *phone = new (std::nothrow) Phone();
    ESP_UTILS_CHECK_NULL_EXIT(phone, "Create phone failed");

    /* System services on app_main's internal stack, outside the LVGL lock (COUNCIL-B1 #8) */
    ai_buddy::sys::init_services();
    ab_escuchar_init();
#ifdef AB_REMOTE
    ab_remote_register();
#endif
#ifdef AB_HUB_LINK
    ab_hub_register();
#endif
#ifdef AB_PATIO_FEED
    ab_patio_feed_init();               /* Phase C: web Patio feed poller (no-op without a provisioned token) */
#endif
    ab_xz_debug_hook();                  /* USB console bench commands ("xz ...", "fx ...", "esc ...") */

    {
        // When operating on non-GUI tasks, should acquire a lock before operating on LVGL
        LvLockGuard gui_guard;

        /* Procedural icons first (the stylesheet points at them), then the round stylesheet, then begin the phone */
        ab_icons_init();
        const Stylesheet round_stylesheet = make_round_display_stylesheet();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->addStylesheet(round_stylesheet), "Add round stylesheet failed");
        ESP_UTILS_CHECK_FALSE_EXIT(phone->activateStylesheet(round_stylesheet), "Activate round stylesheet failed");
        ESP_UTILS_CHECK_FALSE_EXIT(phone->begin(), "Begin failed");
        // assert(phone->getDisplay().showContainerBorder() && "Show container border failed");

        /* Init and install apps from registry */
        std::vector<systems::base::Manager::RegistryAppInfo> inited_apps;
        ESP_UTILS_CHECK_FALSE_EXIT(phone->initAppFromRegistry(inited_apps), "Init app registry failed");
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installAppFromRegistry(inited_apps), "Install app registry failed");

        /* System base: shared-NVS Wi-Fi (xiaozhi list), SNTP (Lima), battery, BOOT short press = Home */
        ai_buddy::sys::attach_ui(phone);

        /* Ring selector = Home (flow sheet v4): visible whenever no app is in the foreground. Created before the lock layer so
         * the lock stays on top of it. */
        ai_buddy::ring::init(phone);

        /* Lock screen layer (Cara / Reloj analógico / Reloj digital): first thing on screen, PWR (GPIO3) or BOOT-long re-locks */
        ai_buddy::lock::init(phone);
        ai_buddy::voice::init();      /* above the lock: talking to xiaozhi on the Cara */
        ai_buddy::music::init();      /* ring > Música */
        ai_buddy::focus::init();      /* 0.5.7: ring > Focus > Focus / Respiración */
        ai_buddy::escuchar::init();   /* ring > Escuchar + top-layer red dot & consent banner */
        ai_buddy::sysgest::init();    /* 0.5.9-b: Home / Recientes / Atras edge gestures (#7, #8 software) */
        ai_buddy::batt::init();       /* 0.5.8: permanent battery indicator, last so it stays on top */
        ai_buddy::alarm::init();      /* 0.5.9-e: local alarm check (#71), 1 s timer, no UI until it rings or is opened */
        ai_buddy::energy::init();     /* 0.5.9-b: Atenuar 15 s / OFF / Pausa USB (#11, #18); its overlay is the topmost layer_sys object in the simulator */
        ai_buddy::sys::mem_probe("ui_ready");

        /* Create a timer to update the clock */
        lv_timer_create([](lv_timer_t *t) {
            time_t now;
            struct tm timeinfo;
            Phone *phone = (Phone *)t->user_data;

            ESP_UTILS_CHECK_NULL_EXIT(phone, "Invalid phone");

            time(&now);
            localtime_r(&now, &timeinfo);
            if (!ai_buddy::sys::time_synced() && timeinfo.tm_year < 126) { return; }   /* no fake time before SNTP (SWE item 1) */

            ESP_UTILS_CHECK_FALSE_EXIT(
                phone->getDisplay().getStatusBar()->setClock(timeinfo.tm_hour, timeinfo.tm_min),
                "Refresh status bar failed"
            );
        }, 1000, phone);
    }

    /* 0.9.0: Confirm running OTA image valid after UI & core init succeeded (cancels bootloader rollback). */
    ab_ota_confirm_running_app();

#ifdef AB_QEMU
    ab_scenario_start();
#endif

    /* base2: report the main-task stack margin once (CONFIG_ESP_MAIN_TASK_STACK_SIZE is 12288 B) */
    ESP_UTILS_LOGI("main stack high-water mark: %u B free", (unsigned)uxTaskGetStackHighWaterMark(nullptr));

    if constexpr (EXAMPLE_SHOW_MEM_INFO) {
        esp_utils::thread_config_guard thread_config({
            .name = "mem_info",
            .stack_size = 4096,
        });
        boost::thread([ = ]() {
            char buffer[128];    /* Make sure buffer is enough for `sprintf` */
            size_t internal_free = 0;
            size_t internal_total = 0;
            size_t external_free = 0;
            size_t external_total = 0;

            while (1) {
                internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
                internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
                external_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
                external_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
                sprintf(buffer,
                        "\t           Biggest /     Free /    Total\n"
                        "\t  SRAM : [%8d / %8d / %8d]\n"
                        "\t PSRAM : [%8d / %8d / %8d]",
                        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), internal_free, internal_total,
                        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM), external_free, external_total);
                ESP_UTILS_LOGI("\n%s", buffer);

                {
                    LvLockGuard gui_guard;
                    ESP_UTILS_CHECK_FALSE_EXIT(
                        phone->getDisplay().getRecentsScreen()->setMemoryLabel(
                            internal_free / 1024, internal_total / 1024, external_free / 1024, external_total / 1024
                        ), "Set memory label failed"
                    );
                }

                boost::this_thread::sleep_for(boost::chrono::seconds(5));
            }
        }).detach();
    }
}