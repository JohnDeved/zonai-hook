.PHONY: campfire-sdk
campfire-sdk:
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"sdk"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/sdk.dylib $(wildcard src/sdk/*.c) optional/campfire/menu.c $(LIB) -framework CoreFoundation -framework CoreGraphics -framework ImageIO -o $(OUT)/mods/sdk.dylib
	codesign -s - -f $(OUT)/mods/sdk.dylib

# the whole menu against a pouch and an event of its own
.PHONY: campfire-test
campfire-test:
	@mkdir -p $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(SAN_pouch_test) optional/campfire/menu_test.c -o $(OUT)/tests/menu_test
	$(OUT)/tests/menu_test
