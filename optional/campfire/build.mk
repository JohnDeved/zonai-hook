CAMPFIRE := optional/campfire/menu.c optional/campfire/look.c optional/campfire/draw.c optional/campfire/overlay.m
CAMPFIRE_LIBS := -framework CoreFoundation -framework CoreGraphics -framework ImageIO -framework CoreText -framework AppKit -framework QuartzCore

.PHONY: campfire-sdk
campfire-sdk:
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"sdk"' -fobjc-arc -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/sdk.dylib $(wildcard src/sdk/*.c) $(CAMPFIRE) $(LIB) $(CAMPFIRE_LIBS) -o $(OUT)/mods/sdk.dylib
	codesign -s - -f $(OUT)/mods/sdk.dylib

CLANG_TEST = xcrun clang $(CFLAGS) -g
DRAW_LIBS := -framework CoreFoundation -framework CoreGraphics -framework ImageIO -framework CoreText
ICONS ?= /nonexistent

# menu_test: the whole menu against a pouch, an event and a controller of its own; it leaves its windows for draw_test,
# which draws them (ICONS: a folder of the game's icons) into $(OUT)/tests/windows. route_test: the controller
# through the loader's own takers.m. look_test: the look's files, once
# under the sanitizers and once counting allocations. The look reads its file and nothing else: its symbols say so
.PHONY: campfire-test
campfire-test:
	@mkdir -p $(OUT)/tests/windows
	$(CLANG_TEST) $(SAN_pouch_test) optional/campfire/menu_test.c optional/campfire/look.c -o $(OUT)/tests/menu_test
	$(OUT)/tests/menu_test $(OUT)/tests/scenes
	$(CLANG_TEST) $(SAN_pouch_test) -c optional/campfire/route_test.c -o $(OUT)/tests/route_test.o
	$(CLANG_TEST) $(SAN_pouch_test) -fobjc-arc $(OUT)/tests/route_test.o optional/campfire/route_stub.m src/loader/takers.m optional/campfire/look.c -framework Foundation -framework AppKit -framework GameController -o $(OUT)/tests/route_test
	$(OUT)/tests/route_test
	$(CLANG_TEST) $(SAN_pouch_test) optional/campfire/look_test.c optional/campfire/look.c -o $(OUT)/tests/look_test_san
	$(OUT)/tests/look_test_san
	$(CLANG_TEST) optional/campfire/look_test.c optional/campfire/look.c -o $(OUT)/tests/look_test
	$(OUT)/tests/look_test
	$(OUT)/tests/look_test print | cmp - optional/campfire/campfire_look.txt
	$(CLANG_TEST) -c optional/campfire/look.c -o $(OUT)/tests/look.o
	@! nm -u $(OUT)/tests/look.o | grep -vE '^_(open|close|read|fstat|memchr|memcmp|memcpy|strchr|strcmp|strlen|snprintf|bzero|memset|os_unfair_lock_(un)?lock|__snprintf_chk|__stack_chk_(fail|guard)|__chkstk_darwin)$$'
	$(CLANG_TEST) $(SAN_pouch_test) optional/campfire/draw_test.c optional/campfire/look.c $(DRAW_LIBS) -o $(OUT)/tests/draw_test
	$(OUT)/tests/draw_test $(OUT)/tests/windows $(ICONS) $(OUT)/tests/scenes
	$(CLANG_TEST) $(SAN_pouch_test) -fobjc-arc optional/campfire/overlay_test.m optional/campfire/overlay.m optional/campfire/draw.c optional/campfire/look.c $(CAMPFIRE_LIBS) -o $(OUT)/tests/overlay_test
	$(OUT)/tests/overlay_test

# a look file checked and drawn without the game: make ... campfire-look LOOK=<file> ICONS=<folder> SHOW=<folder>
.PHONY: campfire-look
campfire-look:
	$(OUT)/tests/draw_test $(SHOW) $(ICONS) $(OUT)/tests/scenes $(LOOK)
