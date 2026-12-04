# Host preview (faces and skins, no QEMU)

Compiles LVGL and the face drawing code natively (headless, 466×466 round, RGB565, PARTIAL render with 50-row strips and the same rounder as the device) and writes PNGs. About 0.06 s per frame (QEMU: 10–15 min per round). The first run builds LVGL (about 3 s with `-j`), then it is cached in `build/`.

```
tools/host-preview/preview.sh <v4|grok|mine|skin:<id>> <mood|all> [t_ms] [-m mood_ms] [-b blink_ms] [-o dir] [-l level] [-w live_ms]
```

- Moods: `reposo parpadeo feliz risa escuchando pensando hablando sueno sorpresa triste guino amor decidido confundido concentrado celebrando`, or `all`.
- Live (no `t_ms`): `-w` ms (default 900) of virtual time after the mood change. The phase of the breathing cycle depends on `-w`; the QEMU gallery frames are live and sit at an arbitrary phase.
- Frozen (with `t_ms`): `ab_lockface_debug_at(t_ms, mood_ms, level)`. `t_ms` = animation clock, `-m` = ms since the mood change (default 2000), `-b` = ms since a blink started. Examples: the 260 ms Grok blink `preview.sh grok reposo 1000 -b 95`, the three dots `preview.sh grok pensando 300`, the morph `preview.sh grok pensando 0 -m 70`.
- Output: `<dir>/<style>-<mood>[-t..-m..-b..].png` (default dir `.`). The page dots and the voice ring belong to the lockscreen, not the face, and are not drawn.

## Inputs (nothing private lives in this repo)

| Variable | Default | What |
|---|---|---|
| `LVGL` | `~/build/ai-buddy-fw/work/wt-047/managed_components/lvgl__lvgl` | LVGL sources of the firmware build |
| `SDK_H` | `.../wt-047/build/config/sdkconfig.h` | its `CONFIG_LV_*` lines become the LVGL config (RGB565, SW draw), so the blending is the device's. Only the OS (FreeRTOS → none) and the allocator (custom → libc) are swapped |
| `OVERLAY` | `~/build/ai-buddy-private/overlay-lock3/components/ai_buddy_apps` | the private overlay: its `*.c` (skins, private faces) are compiled in by path. Without it only the public faces and pets are available |

## Check against QEMU

`compare.py <preview.png> <qemu.png>` (pillow + numpy) diffs pixel by pixel, excluding the page-dot rows. Frozen frames and static skins are identical to QEMU (0 differing pixels). A live frame is identical when the phase matches (v4 reposo: `-w 2150`).

QEMU stays only for the final check before flashing.
