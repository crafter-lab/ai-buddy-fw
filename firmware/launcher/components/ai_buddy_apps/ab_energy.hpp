/* ai-buddy 0.5.9-b: screen energy states (#11/#18, vision sheet 04): Atenuar 15 s, OFF, Pausa USB, Despertar PWR. See ab_energy_pol.h.
 * Dim and OFF act on the AMOLED backlight only (bsp_display_brightness_set); nothing else is powered down and the PMU is only read.
 * Under the simulator a black overlay stands in for the backlight so the frames show the state. */
#pragma once
#include <cstdint>
namespace ai_buddy::energy {
void init();                    /* LVGL lock held, after every other layer_sys UI */
void set_panel(void *panel_handle); /* 0.7.0: hardware AMOLED disp_on_off on AB_EN_OFF */
int  state();                   /* ab_en_state_t */
bool usb_hold();                /* USB-C present while the idle time would have dimmed: "Pausa USB" */
bool wake();                    /* true if the screen was dim or off and was just woken (the caller swallows its input) */
bool swallow_tap();             /* true once if a touch just woke the screen from OFF: the tap must not act */
void go_dark();                 /* 0.6.0-d (t426u): locked -> the dark stage now (black, battery only, bolt on USB) */
bool dark();                    /* the dark lock stage is on screen */
void raise();                   /* keep the stand-in overlay above the battery indicator (simulator) */
void sim_idle(int ms);          /* QEMU: force the idle time; -1 back to the real one */
void sim_usb(bool on);          /* QEMU: USB-C present */
void sim_enable(bool on);       /* QEMU: the policy runs only when a scenario enables it */
}
