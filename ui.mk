# Build only SDCR's LVGL / FreeType targets, not a firmware or recovery image.
# The installer panel embeds the same two Nunito faces for use in MainOS.
ifndef APP_ROOT
SDCR_REV := f156d40d8a7ae8da2f2fa90a42625d9770324626
PANEL_REV := 62d28f430de49fc22486e77d1f9347cd2816dc65
SDCR := .build/sdcr-$(SDCR_REV)
PANEL := .build/panel-$(PANEL_REV)
$(SDCR)/.ready: REV := $(SDCR_REV)
$(PANEL)/.ready: REV := $(PANEL_REV)
$(SDCR)/.ready: REPO := snowsky-disc-custom-recovery
$(PANEL)/.ready: REPO := snowsky-disc-custom-firmware-installer-applet
$(SDCR)/.ready $(PANEL)/.ready:
	git init -q $(@D)
	git -C $(@D) fetch -q --depth=1 https://github.com/linuxct/$(REPO).git $(REV)
	git -C $(@D) checkout -q --detach $(REV)
	touch $@

$(BINARY): $(SOURCES) $(SDCR)/.ready $(PANEL)/.ready Makefile ui.mk | $(APP)
	+$(MAKE) -C $(SDCR) -f recovery/recovery.mk -f $(abspath ui.mk) applet \
		APP_ROOT=$(CURDIR) PANEL=$(abspath $(PANEL)/src/installer-ui) CROSS=$(CROSS) CC=$(CC) \
		TARGET=$(abspath $@) APP_SOURCES='$(abspath $(SOURCES))' APP_FLAGS='$(APP_FLAGS)'
	mkdir -p $(APP)/licenses
	cp LICENSE $(SDCR)/.build/recovery/nunito/OFL.txt $(APP)/licenses/
	cp $(SDCR)/.build/fiio-sdk/third_party/freetype/FTL.TXT $(APP)/licenses/
	cp $(SDCR)/.build/fiio-sdk/third_party/lvgl/LICENSE $(APP)/licenses/LVGL.txt
	cp $(SDCR)/.build/fiio-sdk/third_party/lv_drivers/LICENSE $(APP)/licenses/lv_drivers.txt
else
.PHONY: applet
applet: $(RLIBS) $(R)/evdev.o
	$(CROSS)gcc $(ABI) $(RFLAGS) $(UIFLAGS) -DSDCR_BUILD -I$(PANEL) -Wa,-I$(APP_ROOT) \
		$(APP_SOURCES) $(PANEL)/fonts.S recovery/platform.c $(ENG)/gpio.c $(R)/evdev.o $(RLIBS) \
		-Wl,--gc-sections,--wrap=gpio_write -pthread -lm -ldl $(APP_FLAGS) -s -o $(TARGET)
endif
