# Control (device-agnostic remote control)

Status (0.6.2-a, 2026-12-06): **in the firmware build** (`AB_REMOTE` ON by default; BLE HID only starts while Control is open). Ring > Desktop > **Control** (UI default code `control`; alternate labels `remotes` = "Mandos" and `remote_control` = "Control remoto" tracked for Ignacio's final choice). Backed by an extensible target device registry (`ab_rc_target_t` in `ab_remote.h` / `ab_remote.c`, English identifiers: `hy300`, `android_tv`, ready for additional devices). **HY300 hardware test is BLOCKED** (external projector not connected at the Mac; opening Control to verify Bluetooth handoff with the Hub does not require the projector).

## What the projector accepts (sources, read 2026-12-05)
- Stock remote on HY300 and most HY300 Pro: **infrared**, NEC, address 0x00; Pro+/Ultra ship a Bluetooth air-mouse remote
  (hy300.pro, «HY300 Projector Remote App», updated Sep 2026; «HY300 Projector Remote», 2026).
- Bluetooth keyboards/mice: works on some units (video demo pairs a phone HID app with an HY300 Pro and drives menus, back,
  home and pointer: youtube.com/watch?v=gRXq_EZSZxA), but several sellers say BT is audio-only on their firmware (hy300.pro).
  **Only the real projector can answer this for Ignacio's unit.**
- USB mouse/keyboard always works (Android HID), which confirms the HID usages below reach the UI once a link exists.
- IR codes (NEC addr 0x00): Power 0x14, Mute 0x01, Mouse 0x82, Up 0x03, Down 0x02, Left 0x0E, Right 0x1A, OK 0x07, Back 0x5C,
  Options 0x13, Home 0x48, Vol− 0x58, Vol+ 0x0B (github.com/irplus-remote/irplus-codes.github.io/issues/666, Arduino decode).

## Design
- BLE HID (HOGP) with one report map: keyboard (ID 1: arrows, Enter), consumer (ID 2: AC Back 0x224, AC Home 0x223,
  Menu 0x40, Vol 0xE9/0xEA, Mute 0xE2, Play/Pause 0xCD, Power 0x30), mouse (ID 3: 3 buttons, X/Y/wheel). Android maps these
  through Linux hid-input + `Generic.kl` to DPAD_*, ENTER, BACK, HOME, MENU, VOLUME_*, MEDIA_PLAY_PAUSE, POWER.
- Gestures (`ab_rc_map`): D-pad mode: bezel/gyro ring step = right/left (double tap switches to up/down), tap = OK, swipe up/down
  = up/down, swipe left = menu. Everywhere: swipe right = back, long press = home, side button = play/pause. Volume mode: ring =
  volume, tap = mute. Pointer mode (Trackpad/Puntero): finger delta with `ab_rc_accel` → mouse reports, tap = click.
- IR (optional): external 940 nm LED + transistor on a free GPIO through RMT at 38 kHz. Needed for **Power ON** (HID cannot
  wake a projector in standby) and as fallback if the unit refuses BT HID.

## Verified on the host (`make -C host-test`)
Report map well formed (hid-tools parse: input reports 1/2/3 = 8/2/4 bytes + ID), press/release reports, pointer splitting,
gesture map, acceleration, NEC frames equal the published decodes (e.g. Power 0xEB14FF00), NEC timing 67.5 ms.

## Only on the real projector
Whether it pairs with a BLE HID peripheral at all; which of BACK (consumer) or Escape it honours; pointer speed; that HOME
leaves apps; latency; IR range and angle from the LED module; coexistence with the Hub link (NimBLE max connections 1 → 2).

## Integration as shipped (0.6.0-d)
- Own NimBLE host in `ab_remote_esp.c` (not shared with the Escuchar/Hub server, so `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` stays 1):
  HID 0x1812 + Battery 0x180F + Device Information 0x180A (PnP ID), name "AI Buddy Control", appearance 0x03C0 (Generic HID),
  Just Works + bonding + LE Secure Connections.
- One owner of the radio at a time: opening Control yields the idle/connected hub link (refused only while an Escuchar audio
  stream is active); when Control closes, `hub_task` resumes reconnect advertising automatically.
- Target registry (`ab_rc_target_count` / `ab_rc_target_at` / `ab_rc_target_find`): active target shown in the header (`CONTROL · <target>`),
  tapping the header cycles targets, and the Hub can pass optional `t=<target_id>` on `@rc`.
- RAM: start refused below 40 KB + 16 KB internal free; the serial log prints `BLE HID up: int free A -> B, min C`.
- UI (`components/ai_buddy_apps/ab_mando_ui.cpp`): Flechas (D-pad + OK), Volumen (+/−, play/pause, menu, mute), Puntero
  (trackpad: drag = mouse, tap = click). Everywhere: swipe right = Back, hold = Home. Exit: left-edge back or PWR.
- `-DAB_REMOTE=OFF` builds without it (the app then says "Mando no incluido en esta build").

## Test on the projector (needs Ignacio + the HY300)
1. Ring > Desktop > Mando HY300: status "Empareja \"AI Buddy Mando\"".
2. HY300 Settings > Bluetooth / Remote & accessories > pair "AI Buddy Mando". Expect "Conectado al proyector".
3. Arrows/OK move the launcher focus; swipe right = Back; hold = Home; Volumen; Puntero moves a cursor.
4. If it never appears or pairs but ignores keys: that firmware is BT-audio only → IR LED module fallback (below).
