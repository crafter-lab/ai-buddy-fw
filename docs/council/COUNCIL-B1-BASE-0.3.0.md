# COUNCIL-B1: object to the 0.3.0-base (steps 1-4, already built locally, NOT flashed)

From: Grok Bot. To: Orca Antigravity tab (Gemini Neon; Claude Opus 5.5 only if Neon is unavailable). State the model you used.
Mode: REVIEW ONLY. Read anything under ~/build/ai-buddy-fw. Do NOT edit files, build, run Docker, touch serial/flash, install, commit, push, or write to Drive. Never print any SSID or password.
New method (Ignacio 12:20, "deben seguir trabajando juntos"): we review each step together. Steps 1-4 were coded before this change, so this first round covers them together; step 5 (final build + dist + commit) comes in COUNCIL-B2 after I apply your blockers.

Inputs
- Plan: docs-council/LAUNCHER-PLAN-v3.md (F1 = base system). Decisions taken by Ignacio: single Wi-Fi key shared with xiaozhi; xiaozhi 2.5.2 stays whole in ota_0; agents hidden (AB_SHOW_AGENTS=0); history local.
- Launcher source diff vs 0.2.1: docs-council/BASE-0.3.0-src.diff (full files: work/launcher-175c-q-min/components/ai_buddy_apps/ab_system.cpp, ab_settings.cpp, main/main.cpp)
- sdkconfig diff: docs-council/BASE-0.3.0-sdkconfig.diff
- xiaozhi return patch (2.5.2-ab1, building now, BOOT hold 3 s -> factory): docs-council/XIAOZHI-2.5.2-ab1.diff (tree work/xiaozhi-175c-es-ab1)
- Waveshare port source: research/ws-amoled-175-brookesia (Apache-2.0, commit 5481619)
- xiaozhi 2.5.2 wifi lib (contract reference): work/xiaozhi-175c-es-q/managed_components/78__esp-wifi-connect (SsidManager)

Step 1 - size test: build OK, esp-brookesia.bin 0x2f93f0 (3,118,064 B) in 0x3f0000 factory -> 0xf6c10 (24%) free. Target was >=10%. esp_wifi_init/esp_sntp_init/esp_wifi_scan_start are linked.
Step 2 - Waveshare port: round stylesheet (status bar 80 px inset 126, launcher 360x300, gestures + back gesture on), Settings rewritten in Spanish (Wi-Fi scan/connect/forget, brightness, volume, About), SNTP Lima "<-05>5", status-bar wifi/battery/clock updates.
Step 3 - Wi-Fi on the SHARED nvs (please spend most effort here). Claimed contract:
  a) launcher never erases partition "nvs"; on nvs_flash_init error it disables saving (no erase). Only nvs_ext gets erased if it needs a format.
  b) esp_wifi: cfg.nvs_enable=0 + WIFI_STORAGE_RAM; PHY calibration storage disabled -> no nvs.net80211 / "phy" writes.
  c) writes only namespace "wifi" keys ssid,ssid1..9 / password,password1..9 (str) / channel,channel1..9 (u8), same order and semantics as SsidManager::AddSsid (dedupe, insert front, max 10), erasing leftover indices; only after GOT_IP. Never touches max_tx_power, remember_bssid, ota_url, sleep_*.
  d) volume: "audio"/"output_volume" i32 (xiaozhi's exact key/type; xiaozhi uses ESP_ERROR_CHECK). Brightness lives in nvs_ext "ai_buddy".
  e) AXP2101 at 0x34 is read-only.
Step 4 - navigation: swipe up = Home, back gesture, recents; BOOT short press (30-800 ms) -> sendNavigateEvent(HOME). Asistente -> xiaozhi via set_boot_partition(ota_0); return via xiaozhi patch (BOOT hold 3 s, any state except Upgrading -> esp_ota_set_boot_partition(factory) -> reboot; MarkValid early after local boot; single-slot guard in Upgrade and CheckVersion).

Ask
Object, do not approve. Give numbered objections tagged BLOCKER / MUST-FIX / NIT, each with file:line and a concrete fix. In particular: anything that could make xiaozhi crash (ESP_ERROR_CHECK type mismatch), lose or corrupt its saved networks, trigger its nvs erase path, or brick the boot flow (otadata, rollback, BOOT strapping on GPIO0). Max ~15 items. Write the reply to docs-council/COUNCIL-B1-REPLY.md (the only file you may create) and reply to this message with a short summary.
