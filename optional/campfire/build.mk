CAMPFIRE := optional/campfire/menu.c optional/campfire/draw.c optional/campfire/overlay.m
CAMPFIRE_LIBS := -framework CoreFoundation -framework CoreGraphics -framework ImageIO -framework CoreText -framework AppKit -framework QuartzCore

.PHONY: campfire-sdk
campfire-sdk:
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"sdk"' -fobjc-arc -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/sdk.dylib $(wildcard src/sdk/*.c) $(CAMPFIRE) $(LIB) $(CAMPFIRE_LIBS) -o $(OUT)/mods/sdk.dylib
	codesign -s - -f $(OUT)/mods/sdk.dylib

# menu_test: the whole menu against a pouch, an event and a controller of its own; draw_test: its windows as pictures
.PHONY: campfire-test
campfire-test:
	@mkdir -p $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(SAN_pouch_test) optional/campfire/menu_test.c -o $(OUT)/tests/menu_test
	$(OUT)/tests/menu_test
	xcrun clang $(CFLAGS) -g $(SAN_pouch_test) optional/campfire/draw_test.c optional/campfire/draw.c -framework CoreFoundation -framework CoreGraphics -framework ImageIO -framework CoreText -o $(OUT)/tests/draw_test
	$(OUT)/tests/draw_test $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(SAN_pouch_test) -fobjc-arc optional/campfire/overlay_test.m optional/campfire/overlay.m optional/campfire/draw.c $(CAMPFIRE_LIBS) -o $(OUT)/tests/overlay_test
	$(OUT)/tests/overlay_test
