/* ai-buddy 0.5.9-e: local alarm (#71, vision sheet 04 "Alarma local", our own UI). Ring > Reloj > Alarma.
 *   List: one alarm (hh:mm, Mon-Fri, on/off). Tap = Ajustar hora (bezel 24 degrees = +-1 hour, tap = minutes, tap = save),
 *   a bezel turn = on / off. Swipe down = back.
 *   Fires at the SNTP time of America/Lima (no fake time: nothing fires before the clock is synced). Firing: amber ring, the alarm
 *   tone (#70, earcon bus, plays even with "Clics y tonos" off, over Musica), Posponer (tap / PWR short) = +5 min, Apagar (a bezel
 *   turn or the Apagar button) = done until the next day. Keys in nvs_ext: al_hm (minutes of the day), al_on, al_days (bit 0 = Sunday). */
#pragma once
namespace ai_buddy::alarm {
void init();          /* LVGL lock held: starts the 1 s check (no UI is built until it is needed) */
void open();          /* the list */
void hide();          /* hides the UI; a ringing alarm is switched off */
bool visible();
bool ringing();
bool on_pwr();        /* PWR short: true if it was used (snooze while ringing) */
/* 0.6.5-a: bidirectional Hub sync (@alarm_set / @alarm_state) */
void apply_remote(int hh, int mm, bool on, int days_mask);
void get_state(int *hh, int *mm, bool *on, int *days_mask);
/* QEMU scenario helpers: view 0 list, 1 adjust hours, 2 adjust minutes, 3 ringing, 4 snoozed, 5 off */
void sim_view(int view);
void sim_set(int hh, int mm, bool on);
void sim_check(int hh, int mm, int wday);   /* run the firing check at this local time */
void sim_snooze_elapse(int s);              /* pretend s seconds of the snooze passed */
}
