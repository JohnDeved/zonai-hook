# The map icons' height chevron beside a running SDK (blip_height.c): make -f optional/blip_height/build.mk [test]
# Not in "make all" and never a start version: loaded for one session with the loader's "load", gone with "unload".
include Makefile

BLIP_HEIGHT := $(OUT)/optional/blip_height.dylib
$(BLIP_HEIGHT): optional/blip_height/blip_height.c $(wildcard src/sdk/*) $(LIB) $(API) Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -DZN_LIB='"blip_height"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip \
	  -install_name @rpath/blip_height.dylib $< $(LIB) -o $@
	codesign -s - -f $@
.PHONY: blip-height
blip-height: $(BLIP_HEIGHT)

# the library as built through the loader's own marks code, a renderer and an SDK (LIVE_MAP, LIVE_SDK: copies of the
# ones that are in; the default: this checkout's), its pictures in $(OUT)/blip-height
LIVE_MAP ?= $(OUT)/map.dylib
LIVE_SDK ?= $(OUT)/mods/sdk.dylib
.PHONY: blip-height-test
blip-height-test: $(BLIP_HEIGHT) $(LIVE_MAP) $(LIVE_SDK)
	@mkdir -p $(OUT)/blip-height
	xcrun clang -arch arm64 -g -O1 -mmacosx-version-min=14.0 -Iinclude -Isrc -Wall -Wextra -Wno-unused-function -fobjc-arc \
	  optional/blip_height/blip_height_test.m src/loader/ui/marks.m $(TEST_SHELL) \
	  -framework AppKit -framework QuartzCore -framework Foundation -o $(OUT)/blip-height/test
	$(OUT)/blip-height/test $(BLIP_HEIGHT) $(LIVE_MAP) $(LIVE_SDK) $(OUT)/blip-height
