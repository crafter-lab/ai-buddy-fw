# Remote (Mando): the AI Buddy as a remote for the HY300 projector

Status: logic + host tests on `phase2/hub`; ESP glue written, not compiled, not flashed. Opt-in build flag `AB_REMOTE`.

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

## Integration (2.0-c)
1. Raise `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` to 2 (RAM cost to measure).
2. Append `ab_remote_gatt_svcs` to the GATT table in `ab_escuchar_ble.c`, add Battery 0x180F + DIS PnP ID, appearance 0x0180.
3. Desktop › Trackpad / Puntero + new «Mando» stop drive `ab_remote_hid_action` / `ab_remote_hid_mouse`.
