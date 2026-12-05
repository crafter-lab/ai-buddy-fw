# Brookesia 0.8 spike (ab_super)

Spike of esp-brookesia 0.8 "System Super" for the 1.75C round board (refs #4, #42).
Derived from `examples/system/super` of espressif/esp-brookesia at `708bf2e`
(Apache-2.0, upstream headers kept). Only our deltas live here.

## What is in here

| File | Purpose |
|---|---|
| `main/main.cpp` | upstream main + `AB_HEAP` logs + QEMU scenario (home, settings, swipe-home, Asistente, swipe-home) |
| `main/asistente_app.*` | native IApp "ai.buddy.asistente": JSON UI, XiaoZhi via AgentManager (refs #6) |
| `main/ab_qemu_display.*` | QEMU-only 466x466 HAL display: PSRAM framebuffer, fake esp_lcd handles, FB dump to UART |
| `partitions_ab_q.csv` | table Q layout (factory 0x3f0000 at 0x410000) with assets split into model + littlefs_data |
| `sdkconfig.defaults.ab` | 32 MB flash, custom table |
| `sdkconfig.defaults.qemu` | `CONFIG_AB_QEMU=y`, UART console, real display/audio/power/wifi HAL off |
| `sdkconfig.defaults.trim` | size-trim experiment (-Os, fewer Montserrat sizes, WARN logs) |
| `tools/buildq.sh` | Docker build (espressif/idf:v6.1.1) |
| `tools/qrun-gdb.sh` | QEMU run with the gdb shim for `rtc_clk_bbpll_add_consumer` |
| `tools/pt-qemu16.csv` | QEMU-only 16 MB table (factory 6 MB) |

## Reproduce

```bash
git clone https://github.com/espressif/esp-brookesia && git -C esp-brookesia checkout 708bf2e
cp -r esp-brookesia/examples/system/super esp-brookesia/examples/system/ab_super
cp -r firmware/brookesia08/* esp-brookesia/examples/system/ab_super/
cp firmware/brookesia08/tools/* .    # buildq.sh, qrun-gdb.sh, pt-qemu16.csv next to esp-brookesia/
docker run --rm -v "$PWD":/w -w /w espressif/idf:v6.1.1 bash /w/buildq.sh
# QEMU (needs qemu-out/pt16.bin built from pt-qemu16.csv with gen_esp32part.py)
docker run --rm -v "$PWD":/w -w /w espressif/idf:v6.1.1 bash /w/qrun-gdb.sh 600 run
python3 qemu/fbdecode.py qemu-out/qemu-run.log out --swap
```

Results and verdict: `docs/hardware/OS-BASE-SPEC.md` section 14. Renders: `docs/design/qemu-0.8/`.
