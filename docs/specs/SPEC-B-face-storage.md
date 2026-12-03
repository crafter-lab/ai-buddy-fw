# Spec B — Lock face, budgets and Almacenamiento

Tab 2 · ESP32-S3-Touch-AMOLED-1.75C · ESP-IDF 5.5.5 · LVGL 9 · table Q

Status: proposed decisions and acceptance tests. Begin after the safe-exit evidence in Spec A. Build and emulate only. Keep the default release public and Asistente hidden.

## #48 · Flash budget for the playful face and digital clock

**DECISION: yes, keep the procedural face and the subset digital font in factory, subject to the measured gates below.** The issue describes an unwired prototype. In lock2.1 the public implementation is already in `ab_lockface.c` and wired through Reloj; measure that implementation in the real release build. Preserve two LVGL draw units with uncompressed glyphs. Use the existing Montserrat-SemiBold 150 px, 2 bpp digits, colon and hyphen. Hanken supplies date, temperature and smaller secondary text, including `·` and `°`. Keep the invalid-time placeholder, hide unavailable weather, and keep color weather and temperature off in AOD.

| Item | Flash baseline and acceptance budget | Runtime PSRAM gate |
|---|---|---|
| Complete public factory image | 1,345,728 B known lock2.1 reference; use a fresh paired baseline. Max **1,835,008 B**, slot 4,128,768 B. Record candidate minus baseline and headroom. | Record internal and PSRAM free, minimum and largest usable block. Include Home, clock, face, return and Settings. |
| Public face and clock code, before fonts | Record linked flash text + rodata for `ab_lockface.c` and `ab_clock_app.cpp`. Proposed max **32 KiB** combined. | Current face canvas is 400 × 260 RGB565, 208,000 B before stride padding. Gate at **216 KiB** for the single face canvas, freed off-face. Clock uses no face canvas and no full-screen face buffer. |
| Large digital font | Lock2 recorded about 22.7 KB. Gate linked flash at **24 KiB** for `ab_font_digits_150.c`. Also report the shared Hanken 22/30 linked bytes once. | **0 B** dedicated PSRAM font copy. Report PSRAM contention from the existing renderer through the whole-scene checks. |
| Private face replacement | Measure local opt-in factory image and its delta vs public with matched flags. Apply the same factory hard and budget limits. Report linked face code and whole-image delta in the private run record. | **0 B** private canvas and no steady-state per-frame allocations from the face backend. Proposed added live PSRAM max **16 KiB** above the clock-only control. |
| Almacenamiento | Record whole-image and linked component delta on its own step. Full image remains within factory budget. | Fixed-size snapshot and bounded UI lifetime. Open/close loop uses the same heap recovery gate as the face. |

Measure linked sections with IDF `size-files`, the app map and actual `check-size.sh` output. Keep object bytes distinct from image alignment and shared dependencies. On the QEMU heap run, record capability-specific free/minimum/largest-block values and tracked face allocations at settled checkpoints. Under the same warm state, compare before and after 30 Home/Reloj/face or Settings cycles. Require ≤2 KiB loss in each of internal RAM and PSRAM and ≥40 KiB free internal at idle.

**Close with:** B1–B4 and the public map/heap data showing the playful animations, font and budget pass at the same SHA. Private acceptance is B5–B6 and can be reviewed locally.

## #61 · PSRAM budget and skin format

**DECISION: procedural-first, with a provisional 128 KiB incremental PSRAM ceiling for the one foreground game's scene.** Use a versioned skin descriptor with a local skin ID, original palette, bounded primitive lists and named pose/animation parameters. Render primitives with LVGL. Use zero sprite cache by default. If profiling proves a cache necessary, bound it to two RGB565 tiles of at most 128 × 128 (65,536 B of pixels total before padding). The 128 KiB includes those tiles, stride, staging and scene state. Allocate in PSRAM, account for concurrently live allocations and free them on exit. An allocation failure falls back to direct procedural drawing or a simpler supported pose. Package bytes and script runtime memory get their own measurements in #60.

**Close with:** B9 on the representative skin and Echo prototype, while the launcher remains resident. Record peak incremental usage, largest free PSRAM block, internal idle and post-exit recovery. Ignacio ratifies or revises the provisional ceiling with those numbers. Use the board to establish frame rate.

## #59 · First mascot skins

