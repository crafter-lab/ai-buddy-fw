# Host preview of the world screens (Patio, office, PokePET), same LVGL config as a firmware build. PRIVATE pets read by path.
# Reads the LVGL config of a real firmware build (CONFIG_LV_* lines of its sdkconfig.h) so the blending is the same as on the device.
LVGL    ?= $(HOME)/build/fix053-v6-build/tree/managed_components/lvgl__lvgl
SDK_H   ?= $(HOME)/build/fix053-v6-build/tree/build/config/sdkconfig.h
APPS    := ../../firmware/launcher/components/ai_buddy_apps
# PRIVATE art: read by path from the private overlay, never copied into the repo
OVERLAY ?= $(HOME)/build/ai-buddy-private/checkpoints/overlay-052-src/components/ai_buddy_apps
BUILD   ?= wbuild
CC      ?= cc
CFLAGS  := -O2 -g0 -w -DLV_CONF_SKIP=1 -DLV_CONF_KCONFIG_EXTERNAL_INCLUDE='"ab_host_lvconf.h"' -DAB_HOST_PREVIEW=1 \
           -I$(BUILD)/cfg -I$(LVGL) -I$(LVGL)/src -I$(APPS) -I$(OVERLAY) 
LVSRC   := $(shell find $(LVGL)/src -name '*.c' -not -path '*/drivers/*' -not -path '*/libs/*' -not -path '*/stdlib/builtin/*' -not -path '*/stdlib/micropython/*' -not -path '*/stdlib/rtthread/*' -not -path '*/others/vg_lite_tvg/*' 2>/dev/null)
LVSRC   += $(wildcard $(LVGL)/src/libs/bin_decoder/*.c)
LVOBJ   := $(patsubst $(LVGL)/%.c,$(BUILD)/lv/%.o,$(LVSRC))
APPSRC  := $(wildcard $(APPS)/fonts/ab_font_*.c) $(APPS)/ab_pets.c $(APPS)/ab_world.c $(APPS)/ab_world_art.c $(APPS)/ab_world_ui.c $(APPS)/ab_pokepet.c
PRIV    := $(OVERLAY)/ab_pets_private.c
APPOBJ  := $(patsubst %.c,$(BUILD)/app/%.o,$(notdir $(APPSRC)))
PRIVOBJ := $(patsubst %.c,$(BUILD)/priv/%.o,$(notdir $(PRIV)))

all: $(BUILD)/preview

$(BUILD)/cfg/ab_host_lvconf.h: $(SDK_H)
	@mkdir -p $(dir $@)
	@grep '^#define CONFIG_LV_' $(SDK_H) | grep -v 'CONFIG_LV_OS_\|FREERTOS\|CONFIG_LV_USE_CUSTOM_MALLOC\|CONFIG_LV_USE_ASSERT_MALLOC\|CONFIG_LV_USE_LOG\|CONFIG_LV_USE_SYSMON\|CONFIG_LV_USE_PERF' > $@
	@echo '#define CONFIG_LV_OS_NONE 1' >> $@
	@echo '#define CONFIG_LV_USE_CLIB_MALLOC 1' >> $@
	@echo '#define CONFIG_LV_USE_CLIB_STRING 1' >> $@
	@echo '#define CONFIG_LV_USE_CLIB_SPRINTF 1' >> $@

$(BUILD)/lv/%.o: $(LVGL)/%.c $(BUILD)/cfg/ab_host_lvconf.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/app/%.o: $(APPS)/%.c $(BUILD)/cfg/ab_host_lvconf.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/app/%.o: $(APPS)/fonts/%.c $(BUILD)/cfg/ab_host_lvconf.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/priv/%.o: $(OVERLAY)/%.c $(BUILD)/cfg/ab_host_lvconf.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/preview.o: preview.c $(BUILD)/cfg/ab_host_lvconf.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/preview: $(LVOBJ) $(APPOBJ) $(PRIVOBJ) $(BUILD)/preview.o
	$(CC) -o $@ $^ -lm -lz

clean:
	rm -rf $(BUILD)
