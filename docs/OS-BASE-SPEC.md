# AI buddy OS base: research and spec (draft 1)

Status: 2026-12-02, draft 2 (branch `spike/brookesia-0.8`). Decisions D1 to D6 taken by Ignacio (t969s4245, t969u, t973u). Nothing in this document is flashed.
Hardware: Waveshare ESP32-S3-Touch-AMOLED-1.75C (ESP32-S3, 32 MB flash, 8 MB octal PSRAM, CO5300 466x466 round AMOLED,
CST9217 touch, AXP2101 PMU, BOOT = GPIO0, PWR = AXP2101 power key).
Software today: launcher `0.3.0-base2` (ESP-IDF 5.5.5, LVGL 9.5, esp-brookesia 0.6.0-beta2 phone UI) in `factory`;
stock-patched xiaozhi 2.5.2 (ESP-IDF 6.1.1) in `ota_0`. Partition table Q, see README.

Conventions: **[measured]** = seen on the device or in a build in this repo. **[source]** = read in upstream docs/code (link given).
**[estimate]** = my reasoning, not measured; must be validated before it is relied on.

---

## 0. Decisions

Taken by Ignacio on 2026-12-02 (t969s4245, t969u, t973u):

| # | Decision | Status |
|---|---|---|
| D1 | Base | **Try esp-brookesia 0.8 (System Core + System Super) now.** Spike results in section 14. |
| D2 | xiaozhi | **xiaozhi becomes an app inside the launcher**, through `brookesia_agent_xiaozhi` 0.8.x. The ab2 OTA-slot patch is dropped. ab1 stays only as a recovery image. |
| D3 | Agent face | **FluxGarage RoboEyes style, rendered in white** (https://github.com/FluxGarage/RoboEyes). License note in 3.5. |
| D4 | BOOT short press from LOCK or LAUNCHER | **Opens the assistant and starts listening.** |
| D5 | PIN | Later, not in v1. |
| D6 | Device to bridge | **Direct WSS tunnel to the bridge.** |
| D7 | Maritime | Account exists and is configured on the box (section 10). Ignacio handles billing. |
| D8 | App Store v1 | Bridge apps first (proposal, not yet confirmed). |
| t973u | Entorno IA | Primaries: **his Mac, Maritime (Linux + Android remote), the Grok Bot box.** Cua only as an optional "caja aislada" on the Mac, off by default. |

## 1. Requirements (t965u, t966u, t967u)

1. Every app, including the xiaozhi assistant, returns to the launcher with a bottom-up swipe (Android home gesture).
2. Lock screen: minimalist clock with an agent face.
3. PWR single press goes to the lock screen.
4. BOOT is the action button: it triggers the active app's action; for the assistant that is "listen".
5. The launcher is not the always-open screen; it is reached from the lock screen.
6. Settings gets an "Entorno IA" section (Mac, the Grok Bot box, Maritime primary, Cua as alternative or complement).
7. An App Store for the AI buddy, possibly built together with Grok Bot.
8. Questions: Granola/Beeper on the device, ultralight browser, how far optimisation can go.

---

## 2. Research: OSS bases (part A)

Evidence was read on 2026-12-02 from the GitHub API, upstream READMEs and docs. "Our board" = 1.75C round 466x466, CO5300, CST9217, AXP2101.

### 2.1 Comparison

| Base | License | Activity | Our display / touch / PMU | Lock screen | Gestures | App lifecycle | Footprint |
|---|---|---|---|---|---|---|---|
| **esp-brookesia 0.6.0-beta2** (ours today) | Apache-2.0 | `release/v0.6` is "End of maintenance" [source: README table] | Works, we run it [measured]. Round stylesheet is ours. | None | Edge gestures with indicator bar (left, right, bottom edge) and recents [source: docs/system_ui_phone.md in our tree] | Phone `App` class, recents screen | Launcher image 0x2fa790 B (3.1 MB), 24% of the 4 MB slot free [measured, COUNCIL-B2]. Main stack HWM: 7.9 KB free of 12 KB [measured] |
| **esp-brookesia 0.7 (release/v0.7)** | Apache-2.0 | Stable, bug fixes only, ESP-IDF 5.5 to 6.0 | Components only (services, agent, HAL). No system/GUI shell in this branch. | n/a | n/a | n/a | n/a |
| **esp-brookesia 0.8 (master)**: System Core + System Super | Apache-2.0 | Very active: pushed 2026-12-02, registry versions 0.8.x released through 2026-11-26 [source] | **The HAL registry has our exact board: `hal/brookesia_hal_boards/boards/waveshare/esp32_s3_touch_amoled_1_75c` with CO5300 SPI config and an AXP2101 power manager** [source]. System Super itself targets "handheld rectangular touch screens" and its README says it is verified on ESP32-P4X-EV (1024x600) and S31-Korvo1 (800x480). Round 466 is not verified. | No lock screen. It has Home Dashboard, App Launcher, Notifications, status bar, startup overlay | **Bottom swipe-up indicator that exits the foreground app (exact Android-style home), with hold threshold and rebound animation** [source: docs Overlay page] | Native apps (C++ `IApp`: `on_start`, `on_stop`, `on_action`, `on_timer`) plus runtime apps (Lua, JavaScript/QuickJS, WASM, ELF) in `.bpk` packages; Shell restores after an app stops [source] | Unknown for S3. Needs ESP-IDF >= 6.0, <= 6.2 [source: README table] |
| **Tactility OS 0.7.0** | GPL-3.0 for the firmware; Apache-2.0 for SDK, kernel, modules [source: LICENSE.md] | Very active, 937 stars, pushed 2026-12-02 | Drivers exist for `co5300`, `cst9220` (not `cst9217`), `axp2101` and a board `waveshare-s3-touch-amoled-206` (410x502 rectangular). No 1.75C device. [source: Drivers/, Devices/] | Not found in the device list or docs I read. It has standby settings. | Not Android-style; toolbar back button | `AppManifest` with `main(argc, argv)`, C ABI, apps run as ELF [source: ADR 0005] | Needs an SD card by design ("make it clearer that an SD card is required"). Our 1.75C board has no verified SD use here. |
| **WristFoundry 0.1.0-rc** (macroflux) | Apache-2.0 | Active, pushed 2026-11-26, 0 stars (young) | Waveshare AMOLED **2.06** (CO5300 + FT3168 + AXP2101), ESP-IDF 5.5.5, LVGL | Display dim/off lifecycle, no real lock | GPIO0 = Home/Apps, AXP2101 power-key events [source] | `wf_app_t` lifecycle callbacks, registered before `wf_app_manager_finish_registration()`; apps compiled in | Documents a power policy (docs/POWER.md) and a light-sleep wake on GPIO10 [source]. Best design reference for our power plan. |
| **withinaz/watch-esp32** | Apache-2.0 | Pushed 2026-11-05 | 2.06 board. Vendors Brookesia 0.5.0 with 4 patches | Not described | Launcher pages | Brookesia apps; includes an Assistant that implements the XiaoZhi protocol itself (OTA pairing, WebSocket, Opus 24 kHz) | Known bug: touch does not respond inside the Assistant and the app has no back button. This is exactly our failure mode. |
| **xISPx/ESP32-S3-Touch-AMOLED-2.06** | MIT | Pushed 2026-09-12 | 2.06 board; Arduino/PlatformIO | Watchface, no lock | Swipe up/left from watchface to launcher, swipe right back | `AppHost` slots (0 face, 1 menu, 2+ apps); XiaoZhi assistant as an in-process app with FACE and CHAT modes | Arduino, not our toolchain |
| **reynelfals/watchos** | not checked | n/a | 2.06 board, CO5300 + FT3168 | **Clock cover -> PIN -> launcher** (closest to the requested flow) | Tap | Apps are `/apps/*/app.json` + Lua 5.4 or WASM (wasm3) on LittleFS/SD; OTA install over a SoftAP | Reference for lock flow and script apps |
| **Neol00/OpenWatchFace** | GPL-3.0 | Pushed 2026-09-22 | 2.06 board among others | Watch face + deep sleep | BOOT = universal back/menu | Launcher grid on top layer | GPL, reference only |
| **RAK-OS** (Ethan-chen1234-zy) | not checked | n/a | Waveshare AMOLED **1.8** | None | BOOT hold returns to OS | **Same pattern as ours**: launcher in `ota_0`, one user app image in `ota_1` copied from SD, BOOT hold returns [source: docs/design.md] | Shows the OTA-slot app model works on this family of boards |
| **xiaozhi-esp32 2.6.0** | MIT | Very active (34k stars), v2.6.0 on 2026-11-13, newer than our 2.5.2 | Has board `waveshare/esp32-s3-touch-amoled-1.75` (we use it); registers CST9217 touch to LVGL via `lvgl_port_add_touch` | None | None (BOOT click toggles chat, BOOT double-click toggles AEC) | One app, no launcher; MCP tools; dual OTA slots in stock | Image 0x2d6670 B (2.9 MB) for 2.5.2 ab1 [measured] |
| **Espressif `brookesia_agent_xiaozhi` 0.8.2** | Apache-2.0 | On the registry | Board-agnostic | n/a | n/a | A XiaoZhi agent adapter component for Brookesia, so xiaozhi can live as a service/app inside a Brookesia system [source: README component list] | Unknown, needs measuring |

I did not find an open-source xiaozhi fork that is a launcher with a lock screen and home gesture. The search surfaced RAK-OS (OTA-slot launcher), xISPx and withinaz (XiaoZhi as an in-process app).

### 2.2 Recommendation: keep, do not switch yet

- **Keep Brookesia 0.6.0-beta2 for phases 1 to 3.** It already runs on our board with our round stylesheet, already has the bottom-edge gesture with the "iconito" indicator Ignacio described, and the launcher is flashed and stable. Switching now would restart the hardest part (round layout, board bring-up) to gain features we can build in a few hundred lines (lock screen, power key, action routing).
- **The 0.6 line is end-of-maintenance** and the 0.8 line has the right architecture for our end state: it already has our board in the HAL registry, an `on_action` hook in the app contract (maps to the BOOT action button), the exact home gesture, a package format with signature verification (`package_release_verify.cpp`), runtime apps (Lua, JS, WASM, ELF) and a built-in App Store app. But it requires ESP-IDF 6.0 to 6.2 (xiaozhi already builds on 6.1.1, the launcher on 5.5.5) and System Super is square-screen and unproven on a round S3 board. So: **do a time-boxed spike (2 to 3 days) after phase 3**: build `brookesia_system_super` 0.8.x for the 1.75C on IDF 6.1.1 in QEMU first, check round clipping, RAM and the gesture. Switch only if the spike passes.
- **Do not adopt Tactility.** GPL-3.0 firmware, SD-card-centric, no 1.75C device or CST9217 driver, no lock screen, and it replaces the whole stack including xiaozhi coexistence. It is the best reference for an app package format (section 9), not a base.
- **Use WristFoundry, watchos and xISPx as design references** (power policy, lock flow, app host), not as code bases (different board, Arduino in two cases).

---

## 3. Screens, states and input

### 3.1 States

```
                 PWR short / idle timeout (dim -> off)
   +---------+  <-----------------------------------  any state
   |  OFF    |  ---- PWR short / BOOT / touch / charger plug ---->  LOCK
   +---------+
                     LOCK
                    /  |  \
        swipe up   /   |   \  BOOT click ("listen") 
        or tap    v    |    v
              LAUNCHER |   APP: Asistente (default action target)
                  |    |
        tap icon  v    |
                 APP --+-- bottom-up swipe  -->  LAUNCHER
                 APP -- left-edge swipe / back arrow --> previous screen, or LAUNCHER at the root
                 any state -- PWR short -->  LOCK (display on).  LOCK + PWR short --> OFF
```

- **OFF**: AMOLED off (black pixels draw no power), CPU in light sleep when nothing is running, Wi-Fi in modem sleep.
- **LOCK**: always-on-display style clock with the agent face. Black background, low brightness, 1 Hz redraw, pixel shift every minute (AMOLED burn-in).
- **LAUNCHER**: today's Home. Not the boot screen any more. Boot goes to LOCK.
- **APP**: exactly one foreground app. Native app (in the launcher binary) or external app (separate firmware slot, today only xiaozhi).

### 3.2 Input map

| Input | Where | Effect |
|---|---|---|
| Swipe up starting in the bottom edge zone | APP | Home: stop/pause the app, go to LAUNCHER. Handled by a system overlay before the app sees the touch. |
| Swipe up (anywhere) or tap | LOCK | Go to LAUNCHER. |
| Swipe up in the bottom zone | LAUNCHER | No-op (prevents accidental locks). Optional later: go to LOCK. |
| Left-edge swipe or back arrow | APP, sub-screens | Back one level; at the app root, same as Home. |
| PWR short press | any | Go to LOCK with the display on. |
| PWR short press | LOCK | Display OFF. |
| PWR long press (about 1.5 s) | any | Power menu (reboot, power off). Hardware force-off at 4 s is already configured (`reg 0x27 = 0x10`, seen in the xiaozhi board code). |
| BOOT click | APP | `on_action(click)`: the app's primary action. Assistant: toggle listening (stock xiaozhi already does `ToggleChatState`). |
| BOOT click | LOCK, LAUNCHER | Open the default action app (Asistente) and start listening. |
| BOOT hold >= 3 s, then release | any | **Emergency return to launcher** (the ab1 behaviour). Kept as a safety net. Restart only after GPIO0 is high (strapping pin, COUNCIL-B1 #5). |
| BOOT double click | APP | Reserved (xiaozhi uses it for the AEC toggle). |

Bottom-edge zone on a round screen: start y >= 420 (about 46 px band), x within the chord of the circle at that height (at y = 440 the visible width is about 214 px, from the circle geometry, [estimate]); commit when dy <= -80 px and |dx| < 60 px, or when the existing Brookesia indicator reaches its threshold.

### 3.3 Why the assistant gets trapped today

The stock xiaozhi is a separate firmware in `ota_0` and does not know the launcher exists. With D2 the assistant moves inside the launcher, so the system overlay owns the home gesture for it like for any other app.

### 3.4 Lock screen: face design history

The first search (draft 1) found the Pana "esfera" watch face (`research/pana-companion/docs/img/pantalla-esfera.png`, MIT) and the 16 Pana states. Ignacio chose a different face (D3): **RoboEyes-style white eyes.** Pana sprites stay available for the launcher and for agent status.

### 3.5 Lock screen flow (t969u)

```
 always-on CLOCK (minimal B/W analog, never a black/off screen)
     | tap                         ^ 8 s without touch, or tap again
     v                             |
 FACE (white RoboEyes, quick agent activation: blink, look, moods from agent state)
     | BOOT short (D4) ------------------------------> Asistente app, listening
     | swipe up (from CLOCK or FACE) ----------------> LAUNCHER
 PWR short from anywhere -> CLOCK
```

- **Clock:** white hands and 12 ticks on black. Hours 9 px, minutes 6 px, optional seconds 2 px light grey. No full-screen buffer: `lv_line` objects only. Redraw once per minute (seconds off by default), pixel-shift by 1 to 2 px every minute against burn-in, brightness low. On AMOLED black pixels are off, so this costs little; "never black" means the clock is never switched off, not that the background is lit.
- **Face:** two white rounded rectangles 118x128 px, radius 30, gap 46, centered. **Default is happy-leaning (t983u):** idle = "soft smile" (a black ellipse from below cuts the bottom 26% of each eye). Playful set: happy, laugh (both eyes as ^ arcs with a 14 px bounce), wink (one ^ arc), heart eyes, surprised (round eyes), curious (one eye 0.86x, the other 1.14x, look up), joy hop (squash and stretch, 34 px hop), playful look-around. Secondary moods: neutral, tired (outer upper corner cut), angry (inner upper corner cut). Idle animations: random blink every 3 to 8 s, eye wander (gaze drifts +-30 px and returns), occasional look-around. Reference for the set: RoboEyes' own moods and animations (HAPPY, laugh, confused, curious, flicker), re-implemented clean-room. Rendered into one 300x180 RGB565 canvas in PSRAM (108 KB), only while the face is visible; freed on leave.
- **Agent mapping:** idle = soft smile with random blinks and eye wander; greeting/tap = laugh or joy hop; listening = eyes slightly wider; thinking = look up-left; done = happy; waiting for approval = look at the bottom with a small badge; error = tired; night = blink closed. Same states the bridge already exposes.
- **Settings > Reloj (t986u):** style **analógico | digital**, **segundos on | off** (off by default), plus face timeout, tap action (face / nothing), swipe destination (launcher), always-on on or off, brightness for always-on.
- **Digital style (t986u, layout on 466x466):** hours and minutes stacked on the left, Montserrat SemiBold about 150 px (cap height about 108 px), column centred at x=176, hours top y=82, minutes top y=232. Right column centred at x=336: weather icon about 80x70 px at y=168 (colour allowed as an accent with a role: sun amber #FFC43D, cloud #E1E7F0), date `MM·DD` 32 px SemiBold white at y=258, temperature 32 px grey at y=306, optional seconds 22 px dark grey at y=350. Weather and temperature come **only through the bridge** (no weather API on the device); if the bridge has no data, the icon and temperature are hidden. **AOD low-power variant:** no colour icon and no temperature, digits Montserrat Regular in light grey, date in grey; everything else black. Fonts: LVGL subset of digits plus `·°:` only, to keep flash small.
- **Portable to smartwatches:** every size is derived from the screen diameter (the 466 px numbers scale linearly), no board API inside the face module, LVGL 9 only. The same `ab_lockface.c` builds for a 410x502 watch by passing the short side as the diameter.
- **Prototype:** `firmware/lockface/ab_lockface.{h,c}` (LVGL 9 canvas, not yet wired into the build; it implements analog clock + default/happy/tired/angry, the playful set and the digital face exist in the renders only so far) and `docs/renders/lockface/*.png` rendered by `docs/renders/lockface/render_lockface.py` with the same geometry (stills 01 to 19, `anim-*.gif` and `anim-*-strip.png`).
- **License:** RoboEyes is **GPL-3.0** (`LICENSE.txt` in the upstream repo). Copying its code would make the whole firmware GPL-3.0. Our prototype is a **clean-room re-implementation of the look** (written from the README's description of shapes and moods; no RoboEyes source was read or copied). Keep it that way, or decide explicitly to license the firmware GPL-3.0.

## 4. xiaozhi coexistence with the global gesture (part B)

Three ways, ordered by cost.

### 4.1 Option 1: OTA slot switching with the gesture inside xiaozhi (recommended now)

What exists: ab1 already has `Ota::RebootToFactory()` (sets the boot partition to `factory`, which erases otadata) and the 3 s BOOT hold. xiaozhi on this board already routes touch to LVGL (`lvgl_port_add_touch`, CST9217).

Change ("ab2", small patch over xiaozhi 2.5.2 or 2.6.0):
1. Register an LVGL input-device event callback (`lv_indev_add_event_cb` on the touch indev, `LV_EVENT_PRESSED` and `LV_EVENT_RELEASED`) so it works over any xiaozhi screen without touching widgets. Record the press point; on release, if start is in the bottom zone and the vector is up, call `Ota::RebootToFactory()` then `Application::Reboot()` (which already waits for GPIO0 high).
2. Add AXP2101 power-key handling: read IRQ status (INTSTS2, reg 0x49: bit 3 short press, bit 2 long press, from XPowersLib mask bits 11 and 10), clear it, and on a short press also return to the launcher, which shows LOCK. The IRQ line may or may not reach a GPIO on this board (not verified, check the schematic); fallback is polling at 10 Hz while awake.
3. Keep BOOT click = listen (already stock), BOOT hold 3 s = return (ab1).

Cost and risks:
- **Time:** return trip takes a reboot (a few seconds) and Wi-Fi reconnect, then the launcher boots to LOCK. Opening the assistant is the same in the other direction. [estimate; measure on the device]
- **State:** only NVS (Wi-Fi) is shared; xiaozhi re-establishes its websocket each time. Fine for an assistant, wrong for apps that must stay alive.
- **Flash:** both images fit the current slots (launcher 3.1 MB, xiaozhi 2.9 MB, slots 4.06 MB) [measured].
- **RAM:** no change, each binary owns the whole RAM [measured by construction].
- **Flash wear:** `esp_ota_set_boot_partition(factory)` erases the otadata sector; hundreds of switches per day are not realistic, 100k cycles is far away [estimate].
- **Needs hardware verification** (gesture sensitivity at the round edge). Per the Orca rule this goes to a final Orca review before flashing, and flashing needs Ignacio's explicit OK.

### 4.2 Option 2: same binary (launcher + xiaozhi merged)

Not recommended.
- **Toolchain:** launcher is IDF 5.5.5 on Brookesia 0.6 (supports 5.3 to 5.5); xiaozhi is IDF 6.1.1 (docs now recommend release/v6.1). Merging forces one IDF, which means moving to Brookesia 0.8 (IDF 6.0 to 6.2) first.
- **Flash:** launcher 3.12 MB + xiaozhi 2.98 MB, minus the shared part (IDF, Wi-Fi, lwIP, mbedtls, LVGL, esp_lcd, maybe 1.5 to 2 MB) gives roughly 4.2 to 4.6 MB [estimate] against a 4.06 MB slot. A bigger app slot means a new partition table (an Orca-mandatory change, serial reflash).
- **Internal RAM** is the real limit. Plan v3 already estimated Wi-Fi costs the launcher 50 to 70 KB of internal RAM and set a floor of 40 KB free at idle (F1.7). xiaozhi adds audio in/out tasks, Opus encode/decode, AFE/AEC (`CONFIG_USE_DEVICE_AEC=y` in our config), websocket plus TLS handshake (tens of KB of internal RAM at peak). To fit, stacks and mbedtls buffers would have to move to PSRAM (`xTaskCreateWithCaps`, `MBEDTLS_EXTERNAL_MEM_ALLOC`). Feasible but unmeasured; I would not commit to it without a measurement of xiaozhi's internal free heap during a conversation. [estimate]
- **Maintenance:** xiaozhi ships a release roughly every month (2.5.0 Sep, 2.5.2 Oct, 2.6.0 Nov 2026). A merged binary would fork it permanently.

### 4.3 Option 3: xiaozhi as an app inside the launcher

Possible, and the best long-term shape if the launcher moves to Brookesia 0.8: Espressif publishes `brookesia_agent_xiaozhi` (0.8.2) and community projects (xISPx, withinaz) already run the XiaoZhi protocol in-process.
- **Pros:** instant switching, one binary, the home gesture is free, shared Wi-Fi and display, state stays alive.
- **Cons:** we lose stock xiaozhi features unless the component supports them (wake word, AEC, emotions, MCP tool exposure, assets, fonts), we track protocol drift, and withinaz documents a live bug of this exact type (touch dead and no back button inside their Assistant).
- **Memory feasibility:** unknown. Same internal RAM caveat as option 2; PSRAM is ample (8 MB, a 466x466 RGB565 frame buffer is 434,312 B = 424 KB).
- **Recommendation:** run it as the second half of the 0.8 spike (section 2.2): build the `brookesia_agent_xiaozhi` path in QEMU and on the device, measure `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` and the minimum ever, then decide.

**Verdict (draft 1):** Option 1 now, Option 3 later. **Superseded by D2: Option 3 is the chosen path**, validated by the spike in section 14. Option 2 stays rejected.

---

## 5. App contract

Every app, native or external, must satisfy this contract before it appears in the launcher. A conformance checklist is part of the App Store review (section 9).

### 5.1 Native app interface (in the launcher binary)

```cpp
struct AbApp {
  const char* id;                 // "ai.buddy.assistant"
  // lifecycle (system calls these on the LVGL/system task)
  Result on_create(Ctx&);         // build UI lazily, allocate, subscribe
  void   on_resume(Ctx&);         // came to foreground
  void   on_pause(Ctx&);          // lost foreground: stop timers/audio/network streams
  void   on_destroy(Ctx&);        // free everything, must return all memory
  // input contract
  bool   on_home(Ctx&);           // system is about to leave. save state, return true when ready (<= 500 ms)
  bool   on_back(Ctx&);           // return true if consumed (sub-screen), false = at root -> system goes Home
  void   on_action(Ctx&, Action); // BOOT: click | double | (hold is reserved by the system)
  void   on_low_memory(Ctx&, Level); // shrink caches; 2 levels
  void   on_screen(Ctx&, bool on);   // LOCK/OFF notifications
};
```

Rules enforced by the system, not by good will:
1. **Home is never the app's decision.** The bottom-edge zone is a system overlay on the top layer; it consumes the gesture. `on_home` can only delay it by 500 ms to save state. After that the app is force-stopped.
2. **Every app declares what `on_action` does** in its manifest (`"action": "listen"`). If an app does nothing it must say so (`"action": "none"`) and the system shows a toast.
3. **One foreground app.** On `on_pause` an app releases audio, streams, big buffers and screens (see memory budget).
4. **No app may block the LVGL task** longer than 50 ms. File and flash work run on a worker task (lesson from the stack overflow and the flash worker in 0.3.0).
5. **An app that crashes or hangs 3 times in a row is quarantined** (hidden, shown in Settings > Apps with a reset button). The watchdog returns to the launcher.
6. **Back-compat for external firmware (xiaozhi):** the same contract is implemented by the patch: Home = bottom swipe, back = same, action = BOOT click, `on_screen` = display power-save timer.

### 5.2 Conformance checklist (per app)

- [ ] Bottom-up swipe returns to the launcher in under 1.5 s from every screen of the app.
- [ ] BOOT click does what the manifest says, in every state, including offline.
- [ ] Back from a sub-screen goes up one level; at the root it leaves the app.
- [ ] 30 enter/leave cycles leave internal free heap within 2 KB of the starting value.
- [ ] No touch dead zones (the withinaz failure mode).
- [ ] Survives Wi-Fi loss and the bridge being down with an on-screen state, no hang.
- [ ] Works with the display going dim, off and waking.

---

## 6. Memory budget and flash

### 6.1 What is known

| Item | Value | Source |
|---|---|---|
| Internal SRAM | 512 KB total on ESP32-S3; usable heap after IDF and drivers is a fraction | [source: chip] |
| PSRAM | 8 MB octal, 80 MHz | board |
| Frame buffer 466x466 RGB565 | 434,312 B (424 KB), lives in PSRAM | arithmetic |
| Launcher image | 0x2fa790 = 3,125,136 B, slot 4,128,768 B, 24% free | [measured] |
| xiaozhi 2.5.2 ab1 image | 0x2d6670 = 2,975,344 B | [measured] |
| Main task stack | 12,288 B, 7.9 KB free at the high-water mark | [measured on device] |
| Plan v3 floor | Internal free heap >= 40 KB at idle in Home + Ajustes | Plan v3, F1.7 |
| Storage | `assets` 8 MB (spiffs) and `storage` 16 MB (spiffs) free for content | partition table Q |

**Not measured yet:** free internal RAM and PSRAM at idle on the device, and the minimum during a conversation in xiaozhi. Next serial capture (read-only, no flash, needs Ignacio at the Mac) should log `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)`, `heap_caps_get_minimum_free_size`, the largest free block and PSRAM free. The launcher already logs the stack HWM; adding the heap lines is a one-line change.

### 6.2 Proposed budget (targets, to validate)

| State | Internal free (floor) | PSRAM | Notes |
|---|---|---|---|
| LOCK | >= 60 KB | frame buffer + one font + Pana sprite (about 0.6 MB) | Only the lock screen and the system overlay exist |
| LAUNCHER | >= 50 KB | icons 112x112 ARGB8888 are 50 KB each, keep decoded only for visible pages | Create pages lazily |
| Native app | >= 40 KB | app budget up to 2 MB | `on_destroy` returns it all |
| Script/bridge app | >= 40 KB | up to 1 MB heap for the runtime | One at a time |

Optimisations ranked by payoff (RAM, flash, battery):
1. **Lazy screens:** build on enter, `lv_obj_delete` on leave (RAM).
2. **Images as RGB565A8 or indexed in PSRAM**, pre-scaled; no PNG decode at runtime; icons at 112 px only for the visible page (RAM, flash).
3. **PSRAM for stacks and big buffers** (`xTaskCreateWithCaps`, `MBEDTLS_EXTERNAL_MEM_ALLOC`, LVGL pool in PSRAM) (internal RAM).
4. **Compile out unused Brookesia pieces** (already disabled: AI framework, services, anim player, speaker) and unused Montserrat sizes (flash).
5. **`-Os` for non-hot code, LTO**, `CONFIG_COMPILER_OPTIMIZATION_SIZE` for networking components (flash).
6. **Heavy work off-device** (AI, web, chats): the device renders and dictates (RAM, flash, battery).

---

## 7. Power plan

Evidence: xiaozhi on this board already has `PowerSaveTimer(-1, 60, 300)` (sleep mode after 60 s, shutdown after 300 s when discharging) and sets the AXP2101 force-off to 4 s. WristFoundry documents a light-sleep policy with a GPIO wake on the 2.06 board (docs/POWER.md). Numbers below are targets, not measurements.

| State | Display | CPU / radio | Wake |
|---|---|---|---|
| ACTIVE (app) | 100% or user brightness | 240 MHz, Wi-Fi as needed | n/a |
| DIM (15 s no touch in LAUNCHER/APP, except Assistant while listening) | 20% | same | any touch |
| LOCK | on, low brightness, black background, 1 Hz redraw | CPU dynamic frequency (`esp_pm`), Wi-Fi modem sleep (DTIM) | PWR, BOOT, touch |
| OFF | off | light sleep when no work; Wi-Fi power-save | PWR (AXP2101 IRQ), BOOT (GPIO0), touch INT, RTC alarm |

Rules: no Wi-Fi scans in LOCK/OFF; lock-screen clock from the system RTC (SNTP already runs, TZ Lima); "tethered power" (USB present) pauses dim/off like WristFoundry; battery arc from the AXP2101. To verify on the board: whether the AXP2101 IRQ pin reaches an ESP32 GPIO (needed for wake on PWR in light sleep) and the real current in each state with a USB power meter (Ignacio's side, no flashing needed beyond phase 2).

---

## 8. Thin-client apps (Granola, Beeper, reader browser)

All three follow the same model, the one the voice bridge already uses: **the device draws and dictates, the bridge (Mac or box) does the work.** Nothing runs on the ESP32 except a small renderer and an HTTPS/WSS client.

```
 device (launcher app)  --HTTPS/WSS, device token-->  bridge router (Mac or box)  -->  Granola MCP, Beeper API, fetcher
        draws UI JSON  <-- UI document + assets  ---
```

- **Transport (decision D6).** Today the only device-to-bridge path is voice through xiaozhi.me MCP (outbound from the box). A tappable app needs a direct channel: the launcher opens a WSS to a bridge endpoint (box behind a tunnel, or the Mac), authenticated with a per-device token stored in NVS (never in the repo, never printed). Requests are tiny JSON.
- **UI documents.** The bridge answers with a small declarative UI (list, text, button, image, progress; maximum a few KB per screen) rendered by one generic "bridge app" in the launcher. This is also the simplest App Store tier (section 9).
- **Beeper:** list of chats, last N messages (text only), dictate a reply by voice, "send" requires a tap confirmation on the device. The bridge keeps the Beeper token (already in `process.env` on the Mac, never on the device).
- **Granola:** list of recent meetings, a summary page, "ask about this meeting" by voice answered by the bridge through the Granola MCP.
- **Reader browser:** the bridge fetches the URL, extracts the readable text (Readability), and returns paginated text plus at most one pre-scaled image per page (466 px wide, RGB565 or QOI, tens of KB). Links are numbered and opened by tap. No JavaScript, no TLS stack for arbitrary sites, no fonts beyond ours. Memory: one page of text is a few KB; one image at most ~100 KB in PSRAM. This is realistic; a real browser engine is not (RAM, flash, no JS engine worth the cost).
- **Security:** voice errands remain untrusted and never approve sends or installs; any outgoing message or purchase needs a physical tap. The bridge keeps an allowlist of operations, rate limits, redacted logs.

---

## 9. App Store

### 9.1 What exists in the ecosystems

| Base | Apps that already exist | Distribution mechanism |
|---|---|---|
| **Brookesia 0.8** | Shell (dashboard, launcher, notifications), Settings, Files, **App Store**; runtime apps in Lua, JavaScript (QuickJS), WASM, ELF; examples include a Matter controller (branch) | **`.bpk` (ZIP) with `manifest.json` (id, name per language, version, `systems`, `runtime.type`, entry, resource dir, `services` with minimum versions) + `app/` + `res/`**; `unpack_app_package_to()`, optional `verify_app_package_release()`; installed from USB (`brookesia_service_usb`) or by the built-in App Store app that fetches a remote index over HTTP (budget: 16 requests, 33 events, 768 KiB payload) and installs/removes packages. Services are declared and enforced at call time (sandbox of sorts). [source: docs System Core > App Package, App Store] |
| **Brookesia 0.6** (ours) | AI profile, calculator, 2048, POS, RainMaker, Settings, SquareLine demo, timer, USB NCM | Compiled-in only. No package format. |
| **Tactility 0.7** | Files, Terminal, Mesh chat, Notes, Camera, Maps, Satellite tracker, Settings; App Hub apps: calculator, serial console, GPIO monitor, e-book reader, to-do, Snake, Breakout, 2048, Diceware | **`.app` package = manifest + assets + ELF binaries per chip, native C ABI, built with the Tactility SDK; App Hub (store app, free, open source catalog: `TactilityApps`, `TactilityAppPublisher`); install from SD, from the App Hub, or over Wi-Fi with `tactility.py` (Development service, ~10 s build-run loop)**. Apps load as ELF through `elf_loader`. Updates are manual so far. [source: v0.6.0 release notes, tactilityproject.org/features] |
| **watchos** (2.06 board) | Lua/WASM apps: tilt_maze, waterfall, pcm_lab, sound_deck, portal, mesh_chat, Squish ID | `/apps/*/app.json` on LittleFS or SD; install via a SoftAP upload page; Wi-Fi off by default |
| **RAK-OS** (1.8 board) | Apps are firmware images (PlatformIO) | `app.bin` on SD copied into `ota_1`, BOOT hold returns [source: docs/design.md] |
| **xISPx / WristFoundry / withinaz / OpenWatchFace** | Snake, 2048, stopwatch, fitness, chat, generative music, maze, fighting game, media player, BLE scanner, Wi-Fi provisioning | Compiled in. WristFoundry: "individual app installation is unavailable". |
| **xiaozhi-esp32** | No apps; MCP tools and assets (fonts, emoji, wake word) downloadable to the `assets` partition | OTA of the full firmware; assets package over HTTP |

Conclusion: **the pattern that fits our device is Brookesia's: a signed ZIP package with a manifest, a remote JSON index, and a small runtime** (and Tactility proves the UX works). ELF loading (Tactility, Brookesia ELF runtime) is the most fragile: it ties apps to one IDF version and symbol table.

### 9.2 App tiers for the AI buddy

| Tier | What | Code runs on | Package | Fit |
|---|---|---|---|---|
| **N: native** | Settings, Lock, Launcher, system apps | Device (compiled in) | Firmware update | Keep minimal. Updated via our releases. |
| **B: bridge apps** (recommended first) | Beeper, Granola, reader, Maritime control, agent consoles, dashboards | **Bridge (Mac/box)**; device only renders UI documents | `manifest.json` + `ui/*.json` + icon + optional images, 50 to 300 KB | Zero native code, no ABI, no extra RAM beyond the generic renderer. Can be created by Grok Bot in minutes. |
| **S: script apps** | Offline games (Tamagotchi, Pokewalker clone), small tools | Device, in a sandboxed runtime (Lua or QuickJS; WASM later) | Same package + `app/main.lua` | Needs Brookesia 0.8 runtimes or our own tiny Lua host. Lua heap in PSRAM, cap 1 MB, no raw flash/NVS access. |
| **F: firmware apps** | xiaozhi, heavy apps | Device, own binary | Image copied into the app slot (RAK-OS style) | Switching reflashes a 3 to 4 MB slot (seconds, wear); keep for rare use. xiaozhi already lives in its own slot. |

### 9.3 Package format (proposal, `.abp`)

ZIP (STORE or DEFLATE) with:
```
manifest.json      { "id", "name":{"es","en"}, "version", "tier":"B|S", "min_os":"0.4.0",
                     "action":"listen|none|<custom>", "permissions":["net","mic","bridge:beeper.read","storage"],
                     "bridge":{"service":"beeper"}, "entry":"ui/home.json" or "app/main.lua",
                     "size":..., "files":{"path":"sha256",...} }
ui/*.json          declarative screens (tier B)
app/*.lua          script (tier S)
res/icon-112.rgb565a8 (+ png fallback), res/*.qoi
SIGNATURE          ECDSA P-256 over SHA-256(manifest.json canonical form); manifest lists file hashes
```
- **Signing:** ECDSA P-256 with the public key baked into the launcher (mbedtls is already linked; mbedtls 3.6 in IDF 5.5 has no Ed25519). Brookesia's `verify_app_package_release()` is the precedent. Unsigned packages can be installed only in a developer mode toggle with an on-screen warning.
- **Permissions** are declared and **granted by a physical tap at install time**. Voice errands never grant or install.
- **Version rules:** semantic version, `min_os`, atomic install (download to `storage/tmp`, verify hash and signature, rename), previous version kept for one rollback.

### 9.4 Catalog and install

- **Catalog hosted off-device:** `index.json` in a GitHub Release/Pages of `crafter-lab` (public or private with a token held by the bridge) or on the box. Entries: `{id, name, version, tier, size, sha256, sig, url, icon_url, min_os, permissions, changelog}`. Cap the index at 256 KB (Brookesia's store uses a 768 KiB payload budget); paginate if larger.
- **Install flow:** (1) on the device, App Store app asks the bridge for the index (the bridge can add the compatibility filter and the price/permission summary); (2) the user taps Install; (3) the device (or the bridge, pushing over the WSS) streams the package to `storage` with a streaming SHA-256; (4) signature check; (5) permissions dialog; (6) registered in the launcher without a reboot (tiers B and S). Same path for updates.
- **"Install over Wi-Fi via the bridge":** the bridge is the only thing that talks to the internet for catalog and package fetches, which also keeps TLS certificates, redirects and rate limits off the ESP32. The device can still pull direct HTTPS from the catalog host in a later phase.
- **Building it with Grok Bot:** a bot-side "app maker" skill that produces a tier-B package from a prompt (UI JSON + bridge handler), signs it with a key held on the box, publishes it to the catalog (publishing needs Ignacio's OK each time), and runs the device-side validator in QEMU. This is the part Grok Bot can own end to end.

### 9.5 Limits

- **Flash:** `storage` 16 MB + `assets` 8 MB. At 300 KB per bridge app, 40 apps fit in 12 MB with room to spare. Native tiers do not grow with the store.
- **RAM:** one app at a time; installed apps cost nothing at idle (only the index of manifests, a few hundred bytes each in PSRAM).
- **App size caps:** package <= 1 MB (tier B <= 300 KB), single image <= 150 KB, UI document <= 16 KB, total manifests <= 64 KB.
- **Do not implement ELF loading** in the first versions.
- **The `storage` partition is type spiffs** in table Q. Prefer LittleFS (wear-levelling, dirs, power-fail safety) and mount it on first use; no partition change is required.

---

## 10. Settings > Entorno IA (AI environments)

Purpose: tell the agents which execution environments they may use on command, and let Ignacio wake, sleep or create them from the device. **The device never holds provider credentials and never talks to Maritime or Cua directly.** It sends short requests to the bridge; the bridge runs the CLI.

### 10.1 Screen

```
Entorno IA
  Principales
  [*] Mi Mac                         online            [Disponible para agentes: ON ]
  [*] Computadora de Grok Bot (box)  online            [Disponible para agentes: ON ]
  [*] Maritime                       Linux Bots: dormida · Remote Android: dormido   [Disponible: ON]
        Gasto hoy: $0.00 / tope $2.00      [Despertar] [Dormir]
  Opcional
  [ ] Caja aislada (Cua en el Mac)   apagada por defecto, para pruebas riesgosas     [OFF]
  Tope de gasto diario, máximo de máquinas a la vez, apagado automático (10 min)
```
- A toggle means "agents may use this environment on command" (the allowlist enforced in the bridge).
- Waking or creating a paid machine from the device needs a tap-confirm on the device and a bridge-side budget check.
- Status colours reuse the face moods (asleep = blink closed, working = look, error = tired).

**Current setup (2026-12-02, reported by the parent agent, not changed by this spike):**
- Maritime is configured **on the box**: CLI at `/home/box/.maritime/bin/maritime`, auth through the environment variable `MARITIME_API_KEY` (never printed, never on the device). Two on-demand computers exist and are asleep: **Linux Bots** (`7297d68f`) and **Remote Android** (`950f1850`, Android 720x1280).
- Cua Spaces runs **on Ignacio's Mac**: the app, the `cua` CLI in `~/.local/bin/cua`, its daemon and MCP server.
- So: **the box bridge drives the Maritime CLI**; **the Mac bridge drives `cua`** (only when the optional caja aislada is turned on).

### 10.2 Maritime (primary): what it offers [source: maritime.sh/docs and /pricing, read 2026-12-02]

- **CLI:** `npm install -g maritime-cli` (Node 18+), binary for macOS, Linux, Windows (x64, arm64). Command groups: agents, virtual machines, swarms, **computers**, **sandboxes**.
  - Computers: `maritime computers create --os linux|windows|android [--arch arm64] [--screen WxH]`, `list`, `get`, `delete`, `maritime computers adb <id>|--all`, `maritime phones connect` (CLI >= 2.8.0 for Metal phones).
  - Sandboxes: `maritime sandboxes create --name --idle 10m --time-limit 30m --size`, `maritime sandbox exec <id> -- cmd`, `run`, `shell`, `cp`, `url <id> <port>`, `pause`, `save` (snapshot of disk and memory), `snapshots`, `extend`, `kill`, `usage`.
  - Global flags: `--json`, `--agent` (json, compact, no input, no color, yes), `--dry-run`; documented exit codes (4 = auth, 7 = rate limited). Instructions file for LLMs: `maritime.sh/docs/cli/llms.txt`; agent onboarding: `maritime.sh/agents.md`.
- **Android:** a virtual **Android 15 (AOSP), 720x1280, no Google Play**, with `ui_tree`, `open_app`, `list_apps`, `install_app` (APK), `open_url`, `exec` (am, pm, input), a files area under `/data`, an **adb tunnel** (works with adb, Appium, Maestro, mobile-mcp), screenshot and takeover (viewer) API. Sleeps after 5 idle minutes, wakes in about 1 s, disk persists. **Availability depends on the deployment: where there is no Android host the API answers 403 `machine_unavailable`; `GET /api/computers/plan` reports `androidAvailable`.** I cannot check that without an account.
- **Linux and Windows desktops:** Linux 2 vCPU / 4 GB with screen and viewer; Windows is Server 2022 and only on Growth and above.
- **APIs:** REST `https://api.maritime.sh/api/v1/computers` (`POST` create/get by `externalUserId`, `/actions` with batches up to 50, `/screenshot`, `/exec` up to 30 s, `/files`, `/viewer` takeover link, `/sleep`, `DELETE`), SDKs (TypeScript, Python), and an **MCP server** (`get_computer`, `computer`, `computer_batch`, `run_shell`, `read_file`, `write_file`, `request_takeover`, ...).
- **Auth:** `maritime login` (device code + URL, works headless/SSH), `maritime signup` (email + password), **`maritime keys create --name x --scopes <scopes> [--expires-in-days N]` mints an `mk_...` key; set it as `MARITIME_TOKEN`**. Default key scope is full access (can mint more keys): always narrow it. A `computers` scope exists. New accounts must confirm email first.
- **Pricing:** plans Starter $20/mo (7-day trial with up to $20 usage, **card required, not charged until day 7**), Growth $100/mo, Scale $500/mo, Dedicated $5,000/mo; the plan fee is a usage credit. Rates are the same on every plan, billed per second: **Android $0.15/h awake, Linux desktop $0.12/h, Windows $0.18/h (Growth+)**, VM $0.011/h per vCPU and 2 GB (2 vCPU/4 GB = $0.022/h), sleeping disk $0.08 per GB-month, agent box $1/month per 2 GB. Usage beyond the credit is **uncapped** at the same rates: hence the budget cap in our bridge. Limits: Starter machines awake at once is capped by plan (429 beyond).
- **Fit for us:** excellent. One CLI covers Linux, Windows and Android on demand with a JSON mode designed for agents, and per-second billing with sleep fits "spin up on command". Costs for our use: an Android phone for 2 hours a day is about $9/month plus the $20 plan; a Linux sandbox for coding is cents per hour.

### 10.3 Cua Spaces (cua.ai): optional caja aislada only (t973u) [source: cua.ai, docs.cua.ai pages, read 2026-12-02]

Role decided by Ignacio: **not a primary environment.** It appears in Settings only as an optional isolated sandbox on the Mac for risky tests, **off by default**. Research kept for reference:


- **What it is:** Spaces = desktops (VMs or containers) that agents use and you can watch, on **your Mac, on other computers you own, or in your own cloud (AWS, GCP, Azure, Hetzner, Modal)**. **Cua does not host or rent computers**: "Cua Cloud" ended on 18 October 2026 (the SDK now fails with a clear error if you ask for it). A relay (`relay.cua.ai`) lets your devices reach them; sandboxes dial out, nothing listens.
- **Images:** Linux, Windows (preview), macOS, and **Android 14 as a QEMU VM** (`Image.android()`), with `mobile` touch and key APIs.
- **CLI/API:** `pip install cua` (or `uv tool install cua`); groups `cua sandbox|sb`, `spaces`, `cloud`, `do` (click, type, screenshot), `mcp` (stdio MCP server), `agent`, `auth`, `host`, `teleport`, `image`, `doctor`, `config`. Example: `cua sb create android --on aws --name x`, `cua spaces create linux --on aws`, `cua spaces stop/start/delete`. Python SDK `Sandbox.create(image, on="aws")`.
- **Cost controls:** per-cloud budgets (`--max-size`, a dollar budget that refuses new machines once reached), a default 8-hour time limit, `cloud_sweep`, `cloud_audit`. Cloud VM estimates: AWS `t4g.medium` about $0.04/h (Linux), you pay the cloud directly.
- **Pricing:** the app is free: Spaces on every computer you connect, 2 computers in use at once, 20 remote hours per month on the hosted relay; Pro about $15 to $18/month, Teams $25 to $30 per seat (yearly vs monthly billing, the site shows both). Spaces on your own network do not use the relay.
- **Auth:** `cua auth` account (free account needed for sharing and remote use); cloud credentials stay in your cloud account.
- **Fit (draft 1 assessment, now narrowed by t973u to the caja aislada role):** a **complement**, not a replacement. It gives free local Mac VMs and an Android emulator without a vendor bill, and works with the Mac the agents already use. It does not remove the need for compute: Android on AWS needs a VM large enough for QEMU (hardware acceleration/nested virtualization should be checked before relying on it; I did not verify that). Use Cua for local and for "my own cloud" cases; Maritime for hosted on-demand.

### 10.4 How the device triggers them (thin client)

```
device Settings > Entorno IA --tap--> bridge /env API (WSS, device token)
bridge validates: allowlist, budget, concurrency, tap-confirmation id
  -> box bridge -> Maritime CLI (/home/box/.maritime/bin/maritime, MARITIME_API_KEY in env):
                  wake/sleep the existing computers (Linux Bots 7297d68f, Remote Android 950f1850), `--json --agent`
  -> Mac bridge -> `cua` (caja aislada, only when toggled ON): `cua sb create linux --on local`
  -> Mac / box:  existing CLI access
bridge returns: {state, id, name, cost_so_far} -> device draws it
agents (Grok Bot, SWE) use the same bridge ops through MCP tools: env_list, env_wake, env_sleep, env_exec, env_screenshot
```
- Credentials (`MARITIME_API_KEY` on the box, cloud keys) live in `~/.secrets` on the bridge host with mode 600, never on the device, never in the repo, never printed.
- Bridge guards: per-environment allowlist (the toggles above), daily budget (default $2), maximum two machines awake at once, idle sleep 10 min, `--time-limit` on every sandbox, audit log with redacted values, `--dry-run` support to preview a command.
- **Unattended use by agents** is allowed only on environments toggled ON and within the budget; creating a new paid machine from a voice request is refused unless confirmed by a tap or Ignacio's own message.
- Android route for the buddy: ask for a phone, the bridge creates it, an agent installs an APK or opens an app via `open_app`/`ui_tree`, screenshots come back to the device as small images, and `request_takeover` gives Ignacio a viewer link on his Mac or phone (not on the 466 px screen).

---

## 11. Phased plan (final list, approved by Ignacio t982u / t990, 2026-12-02)

| Phase | Content | Risk | Needs from Ignacio |
|---|---|---|---|
| **1: Base OS** | esp-brookesia 0.8 System Super on IDF 6.x for the 1.75C (466x466 round), table Q (`factory` 0x3f0000 at 0x410000); xiaozhi runs as the "Asistente" app inside the launcher through `brookesia_agent_xiaozhi` 0.8.x (D2); swipe-home from every app. Spike results in section 14. **Fallback:** Brookesia 0.6 (launcher 0.4.0) with the same features if the spike is no-go. The old ab2 patch to the standalone xiaozhi in `ota_0` is dropped. | Binary size vs the slot; square shell on a round panel; internal RAM floor 40 KB | OK to flash `factory` after the QEMU go and the Orca review |
| **2: Lock, states, power** | Lock face configurable in Settings > Reloj: **analog B/W or digital** (reference layout, section 3.5), segundos on/off; white RoboEyes-style face, **happy/playful by default**; side button cycles faces (clock, face, focus timer, dice) in the style of Watt (section 13.1); PWR short press locks; BOOT short press opens the Asistente and listens (D4); states OFF/LOCK/LAUNCHER/APP; dim/off plan; PIN later | AXP2101 IRQ and wake; AMOLED burn-in (pixel shift) | OK to flash each build |
| **3: Base apps** | Agents app: tap-talk-tap (STT on the Mac or box, only text goes to the agent) and **approve agent requests on the device** (tap-confirm); direct WSS tunnel to the bridge (D6); Settings > Entorno IA with **Maritime primary** (Linux Bots + Remote Android), his Mac and the box; Cua only as an optional "caja aislada" on the Mac, off by default (section 10) | Tunnel auth, reconnect, pairing UX | none beyond reviews |
| **4: Tunnel apps** | Granola, Beeper, reader browser as thin clients over the tunnel; tap-confirm for any send (section 8) | Generic renderer size | none beyond reviews |
| **5: App Store** | Three tiers: **bridge** (UI rendered from the bridge), **script** (`.bpk` Lua/JS/WASM packages), **full-firmware** (whole image for a slot). Signing, off-device catalog, install over the bridge (section 9). Watt is a **candidate** for the first full-firmware entry, pending a QEMU test and the author's permission (no LICENSE today; its own partition table must not replace ours, so it would need a slot-compatible build). Web installer (Chrome/Edge Web Serial) later. | Key custody; round-panel UI; full-firmware safety | Catalog host, who may publish |
| **6: Agent games as Store apps** | PokePET-style virtual pet with the skins of his agents (issue #2), then Tilt-a-tron starting with Echo (issue #3); offline round game (circular Pong idea) when the bridge is down | Licenses (clean-room art); PSRAM for sprites | Which agents/skins first |

Parked: **Mi Band 5 via Gadgetbridge (issue #1)**; **port to an ESP32 smartwatch** (the lock face module is already diameter-based, section 3.5).

Everything that writes to the device stays gated by Ignacio's explicit OK per step. Orca is called only before flashing, for unclear bugs, nvs/boot/partition changes and big design decisions.

**Known issue on the device today (2026-12-02):** opening "Asistente" from the 0.6 launcher boots `ota_0` (ab1 xiaozhi), and BOOT 3 s does not return to the launcher. Phase 1 removes this path (xiaozhi becomes an in-launcher app, no partition switch). Triage without writing: if "Suelta BOOT para volver al launcher" never appears after 3 s, `ota_0` is not running the ab1 patch (step B of `docs/FLASH-AND-ROLLBACK.md` is optional and separate). The proven way back is erasing `otadata` (8 KB, bootloader falls back to `factory`), only with Ignacio's explicit OK.

---

## 12. Answers to the open questions

- **Granola/Beeper:** yes, as thin clients through the bridge (section 8). They never run on the ESP32.
- **Ultralight browser:** a reader (text plus one pre-scaled image per page, rendered off-device), not a browser engine.
- **Can the hardware support all this?** Yes, with: one foreground app, lazy screens, PSRAM for big buffers, and heavy work off-device. The one real unknown is internal RAM during a conversation; it has to be measured before any merge of xiaozhi and the launcher.
- **Ultra-optimisation:** section 6.2 (ranked), section 7 (power).

## 13. Sources

### 13.1 References (t987u): Watt, the puck

[Watt, the puck](https://watt.sourabhdaroji.com/) runs on our exact board (Waveshare ESP32-S3-Touch-AMOLED-1.75C) as a Mac companion dial. **UX reference only, no code reuse.** Repo [gizmofalcon/watt-puck](https://github.com/gizmofalcon/watt-puck) has no LICENSE (all rights reserved by default). The firmware is binary-only (`firmware/watt.bin` about 1.06 MB plus bootloader, partitions and boot_app0: an Arduino-ESP32 build with its own partition table and a web-flash manifest); no source is public. Its games folder is web HTML/JS (catch, hamlet, pants, tasks, torch, tower); the Mac app bundles media-control (BSD-3). **Do not flash Watt on our device:** it would overwrite our partition table (table Q), bootloader and launcher. Ideas mapped to our phases:

| Watt idea | Our version | Phase |
|---|---|---|
| Side button switches faces (focus timer, spinner, dice) | Lock/AOD faces cycle (analog, digital, RoboEyes face) plus small utility faces (timer, dice) | 2 |
| Tap, talk, tap to send to Claude; voice becomes text on the Mac, only the text goes to the agent | Agents app: tap-talk-tap, STT on the Mac or box through the bridge, only text reaches the agent (same privacy rule) | 3 |
| Approve Claude Code requests from the puck | Agents app approval card, same tap-confirm we use for sends (section 8) | 3 |
| Pairing by turning to the numbers it shows | Bridge pairing: device shows numbers, user confirms by turning (IMU) or tapping; replaces typing a code | 3 |
| Offline fallback game (circular Pong) | Offline round game when the bridge is down, alongside the virtual pet | 6 |
| Web installer from a page (Chrome/Edge Web Serial, https) | Future install path for releases (esp-web-tools style), after the App Store; flashing still only with explicit OK | later (after 5) |


- esp-brookesia README, versioning table and component list: https://github.com/espressif/esp-brookesia
- System Super and Overlay docs: https://docs.espressif.com/projects/esp-brookesia/en/latest/system/super/index.html and `.../super/overlay.html`
- System Core app package, App Store: `.../system/core/app_package.html`, `.../app/store.html`
- Our board in the HAL registry: https://github.com/espressif/esp-brookesia/tree/master/hal/brookesia_hal_boards/boards/waveshare/esp32_s3_touch_amoled_1_75c
- Tactility: https://github.com/TactilityProject/Tactility (LICENSE.md), https://tactilityproject.org/features/, v0.6.0 release notes, docs ADR 0005
- WristFoundry: https://github.com/macroflux/wristfoundry; withinaz: https://github.com/withinaz/watch-esp32; xISPx: https://github.com/xISPx/ESP32-S3-Touch-AMOLED-2.06; watchos: https://github.com/reynelfals/watchos; OpenWatchFace: https://github.com/Neol00/OpenWatchFace; RAK-OS: https://github.com/Ethan-chen1234-zy/RAK-OS/blob/develop/docs/design.md
- xiaozhi-esp32: https://github.com/78/xiaozhi-esp32 (v2.6.0)
- Maritime: https://maritime.sh/docs/cli, https://maritime.sh/docs/phones, https://maritime.sh/pricing, https://maritime.sh/agent-guide.md
- Cua: https://cua.ai/, https://cua.ai/docs/cua-cli, https://cua.ai/docs/cua-sdk/guides/your-cloud, https://cua.ai/docs/cua-sdk/reference/python/sandbox
- Pana companion (MIT): `research/pana-companion` in the local workspace (not in this repo)

## 14. Spike results: Brookesia 0.8 on the 1.75C (refs #4, #42)

Run 2026-12-02, 20:00 to 23:00 (America/Lima). esp-brookesia `708bf2e`, ESP-IDF v6.1.1 in Docker, QEMU esp32s3 (Espressif fork). Sources: `firmware/brookesia08/`. Renders: `docs/renders/qemu-0.8/`.

### 14.1 Verdict

**NO-GO on table Q as it stands.** 0.8 builds, boots, swipes home and has plenty of RAM, but the app does not fit the 0x3f0000 factory slot, not even trimmed and without the Wi-Fi and audio stack. Fallback: phase 1 continues on 0.6 (#5) until a partition decision is taken (Orca review + Ignacio OK, see 14.5).

| Criterion | Result | Evidence |
|---|---|---|
| Builds | PASS | IDF v6.1.1, only `app_check_size` fails |
| Fits factory 0x3f0000 (4,128,768 B) | **FAIL** | 5,948,656 B stock -O2; 4,762,096 B trimmed (-Os, 6 Montserrat sizes, WARN logs); both without Wi-Fi/audio drivers |
| Boots in QEMU without panic | PASS | services, LVGL, launcher up; no panic in 120 s scenario |
| Swipe-home works | PASS | Settings → home 513 ms, Asistente → home 518 ms (`swipe_up_exit` via `inject_touch`) |
| Round display usable | PARTIAL | 466x466 renders; stock launcher grid and Settings list are rectangular and get clipped at the edge (needs round insets, #9) |
| Internal RAM ≥ 40 KB | PASS (caveat) | 178 KB free, 137 KB min, 104 KB largest block. **Measured with the HALs off**: no Wi-Fi/lwIP, no audio/codec path, no TLS buffers, so the margin on the real board is smaller (see 14.3) |

### 14.2 Sizes

- Stock super example trimmed to our apps (no video, NES, Coze, JS runtime), -O2: **5,948,656 B**. Overflow 1.82 MB.
- Size-trim experiment (`sdkconfig.defaults.trim`): **4,762,096 B**. Overflow **633 KB**. Saved 1.19 MB.
- Top archives after trim: system_core 485 KB, gui_interface 484 KB, lvgl 462 KB, esp_stdio 412 KB, libstdc++ 221 KB, app_settings 186 KB, service_manager 168 KB, app_store 157 KB, service_display 139 KB, system_super 134 KB.
- Not linked in the QEMU build: net80211/pp/wpa_supplicant and the audio codec path. The real board adds an estimated 0.7 to 1.0 MB, so a real 0.8 image lands around **5.5 to 5.8 MB** even trimmed.
- Further trims that are realistic (app_files, app_store as package, eh_frame 230 KB cannot go while the C++ code uses exceptions) do not close a 1.4 MB gap.
- Reference: launcher 0.6 is 3,125,136 B.

### 14.3 RAM

> Caveat (SWE review): every number below was taken in QEMU with the Wi-Fi, audio and TLS HALs **off**. Treat the internal-RAM PASS as an upper bound; re-measure on the real board once those drivers are linked.

| Point | internal free | internal min | largest | PSRAM free |
|---|---|---|---|---|
| app_main | 305,651 | 273,620 | 208,896 | 4,431,208 |
| boot + 10 s (launcher) | 178,523 | 136,888 | 104,448 | 2,346,112 |
| Settings open | 178,427 | 136,888 | 104,448 | 2,191,240 |
| Asistente open | 178,619 | 136,888 | 104,448 | 2,187,716 |

PSRAM: `SPIRAM_FETCH_INSTRUCTIONS` copies code and rodata into PSRAM, so only about 4.3 MB of 8 MB is free at boot and 2.0 MB minimum once the GUI is up. Wi-Fi + TLS + xiaozhi audio will eat into both; internal ≥ 40 KB still looks safe, PSRAM is the tighter budget (#43, #61).

### 14.4 QEMU workarounds (spike only, nothing ships)

- QEMU flash max is 16 MB: QEMU-only table `tools/pt-qemu16.csv` (factory 6 MB at 0x20000).
- BBPLL calibration never completes in QEMU; the USB-Serial-JTAG secondary console spins in `rtc_clk_bbpll_add_consumer`. `tools/qrun-gdb.sh` returns early from it via gdb. Alternative: `CONFIG_ESP_CONSOLE_SECONDARY_NONE=y`.
- Virtual display `AbQemuDisplay` (466x466, PSRAM framebuffer). The LVGL source needs `get_driver_specific` (io/panel handles, Generic bus, event dispatcher) and a `ColorTransDone` event after each flush, or the adapter fails / stalls.
- Framebuffer is byte-swapped RGB565: decode with `qemu/fbdecode.py <log> <dir> --swap`.
- Audio and Wi-Fi HAL are off; audio start failure is non-fatal only under `CONFIG_AB_QEMU`. AgentManager needs SNTP which needs network, so the Asistente app shows "no se pudo enlazar AgentManager" in QEMU (expected).

### 14.5 What would turn it into a GO (decision for Orca + Ignacio, #42)

A table change, because 0.8 needs about 6 MB of app slot:

- **Option R1:** factory at 0x20000, size 0x5f0000 (6.06 MB); ota_0 at 0x610000, size 0x1f0000 (2 MB) for the full-firmware Store tier; assets unchanged at 0x800000. Needs erase of the current ota_0 (today xiaozhi/Watt) and a new bootloader-compatible table. D2 (xiaozhi as an app) makes the big ota_0 obsolete.
- **Option R2:** factory 0x7e0000 (about 8 MB), no ota slot. Simplest, but kills the full-firmware tier (#34, #37).

Any table change is a partition/boot change: Orca review before anything touches the device, and an explicit OK for every flash/erase step.

**Update 2026-12-03 (Orca review of #42 and size work).** Orca recommends staying on Brookesia 0.6 on table Q for phases 1 to 3, with no R1 or R2 now; revisit only after a fully linked 0.8 real-board build (Wi-Fi, audio, `brookesia_agent_xiaozhi`) and, if it passes, reclaim space from `assets` rather than from `ota_0`. The size work on 0.6 (`docs/SIZE-REPORT.md`) shows a trimmed 0.8 still does not fit the 0x3f0000 slot: 4,762,096 B trimmed, and moving fonts and images to `assets` saves at most 0.28 MB. The 0.6 launcher with Wi-Fi is now 1.36 MB.

### 14.6 What the spike already proved for phase 1 (carry over to whichever base)

- xiaozhi as a native app (`asistente_app.*`, #6): JSON UI, `SetTargetAgent(XiaoZhi)` + Activate/Start on open, `ManualStartListening` on "Hablar", Sleep on close.
- System swipe-home from any app (#7) in about 0.5 s.
- Launcher label shows "Assistant" (i18n key) and a placeholder icon: needs a localized name and icon asset.
