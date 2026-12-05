/* QEMU scenario for 0.4.1-ring (ring phase after 15d, ring accent check 20b; lock3 phases unchanged) -- was 0.4.0-lock3 (compiled only with -DAB_QEMU=1). Phase 1: boot lock (face), moods/anims/looks, tap, swipe cycle,
 * swipe-up unlock, home without Reloj, Ajustes > Pantalla de bloqueo (digital + segundos + siempre activa), PWR short press,
 * then the committed nvs_ext values are read back (QEMU flash does not survive a reset), the lock shows digital+aod, defaults restored. */
#include <cstdio>
#include <cmath>
#include <sys/time.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ab_qemu.h"
#include "ab_lockface.h"
#include "ab_lockscreen.hpp"
#include "ab_voice.hpp"
#include "ab_xz.h"
#include "ab_system.hpp"
#include "ab_ring.hpp"
#include "ab_pets.h"
#include "ab_music.h"
#include "ab_i18n.hpp"
#include "ab_music_ui.hpp"
#include "nvs.h"

static void wait(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static void mood(ab_mood_t m) { ab_qemu_lock(-1); ab_lockface_set_mood(m); ab_qemu_unlock(); }
static void look(int dx, int dy) { ab_qemu_lock(-1); ab_lockface_set_look(dx, dy); ab_qemu_unlock(); }
static void play(ab_anim_t a) { ab_qemu_lock(-1); ab_lockface_play(a); ab_qemu_unlock(); }
static void pwr() { ab_qemu_lock(-1); ai_buddy::lock::on_pwr_short(); ab_qemu_unlock(); }
static void swipe_left() { ab_qemu_swipe(340, 233, 120, 233, 300); wait(600); }
static void swipe_right() { ab_qemu_swipe(120, 233, 340, 233, 300); wait(600); }
static void swipe_up() { ab_qemu_swipe(233, 400, 233, 180, 300); wait(1500); }
static void log_state(const char *what);
static void style_set(int st, int skin) { ab_qemu_lock(-1); ab_lockface_set_style((ab_face_style_t)st, skin); ab_qemu_unlock(); }
static void swipe_down() { ab_qemu_swipe(233, 150, 233, 330, 300); wait(800); }
static void ring_log(const char *what)
{
    ab_qemu_lock(-1);
    ESP_LOGW("QEMU", "AB_RING %s visible=%d level=%d idx=%d/%d name=%s", what, ai_buddy::ring::visible(), ai_buddy::ring::level(),
             ai_buddy::ring::index(), ai_buddy::ring::count(), ai_buddy::ring::name());
    ab_qemu_unlock();
}
static void ring_reset() { ab_qemu_lock(-1); ai_buddy::ring::reset(); ab_qemu_unlock(); wait(400); }
/* finger along the bezel: from a0 to a1 degrees (0 = 3 o'clock, clockwise), radius 200 */
static void bezel(float a0, float a1)
{
    const int n = 16;   /* ~1.3 s per arc: a slow, real finger turn */
    for (int i = 0; i <= n; i++) {
        const float a = (a0 + (a1 - a0) * i / n) * 3.14159265f / 180.0f;
        ab_qemu_touch(233 + (int)(200 * cosf(a)), 233 + (int)(200 * sinf(a)), true); wait(80);
    }
    ab_qemu_touch(233 + (int)(200 * cosf(a1 * 3.14159265f / 180.0f)), 233 + (int)(200 * sinf(a1 * 3.14159265f / 180.0f)), false); wait(700);
}
static void ring_phase()
{
    ring_log("home"); ab_qemu_dump("30-ring-ajustes");
    swipe_right(); ring_log("end stop start");                      /* no wrap: stays on Ajustes */
    swipe_left();  ring_log("swipe"); ab_qemu_dump("31-ring-reloj");
    bezel(-80, 0); ring_log("bezel +80deg"); ab_qemu_dump("32-ring-aro");
    bezel(0, -26); ring_log("bezel -26deg");                         /* back one stop */
#if AB_V6_FLOW
    while (ai_buddy::ring::index() < 5) { swipe_left(); }   /* Focus (includes Respiración) */
    ring_log("focus"); ab_qemu_dump("33-ring-focus");
    ab_qemu_tap(233, 215); wait(700); ring_log("open focus"); ab_qemu_dump("33a-focus-submenu");
    swipe_left(); ab_qemu_tap(233, 215); wait(700); ring_log("breath soon"); ab_qemu_dump("33b-proximamente");
    swipe_down(); wait(500); swipe_down(); wait(500); ring_log("back from focus");
    while (ai_buddy::ring::index() < 12) { swipe_left(); }   /* Juegos */
    ring_log("juegos"); ab_qemu_dump("33c-ring-juegos");
    ab_qemu_tap(233, 215); wait(700); ring_log("open juegos");
    swipe_left(); ab_qemu_tap(233, 215); wait(700); ring_log("pong soon"); ab_qemu_dump("33d-pong-proximamente");
    swipe_down(); wait(400); swipe_down(); wait(500);
    while (ai_buddy::ring::index() > 8) { swipe_right(); }
    while (ai_buddy::ring::index() < 8) { swipe_left(); }   /* Agentes is stop 8 of 13 */
#else
    while (ai_buddy::ring::index() < 8) { swipe_left(); }   /* Escuchar is stop 4 since 0.5.0 -> Echo is 8 */
    ring_log("echo"); ab_qemu_dump("33-ring-echo");
    ab_qemu_tap(233, 215); wait(500); ring_log("tap echo"); ab_qemu_dump("33b-echo-proximamente");
    while (ai_buddy::ring::index() < ai_buddy::ring::count() - 1) { swipe_left(); }
#endif
    ring_log("agentes"); ab_qemu_dump("34-ring-agentes");
#if AB_V6_FLOW
    swipe_left(); ring_log("after agentes still desktop?");
    while (ai_buddy::ring::index() > 8) { swipe_right(); }
#else
    swipe_left(); ring_log("end stop main");
#endif
    ab_qemu_tap(233, 215); wait(900); ring_log("open agentes"); ab_qemu_dump("35-agentes-00");
    for (int i = 1; i < ai_buddy::ring::count(); i++) {
        swipe_left(); char n[32]; snprintf(n, sizeof(n), "35-agentes-%02d", i); ab_qemu_dump(n);
    }
    ring_log("last agent");
    swipe_left(); ring_log("end stop agents");
#if AB_AGENT_OFFICE
    ab_qemu_tap(233, 215); wait(900); ring_log("office"); ab_qemu_dump("36-agente-oficina");
    swipe_left(); wait(500); ring_log("office encargos"); ab_qemu_dump("36b-oficina-encargos");
    swipe_down(); ring_log("back to agentes");
#else
    ab_qemu_tap(233, 215); wait(900); ring_log("card"); ab_qemu_dump("36-agente-tarjeta");
    ab_qemu_tap(233, 233); wait(600); ring_log("card closed");
#endif
    swipe_down(); ring_log("back to main"); ab_qemu_dump("37-ring-vuelta");
    ring_reset(); swipe_left(); ab_qemu_tap(233, 215); wait(1500);
    log_state("ring reloj"); ab_qemu_dump("38-ring-reloj-abre-carrusel");
    swipe_up(); ring_log("after reloj"); ring_reset();
    /* Música (0.4.2): stop 3, open, play, next by swipe, close keeps playing, pause */
    while (ai_buddy::ring::index() < 3) { swipe_left(); }
    ring_log("musica"); ab_qemu_dump("39-ring-musica");
    ab_qemu_tap(233, 215); wait(900); ESP_LOGW("QEMU", "AB_MUSIC open visible=%d", ai_buddy::music::visible()); ab_qemu_dump("39a-musica-abierta");
    ab_qemu_tap(233, 240); wait(2600); ESP_LOGW("QEMU", "AB_MUSIC play playing=%d tune=%d pos=%d", ab_music_playing(), ab_music_current(), ab_music_pos_ms()); ab_qemu_dump("39b-musica-reproduce");
    swipe_left(); wait(1200); ESP_LOGW("QEMU", "AB_MUSIC next tune=%d", ab_music_current()); ab_qemu_dump("39c-musica-siguiente");
    swipe_down(); wait(800); ESP_LOGW("QEMU", "AB_MUSIC closed visible=%d playing=%d", ai_buddy::music::visible(), ab_music_playing()); ring_log("after musica"); ab_qemu_dump("39d-musica-cerrada-anillo");
    ab_music_toggle(); wait(400); ESP_LOGW("QEMU", "AB_MUSIC paused playing=%d", ab_music_playing());
    ring_reset();
}
static void voice_log(const char *what)
{
    ab_qemu_lock(-1);
    ESP_LOGW("QEMU", "AB_VOICE %s active=%d xz=%d locked=%d screen=%d ring_visible=%d level=%d", what, ai_buddy::voice::active(), (int)ab_xz_state(),
             ai_buddy::lock::locked(), ai_buddy::lock::screen(), ai_buddy::ring::visible(), ai_buddy::ring::level());
    ab_qemu_unlock();
}
static void xz_state(ab_xz_state_t st) { ab_xz_sim_state(st); wait(700); }
static void xz_text(ab_xz_ev_kind_t k, const char *t) { ab_xz_sim_text(k, t); wait(300); }
/* 0.4.2-voice: xiaozhi from the Agentes ring and from the Cara; the scenario plays the server (QEMU has no network/audio) */
static void voice_phase()
{
    ring_reset();
#if AB_V6_FLOW
    while (ai_buddy::ring::index() < 8) { swipe_left(); }   /* Agentes, not the last main stop */
#else
    while (ai_buddy::ring::index() < ai_buddy::ring::count() - 1) { swipe_left(); }
#endif
    ab_qemu_tap(233, 215); wait(900); ring_log("agentes for voice");             /* sub-ring, xiaozhi first */
#if AB_AGENT_OFFICE
    ab_qemu_tap(233, 215); wait(900); ring_log("xiaozhi office");                /* tap opens office, not voice */
#endif
    ab_qemu_tap(233, 215); wait(900); voice_log("open xiaozhi"); ab_qemu_dump("40-voz-conectando");
    xz_state(AB_XZ_LISTENING); voice_log("listening"); ab_qemu_dump("41-voz-escuchando");
    xz_text(AB_XZ_EV_USER_TEXT, "\xC2\xBFQu\xC3\xA9 tiempo hace en Lima?");
    xz_state(AB_XZ_THINKING); ab_qemu_dump("42-voz-pensando");
    ab_xz_sim_text(AB_XZ_EV_EMOTION, "laughing"); wait(100);
    xz_state(AB_XZ_SPEAKING);
    xz_text(AB_XZ_EV_BOT_TEXT, "Nublado y 19 grados, como casi siempre en Lima.");
    wait(600); voice_log("speaking"); ab_qemu_dump("43-voz-hablando");
    ab_qemu_tap(233, 233); wait(700); voice_log("tap interrupts"); ab_qemu_dump("44-voz-interrumpe-escucha");
    swipe_down(); wait(1500); voice_log("swipe down hangs up"); ab_qemu_dump("45-voz-colgar-vuelve-anillo");
    pwr(); wait(1500);
    ab_qemu_tap(233, 233, 900); wait(900); voice_log("long press cara"); ab_qemu_dump("46-voz-desde-cara");
    xz_state(AB_XZ_LISTENING);
    xz_state(AB_XZ_OFF); wait(1800); voice_log("session ended"); ab_qemu_dump("47-voz-fin-sigue-en-cara");
    swipe_up(); ring_reset(); voice_log("back home");
}
static void log_state(const char *what)
{
    ESP_LOGW("QEMU", "AB_STATE %s locked=%d screen=%d default=%d seconds=%d aod=%d", what,
             ai_buddy::lock::locked(), ai_buddy::lock::screen(), ai_buddy::sys::lock_default(), ai_buddy::sys::clock_seconds(), ai_buddy::sys::lock_aod());
}

/* faces v4: every expression of the sheet, eyes (A, 16) then "Tu mascota" (B, 12), each frame ~0.7 s after the change */
static void face_gallery()
{
    static const struct { ab_mood_t m; const char *n; } __attribute__((unused)) kA[] = {
        {AB_MOOD_SOFT, "reposo"}, {AB_MOOD_BLINK, "parpadeo"}, {AB_MOOD_HAPPY, "feliz"}, {AB_MOOD_JOY, "risa"},
        {AB_MOOD_LISTENING, "escuchando"}, {AB_MOOD_THINKING, "pensando"}, {AB_MOOD_SPEAKING, "hablando"}, {AB_MOOD_TIRED, "sueno"},
        {AB_MOOD_SURPRISED, "sorpresa"}, {AB_MOOD_SAD, "triste"}, {AB_MOOD_WINK, "guino"}, {AB_MOOD_HEART, "amor"},
        {AB_MOOD_ANGRY, "decidido"}, {AB_MOOD_CONFUSED, "confundido"}, {AB_MOOD_FOCUSED, "concentrado"}, {AB_MOOD_CELEBRATE, "celebrando"},
    };
    static const struct { ab_mood_t m; const char *n; } __attribute__((unused)) kB[] = {
        {AB_MOOD_SOFT, "reposo"}, {AB_MOOD_BLINK, "parpadeo"}, {AB_MOOD_HAPPY, "feliz"}, {AB_MOOD_LISTENING, "escuchando"},
        {AB_MOOD_THINKING, "pensando"}, {AB_MOOD_SPEAKING, "hablando"}, {AB_MOOD_TIRED, "sueno"}, {AB_MOOD_SURPRISED, "sorpresa"},
        {AB_MOOD_SAD, "triste"}, {AB_MOOD_WINK, "guino"}, {AB_MOOD_HEART, "amor"}, {AB_MOOD_ANGRY, "enojado"},
    };
    char n[40];
    ab_qemu_lock(-1); ab_lockface_hold_level(55); ab_qemu_unlock();   /* a mid-level voice so the Escuchando ring is alive */
#if AB_FACE_GALLERY < 2
    for (int i = 0; i < (int)(sizeof(kA) / sizeof(kA[0])); i++) {
        mood(kA[i].m); wait(700); snprintf(n, sizeof n, "g-a%02d-%s", i, kA[i].n); ab_qemu_dump(n);
    }
#endif
    /* round 5: 12 frozen animation frames (exact clocks): the 260 ms blink (95 close / 33 shut / 131 open) x7, then Pensando's three dots x5
     * (morph at 70 and 200 ms, then the hop wave at three phases). debug_at(t_ms, mood_ms, level<0 = -ms since the blink started) */
    {
        struct F { ab_mood_t m; uint32_t t, mt; int lvl; const char *n; };
        static const F kM[] = {
            {AB_MOOD_SOFT, 1000, 2000, 0,    "blink-000ms"}, {AB_MOOD_SOFT, 1000, 2000, -48,  "blink-048ms"},
            {AB_MOOD_SOFT, 1000, 2000, -95,  "blink-095ms"}, {AB_MOOD_SOFT, 1000, 2000, -111, "blink-111ms"},
            {AB_MOOD_SOFT, 1000, 2000, -128, "blink-128ms"}, {AB_MOOD_SOFT, 1000, 2000, -195, "blink-195ms"}, {AB_MOOD_SOFT, 1000, 2000, -250, "blink-250ms"},
            {AB_MOOD_THINKING, 0, 70, 0, "dots-morph070ms"}, {AB_MOOD_THINKING, 0, 200, 0, "dots-morph200ms"},
            {AB_MOOD_THINKING, 300, 2000, 0, "dots-t0300ms"}, {AB_MOOD_THINKING, 500, 2000, 0, "dots-t0500ms"}, {AB_MOOD_THINKING, 700, 2000, 0, "dots-t0700ms"},
        };
        style_set(AB_STYLE_GROK, -1); wait(300);   /* the 260 ms blink and the three dots belong to the Grok Bot style */
        mood(AB_MOOD_SOFT); wait(300);
        for (int i = 0; i < (int)(sizeof(kM) / sizeof(kM[0])); i++) {
            mood(kM[i].m); wait(150);
            ab_qemu_lock(-1); ab_lockface_debug_at(kM[i].t, kM[i].mt, kM[i].lvl); ab_qemu_unlock();
            wait(500); snprintf(n, sizeof n, "g-m%02d-%s", i, kM[i].n); ab_qemu_dump(n);
        }
        mood(AB_MOOD_SOFT); wait(300);   /* the face is still frozen: switching the style back re-creates it and releases the clocks */
        style_set(AB_STYLE_V4, -1); wait(600);
    }
#if AB_FACE_GALLERY < 2
    ab_qemu_lock(-1); ab_lockface_hold_level(55); ab_lockface_set_kind(AB_FACE_PET); ab_qemu_unlock(); wait(400);
    ESP_LOGW("QEMU", "AB_FACE kind=%d", (int)ab_lockface_kind());
    for (int i = 0; i < (int)(sizeof(kB) / sizeof(kB[0])); i++) {
        mood(kB[i].m); wait(700); snprintf(n, sizeof n, "g-b%02d-%s", i, kB[i].n); ab_qemu_dump(n);
    }
#endif
    ab_qemu_lock(-1); ab_lockface_set_kind(AB_FACE_EYES); ab_qemu_unlock();
    mood(AB_MOOD_SOFT); wait(600);
    ESP_LOGW("QEMU", "AB_FACE gallery done kind=%d", (int)ab_lockface_kind());
}

/* Caras: one frame per style and mood, one per agent skin, then the selector itself (ring stop Caras, every stop, choosing, persistence) */
static void style_gallery()
{
    char n[56];
#if AB_FACE_GALLERY >= 3   /* only the last agent skin (Meta Muse): every expression, then its card in the style selector */
    {
        static const struct { ab_mood_t m; const char *n; } kP[] = { {AB_MOOD_SOFT, "reposo"}, {AB_MOOD_BLINK, "parpadeo"}, {AB_MOOD_HAPPY, "feliz"},
            {AB_MOOD_LISTENING, "escuchando"}, {AB_MOOD_THINKING, "pensando"}, {AB_MOOD_TIRED, "sueno"}, {AB_MOOD_SURPRISED, "sorpresa"},
            {AB_MOOD_WINK, "guino"}, {AB_MOOD_HEART, "amor"}, {AB_MOOD_ANGRY, "enojado"} };
        const int idx = ab_pets_count() - 2;
        style_set(AB_STYLE_SKIN, idx); wait(500);
        ab_qemu_lock(-1); ab_lockface_hold_level(55); ab_qemu_unlock();
        for (int j = 0; j < (int)(sizeof(kP) / sizeof(kP[0])); j++) { mood(kP[j].m); wait(900); snprintf(n, sizeof n, "g-mm%02d-%s", j, kP[j].n); ab_qemu_dump(n); }
        mood(AB_MOOD_SOFT);
        ab_qemu_lock(-1); ai_buddy::lock::unlock(); ab_qemu_unlock(); wait(1200);
        ring_reset();
        ab_qemu_lock(-1); for (int i = 0; i < 4; i++) { ai_buddy::ring::step(1); } ab_qemu_unlock(); wait(500);
        ab_qemu_tap(233, 215); wait(900);
        while (ai_buddy::ring::index() < ai_buddy::ring::count() - 1) { swipe_left(); }
        ring_log("meta muse"); ab_qemu_dump("g-mm-selector");
        return;
    }
#endif
    static const struct { int st; const char *n; } kS[] = { {AB_STYLE_V4, "v4"}, {AB_STYLE_GROK, "grok"}, {AB_STYLE_MINE, "mascota"} };
    static const struct { ab_mood_t m; const char *n; } kMo[] = { {AB_MOOD_SOFT, "reposo"}, {AB_MOOD_LISTENING, "escuchando"}, {AB_MOOD_THINKING, "pensando"},
                                                                 {AB_MOOD_FOCUSED, "concentrado"}, {AB_MOOD_HAPPY, "feliz"} };
    for (int i = 0; i < 3; i++) {
        style_set(kS[i].st, -1); wait(500);
        for (int j = 0; j < 5; j++) { mood(kMo[j].m); wait(900); snprintf(n, sizeof n, "g-s%d-%s-%s", i, kS[i].n, kMo[j].n); ab_qemu_dump(n); }
    }
    mood(AB_MOOD_SOFT);
    for (int i = 0; i < ab_pets_count() - 1; i++) {
        style_set(AB_STYLE_SKIN, i); wait(500); mood(AB_MOOD_SOFT); wait(800);
        snprintf(n, sizeof n, "g-k%02d-%s", i, ab_pet(i)->id); ab_qemu_dump(n);
    }
    style_set(AB_STYLE_V4, -1); wait(400);
    ab_qemu_lock(-1); ai_buddy::lock::unlock(); ab_qemu_unlock(); wait(1200);
    ring_reset();
    ab_qemu_lock(-1); for (int i = 0; i < 5; i++) { ai_buddy::ring::step(1); } ab_qemu_unlock(); wait(600);
    ring_log("caras"); ab_qemu_dump("g-r-00-anillo-caras");
    ab_qemu_tap(233, 215); wait(900); ring_log("open caras"); ab_qemu_dump("g-r-01-v4");
    const int total = ai_buddy::ring::count();
    for (int i = 1; i < total; i++) {
        swipe_left(); snprintf(n, sizeof n, "g-r-%02d-estilo%02d", i + 1, i); ab_qemu_dump(n);
    }
    ring_log("last style");
    swipe_right(); swipe_right();   /* back to Grok Bot... */
    while (ai_buddy::ring::index() > 1) { swipe_right(); }
    ring_log("grok"); ab_qemu_tap(233, 215); wait(900); ab_qemu_dump("g-r-30-elegido-grok");
    ESP_LOGW("QEMU", "AB_STYLE chosen=%d lockface=%d", ai_buddy::sys::face_style(), (int)ab_lockface_style());
    swipe_down(); ring_reset(); wait(400);
    pwr(); wait(2200); ab_qemu_dump("g-r-31-bloqueo-con-grok");
    swipe_up(); wait(800);
    ring_reset(); ab_qemu_lock(-1); for (int i = 0; i < 5; i++) { ai_buddy::ring::step(1); } ab_qemu_unlock(); wait(400);
    ab_qemu_tap(233, 215); wait(900);
    while (ai_buddy::ring::index() < total - 1) { swipe_left(); }   /* the last skin: Meta Muse */
    ring_log("metamuse"); ab_qemu_tap(233, 215); wait(900); ab_qemu_dump("g-r-32-elegido-metamuse");
    ESP_LOGW("QEMU", "AB_STYLE chosen=%d lockface=%d", ai_buddy::sys::face_style(), (int)ab_lockface_style());
    swipe_down(); ring_reset(); wait(400);
    pwr(); wait(2200); ab_qemu_dump("g-r-33-bloqueo-con-metamuse");
    ai_buddy::sys::set_face_style(0); style_set(AB_STYLE_V4, -1); wait(600);   /* restore the default */
}

static void phase2();
static void phase1()
{
    int x, y;
    wait(8000);
    log_state("boot");
    ab_qemu_dump("01-boot-lock-cara");
    face_gallery();
#if defined(AB_FACE_GALLERY)
    style_gallery();
    ESP_LOGW("QEMU", "scenario done; idling (watching for panics)");
    return;
#endif
    wait(1800); ab_qemu_dump("02-cara-idle");
    mood(AB_MOOD_JOY);       wait(700); ab_qemu_dump("04-mood-joy");
    mood(AB_MOOD_SURPRISED); wait(700); ab_qemu_dump("05-mood-sorpresa");
    mood(AB_MOOD_TIRED);     wait(1200); ab_qemu_dump("06-mood-sueno");
    mood(AB_MOOD_LISTENING); wait(900); ab_qemu_dump("06a-escuchando");
    mood(AB_MOOD_SOFT);      wait(1500);
    play(AB_ANIM_LAUGH); wait(500); ab_qemu_dump("06b-anim-risa"); wait(2000);
    play(AB_ANIM_WINK);  wait(240); ab_qemu_dump("06c-anim-guino"); wait(2000);   /* ring: real wink, right eye closed 0.12..0.42 s */
    look(36, -12);  wait(900); ab_qemu_dump("07-mirada-derecha");
    look(-36, -12); wait(900); ab_qemu_dump("08-mirada-izquierda");
    look(0, 14);    wait(900); ab_qemu_dump("08b-mirada-abajo");
    look(0, 0);     wait(1200);
    for (int i = 0; i < 3; i++) { wait(780); char n[24]; snprintf(n, sizeof(n), "09-idle-fase%d", i); ab_qemu_dump(n); }

    swipe_left();  ab_qemu_dump("10-swipe-izq-analogico-sin-hora");
    struct timeval tv = { .tv_sec = 1796214521, .tv_usec = 0 };   /* 2026-12-02 07:28:41 Lima */
    settimeofday(&tv, nullptr); wait(1500); ab_qemu_dump("11-analogico-hora");
    swipe_left();  wait(500); ab_qemu_dump("12-digital");
    ai_buddy::sys::set_time_synced_for_test(); ai_buddy::sys::set_weather_for_test(2 /* PARTLY */, 19); wait(2200); ab_qemu_dump("12w-digital-clima-sobre-fecha");
    swipe_left();  wait(500); ab_qemu_dump("12b-uso-acumulado");
    swipe_left();  wait(1200); ab_qemu_dump("13-vuelta-a-cara");
    swipe_right(); wait(500); ab_qemu_dump("14-swipe-der-uso");
    log_state("before unlock");
    swipe_up();    ab_qemu_dump("15-home-tras-swipe-arriba-sin-reloj");
    pwr(); wait(1500); ab_qemu_dump("15b-pwr-corto-bloqueo");
    ab_qemu_tap(233, 233); wait(250); ab_qemu_dump("15c-tap-cara-sonrie");
    wait(1500); log_state("after tap"); ab_qemu_dump("15d-tap-desbloquea-home");
    ring_phase();
    voice_phase();

    if (ab_qemu_find_label("Ajustes", &x, &y)) { ab_qemu_tap(x, y - 70); } else { ESP_LOGE("QEMU", "AB_ICON Ajustes not found"); }
    wait(2500); ab_qemu_dump("16-ajustes-menu");
    if (ab_qemu_find_label("Giroscopio", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Giroscopio not found"); }
#if AB_V6_FLOW
    wait(900); ab_qemu_dump("16b-ajustes-giroscopio");
    if (ab_qemu_find_label("Activado", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Activado not found"); }
#endif
    wait(800); ESP_LOGW("QEMU", "AB_GYRO %d", ai_buddy::sys::gyro_enabled()); ab_qemu_dump("16b-ajustes-giroscopio-off");
#if AB_V6_FLOW
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }
    wait(800);
#endif
    ab_qemu_scroll_to_label("Color"); wait(300); ab_qemu_dump("16b2-ajustes-menu-abajo");
    if (ab_qemu_find_label("Color", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Color not found"); }
    wait(2000); ab_qemu_dump("16c-ajustes-color-lima");
    if (ab_qemu_find_label("Lavanda", &x, &y)) { ab_qemu_tap(x, y - 40); }
    wait(1500); ab_qemu_dump("16d-ajustes-color-lavanda"); ESP_LOGW("QEMU", "AB_ACCENT %d", ai_buddy::sys::accent_index());
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }   /* back to the menu */
    wait(1500);
    ab_qemu_dump("16e-ajustes-menu-lavanda");
    ab_qemu_scroll_to_label("Acerca de"); wait(300);
    if (ab_qemu_find_label("Acerca de", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Acerca de not found"); }
    wait(1500); ab_qemu_dump("16f-acerca-de-creditos");
    ab_qemu_swipe(233, 390, 233, 140, 400); wait(900); ab_qemu_dump("16g-acerca-de-abajo");
    ab_qemu_swipe(233, 140, 233, 390, 400); wait(900);   /* back to the top: the back button scrolls with the page */
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }
    wait(1500);
    ab_qemu_scroll_to_label("Idioma"); wait(300);
    if (ab_qemu_find_label("Idioma", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Idioma not found"); }
    wait(1500); ab_qemu_dump("16h-idioma-es"); ESP_LOGW("QEMU", "AB_LANG %d", ai_buddy::language());
    if (ab_qemu_find_label("English", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW English not found"); }
    wait(1500); ESP_LOGW("QEMU", "AB_LANG %d code=%s", ai_buddy::language(), ai_buddy::language_code()); ab_qemu_dump("16i-idioma-en");
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }
    wait(1500); ab_qemu_dump("16j-ajustes-menu-en");
    ab_qemu_scroll_to_label("About"); wait(300);
    if (ab_qemu_find_label("About", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW About not found"); }
    wait(1500); ab_qemu_dump("16k-about-en");
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }
    wait(1500);
    ab_qemu_scroll_to_label("Language"); wait(300);
    if (ab_qemu_find_label("Language", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Language(en) not found"); }
    wait(1500);
    if (ab_qemu_find_label("Espa\xC3\xB1ol", &x, &y)) { ab_qemu_tap(x, y); } else { ESP_LOGE("QEMU", "AB_ROW Espanol not found"); }
    wait(1500); ESP_LOGW("QEMU", "AB_LANG %d (back to es)", ai_buddy::language()); ab_qemu_dump("16l-idioma-vuelve-es");
    if (ab_qemu_find_label(LV_SYMBOL_LEFT, &x, &y)) { ab_qemu_tap(x, y); } else { ab_qemu_swipe(4, 233, 250, 233, 300); }
    wait(1500);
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
        esp_err_t oe = nvs_open_from_partition("nvs_ext", "ai_buddy", NVS_READONLY, &h);
        ESP_LOGW("QEMU", "AB_NVS_OPEN %s", esp_err_to_name(oe));
        if (oe == ESP_OK) {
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
    ab_qemu_lock(-1); ai_buddy::lock::unlock(); ab_qemu_unlock(); wait(800);
#if AB_V6_FLOW
    ab_qemu_lock(-1); ai_buddy::ring::reset(); for (int i = 0; i < 8; i++) { ai_buddy::ring::step(1); } ab_qemu_unlock();
#else
    ab_qemu_lock(-1); ai_buddy::ring::reset(); for (int i = 0; i < 11; i++) { ai_buddy::ring::step(1); } ab_qemu_unlock();
#endif
    wait(1200); ring_log("lavanda"); ab_qemu_dump("20b-ring-agentes-lavanda");   /* accent tints the dots, never the pets */
    ab_qemu_lock(-1); ai_buddy::ring::reset(); ab_qemu_unlock();
    pwr(); wait(800);   /* back under the lock, as phase 2 expects */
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
    /* English tour (0.4.2): ring names, hint, usage page, then back to Spanish */
    ai_buddy::set_language(ai_buddy::LANG_EN); ab_qemu_lock(-1); ai_buddy::lock::refresh_language(); ab_qemu_unlock();
    ab_qemu_lock(-1); ai_buddy::lock::unlock(); ab_qemu_unlock(); wait(1500); ring_reset();
    ab_qemu_dump("51-en-ring-settings");
    swipe_left(); swipe_left(); swipe_left(); wait(600); ab_qemu_dump("52-en-ring-music");
    ab_qemu_tap(233, 215); wait(900); ab_qemu_dump("53-en-music");
    swipe_down(); wait(800); ring_reset();
    pwr(); wait(1500);
    swipe_left(); swipe_left(); swipe_left(); wait(500); ab_qemu_dump("50-en-uso");
    ai_buddy::set_language(ai_buddy::LANG_ES); ab_qemu_lock(-1); ai_buddy::lock::refresh_language(); ab_qemu_unlock();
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
