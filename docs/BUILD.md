# Build

Everything builds in Docker; nothing is installed system-wide.

| Target | Image | ESP-IDF |
|---|---|---|
| Launcher (`firmware/launcher`) | `espressif/idf:v5.5.5` | 5.5.5 |
| xiaozhi (`ab1`) | `espressif/idf:v6.1.1` | 6.1.1 |

## Launcher

```sh
# Put an unmodified brookesia_core 0.6.0-beta2 in firmware/launcher/components/ first (docs/UPSTREAMS.md)
docker run --rm -v "$PWD":/w -w /w/firmware/launcher espressif/idf:v5.5.5 bash -lc '
  source /opt/esp/idf/export.sh &&
  idf.py set-target esp32s3 &&
  idf.py build'
```

Result: `build/esp-brookesia.bin` (project name is still `esp-brookesia`; the app version is in `version.txt`, e.g. `ai-buddy-launcher-0.3.0-base2`).

Rules that bit us:
- `sdkconfig.defaults` is the source of truth; `sdkconfig` is generated and not tracked.
- Keep `CONFIG_ESP_MAIN_TASK_STACK_SIZE=12288`. The default 3584 B overflows in `app_main` (see CHANGELOG 0.3.0-base).
- The image must stay under the 0x3f0000 (4,128,768 B) slot. 0.3.0-base2 is 0x2faaa0 (24% free).
- Header: flash size 32 MB, DIO, 80 MHz.

## xiaozhi ab1

```sh
git clone https://github.com/78/xiaozhi-esp32 && cd xiaozhi-esp32
git checkout 49b4380b3faa0ceadd28a3e78aaf0f311c46c57e
git am /path/to/ai-buddy-fw/firmware/xiaozhi/0001-*.patch
cp /path/to/ai-buddy-fw/firmware/xiaozhi/partitions-v2-ai-buddy-32m.csv partitions/v2/ai-buddy-32m.csv
docker run --rm -v "$PWD":/w -w /w espressif/idf:v6.1.1 bash -lc '
  source /opt/esp/idf/export.sh &&
  python scripts/release.py esp32-s3-touch-amoled-1.75 -c config-aibuddy.json'
```

`config-aibuddy.json` (added by the patch) selects the 1.75C board, 32 MB flash and partition table Q.
The exact `release.py` invocation was reconstructed from the repo layout; confirm against `scripts/release.py --help`.

**Do not use `idf.py flash` or any `merged-binary.bin`**: on table Q, IDF would put `xiaozhi.bin` in `factory` (0x410000).
Flash offsets are always given by hand (docs/FLASH-AND-ROLLBACK.md).

## Images and checksums

Binaries are not in git. After a build, record them:

```sh
cd dist && shasum -a 256 *.bin > SHA256SUMS   # run where the binaries are; commit only SHA256SUMS and IMAGE-INFO.txt
```
Binaries will be published as GitHub Release assets and checked with `shasum -a 256 -c SHA256SUMS`.
