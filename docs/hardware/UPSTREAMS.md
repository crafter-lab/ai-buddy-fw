# Upstreams and what is vendored

Our own code is tracked as source (launcher) or as patches (xiaozhi, QEMU harness). Upstream checkouts are **not** committed.

| Upstream | Pinned | Where it lived on the dev Mac | How we track it |
|---|---|---|---|
| [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) | `49b4380b3faa0ceadd28a3e78aaf0f311c46c57e` (v2.5.2, "ci: add manual full-matrix firmware release workflow (#2302)") | `work/xiaozhi-175c-es*`, `src/xiaozhi-esp32` | `firmware/xiaozhi/0001-*.patch` applies on the pin |
| [espressif/esp-brookesia](https://github.com/espressif/esp-brookesia) `brookesia_core` | version `0.6.0-beta2`, commit `5794458c96cad0f8ea639f67351d0ecca9b54500` (2025-10-28), directory `core/brookesia_core` (git tree `e8aeefc59ccfe2e953e127b9005c944d2273ba29`) | `work/launcher-175c-q-min/components/brookesia_core` (472 files, 47 MB) | **Not tracked, rebuilt by script**: upstream commit + `firmware/launcher/patches/0001` (Waveshare 1.75C variant) + `0002` (slim default stylesheet). `bash firmware/launcher/tools/restore-brookesia.sh` |
| LVGL | `lvgl/lvgl 9.5.0` | IDF component manager | `firmware/launcher/main/idf_component.yml` + `dependencies.lock` |
| Waveshare BSP | `waveshare/esp32_s3_touch_amoled_1_75c ^3.0.0` | IDF component manager | same |
| [waveshareteam/ESP32-S3-Touch-AMOLED-1.75C](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C) | `c2f5ee1` (factory firmware 20261031) | `src/ws-amoled-175c` | reference only |
| [waveshareteam/ESP32-S3-Touch-AMOLED-1.75](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75) | `5481619` | `src/ws-amoled-175` | reference only |
| [espressif/esp-brookesia](https://github.com/espressif/esp-brookesia) master | `a97deb2` | `src/esp-brookesia` | reference only (its layout no longer has `core/brookesia_core`) |
| xiaozhi MCP pipe ([78/mcp-calculator](https://github.com/78/mcp-calculator)) | unmodified `mcp_pipe.py` | box `/home/box/xiaozhi-bridge` | copied into `bridge/xiaozhi-bridge/` (small) |

## Restoring brookesia_core

`brookesia_core` is not in the IDF component registry (the registry only has the later `esp-brookesia` 0.5.x line) and upstream master no longer has `core/brookesia_core`, but the commit above still has it. A clean clone therefore does:

```sh
bash firmware/launcher/tools/restore-brookesia.sh   # clones espressif/esp-brookesia (blobless), checks the tree id, applies patches/*.patch
```

The earlier note "unmodified copy" was inexact: the dev tree was upstream `5794458` plus 14 modified files (the Waveshare 1.75C variant, now `0001`). `dependencies.lock` no longer carries a `type: local` entry for it (the component comes from `components/`, which is git-ignored). No tarball in a Release is needed.

## Not included on purpose

- `research/pana-companion`, `research/ws-amoled-175-brookesia`, `research/logos`: third-party material with its own licenses and brand assets.
- `src/ai-buddy-amoled175c-firmware`: an older separate git repo (planning and an audit; it also holds device backups). Left where it is.
- `qemu-tools/`: prebuilt `qemu-xtensa` (esp_develop_9.2.2_20260417), 71 MB of binaries. The Docker image ships its own QEMU.
- `work/*` build trees (12 GB, include `build/` and `managed_components/`) and the other launcher variants (`launcher-175c`, `-p32`, `-q`, `-dbg`, `-base2` is identical to `-q-min`).
