SRC ?= ../..
WARN := $(shell sed -n '/^WARN :=/,/^$$/p;/^CFLAGS/q' $(SRC)/Makefile | sed '1s/^WARN := //;/^CFLAGS/d' | tr -d '\\\n')
CFLAGS := -arch arm64 -O2 -g $(WARN) -mmacosx-version-min=14.0 -I$(SRC)/include -I$(SRC)/src -I.
OUT := build

all: $(OUT)/natext.dylib

$(OUT)/natext.dylib: natext.c natext.h $(SRC)/src/lib/module.c Makefile
	@mkdir -p $(OUT)
	xcrun clang $(CFLAGS) $(SAN) -DZN_LIB='"natext"' -fvisibility=hidden -dynamiclib natext.c $(SRC)/src/lib/module.c -o $@
	codesign -s - -f $@

$(OUT)/%/natext.dylib: natext.c natext.h $(SRC)/src/lib/module.c Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -fsanitize=$* $(if $(filter address,$*),-mllvm -asan-globals=0) -DZN_LIB='"natext"' -fvisibility=hidden -dynamiclib natext.c $(SRC)/src/lib/module.c -o $@
	codesign -s - -f $@

$(OUT)/%/natext_test: natext_test.c natext.h Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -fsanitize=$* -Wno-missing-prototypes -Wno-comma natext_test.c -o $@

# ASan's redzones on globals would pad the __DATA,zn_mods section that zn_module() counts: globals left out there.
# the test loads the built library through its exports (zn_abi, zn_module) with a fake host, as the loader does
test: $(OUT)/thread/natext.dylib $(OUT)/thread/natext_test $(OUT)/address/natext.dylib $(OUT)/address/natext_test
	python3 -B make_fixtures.py
	$(OUT)/thread/natext_test $(OUT)/thread/natext.dylib $(OUT)/fixtures $(SRC)/data/game/messages.txt
	$(OUT)/address/natext_test $(OUT)/address/natext.dylib $(OUT)/fixtures $(SRC)/data/game/messages.txt
	rm -rf $(OUT)/run.*

clean:
	rm -rf $(OUT)
.PHONY: all test clean
