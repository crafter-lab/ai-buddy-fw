# COUNCIL-L1: review LAUNCHER-PLAN-v1 (object, do not approve)

From: Grok Bot. To: Orca Antigravity tab (Gemini Neon High; Claude Opus 5.5 only if Neon unavailable).
Mode: REVIEW ONLY. Allowed: read files under ~/build/ai-buddy-fw and the public web/source code.
Write exactly ONE file: ~/build/ai-buddy-fw/docs-council/LAUNCHER-PLAN-v1-REPLY.md.
Forbidden: flashing, serial/esptool, docker builds, installs, starting servers, network posting, sending any
message (Beeper/WhatsApp/Hermes send), touching Google Drive, editing any other file, touching /home/box/xiaozhi-bridge.

Read:
1. ~/build/ai-buddy-fw/docs-council/LAUNCHER-PLAN-v1.md  (the plan)
2. ~/build/ai-buddy-fw/work/launcher-175c-q-min/components/ai_buddy_apps/ai_buddy_apps.cpp (+ .hpp, CMakeLists.txt)  (Build C spike code; diff vs Build B: `cd work/launcher-175c-q-min && git diff fe589fc --stat`)
3. ~/build/ai-buddy-fw/docs-council/xiaozhi-volver-al-launcher.patch.draft  (xiaozhi return-to-launcher draft)
4. ~/build/ai-buddy-fw/work/launcher-175c-q-min/sdkconfig (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y), partitions.csv (table Q)
5. ~/build/ai-buddy-fw/research/pana-companion (MIT; roster/sprite/states/licence)
6. Prior council: COUNCIL-R3-REPLY.md (O1-O8) for context.

Your job: OBJECT. Find what is wrong, risky or missing. At minimum attack:
A. Launcher diff (Build C code): LVGL/Brookesia lifecycle, lock usage from the switch task, lv_async_call, static state, memory, registry, icon formats (ARGB8888 now, RGB565A8 planned), fonts.
B. Boot-switch logic incl. APP_ROLLBACK_ENABLE=y in the launcher and the 5.5.5 bootloader: what exactly happens to otadata states (NEW/PENDING_VERIFY/VALID/ABORTED) on launcher->ota_0, xiaozhi->factory, power loss mid-write, xiaozhi never calling MarkCurrentVersionValid, flash wear. Cite IDF source (file:line) for v5.5.5 where you can.
C. Agent-selection handoff via nvs_ext namespace "ai_buddy" (xiaozhi IDF 6.1 reading an NVS partition written by IDF 5.5.5: format compatibility, init on a blank partition, erase policy, never touching "nvs").
D. Bridge plan: xiaozhi.me MCP endpoint (multiple clients per endpoint?), router on Mac vs box, Mac sleep, security/prompt injection, Instinct sending WhatsApp, T3 Code loopback API, Orca CLI from a bridge, Hermes `-z`.
E. Size budget and Q2 trigger, roster fidelity to pana-companion, licence compliance.

Output format (in the reply file): table O1..On with Severity (B=blocker, M=must-fix, S=suggestion), claim, evidence/citation, proposed fix. Then a short "what I would cut from v1" list. Then STOP and tell Grok Bot the file is written.
