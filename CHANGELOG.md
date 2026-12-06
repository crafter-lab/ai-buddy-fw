# Changelog

Times are America/Lima. Versions are the launcher's unless noted. Desktop app releases follow independent SemVer starting at `0.4.0` in [desktop-app/CHANGELOG.md](desktop-app/CHANGELOG.md).

## 0.6.2-a - 2026-12-06 (phase 2: auto-reconnect, status pill, native notifications, Claude Code approval bridge)

- **BLE auto-reconnect & status pill (#29):**
  - Firmware: `hub_task` (`main/link/ab_hub_dev.c`) keeps advertising every 5 s while paired and disconnected (skips while Mando BLE HID is active), sends `@bat p chg` on session up and every 60 s, and lets Mando take Bluetooth from an idle or connected hub link (busy only during an Escuchar audio stream).
  - App: `connect_ble(app, hub, auto)` with background supervisor started at setup (quiet scan/connect every 5 s with backoff to 30 s while paired and not manually disconnected; reuses existing macOS bond immediately; disconnects and sends a one-shot `needs_repair` notification if unbonded for 20 s). Stores device battery %, charging flag, and `peer_fw` (`ab-link`), extends `link_status`, emits `{"kind":"status",...}`, and shows a top status pill in `ui/index.html` (CSS classes only, CSP-clean).
- **Native notifications (`tauri-plugin-notification` v2):** shared notification policy (`notify.rs`) wired for pending approval requests, unexpected link loss (only when a session was up and not a manual disconnect), missing bond (`needs_repair`), and low battery (<= 20 %, once until > 25 % or charging).
- **Claude Code approval bridge (#22 / #52):**
  - Firmware: `ask` / `cancel` -> `¿Permitir?` overlay card (`components/ai_buddy_apps/ab_ask_ui.cpp`, sheet `aprobar`): tap = allow (`answer id ok=1`), bezel turn back 24° -> `¿Denegar?` + tap = deny (`ok=0`), 60 s timeout = deny, Mac `cancel` = cancelled. Only a physical tap sends `answer ok=1`.
  - App (`approve.rs`): `tiny_http` loopback server bound strictly to `127.0.0.1:7431` with constant-time Bearer token authentication (`com.aibuddy.hub.bridge` / `hook-token`, created via `/usr/bin/security -i` stdin so the token never appears in argv). Routes one `POST /v1/claude/permission` at a time to the device (50 s wait, fallback `{}` when disconnected, busy, timed out, or cancelled via the Mac UI's "Responder en la terminal" button — no allow button in the Mac UI). Includes idempotent hook script (`~/.aibuddy/claude-permission-hook.sh`, 0700, `curl --config -` stdin) and `~/.claude/settings.json` backup/install/uninstall commands.
- **Header version & device-agnostic Control:**
  - App header (`#ver`) now displays `HubSnapshot.app_version` (`0.6.2-a`), moving the `bridge.py` sidecar version to the secondary bridge status line.
  - Renamed "Mando" / "Mando HY300" to device-agnostic **`Control remoto`** (code `remote_control`, chosen by Ignacio) in both app and firmware, backed by an extensible English-identifier target device registry (`control.rs` in desktop app, `ab_rc_target_t` in firmware, initial targets `hy300`, `android_tv`, planned `mac_media`; BLE HID advertises `"AI Buddy Control"`).
- **40 KB internal heap floor fix (firmware):** moved `ab_hub` (`hub_task`) stack to PSRAM (`xTaskCreatePinnedToCoreWithCaps`) and trimmed panel DMA double draw buffers from 2x20 to 2x16 rows (`AB_DRAW_BUF_ROWS = 16`, reclaiming ~11.8 KB internal DRAM) so the NimBLE reconnect-advertising startup transient stays above the 40 KB floor.
- **Cross-platform adapters (`platform.rs`):** secret store and bridge token isolated behind OS adapters so the link, reconnect supervisor, notification policy, and approval state machine remain platform-free for Android / Windows / Linux ports.

## 0.6.1-b - 2026-12-06 (Ignacio t439u)

- **Pairing no longer fails silently.** Live evidence (macOS bluetoothd, 04:53 Lima): the app connected and subscribed, macOS raised the Bluetooth "Passkey Entry" alert for the app, nobody typed the 6-digit PIN, and ~25 s later the device dropped the link ("Pairing failed ... error 719"). The three 00..99 numbers can only appear after that PIN step (every hub write needs an encrypted link), so Ignacio was dialing numbers on a device that was not in the SAS state and the tap just beeped and reset. Fixes:
  - App: "Conectar BLE" now walks the whole chain by itself (scan, connect, PIN, pair1, numbers, Keychain) with a visible checklist, a red error line for every failure (write errors, link lost before the PIN, no answer from the device in 15 s, no dial in 3 min, Keychain failure), a clear "PIN de Bluetooth" box that explains it is the 6-digit PIN on the device screen and not the 3 numbers, and automatic `pair1` once the link is encrypted. A debug line per step goes to `~/build/escuchar-bridge/logs/hub-link.log` (types and results only, never keys, numbers, PINs or ids).
  - Firmware: the 6-digit PIN is shown large in the three boxes (header "PIN BLUETOOTH") while macOS is asking for it; the BLE auth deadline is 120 s (was 30 s); new state "El Mac se desconectó · pulsa Conectar otra vez" (red) when the link drops before pairing finished; the "pulsa Emparejar" line becomes "Mac cifrado · esperando los números"; AbHub logs every pairing step (`link rx/tx @type`, pair1 accepted or refused, dial result, disconnect), never secrets.
  - `ab-link` (Rust) records why a pairing attempt failed (`last_fail`: the peer's `why=`/`code=` or a local reason) so the app can say what to do.

## 0.6.1-a - 2026-12-06 (Ignacio t435u)

- **Hub BLE scan (t437u, t438u):** "Conectar BLE" no longer requires the Nordic UART UUID in the advertisement (the puck advertises the Omi service; NUS is only on GATT). It also reuses an already-connected "AI Buddy". The only visible Mac app is `/Applications/AI Buddy.app`; `npm run build:mac` installs there and removes the target bundle.
- **Home has exactly 5 pages (t436u):** Cara, Analógico, Digital, Uso, Patio. A swipe past the Patio wraps to Cara (and the other way around). The leftover Temporizador page (and the lock-cycle Dados view) from the old Reloj/Cara/Timer PWR cycle is gone; Focus and Juegos > Dados are unchanged. The five page dots follow the 5-page carousel.
- **Pairing SAS range 0..99:** hub link v1 now derives the three numbers as `BE32(t[4i..4i+3]) mod 100` (was `mod 60`). The device bezel selector, device-side validation, desktop app hint, `ab-link` (Rust and C) and docs all use 0..99, two digits, wrapping. Firmware 0.6.1-a and the AI Buddy app 0.6.1-a must be used together; 0.6.1 (mod 60) will not agree on the numbers. A man in the middle now matches with probability 1/1 000 000 per attempt.

## 0.6.0-c - 2026-12-05 (Ignacio t425u)

- **Patio as the 5th lock / home page:** the carousel is Cara, Analógico, Digital, Uso, Patio (five dots). The Patio page borrows the world layer and renders the live Patio as an ambient page at 4 fps (the full world runs at 8); it stops redrawing once the dark lock stage starts (15 s idle) and the dark-stage rule still applies. Lock swipes keep moving between pages (the page has no pan). A tap opens the full Patio as today; back returns to the main ring. The battery indicator stays on top.

## 0.6.0-b - 2026-12-05 (Ignacio t417u, t422u)

- **Dark second lock stage:** after 15 s idle on the lock screen the screen goes fully black (with or without USB-C). No charge ring, no text; only the battery indicator stays, and while charging its icon turns into a lightning bolt (the percentage stays).
- **Dados moved to Juegos:** the side-button lock cycle is now Reloj, Cara, Temporizador (3 steps). Juegos > Dados opens a full-screen dice app: tap rolls, swipe down, the left-edge back or PWR closes.
- **Juegos label:** the tilt game shows its real name, Tilt-a-Tron (was "Echo"; display label only).
- **Office arrows:** a 44 px arrow at the left and right edge of every office jumps to the previous / next office in patio door order, wrapping over all 16, with a 150 ms ease-out slide (room and agent, light parallax).

## 0.5.9 - in progress (phase 1 close-out; steps a to e done, waiting for the device check)

- **Step b, energy (#11, #18, vision sheet 04):** after 15 s without touch or turn the AMOLED backlight drops to ~15 % of the user's brightness; after 45 s idle it goes to 0 (OFF, the device keeps running, no light sleep) and the lock screen is shown so a wake lands on it. USB-C present (AXP2101 reg 0x00 bit 5, read-only) pauses both steps and the lock screen shows a charge ring, bolt, "USB-C - NN %" and "Pausa USB: no se apaga". A short PWR press or a touch wakes (the touch that wakes from OFF is swallowed). Voice, Escuchar and the power menu keep the screen awake. A turn of the body counts as activity. Policy is pure C (`ab_energy_pol.c`, host test `tests/energy/t_energy.c`). Not measured on the device: wake time and real current (#46 is Ignacio's).
- **Step b, system gestures (#7, #8 software):** invisible strips on the system layer: swipe up from the bottom edge = Home (the BOOT-hold action, now `sys::home_all()`), swipe up and hold 0.7 s = Recientes (jump to the previous of Musica / Focus / Respiracion / Escuchar), swipe right from the left edge = Atras. Hidden while locked, in the power menu and over the Aprobar modal. xiaozhi and Ajustes are not launcher overlays and are not in the recents list; the bootloader safe-exit (#8, #37, #44) stays out (needs the 0x0 OK).
- **Step b, instrumentation:** `AbMem` WARN lines (free PSRAM, largest PSRAM block, internal free / min / largest) at init_services, attach_ui, ui_ready and +3, +10, +27, +60 s. `ab_pwr` trace on every stable GPIO3 change: uptime, the last 12 raw edges with timestamps and a read-only AXP2101 snapshot (status 0x00/0x01, IRQ enable 0x40-0x42, IRQ status 0x48-0x4A); nothing is written to the PMU (#45 spike, read-only).
- **Step b, synth speed:** 0.5.9-a measured 30,711 us per 10 ms chunk for the boot chime on the device. The synth no longer calls sinf / expf / cosf per sample: a 1024-point sine table driven by a 32-bit phase, the decay as a running product and the 8 ms attack and release read from the same table. Output equals the old render within 2 LSB (SNR 72 to 85 dB), the earcon levels are unchanged (`t_audio_out` passes). Host render of the boot chime is 8x faster; the device ratio is expected to be larger because libm sinf is software there. Verify with the existing `worst chunk render` WARN line (target under 3 ms).
- Boot banner prints the full version (0.5.9-a printed "a").
- **Step c, vision sheet drift (04, 05, 07), each screen built against its sheet:**
  - *PWR long (sheet 04):* ring selector with three stops (Apagar red, Reiniciar accent, Cancelar gray): a 24 degree bezel step moves the stop, a tap confirms, header "PWR LARGO ~1,5 s", the stop dots on the rim, "n/3" hint. "Apagando..." and "Reiniciando..." are full-screen rotating-ring pages with the line "PWR 4 s = corte fisico directo". The stop logic (clean stop, deep sleep, restart) is unchanged.
  - *Focus (sheet 05):* Ajustar is a big 25:00 with "1 a 60 min" (bezel 24 degrees = 1 min, tap starts; the -/+ and Empezar buttons are gone). Cuenta atras shows "ENFOQUE", big mm:ss and "de 25:00". En pausa is amber with "toca = reanudar" / "mantener 1 s = reiniciar". Completada shows the sound mark, "Sesion completada!" and "toca = nueva sesion". Respiracion keeps its own pages.
  - *Musica volume (sheet 07):* the -/+ buttons are replaced by the bezel (24 degrees = 5 %); a 270 degree tick arc with the big percentage ("VOLUMEN - SYNTH", "tope 10 / 100 %") shows for 1.5 s after each change.
  - *Lock side-button cycle (sheet 04):* PWR short while locked goes Reloj, Cara, Temporizador, Dados, back to Reloj, with the "n/4 - name" line (the two proposed steps in amber) and the four dots as the cycle position. Temporizador shows the Focus session (tap = start / pause / resume). Dados rolls two dice on a tap (no shake detection). Swipes leave the cycle. The old AOD step is gone (AOD stays a setting).
  - *Analog clock:* dial proportions follow sheet 04: 60 ticks (12 bold), shorter hour and minute hands with a tail, accent second hand with a tail (only when "seconds" is on, as before).
  - Flagged against the sheets: the digital lock clock is still the stacked 11 / 42 layout of 0.5.8 (the sheet shows 11:42 on one line); "Cara" in the cycle shows two static eyes (the live face is hidden for that step); the ring FOCUS sub-menu keeps its 0.5.8 look.

- **Step d, Desktop complete (vision sheet 09), each screen built against its sheet:** the six "Próximamente" stops are now full screens with example data. Trackpad (dot grid with the touch glow, tap = click, hold = menu) and Puntero (sight, toggle by tap), Terminal 32x16 (example lines, bezel scrolls), Lector (image card plus clean text, bezel turns pages, "pág 1/4"), Chat (example thread, "Borrador por voz", Enviar asks first: amber ring "¿Enviar?", tap sends, a turn cancels, "confirmación física · nunca por voz"), Home Automation (toggles; the lock row opens the red "ACCIÓN SENSIBLE" screen: hold 1 s to open, a turn cancels), Entornos IA (Mac local, box-linux, Maritime, Cua) and Tailscale "Sin tailnet" (tap the Tailscale box). Brillo / volumen dial: arrow chips and "toca = silenciar" (tap mutes the volume example). Visible names: Chat (module stays Beeper) and Home Automation. Nothing talks to a Mac or to Home Assistant yet. Not done: Puntero by tilting (the IMU is not wired, a tap switches); the terminal uses Hanken (no mono font in flash).
- **Step d, Uso (vision sheet 15):** ring > Uso opens a new app instead of the lock view: Total mensual (68 % ring, 18,4 M tokens, $42,80, "Próximamente"), swipe to Por agente and Por proveedor, tap Por agente = Elegir agente (8 agents, bezel 24 degrees with end stops, "Uso · n/8"), tap = Detalle (ring at the agent's quota, card with tokens, cost, week; bezel = other agent), swipe down = back. Aviso 90 %, Límite 100 % and Sin hub are drawn and reachable only from the simulator hook (no Hub sends alerts yet). The lock carousel Uso view follows sheet 15 "Bloqueo 4a vista" (top 4 agents plus Resto, bars). All numbers are example data; coloured dots stand in for the agent mascots.
- **Step e, local alarm (#71, vision sheet 04 alarm row), each screen built against its sheet:** ring > Reloj is now a two-stop sub-menu (Reloj, Alarma). Alarma local: one alarm card (hh:mm, Lun a Vie, toggle), tap = Ajustar hora (two boxes, the active one amber, 30 rim ticks with the hand position, bezel 24 degrees = 1 hour, tap = minutes, tap = save and switch on), a bezel turn on the list = on / off. It fires only on the SNTP time of America/Lima (never before the clock is synced): screen woken, amber ring, bell, "Alarma · tono ES8311", Posponer (tap, or PWR short) = +5 min with a countdown ring and back to Lock, Apagar (a bezel turn or the Apagar button) = check mark, "próxima: mañana 07:00", back after 1.2 s. One minute fires once; unanswered for 3 min = snooze. Saved in nvs_ext (`al_hm`, `al_on`, `al_days`). Simulator: 10 ring / snooze / PWR / off cycles with no heap change.
- **Step e, alarm tone (#70):** new synthesized sound "alarm" (two double plucks, A5 / E6), repeated every 2.2 s while ringing, on the earcon bus: peak -11.5 dBFS, worst 100 ms RMS -21.0 dBFS at volume 100 % (`t_audio_out` passes). It plays even with "Clics y tonos" off and goes over Música like the other critical sounds.
- **Step e, AbPerf v2 (#69):** with the frame monitor on (USB `fx perf 1`), every 3 s a WARN line `AbPerf2` adds the face frame interval avg / p95 / max, draw+flush avg / p95 / max per refresh, the lowest internal heap and the verdict `ok30` (draw+flush avg <= 33 ms, p95 <= 38 ms, internal heap minimum >= 45 KB). Percentiles in pure C (`ab_perf_stats.c`, host test `tests/perf/t_perf.c`). The 30 fps number itself can only be measured on the device.
- **Step e, faces (#68):** measured with `tools/host-preview/` (16 moods each): v4 and Grok Bot draw all 16 distinct with lit-pixel luma >= 105 and a halo round the eyes; the pixel pet has no eye aura by design. No approved face was changed.

- **Earcon bus (0.5.9-a):** system sounds, app-open sounds and the xiaozhi earcons no longer go through the voice/music stage. They use `ab_ear_process`: 350 Hz high-pass, software gain capped at +3 dB, 1.5 ms look-ahead limiter with a -6 dBFS ceiling (smooth gain, 80 ms release). 0.5.8 reached a 100 ms RMS of -11 dBFS (boot, Focus end) and a +0.4 dBFS true peak (old clips) at the DAC at volume 100 %.
- Boot chime 980 -> 820 ms and Focus end 1660 -> 1450 ms, 8 ms attack, faster decay, boot / Focus end / approve re-levelled. Host test `t_audio_out` checks the ceiling, the high-pass and the 100 ms RMS of every sound.
- Desktop labels: the "Beeper" stop is shown as "Chat" (module unchanged), "Casa" is shown as "Home Automation".
- Not flashed.

## 0.5.8 - 2026-12-05 (sound pack, Desktop on the device, permanent battery indicator)

- **Sound pack (our own synthesis, no samples):** a 17-sound family generated at run time from note tables (`ab_sfx_synth.c`, one "glass pluck" timbre, pentatonic palette): boot chime, unlock, low battery (under 15 % and 5 %), listen-start / listen-end earcons for xiaozhi, Focus 00:00 chime, Respiración Inhala / Mantén / Exhala cues, one open sound per app family (Escuchar, Música, Focus, Ajustes, Agentes, Caras, Juegos) and an Aprobar sound. All go through the `ab_audio_out` limiter, follow the volume and the "Clics y tonos" switch, and are under 300 ms except the boot and Focus chimes. Ring ticks are rate-limited (one per 55 ms).
- **xiaozhi earcons are mic-safe:** listen-start plays before the mic opens, the capture ring is flushed after it; listen-end plays after the mic closed. Speaker writes of TTS and earcons are serialized with a mutex.
- **Over Música:** only critical sounds (error, low battery) play, mixed over the tune (tune ducked -9 dB with ramps); every other sound stays silent while music plays.
- **Desktop on the device (vision sheet 09):** ring > Desktop is now the 10 stops of the sheet. Sin hub card, Emparejar Mac (3-digit code by bezel or tap, swipe up = example QR), Brillo y volumen (DialKit dial, local example value), Tailscale (clearly marked example data); Trackpad / Puntero, Terminal, Lector, Beeper, Casa and Entornos IA say Próximamente. There is no Hub yet: nothing talks to a Mac. New procedural glyphs are drawn on first use; new 64 px digits font.
- **Battery indicator:** a small low-contrast icon and percentage at the top of every screen (system layer, also on the lock screen and dimmed on AOD). Real AXP2101 reading (read-only), red only under 20 %, green while charging.
- **Pre-flash gate:** captures `ab_scenario_058.cpp` (repeats every 057 frame, adds Desktop and battery frames).
- App version `ai-buddy-launcher-0.5.8`. Not flashed.

## 0.5.7 - 2026-12-05 (Música states, Reloj cycle and PWR menu, Focus, louder audio)

- **Audio output stage (`ab_audio_out`):** xiaozhi TTS, Música and system sounds share one stage. The ES8311 DAC digital volume now stays at or below 0 dB (before: +3.6 dB at 100 %, register 0xC6, which hard-clipped every sample above -3.6 dBFS); gain above 0 dB is applied in software, then a 20 Hz DC blocker and a -1 dBFS peak limiter (instant attack, 60 ms release). Volume 10..100 % maps to -36..+6 dB. Peaks at the amplifier input never exceed DAC full scale, the same ceiling the old path already reached. Host measurement (`firmware/launcher/tests/audio/t_audio_out.c`, level at the DAC): Música +8 to +10 dB, system sounds +1.6 to +4.2 dB, everything +3.3 to +4.1 dB at 50-70 %; a steady 1 kHz tone at 100 % goes from THD -18.5 dB (hard clip) to -58.5 dB. A synthetic, already full-scale speech signal at 100 % measures 1.8 dB lower RMS than the old clipped output (it was louder only by clipping); real xiaozhi TTS was not measured.
- **Volume:** the saved volume now applies from boot to Música and system sounds (they used 70 % until the first conversation), Ajustes > Sonido applies it live, and a new "Clics y tonos" switch mutes system sounds (`nvs_ext` key `sfx_on`).
- **Música (#94):** the synth renders 6 dB hotter (peak -5.2 dBFS; +8 to +10 dB at the DAC with the new stage), fades in and out instead of clicking, pauses while xiaozhi talks (notice "xiaozhi habla · música en pausa") and resumes 0.8 s after the conversation; - / + volume on the player.
- **Lock sound:** a short two-part latch click on PWR lock, our own procedural synthesis (`tools/sfx_lock_gen.py` -> `ab_sfx_lock.c`).
- **Reloj (#16):** while locked, PWR short cycles analog -> digital -> AOD -> analog.
- **PWR menu (#17):** hold PWR 1.5 s for Apagar / Reiniciar / Cancelar. Both actions stop Escuchar (queue kept on LittleFS), Música and the voice first. Apagar is ESP32-S3 deep sleep woken by PWR; no PMU writes; the AXP2101 hard cut-off stays as the emergency path.
- **Focus (#66):** Focus timer (1..60 min, pause/resume, end sound) and Respiración (4-7-8, Caja, Coherencia; 1..5 min; get-ready 3-2-1; guided circle; summary) replace the Próximamente stub.
- Alarm (#71) deferred.
- **Pre-flash gate:** also captures `ab_scenario_057.cpp` when present.
- App version `ai-buddy-launcher-0.5.7`. Not flashed.

## 0.5.6 - 2026-12-05 (Escuchar close-out, Ajustes Almacenamiento and gyro calibration)

- **Escuchar:** after the 4.5 s consent banner a compact "Estoy grabando" pill stays on top of every screen while the Escuchar screen is closed (drifts with the red dot). While recording, the hint line says when xiaozhi is listening or speaking (one mic, two readers). On stop, a local summary card shows duration, chunks ok/pending and size; with chunks still queued it shows "Sesión en cola" and "Reintentar ahora". Notion stays dry-run: `esc notion` prints the preview payload; nothing is written to Notion.
- **Ajustes > Almacenamiento (#67):** read-only LittleFS usage (used, total, free) and a Desglose page (Grabaciones = session being recorded, Cola = finished sessions waiting for the LAN upload, Otros = metadata and file system). No cleanup actions.
- **Ajustes > Giroscopio > Calibrar (#19):** guided two-step flow: one slow flat lap with a 24° tick ring, then 2 s still to measure the gz bias (restarts if it moves); result saved by the firmware in `nvs_ext` (`gyro_bias`, `gyro_nse`).
- **Pre-flash gate:** captures `ab_scenario_056.cpp` frames; allowlist reasons starting with `changed:` waive intentional redesigns of golden frames, listed in `report/gate-check.txt`.
- App version `ai-buddy-launcher-0.5.6`. Not flashed.

## 0.5.5 - 2026-12-05 (package A: flash size and heap guard)

- **Logs:** default log level is WARN; esp-lib-utils check logs are silent; launcher telemetry stays at INFO; check-failure errors in launcher code are kept.
- **Wi-Fi:** SoftAP support is off (the launcher is STA only).
- **Fonts:** Montserrat 14/18/22 are glyph-subset fonts generated by `firmware/launcher/tools/subset_montserrat.py` and stored in `firmware/launcher/lvgl-fonts/`; the pre-flash gate stages them. See `docs/plan/PLAN-055-fonts.md`.
- **Pre-flash gate:** `tools/scripts/heap-guard.py` fails the gate if minimum internal heap in simulator logs (or `HEAP_LOG` serial captures) drops below 40 KB. Serial captures stay private and are not committed.
- App version `ai-buddy-launcher-0.5.5`. Flashed to the factory partition and verify-flash succeeded on 2026-12-05 (America/Lima).

## 0.5.3 - 2026-12-05 (v6 device flow, not verified on hardware)
- **Shared ring (#90, #65 partial):** one selector widget for Home and every submenu. Main ring has 13 stops in approved order: Ajustes, Reloj, Uso, Música, Escuchar, Focus, Caras, Patio, Agentes, Desktop, MCP Apps, App Store, Juegos. Aprobar is a floating overlay on `lv_layer_sys()`, not a ring entry.
- **Gyroscope navigation (#91, #19 partial, #92):** QMI8658 polling (I2C 0x6B then 0x6A). While the device is lying flat, `gz` integrates at 24°/step with enter/leave hysteresis. Touch, bezel and BOOT keep working. Ajustes > Giroscopio: Activado (existing `gyro` key), Navegar apoyado, Tic por paso, Paso 24°, Calibrar (slow turn then 2 s still). New keys `gyro_nav`, `gyro_tick`, `gyro_bias`, `gyro_nse` do not rename or drop `gyro`.
- **Próximamente:** every destination that is not built yet opens a full screen (not a toast). Desktop items open the Sin hub card (no Mac hub in this build).
- **Submenus:** Agentes (16, v6 order, Hermes/Pana, Tu mascota last), Desktop (10), MCP Apps (9), Juegos (#95: Emulador slot first, then Pong, Echo, Radar del Dragón, Laberinto, Spinner, Burbujas, Tetris fácil, PokePET; generic shapes only), Focus (Focus + Respiración), Caras (#93: 17 stops = v4 + Grok Bot + 15 skins; NVS `face_style=3+n` maps frozen 0.5.2 pet ids, not the v6 display index; `face_style=2` still valid on the lock). Música player unchanged.
- **Agent office (#76 partial):** tap an agent opens PokePET mascot bars (Comida, Ánimo, Energía, Orden) and swipe pages Hablar / Encargos / Uso / Aprobar. xiaozhi tap no longer starts voice; short BOOT on that office (or tap Hablar) keeps the existing talk path.
- Host test `tests/gyro`. Factory size budget in `scripts/check-size.sh` aligned with ROADMAP (2.50 MiB); GNU `stat -c` is tried first so the gate works on Linux. Image **2,044,048 B** (77 % of 2.50 MiB, 49 % of the 4 MiB slot used), sha256 `b5f3f8eb329f82449a441acb6c63db27e34a529f9c5231e7f3cb615296e68cbc`. Built with Docker `espressif/idf:v5.5.5` (ESP-IDF v5.5.5). **Not flashed; IMU axis sign, flat detection and calibration need a human on the device.**
- Follow-up: `face_style=3+n` maps frozen 0.5.2 pet ids; Calibrar does not write NVS without IMU samples; Aprobar labels refresh on open; gyro disable drops the flat latch; agent office pet/name/stats no longer overlap. Próximamente / Sin hub re-align the title after the office card so it does not sit on the glyph.

## 0.4.2 - 2026-12-03 (voice, Wi-Fi hardening, weather, Música)
- **Voice:** native xiaozhi.me client in the launcher (WebSocket v1, Opus 16 kHz, MCP), reusing the activation in the shared NVS. Never logs the token. Long press on the Cara, BOOT short on Home, or ring > Agentes > xiaozhi opens it. Escuchando, Pensando, and Hablando drive the face.
- **Wi-Fi:** WPA3 SAE H2E and hunt-and-peck, no RSSI floor, directed probe of saved networks (hidden SSIDs and sleeping phone hotspots), retry backoff 30 s to 300 s, TX power 20 dBm, reason codes in the log (never the SSID), and clearer errors (2.4 GHz hotspot, WPA3-only, weak signal).
- **Location and weather:** IP geolocation (`ipwho.is`) sets the time zone; Arequipa (America/Lima, UTC-5) is the fallback. Before 0.4.2 the zone was fixed to UTC-5 and the weather was never shown. Open-Meteo current weather every 30 min. No GPS, no keys. The city appears only in Ajustes > Acerca de.
- **Digital clock:** weather icon and temperature now sit above the date.
- **Acerca de:** AI Buddy OS, created by Ignacio Velásquez (TheVeller). Page scrolls, shows location and third-party licenses.
- **Música:** new ring stop with four built-in tunes (three public domain, one original) rendered by a small synth. The voice assistant takes the speaker when you talk.
- **Idioma:** Ajustes > Idioma picks Español (default) or English. One string table (`ab_strings.def`, 107 strings), stored in `nvs_ext` key `lang`, whole UI follows (Ajustes, ring, lock Uso page, voice, Música, Wi-Fi errors, location line). Host test `tests/i18n`. The xiaozhi voice language will follow this setting later (`language_code()`).
- Common CA bundle instead of the full one. Image 1,775,968 B (96 % of the 1.75 MiB budget).

## 0.5.2 - 2026-12-05 (flashed on device)
- **Modo Escuchar UI & audio:** estado de puente (`/v1/health`) y cola offline en pantalla, manteniendo banner de consentimiento y punto rojo visible; silencio inicial de 200 ms y ganancia PGA +34,5 dB en ES7210.
- **Hub multiplataforma (`desktop-app/`):** base Tauri 2 con registro modular (`HubModule`), supervision automatica del puente local, soporte BLE (`tauri-plugin-blec`) y `docs/hub-architecture.md`.
- **Imagen:** `2,071,952 B` (79 % del presupuesto de 2,50 MiB, 50 % del slot de 4 MiB libre), boot limpio (`0 E (`).
- **Plan v5 (`docs/ROADMAP.md`):** 7 fases aprobadas, anillo principal de 13 entradas y submenus alineados con milestones e issues de GitHub.

## 0.5.0-0.5.1 - 2026-12-04 (flashed on device)
- **BLE NimBLE + Modo Escuchar:** servicio Omi de audio + linea NUS + emparejamiento LE SC con passkey; captura ES7210 -> Opus, almacenamiento LittleFS en particion `storage` (`#58`), formato ABEC v1 y cliente HTTP LAN RFC1918 con HMAC-SHA256.
- **RAM con BLE activo (`0.5.1`):** ajuste de buffer de dibujo y Wi-Fi estatico (`49,3 KB` heap interno minimo con BLE + Opus + LAN simultaneos, `#43`).

## 0.4.5-0.4.9 - 2026-12-04 (flashed on device)
- **Voz estable (`0.4.5`):** reconexion xiaozhi con backoff, causas claras en pantalla y pruebas de puente.
- **Caras v4 y estilos (`0.4.6-0.4.8`):** caras procedurales v4, selector de estilos en Caras, render por dirty boxes, sonidos propios sintetizados y `tools/host-preview/`.
- **Recursos (`0.4.9`):** DMA interno doble buffer, cache halo A8, `AbPerf v2` y ajuste Wi-Fi/PSRAM (`94,6 KB` heap interno minimo en voz+TLS).

## 0.4.0-lock2.1 - 2026-12-03 (safe-exit release; Asistente hidden)
- **Why:** on 2026-12-03 Ignacio tapped Asistente in lock2 and got stuck in xiaozhi (ota_0 marks itself valid; no safe exit exists until the Y-lite bootloader is flashed). Recovery was an otadata erase over USB.
- **Asistente is not registered** in this build (`AB_ENABLE_ASSISTANT=0`, `components/ai_buddy_apps/CMakeLists.txt`): the launcher shows Ajustes + Reloj only and no code path can reach ota_0. Y-lite variant: `-DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1` (needs the hardened bootloader flashed first).
- Handoff now arms the Y-lite token after its 300 ms delay, right before `esp_restart()` (`ab_boot_arm_handoff_token()`, no-op without `AB_BOOT_YLITE`).
- **Y-lite hook hardened** per Orca's review: partition table verified (MD5), geometry guard on otadata/factory, blank check first, whole-factory `esp_image_verify` before erasing otadata, erase result logged. Bootloader +1,008 B (20,912 -> 21,920 B). QEMU: `docs/QEMU-X9-RESULTS.md` (T1 to T8, B1). **Not flashed; 0x0 needs Ignacio's OK.**
- Image **1,345,728 B** (73 % of the 1.75 MiB factory budget), sha256 `8fb222cf70ba300c22eadc8b8ec07d5f9990a6ea40f71bd7550e148d1305adbb`, `scripts/check-size.sh` OK.

## 0.4.0-lock2 - 2026-12-03 (built, QEMU-tested, NOT flashed)
- Image **1,355,008 B** (was 3,237,328 B for lock1, -58 %), flash request kept in the private notes. Size per item: `docs/SIZE-REPORT.md`. Project rule "procedural first, size budget per partition" in `docs/ROADMAP.md` and `CONTRIBUTING.md`; `scripts/check-size.sh`.
- **Orca pre-flash review (OK-TO-ASK) applied:** rollback to xiaozhi uses `ota0-current-full.bin`; `ClockApp::pause()` and `resume()` (timers and eye canvas stop while the app is paused in background); double `create()` and `LV_EVENT_DELETE` guards on the lock face root; handoff now blanks otadata first (`ab_boot.c`, design X, QEMU-tested: `docs/QEMU-X8-RESULTS.md`).
- **SWE Bot review applied** (#5, #12 to #15): no fake time before SNTP (`--:--` / `--` placeholder on both clock faces and no status bar time until valid); the 0.6 base builds from a clean clone (`tools/restore-brookesia.sh`: upstream commit + two patches, no `type: local` lock entry); the clock redraws only what changed, the eyes timer is event-driven (period from the next keyframe, idle stop) and the 208 KB eye canvas is freed when leaving the face, on pause and on destroy; `nvs_ext` write failures are returned and shown in Ajustes; weather SUN shows no cloud. 0.8 scaffold: `CONFIG_ESP_TLS_INSECURE` and `SKIP_SERVER_CERT_VERIFY` off, spec notes that the RAM PASS was measured with the HALs off.
- Fonts: digits 2 bpp with `-`, Hanken 4 bpp, both uncompressed (RLE compression garbles glyphs with 2 LVGL draw units, found in QEMU), `tools/gen_fonts.sh` regenerates all from `tools/fonts/`.
- #8 universal PWR exit prototyped **in QEMU only**: design X (in the image) and design Y-lite (`firmware/launcher/ylite/bootloader_components/ab_exit`, not in the image, needs a bootloader review before 0x0).
- QEMU (harness `qemu/launcher-lock2-qemu-harness.patch`, about 410 s scenario): 19 frames in `docs/renders/lock2-0.6/` (contact sheet included), no panic, internal free 136 KB (min 96 KB), main stack 8.3 KB free. Clean-clone build (`restore-brookesia.sh` + docker) gives the same size, 1,355,008 B (not bit-identical: the app descriptor embeds build time and path). Residual: the Brookesia status bar shows its default `00:30` until the first valid time (no hide API); Reloj itself shows `--:--`.

## 0.4.0-lock1 - 2026-12-02 (built, QEMU-tested, NOT flashed, superseded by lock2)
- Base: **Brookesia 0.6 fallback** (`brookesia_core` 0.6.0-beta2, ESP-IDF 5.5.5). The 0.8 spike is no-go on table Q (spec section 14, #42).
- New app **Reloj** (refs #12 #13 #14 #15): analog B/W clock or digital clock (Montserrat SemiBold 150 px), tap toggles clock and robot eyes, long press plays laugh, wink, joy hop, look-around. Idle loop blinks and wanders. Default mood is the soft smile; tired and angry stay available as secondary moods.
- **Ajustes > Reloj**: Analógico | Digital, Segundos on/off, stored in `nvs_ext` (`clk_style`, `clk_sec`; launcher-only partition) with a RAM cache.
- Digital face: date MM·DD only after SNTP sync; weather icon and temperature only when the bridge sends them (hidden otherwise); AOD variant drops colour, temperature and seconds.
- Ajustes menu rows 64 -> 56 px so 5 rows stay inside the circle.
- Image: 3,237,328 B (22% of the 0x3f0000 slot free), sha256 `86311f4160a3f6234fd4ebe5c3070e72fd423b8136e05a5c0df87ee2d924ae9e`.
- QEMU (harness `qemu/launcher-lock1-qemu-harness.patch`): 16 frames in `docs/renders/lock1-0.6/`, no panic, no heap-corruption report with comprehensive poisoning; internal free 116 KB (min 78 KB) after the scenario.

## 0.3.0-base2 - 2026-12-02
- **Flashed to `factory` at 0x410000 and booting OK on 2026-12-02 at 20:15** (verify-flash passed, otadata erased so the device boots the launcher; one clean boot, no panic, Wi-Fi connected, screen and touch up; main-stack high-water mark leaves 7.9 KB of 12 KB free).
- Fix: main task stack 3584 B -> **12288 B** (`CONFIG_ESP_MAIN_TASK_STACK_SIZE`), plus a high-water-mark log line.
- Image: 3,123,872 B, sha256 `2c12fd6c444b4efbb600303d3e57864a9bbd31722f4470d889cd644c066eef38`.
- Pre-flash review by Orca (B4 FINAL): OK-TO-ASK. Plan A (factory only) executed. Plan B (xiaozhi `ab1` in ota_0) pending a separate OK.

## 0.3.0-base - 2026-12-02 (bootloop, replaced)
- Added: Ajustes (Wi-Fi shared with xiaozhi via NVS, brightness, volume, About), round status bar, navigation, SNTP clock for Lima, flash worker task, fixes from the B1/B2/B3 reviews.
- **Root cause of the bootloop:** the main task stack was the default 3584 B but the `app_main` frame is 0x920 B because the Brookesia Stylesheet is built on the stack. The overflow corrupted the heap and surfaced as `assert block_trim_free`. Reproduced in QEMU ("stack overflow in task main" with poisoning). Earlier suspect (`SPIRAM_MALLOC_RESERVE_INTERNAL`) was wrong.
- Why reviews missed it: B1-B3 were static diff reviews; the stack size is not in the diff and the frame size only exists in the compiled output. Lesson: run every image in QEMU before asking for a flash OK.
- Image sha256 `46913fb8f8503b0531582eda70aab7a0d63abea3a1400a48cc07ced34d51b4fb`. Flashed once, looped, rolled back to xiaozhi.

## 0.2.1-q - 2026-12-02
- Real agent logos as pixel-art icons (`tools/icons-v021`).

## 0.2.0-q - 2026-12-02
- Roster Pana, Grok Bot, Cue, Instinct, OpenBot, Orca, T3 Code. "Hablar" uses `nvs_ext`. Hanken Grotesk fonts. Council L1 fixes. Not flashed.

## 0.2.x baseline - 2026-12-02
- Build B: minimal Brookesia phone launcher for the 1.75C on partition table Q.

## xiaozhi 2.5.2-ab1 - 2026-12-02 (built, not flashed)
- BOOT held 3 s then released returns to the factory launcher; early `MarkValid`; single-slot OTA guard; `Reboot` waits for GPIO0 high.
- Image sha256 `35b08afe1c70e4e9b4fc9003c3fedd0119ea7559732522753a157682f5d99f85`.

## Infrastructure
- 2026-12-02: partition table Q (32 MB), bootloader built with a 32 MB header, full flash backup taken (kept outside the repo).
- 2026-12-02: voice bridge xiaozhi.me <-> Grok Bot.
