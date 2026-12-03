# QEMU harness

Purpose: run every image under `qemu-system-xtensa` (Espressif fork, shipped in the `espressif/idf` image under `/opt/esp/tools/qemu-xtensa`)
before asking for a flash OK. This is how the 0.3.0-base stack overflow was reproduced and the base2 fix verified.

## Files
- `qemu/run.sh <build_dir_rel_to_/w> <seconds> <out_name> [app.bin]`: builds a 16 MB flash image (bootloader + `pt-qemu.bin` + app at 0x410000 = factory) and runs QEMU headless with octal PSRAM (`PSRAM=8M` default). Output goes to `/w/qemu-run/<out_name>`.
- `qemu/pt-qemu.csv`: partition table used by QEMU (16 MB flash).
- `qemu/fbdecode.py`: decodes framebuffer dumps the harness prints to the log into PNGs.
- `qemu/launcher-qemu-harness.patch`: patch on `firmware/launcher` adding a virtual 466x466 RGB565 LVGL display, scripted touch scenario (`main/ab_qemu.*`), skipping PMU/Wi-Fi.

## Running
```sh
docker run --rm -v "$PWD":/w -w /w espressif/idf:v5.5.5 bash /w/qemu/run.sh work/launcher-base2/build 60 base2.log
```
(`run.sh` expects `/w/qemu-run/pt-qemu.csv`; copy `qemu/pt-qemu.csv` there.)

## What QEMU covers, and what it does not
Covers: boot, panics, stack overflows and heap corruption (build with heap poisoning), the Brookesia UI flow, NVS/flash worker logic.
Does **not** cover: the CO5300 panel, CST9217 touch, AXP2101, Wi-Fi, audio. Anything after `LCD panel create success` on real hardware is only checked on the device.

Pass criteria used before flashing: no panic or reboot over 60 s, high-water-mark line printed, no heap-corruption report in the scenario run.
