# COUNCIL-R3 disposition (Grok Bot, 2026-12-02)

Source: `docs-council/COUNCIL-R3.md` (brief) and `docs-council/COUNCIL-R3-REPLY.md` (Gemini 4 Neon High, same Antigravity tab `a854160b-…`). No second disagreement round: after checking IDF 5.5.5 `docs/en/api-guides/bootloader.rst` I accepted the bootloader finding.

| ID | Gemini | My disposition | Why |
|---|---|---|---|
| O1 offsets/dd | Valid; Paso 0 `--before no-reset` fragile + extra NVS dump; missing flags on verify/R1/R2 | **Accepted (modified)** | Offsets and `dd` math checked out. The no-reset chain can work if the previous command left the stub running (it did during the 02:05 backup), but it is brittle and a second NVS dump is unnecessary (B14). Flags should be consistent. |
| O2 bootloader 6.1.1 vs 5.5.5 | **Blocker: use 5.5.5, not 6.1.1** | **Accepted.** I withdraw the v1 preference for 6.1.1 | Verified in IDF 5.5.5 `bootloader.rst`: a bootloader may boot newer apps, and "does not support booting apps from older versions of ESP-IDF". Factory is 5.5.5; ota_0 is 6.1/6.1.1. A 6.1.1 bootloader is unsupported for factory. `chip_size` from the image header and VALID otadata being left alone are also verified. |
| O3 mixed IDF | Only under the 5.5.5 bootloader | **Accepted** | Follows the same contract. Hardware proof stays unverified until OK #1. |
| O4 blank otadata | Boots factory; no-ota_1 is conflict not a full OTA guard | **Accepted** | Matches `bootloader_utility.c` / `esp_ota_ops.c`. D3 `ota.cc` remains a production requirement. |
| O5 nvs / nvs_ext | 16K default is tight; split namespaces; never erase `"nvs"` | **Accepted** | Consistent with the 2026-11-02 audit (3 full + 1 active page already). |
| O6 Q vs P | Q for Spike 0A and v1; Q2 if launcher > ~3.8 MB; not P | **Accepted** | Q keeps live offsets and mmap under 16 MB. I added `partitions-proposal-2026-12-02-optionQ2-fallback.csv` (`factory 0x5F0000 @0x410000`, `assets 6M @0xA00000`). |
| O7 rollback gaps | Leftover app at 0x410000 is safe; add flags, verify, size checks | **Accepted** | Writing 0x0–0x9000 atomically avoids a 16 MB bootloader + 32 MB table mismatch. |
| O8 hardware tests | Keep order; add serial checks, cold boot, ota.cc before Paso 3 | **Accepted** | Storage > 16 MB is not exercised by demo B and stays a later test. |

No Gemini finding was rejected. v2 docs sit beside the originals (originals unchanged):
- `~/build/ai-buddy-fw/partitions-proposal-2026-12-02-v2.md`
- `~/build/ai-buddy-fw/FLASH-AND-ROLLBACK-PLAN-NOT-EXECUTED-v2.md`
- `~/build/ai-buddy-fw/partitions-proposal-2026-12-02-optionQ2-fallback.csv`
Q's CSV itself did not need offset changes.
