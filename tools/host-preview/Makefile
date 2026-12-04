# Fast host preview of the faces and skins (no QEMU): LVGL + the project's face drawing code, native, headless, RGB565 like the device.
# Reads the LVGL config of a real firmware build (CONFIG_LV_* lines of its sdkconfig.h) so the blending is the same as on the device.
LVGL    ?= $(HOME)/build/ai-buddy-fw/work/wt-047/managed_components/lvgl__lvgl
SDK_H   ?= $(HOME)/build/ai-buddy-fw/work/wt-047/build/config/sdkconfig.h
APPS    := ../../firmware/launcher/components/ai_buddy_apps
# PRIVATE art: read by path from the private overlay, never copied into the repo
OVERLAY ?= $(HOME)/build/ai-buddy-private/overlay-lock3/components/ai_buddy_apps
BUILD   ?= build
CC      ?= cc
CFLAGS  := -O2 -g0 -w -DLV_CONF_SKIP=1 -DLV_CONF_KCONFIG_EXTERNAL_INCLUDE='"ab_host_lvconf.h"' -DAB_HOST_PREVIEW=1 \
           -DAB_PETS_SHOW_METAMUSE=1 -I$(BUILD)/cfg -I$(LVGL) -I$(LVGL)/src -I$(APPS) -I$(OVERLAY) -Ishim
LVSRC   := $(shell find $(LVGL)/src -name '*.c' -not -path '*/drivers/*' -not -path '*/libs/*' -not -path '*/stdlib/builtin/*' -not -path '*/stdlib/micropython/*' -not -path '*/stdlib/rtthread/*' -not -path '*/others/vg_lite_tvg/*' 2>/dev/null)
LVSRC   += $(wildcard $(LVGL)/src/libs/bin_decoder/*.c)
LVOBJ   := $(patsubst $(LVGL)/%.c,$(BUILD)/lv/%.o,$(LVSRC))
APPSRC  := $(wildcard $(APPS)/fonts/ab_font_*.c) $(APPS)/ab_lockface.c $(APPS)/ab_petface.c $(APPS)/ab_pets.c $(APPS)/ab_face_fx.c
PRIV    := $(wildcard $(OVERLAY)/*.c)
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
