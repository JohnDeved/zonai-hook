# Markers in the world (world_marker.c), a library of its own: make -f optional/world_marker/build.mk world-marker
# Not in "make all": it is on trial.
include Makefile

WORLD_MARKER := $(OUT)/optional/world_marker.dylib
WORLD_FRAMEWORKS := -framework CoreText -framework CoreGraphics -framework CoreFoundation
$(WORLD_MARKER): $(wildcard optional/world_marker/*.[ch]) src/sdk/map.c src/sdk/sdk_int.h $(LIB) $(API) Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -DZN_LIB='"world_marker"' -fvisibility=hidden -dynamiclib \
	  -Wl,-dead_strip -install_name @rpath/world_marker.dylib optional/world_marker/world_marker.c $(LIB) \
	  $(WORLD_FRAMEWORKS) -o $@
	codesign -s - -f $@
.PHONY: world-marker
world-marker: $(WORLD_MARKER)

# offline, against the game's code on disk (MAIN), its physics layers and masks (Python 3.14) and a renderer (LIVE_MAP: a
# copy of the one that is in)
LIVE_MAP ?= $(OUT)/map.dylib
.PHONY: world-marker-test
world-marker-test: $(WORLD_MARKER) $(LIVE_MAP)
	@mkdir -p $(OUT)/world-marker
	xcrun clang -arch arm64 -g -O1 -mmacosx-version-min=14.0 -Iinclude -Isrc -Wall -Wextra -Wno-unused-function -fobjc-arc \
	  optional/world_marker/world_marker_test.m \
	  -framework AppKit -framework QuartzCore -framework Foundation -o $(OUT)/world-marker/test
	python3.14 optional/world_marker/masks_test.py "$(MAIN)" $(OUT)/world-marker/masks.txt
	$(OUT)/world-marker/test $(WORLD_MARKER) $(LIVE_MAP) "$(MAIN)" $(OUT)/world-marker $(OUT)/world-marker/masks.txt

# the nodes it asks, in an SDK as built (LIVE_SDK) and its data files (LIVE_DATA: a folder with nodes.txt and enums.txt),
# and the calls with a height in a newer one (NEW_SDK)
LIVE_SDK ?= $(OUT)/mods/sdk.dylib
NEW_SDK ?= $(OUT)/mods/sdk.dylib
.PHONY: world-marker-contract
world-marker-contract: $(LIVE_SDK) $(NEW_SDK)
	@mkdir -p $(OUT)/world-marker
	xcrun clang -arch arm64 -g -Iinclude -Wall -Wextra optional/world_marker/nodes_contract_test.c -o $(OUT)/world-marker/contract
	$(OUT)/world-marker/contract "$(LIVE_DATA)" $(LIVE_SDK) $(NEW_SDK)
