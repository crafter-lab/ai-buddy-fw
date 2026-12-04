# X10: real Y-lite launcher (Asistente enabled) and default build, built from the committed tree (2026-12-03, America/Lima)
Scope: build + QEMU + symbols. **Nothing of the Asistente-enabled launcher is flashed.** Helpers: `scripts/wtbuild.sh`, `scripts/wtqemu.sh`.

| Build | flags | size | sha256 | check-size |
|---|---|---|---|---|
| default (Asistente hidden) | none | 1,345,728 B | `55a9b8ac…555255` (build-path dependent; same size as lock2.1) | OK 73% of 1.75 MiB |
| Y-lite enabled | `-DAB_ENABLE_ASSISTANT=1 -DAB_BOOT_YLITE=1` (+ hook bootloader via `YLITE_BL=1`) | 1,355,056 B (+9,328 B) | `1ea2c80e…cc1f9b` | OK 73% |

Symbol check (objdump of `esp-brookesia.elf`): the enabled ELF has `ab_boot_arm_handoff_token` = `l32r a8 -> 0x60008050` (RTC_CNTL_STORE0_REG), `l32r a9 -> 0xab1e0a01`, `memw; s32i.n a9,a8,0; retw.n`, called by the handoff job (`call8` from the Asistente worker). The default ELF has neither the function nor the constant 0xAB1E0A01 (0x60008050 alone appears in both: IDF code uses the same register).

QEMU, real enabled launcher under the display harness: 0 `E (`, no panic. Hook bootloader tests T1..T8 (x9) are in `QEMU-X9-RESULTS.md` (all PASS, hook rebuilt with the tri-state check). The Asistente -> ota_0 handoff itself is not driven by the display harness: proven by the x8 fixture (compiles the launcher's own `ab_boot.c`) + the symbol check above.
Hardware-only, still UNVERIFIED: STORE0 survives `esp_restart()` on the real board; PWR hold / AXP cutoff returns to the launcher.