**DECISION: ship an original neutral mascot plus one agent skin selected by Ignacio.** Use the neutral skin as the default and as the fallback for unknown or removed IDs. Both skins share the same poses and renderer. The first agent and its visual identity stay pending Ignacio's selection.

**Close with:** Ignacio chooses the agent and approves the two original designs on a 466 × 466 preview sheet. B9 demonstrates skin switching, fallback and restore after restart. Record art provenance with the package.

## #60 · Package tier for the mascot and Echo

**DECISION: on-device Script for both.** The mascot's state and Echo's input/game loop run locally. Allow the bridge to deliver optional mascot activity through the same app API. Persist state through the quota-bound runtime API. Echo can consume the eventual calibrated IMU input (#47). Preserve the system Home gesture and a single foreground app. Use the planned Store script runtime and its separate PSRAM heap quota once available.

**Close with:** B9 on signed test packages in the future Store/runtime. Record peak script heap separately from the graphics ceiling, demonstrate install/open/close and Home, then cold start with the bridge offline. Ignacio records the tier decision. Runtime, package plumbing and games are outside this build.

## Private Watt-face overlay

1. Add a generic opt-in backend at the public face lifecycle boundary. Use a proposed CMake flag `AB_PRIVATE_FACE=1` with explicit adapter presence validation and a default-off build. Exclude private adapter files from the normal source glob. The public branch continues using its in-tree procedural face.
2. Stage only the private source and adapter required by the build under `~/build/ai-buddy-private/watt-face/overlay/components/ai_buddy_apps/`. Keep the private root and staging/output directories owner-only (0700), outside Git. Consult the private notes in place. Keep the backend implementation, art, measurements, firmware, frames and contact sheet local.
3. Bind the adapter to create/show, mood and look updates, hide/close and LVGL parent deletion. Use one live backend per face. Reenter after hide/release without orphaned timers. Pause/close/Home stops its activity and releases its resources. On a failed create, show the public face or clock. Probe idle, blink, joy, surprise, sleep and gaze in QEMU through the generic interface.
4. Use a fresh private build label and `umask 077` with `wtbuild.sh`. The helper applies the overlay after worktree sources to `work/wt-<label>`. Confirm owner-only scratch and move it into the private root after checks. For private QEMU rendering, use the isolated runner below so the merged image, logs and captures are created under the private root.

## Ajustes > Almacenamiento

- Add a row and a back-navigable page in the existing Spanish settings UI. Fit six menu rows using the existing scroll container and keep the bottom row tappable within the round display. Show **Flash** total from the ESP flash API and the table's allocated bytes (sum the bounded, valid partition entries), then show named capacities for factory, ota_0, assets and storage. Present allocations as reserved capacity. Unpartitioned bytes can include bootloader/table space.
- Show storage used and total from the current filesystem owner when counters are available. For an already-mounted SPIFFS `storage`, use `esp_spiffs_info("storage", …)`. Label filesystem total separately from raw partition capacity. On the unmounted table Q partition, display the 16 MiB capacity and “Uso no disponible”. Missing partition (including standard 16 MiB QEMU), unknown filesystem, inconsistent counters or provider failure gets a clearly labeled unavailable state. Only a measured zero displays as zero used.
- Take a small snapshot using the existing internal-stack flash worker and pass bounded numbers/status to LVGL. Request on entering the page. Keep the result valid across immediate Back or repeated opens, with a loading or unavailable state on queue failure. The page does no mount, format, erase, scans of raw data, persistence, or NVS/OTA mutation. Assets has no assumed filesystem-used value.

## Files for the builder

| File | Work |
|---|---|
| `firmware/launcher/components/ai_buddy_apps/{CMakeLists.txt,ab_lockface.c,ab_lockface.h}` | Default-off generic backend and file selection, face lifecycle and public fallback. Add the SPIFFS dependency only for the information query if required. |
| `firmware/launcher/components/ai_buddy_apps/ab_clock_app.cpp` | Reuse its normal Reloj entry, preview/pause/close. Adjust lifecycle only if the backend requires it. |
| `firmware/launcher/components/ai_buddy_apps/{ab_settings.cpp,ai_buddy_apps.hpp}` | Settings menu, page, bounded layout and lifetime. |
| `firmware/launcher/components/ai_buddy_apps/{ab_system.cpp,ab_system.hpp}` | Read-only flash/storage snapshot on the existing worker, with explicit unavailable states. |
| `firmware/launcher/tools/gen_fonts.sh` and `firmware/launcher/components/ai_buddy_apps/fonts/ab_font_digits_150.c` | Measure first. Change/regenerate only if necessary. Preserve no-RLE and glyph coverage. |
| `qemu/launcher-lock21-qemu-harness.patch` | Keep the public scenario and add storage-state and heap scenarios using test-only input data. Allow generic backend stimulus with the private fixture. Adapt patch hunks after source changes. |
| Under `~/build/ai-buddy-private/watt-face/` only | Overlay adapter and files, private QEMU runner, private state controls, build/capture outputs and contact sheet. |

## Ordered build and capture

1. Build the paired baseline from before this tab's changes. Check the public face and font sizes and perform the public face QEMU scenario. Wire the generic backend and verify the private opt-in in isolation.
2. Capture the private face and verify cleanup. Then implement Almacenamiento and capture page navigation and usage states. Rebuild both release variants after storage lands using fresh labels. Run `check-size.sh` after every release and every QEMU build, including fixture variants. Keep the results for both with and without the overlay.
3. Review budgets and output. Report only public frames and public size numbers beyond the private workspace. Record the private acceptance outcome for Ignacio without attaching private material.

`WT` is the absolute worktree path, `BASE` the checkout of the parent SHA before this tab's changes, `B="$HOME/build/ai-buddy-fw"`, and `P="$HOME/build/ai-buddy-private/watt-face"`. Suffix labels when repeating. Use separate paired public runs for the before/after storage delta, or record the interim public image explicitly.

```sh
env -u OVERLAY -u YLITE_BL "$B/work/wtbuild.sh" "$BASE" specb-base
env -u OVERLAY -u YLITE_BL "$B/work/wtbuild.sh" "$WT" specb-public
env -u OVERLAY -u YLITE_BL "$B/work/wtqemu.sh" "$WT" specb-public 900
bash "$WT/scripts/check-size.sh" "$B/work/wtq-specb-public/build/esp-brookesia.bin" factory
bash "$WT/scripts/check-size.sh" --sources
(umask 077; env -u YLITE_BL OVERLAY="$P/overlay" "$B/work/wtbuild.sh" "$WT" specb-private -DAB_PRIVATE_FACE=1)
```

For private QEMU, make an owner-only copy of `wtqemu.sh` at `$P/wtqemu-private.sh`. Point its build root and both Docker `/w` mounts at `$P/qemu`. Seed that root's `work/launcher-opt` from the clean public build template, excluding `build`; copy the public `qemu-tools/run-lock1.sh`, `qemu-run/pt-qemu.csv` and `qemu-run/fbdecode.py` into their equivalent paths there. Redirect all capture and merged-image outputs to that root's `qemu-run/`. Keep helper arguments and QEMU target identical to the public workflow. Make a contact sheet in scenario order using a local Pillow script `$P/make_contact_sheet.py` that reads the decoded frames, labels them with frame IDs and saves one PNG.

```sh
(umask 077; env -u YLITE_BL OVERLAY="$P/overlay" bash "$P/wtqemu-private.sh" "$WT" specb-private 900 -DAB_PRIVATE_FACE=1)
bash "$WT/scripts/check-size.sh" "$P/qemu/work/wtq-specb-private/build/esp-brookesia.bin" factory
python3 "$P/make_contact_sheet.py" "$P/qemu/qemu-run/wtq-specb-private-frames" "$P/contact-sheet.png"
```

Frame manifest (all decoded at 466 × 466):

- **Public face and clock:** `01-home`, `02-reloj-analogico-sin-hora`, `02b-reloj-analogico-hora`, `03-cara-sonrisa`, `04-cara-risa`, `05-cara-guino`, `06-cara-salto`, `07-cara-mirada`, `07b-cara-corazon`, `07c-cara-sorpresa`, `08-home-tras-gesto`, `09-ajustes`, `10-ajustes-reloj`, `11-ajustes-reloj-digital`, `12-reloj-digital`, `13-reloj-digital-fecha-clima-demo`, `13b-reloj-digital-sol`, `14-reloj-digital-aod`, `15-reloj-digital-sin-hora`.
- **Private sheet:** `private-clock`, `private-idle`, `private-blink`, `private-joy`, `private-surprise`, `private-sleep`, `private-look`, `private-home`, `private-reopen`. Use test-only state selection and sample after settling, except for the timed blink frame.
- **Storage:** `storage-menu`, `storage-absent` on stock QEMU, `storage-unmounted`, `storage-empty`, `storage-used`, `storage-unavailable` with synthetic snapshots, and `storage-back`. Supply 32 MiB flash and 16 MiB raw storage to the rendering fixture, with mock counters of 0 and 3 MiB used out of 15 MiB filesystem capacity. The stock QEMU table proves absent-partition behavior with real metadata.

## Acceptance tests

| ID | Command or procedure | Expected output | Pass / fail |
|---|---|---|---|
| B1 · Public binary | Paired `specb-base` and `specb-public` builds and `check-size.sh --sources` above | Actual byte count, budget, headroom and SHA-256 per build including interim public and QEMU images. Source gate OK. Default app links without a private checkout. | Any missing measurement, private backend linkage or budget breach fails. |
| B2 · Flash attribution | From each release build in the IDF environment, run `idf.py -B build size-files` and inspect `build/esp-brookesia.map` | Face/clock and large font fit the stated object budgets. Shared font entries and Settings and full-image deltas are identified. | Fail on over-budget or missing attribution. |
| B3 · Public visuals | Public `wtqemu.sh` command and explicit size gate above | Every public face/clock frame decodes. Animations differ by state, both clocks fit the circle, placeholder legible, AOD has no color icon or temperature. Scenario completion marker, 0 `E (` and no panic. | Fail on missing/garbled frames, panic, a nonzero error count or no scenario completion. |
| B4 · Lifecycle | QEMU repeat scenario through the same `wtqemu` command. Capture checkpoints after warm-up and after 30 open/face/Home cycles and 30 Settings cycles. | Face canvas freed, no accumulating live face objects/timers, same budgets as table. Each suite ends with a completion marker, 0 `E (`, no panic and ≤2 KiB heap loss after settling. | Fail on an unreleased resource, growth beyond the gates, a panic or nonzero error count. |
| B5 · Private binary | Private `wtbuild.sh` command, factory size gate and B2 map check | Actual before/after bytes, within factory budget, generic backend linked only when enabled. Private material stays local. | Fail on missing private backend, shared build output or a gate breach. |
| B6 · Private QEMU | Isolated capture, size gate and contact-sheet command above. Run B4 face lifecycle with the private backend. | All nine private captures and contact sheet, no private canvas, lifecycle and heap pass, 0 `E (`, no panic and scenario complete. | Fail on missing/indistinct reactions, resources left after exit, errors or output outside the allowed location. |
| B7 · Storage values and Back | Include storage cases in the public display scenario and size gate | Menu row reachable. Missing and unmounted report unavailable with known capacity where applicable. Measured zero vs nonzero used is accurate, provider failure is unavailable, and Back returns to Ajustes. 0 `E (`, no panic. | Fail on guessed usage, clipped/inaccessible navigation, missing frames or error. |
| B8 · Storage read-only | QEMU test fixture counts calls on the snapshot path and spies on write/erase/format/mount entry points from that path. Exercise refresh and rapid Back/reopen. | One bounded read request per open, successful worker handoff or graceful unavailable, zero mutations and no late LVGL access. | Any mutation request, stale render, retained UI reference or blocked LVGL task fails. |
| B9 · Game decision evidence (later) | Run the same descriptor against the mascot and Echo prototypes. Switch approved/unknown IDs, cold start each signed test package offline, return Home and repeat 10 times. | Foreground graphics ≤128 KiB, script heap measured separately, internal idle ≥40 KiB, no leaks or missing fallback. Local state survives restart, original skins render, Echo input and Home work offline. | Keep #59, #60 and #61 pending until the corresponding artifacts, measurements and Ignacio decisions exist. |

## Risks and out of scope

- The baseline already includes the playful face and clock. An unchanged image size alone cannot attribute their costs. Linked maps and per-view allocations supply that evidence.
- The standard 16 MiB QEMU image omits `storage`. It can prove missing-partition handling and mocked UI states. A later approved board check is needed for real counters on an already-mounted 32 MiB table Q device.
- Overlay copies, merged images and captures are private, including scratch output. Use distinct labels and inspect the staged file list before committing.
- Out of scope: device access/flashing, a new filesystem or migration (#58), erase/format/reset or per-app deletion, raw flash scanning, production Store/runtime implementation, mascot or Echo gameplay, third-party art and distribution of the private face.

See [the roadmap](../ROADMAP.md), [the size report](../SIZE-REPORT.md) and [contribution rules](../../CONTRIBUTING.md).
