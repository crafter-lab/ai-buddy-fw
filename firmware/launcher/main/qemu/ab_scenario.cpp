/* QEMU scenario for 0.4.0-lock3 (compiled only with -DAB_QEMU=1). Phase 1: boot lock (face), moods/anims/looks, tap, swipe cycle,
 * swipe-up unlock, home without Reloj, Ajustes > Pantalla de bloqueo (digital + segundos + siempre activa), PWR short press,
 * then the committed nvs_ext values are read back (QEMU flash does not survive a reset), the lock shows digital+aod, defaults restored. */
#include <cstdio>
#include <sys/time.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ab_qemu.h"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"
#include "nvs.h"

static void wait(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static void mood(ab_mood_t m) { ab_qemu_lock(-1); ab_lockface_set_mood(m); ab_qemu_unlock(); }
static void look(int dx, int dy) { ab_qemu_lock(-1); ab_lockface_set_look(dx, dy); ab_qemu_unlock(); }
static void play(ab_anim_t a) { ab_qemu_lock(-1); ab_lockface_play(a); ab_qemu_unlock(); }
static void pwr() { ab_qemu_lock(-1); ai_buddy::lock::on_pwr_short(); ab_qemu_unlock(); }
static void swipe_left() { ab_qemu_swipe(340, 233, 120, 233, 300); wait(600); }
static void swipe_right() { ab_qemu_swipe(120, 233, 340, 233, 300); wait(600); }
static void swipe_up() { ab_qemu_swipe(233, 400, 233, 180, 300); wait(1500); }
static void log_state(const char *what)
{
    ESP_LOGW("QEMU", "AB_STATE %s locked=%d screen=%d default=%d seconds=%d aod=%d", what,
             ai_buddy::lock::locked(), ai_buddy::lock::screen(), ai_buddy::sys::lock_default(), ai_buddy::sys::clock_seconds(), ai_buddy::sys::lock_aod());
}

static void phase2();
static void phase1()
{
    int x, y;
    wait(8000);
    log_state("boot");
    ab_qemu_dump("01-boot-lock-cara");
    wait(1800); ab_qemu_dump("02-cara-idle");
    mood(AB_MOOD_JOY);       wait(700); ab_qemu_dump("04-mood-joy");
    mood(AB_MOOD_SURPRISED); wait(700); ab_qemu_dump("05-mood-sorpresa");
    mood(AB_MOOD_TIRED);     wait(1200); ab_qemu_dump("06-mood-sueno");
    mood(AB_MOOD_LISTENING); wait(900); ab_qemu_dump("06a-escuchando");
    mood(AB_MOOD_SOFT);      wait(1500);
    play(AB_ANIM_LAUGH); wait(500); ab_qemu_dump("06b-anim-risa"); wait(2000);
    play(AB_ANIM_WINK);  wait(300); ab_qemu_dump("06c-anim-guino"); wait(2000);
    look(36, -12);  wait(900); ab_qemu_dump("07-mirada-derecha");
    look(-36, -12); wait(900); ab_qemu_dump("08-mirada-izquierda");
    look(0, 14);    wait(900); ab_qemu_dump("08b-mirada-abajo");
    look(0, 0);     wait(1200);
    for (int i = 0; i < 3; i++) { wait(780); char n[24]; snprintf(n, sizeof(n), "09-idle-fase%d", i); ab_qemu_dump(n); }

    swipe_left();  ab_qemu_dump("10-swipe-izq-analogico-sin-hora");
    struct timeval tv = { .tv_sec = 1796214521, .tv_usec = 0 };   /* 2026-12-02 07:28:41 Lima */
    settimeofday(&tv, nullptr); wait(1500); ab_qemu_dump("11-analogico-hora");
    swipe_left();  wait(500); ab_qemu_dump("12-digital");
    swipe_left();  wait(500); ab_qemu_dump("12b-uso-acumulado");
    swipe_left();  wait(1200); ab_qemu_dump("13-vuelta-a-cara");
    swipe_right(); wait(500); ab_qemu_dump("14-swipe-der-uso");
    log_state("before unlock");
    swipe_up();    ab_qemu_dump("15-home-tras-swipe-arriba-sin-reloj");
    pwr(); wait(1500); ab_qemu_dump("15b-pwr-corto-bloqueo");
    ab_qemu_tap(233, 233); wait(250); ab_qemu_dump("15c-tap-cara-sonrie");
    wait(1500); log_state("after tap"); ab_qemu_dump("15d-tap-desbloquea-home");

    if (ab_qemu_find_label("Ajustes", &x, &y)) { ab_qemu_tap(x, y - 70); } else { ESP_LOGE("QEMU", "AB_ICON Ajustes not found"); }
    wait(2500); ab_qemu_dump("16-ajustes-menu");
    if (ab_qemu_find_label("Giroscopio", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Giroscopio not found"); }
    wait(800); ESP_LOGW("QEMU", "AB_GYRO %d", ai_buddy::sys::gyro_enabled()); ab_qemu_dump("16b-ajustes-giroscopio-off");
    ab_qemu_scroll_to_label("Color"); wait(300); ab_qemu_dump("16b2-ajustes-menu-abajo");
    if (ab_qemu_find_label("Color", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Color not found"); }
    wait(2000); ab_qemu_dump("16c-ajustes-color-lima");
    if (ab_qemu_find_label("Lavanda", &x, &y)) { ab_qemu_tap(x, y - 40); }
    wait(1500); ab_qemu_dump("16d-ajustes-color-lavanda"); ESP_LOGW("QEMU", "AB_ACCENT %d", ai_buddy::sys::accent_index());
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }   /* back to the menu */
    wait(1500);
    ab_qemu_dump("16e-ajustes-menu-lavanda");
    ab_qemu_scroll_to_label("Pantalla de bloqueo"); wait(300);
    if (ab_qemu_find_label("Pantalla de bloqueo", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Pantalla de bloqueo not found"); }
    wait(2000); ab_qemu_dump("17-ajustes-bloqueo");
    if (ab_qemu_find_label("Digital", &x, &y)) { ab_qemu_tap(x, y); }
    wait(500);
    if (ab_qemu_find_label("Segundos", &x, &y)) { ab_qemu_tap(333, y); }
    wait(500);
    if (ab_qemu_find_label("Siempre activa", &x, &y)) { ab_qemu_tap(333, y); }
    wait(1200); ab_qemu_dump("18-ajustes-bloqueo-digital-seg-aod");
    if (ab_qemu_find_label("Digital", &x, &y)) { ab_qemu_tap(x, y); }
    log_state("settings changed");

    pwr();   /* same callback the GPIO3 detector calls (it runs in the LVGL task, so take the lock) */
    wait(1500); ab_qemu_dump("19-pwr-corto-digital-seg-aod");
    log_state("after pwr");
    wait(1000);
    /* persistence: read the committed values straight from nvs_ext (QEMU's flash model does not survive esp_restart) */
    ai_buddy::sys::flash_call([] {
        nvs_handle_t h; int32_t a = -1, b = -1, c = -1, d = -1, e = -1;
        if (nvs_open_from_partition("nvs_ext", "ai_buddy", NVS_READONLY, &h) == ESP_OK) {
            nvs_get_i32(h, "lk_def", &a); nvs_get_i32(h, "clk_sec", &b); nvs_get_i32(h, "lk_aod", &c); nvs_get_i32(h, "gyro", &d); nvs_get_i32(h, "accent", &e);
            nvs_close(h);
        }
        ESP_LOGW("QEMU", "AB_NVS lk_def=%d clk_sec=%d lk_aod=%d gyro=%d accent=%d", (int)a, (int)b, (int)c, (int)d, (int)e);
    });
    phase2();
}

static void phase2()
{
    int x, y;
    log_state("after settings"); ESP_LOGW("QEMU", "AB_GYRO_REBOOT %d AB_ACCENT_REBOOT %d", ai_buddy::sys::gyro_enabled(), ai_buddy::sys::accent_index());
    ab_qemu_dump("20-bloqueo-digital-aod-con-hora");
    /* restore defaults, PWR short wakes to the (now) face */
    ai_buddy::sys::set_lock_default(ai_buddy::sys::LOCK_FACE);
    ai_buddy::sys::set_clock_seconds(false);
    ai_buddy::sys::set_lock_aod(false);
    ai_buddy::sys::set_gyro_enabled(true);
    ai_buddy::sys::set_accent_index(0);
    pwr();
    wait(2200); ab_qemu_dump("21-pwr-cara-restaurada");
    swipe_up(); ab_qemu_dump("22-home-final");
    if (ab_qemu_find_label("Ajustes", &x, &y)) { ab_qemu_tap(x, y - 70); }
    wait(2500); ab_qemu_dump("23-ajustes-lima");
    if (ab_qemu_find_label("Pantalla de bloqueo", &x, &y)) { ab_qemu_tap(x, y); }
    wait(2000); ab_qemu_dump("24-ajustes-bloqueo-cara-default");
    log_state("final");
    ESP_LOGW("QEMU", "AB_HEAP internal_free=%u internal_min=%u psram_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    ESP_LOGW("QEMU", "scenario done; idling (watching for panics)");
}

void ab_scenario_start()
{
    xTaskCreate([](void *) {
        setenv("TZ", "<-05>5", 1); tzset();
        struct timeval tv0 = { .tv_sec = 0, .tv_usec = 0 };   /* RTC unset: clocks must show a placeholder, not a fake time */
        settimeofday(&tv0, nullptr);
        phase1();
        vTaskDelete(nullptr);
    }, "scen", 40960, nullptr, 4, nullptr);
}
