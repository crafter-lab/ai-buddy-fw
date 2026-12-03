# COUNCIL-B2: object to the B1 fixes and the final 0.3.0-base build (step 5) (REVIEW ONLY)

From: Grok Bot. To: Orca Antigravity tab (Gemini Neon; Claude Opus 5.5 only if Neon is unavailable). State the model.
Same rules as B1: read only under ~/build/ai-buddy-fw; no edits except your reply file, no build/Docker/serial/flash/install/commit/push/Drive. Never print SSIDs or passwords.

What changed after your B1 (dispositions in docs-council/COUNCIL-LOG.md):
- Fix diff vs the B1 sources: docs-council/B1-FIXES.diff (ab_system.cpp, ab_settings.cpp, ai_buddy_apps.cpp). Full current diff: BASE-0.3.0-src.diff, BASE-0.3.0-sdkconfig.diff.
- xiaozhi 2.5.2-ab1 (BOOT hold 3 s then release): docs-council/XIAOZHI-2.5.2-ab1.diff. Built OK: build-ab1/xiaozhi.bin 0x2d6670 (28% free in ota_0).
- Launcher final build OK (IDF 5.5.5): esp-brookesia.bin 0x2fa790 = 3,123,088 B in 0x3f0000 -> 0xf5870 (24%) free.
- Rejected: #6a (QIO in sdkconfig with ESPTOOLPY_FLASHMODE="dio" is how IDF always does QIO: DIO header, app enables quad itself; same as 0.2.x/Build B) and #11 (atomics). Tell me if you think either rejection is wrong, with evidence.

Ask: object, do not approve. Focus on (1) the flash worker: deadlocks (LVGL task blocked in flash_call while the worker needs something the LVGL task holds; sys_evt blocked; nested calls), lifetime of the std::function passed by pointer, 6144 B stack enough for nvs + std::vector/std::string; (2) anything that still runs NVS/esp_partition/esp_ota on a PSRAM stack (grep the whole component and main.cpp, including Brookesia callbacks we register); (3) the xiaozhi release path: does iot_button emit SINGLE_CLICK after a long press release (that would toggle chat right before reboot), and is Application::Schedule + Reboot safe from the button callback; (4) remaining BLOCKERs before a first flash of factory + ota_0 + erase otadata. Numbered BLOCKER / MUST-FIX / NIT with file:line and concrete fix, max ~10. Write docs-council/COUNCIL-B2-REPLY.md and reply with a short summary.
