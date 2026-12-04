# 0.4.0-lock3: lock screen layer, Ajustes v3, eye fix (2026-12-03, America/Lima)

Design source: flow sheet v3 (private design repo, commit 7c0be20, `design/SCREENS.md`, `docs/DECISIONS.md`). Only our own code is here; the
private face art stays in a local overlay and plugs in through `ab_face_backend.h` (public builds use the built-in eye canvas).

## Left eye bug (reported on the device with lock2.1 + face)
Findings, in order:
1. **Not partial invalidation, x offset or the round mask in emulation.** The QEMU harness now renders like the device (`main/qemu/ab_qemu.cpp`:
   PARTIAL mode, 466x50 double strips, the BSP's even/odd rounder, a separate panel buffer that only receives flushed strips). Every dump
   compares the panel with a forced full repaint: `stale_px=0` on all face frames, no unaligned flush.
2. **The face itself made the eyes unequal.** The lock2.1 face scaled each eye by +-4 % with the gaze ("depth cue") and rounded each eye's x/size
   separately, while the idle loop drifts the gaze up to 15 px. Measured at 1:1 on the lock2.1 QEMU idle frame: left eye 8,114 lit px vs right
   7,948 and 1 px taller, mirror axis at x=227 instead of 232.5. On the device this reads as a "wrong" left eye most of the time.
   **Fix:** one geometry for both eyes, the left is the exact mirror of the right, sizes, gap, gaze and y are even (2-px panel grid).
3. **Device-only race, fixed defensively (not provable in QEMU):** the launcher ran 2 LVGL SW draw units on the two real cores; the eyes are
   radius-circle rects drawn by separate tasks through the shared SW mask/circle cache, and the full-screen `clip_corner` mask on the face
   root added a 466-px radius layer on every strip. 2 draw units already garbled RLE fonts in lock2 (`CHANGELOG.md`). Now
   `CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT=1` and no `clip_corner` on the face root (the panel is round anyway).
Unverified on hardware: which of 2/3 Ignacio actually saw. Check on the device: both eyes identical in every mood.

## Lock screen (`ab_lockscreen.cpp`)
- A layer on `lv_layer_sys()` above Brookesia (status bar and navigation bar included). Shown at boot; the Reloj app tile is gone.
- **Unlock: swipe up or tap** (both, as the v3 decision recommends). Tap on Cara plays a short smile, then unlocks after 650 ms.
- **Swipe left/right** cycles Cara (default), Reloj analógico, Reloj digital, Uso acumulado; page dots at the bottom.
- **Uso acumulado**: Claude, Codex, Grok, Antigravity, Cue · Manus, xiaozhi with brand-colour mark (ring = subscription service) and bar,
  % of the month. **Sample data** ("datos de ejemplo"); no live source yet. Pets are not drawn yet (simple marks instead).
- **PWR short press -> lock** from anywhere: GPIO3 (conditioned PWR/SYS_OUT, #45) as a plain input, polled every 15 ms, 25 ms debounce,
  polarity learned at boot (first level stable for 500 ms), short < 1.5 s, re-arm 300 ms, self-heals a mis-learned idle level after 8 s.
  Host test: `cc -I firmware/launcher/components/ai_buddy_apps tests/pwr_det_test.c firmware/launcher/components/ai_buddy_apps/ab_pwr_sense.c && ./a.out`.
  Logs `ab_pwr: GPIO3 stable=.. idle=..` on every level change so the press can be confirmed on the serial console.
  **Not verified on the device** (QEMU has no PMU; the PMU owns the long-hold power-off). Fallbacks: the lock shows at every boot, and the
  launcher locks itself after 2 min without touch.
- **BOOT**: hold >= 0.8 s = Home from anywhere (also unlocks), v3. Short press = Home as in lock2.1, ignored while locked. BOOT is ignored until it
  has been seen released once after boot (held at boot / QEMU reads it low).

## Ajustes (as installed lock2.1, plus v3 rows)
Wi-Fi, Pantalla (Brillo), **Pantalla de bloqueo** (was Reloj), Sonido (Volumen), **Giroscopio** switch, Acerca de. Accent **Lima #2EE6A6**.
Pantalla de bloqueo: default screen Cara / Analógico / Digital / Uso, Segundos, Siempre activa (dim, no colour, no seconds; on Cara the
sleepy face). `nvs_ext` keys (launcher only): `lk_def` (0..3, default 0), `clk_sec`, `lk_aod`, `gyro` (default 1). `clk_style` is no longer read.
Giroscopio is stored only: no launcher feature reads the IMU yet.

Not in lock3 (v3 items for later): Color submenu, Emparejar Mac, onboarding, selector ring, Home agent face, pets, Echo.

## QEMU
`OVERLAY=<private overlay> scripts/wtq3.sh <worktree> <label> <seconds>` (in-tree harness, `-DAB_QEMU=1`; release builds never compile `main/qemu/`).
Scenario `main/qemu/ab_scenario.cpp`: boot lock, moods/anims/looks, blink phases, 4-screen carousel, swipe-up unlock, PWR lock, tap unlock,
Ajustes (Giroscopio off, Pantalla de bloqueo digital + segundos + siempre activa), PWR, `esp_restart()`, persisted default after reboot.

## Result (2026-12-03)
QEMU (partial-render harness, one SW draw unit): 38 frames, scenario done, 0 `E (`, no panic, 0 stale pixels at every check; both eyes are a pixel-exact mirror in every mood and animation. Persistence was checked by decoding the committed `nvs_ext` entries from the emulated flash (QEMU's flash does not survive a reset, and an in-process re-read did not return the values, so a real reboot check on the device is still open). Flashed to factory 0x410000 only (verify-flash digest matched); boot reached the lock screen with Wi-Fi up and 0 `E (`.
