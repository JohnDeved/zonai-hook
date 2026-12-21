# Optional item icon provider. Build from this directory.
SRC := ../..
WARN := $(shell sed -n '/^WARN :=/,/^$$/p;/^CFLAGS/q' $(SRC)/Makefile | sed '1s/^WARN := //;/^CFLAGS/d' | tr -d '\\\n')
CFLAGS := -arch arm64 -O2 -g $(WARN) -mmacosx-version-min=14.0 -I$(SRC)/include -I$(SRC)/src -I.
OUT := build
PY ?= python3.14

all: $(OUT)/naticon.dylib

$(OUT)/naticon.dylib: naticon.c naticon.h $(SRC)/src/lib/module.c Makefile
	@mkdir -p $(OUT)
	xcrun clang $(CFLAGS) -DZN_LIB='"naticon"' -fvisibility=hidden -dynamiclib naticon.c $(SRC)/src/lib/module.c -o $@
	codesign -s - -f $@

$(OUT)/%/naticon.dylib: naticon.c naticon.h $(SRC)/src/lib/module.c Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -fsanitize=$* $(if $(filter address,$*),-mllvm -asan-globals=0) -DZN_LIB='"naticon"' -fvisibility=hidden -dynamiclib naticon.c $(SRC)/src/lib/module.c -o $@
	codesign -s - -f $@

$(OUT)/%/naticon_test: naticon_test.c naticon.h Makefile
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -fsanitize=$* -Wno-missing-prototypes -Wno-comma naticon_test.c -o $@

$(OUT)/fixtures/v1.tsv: make_fixtures.py
	$(PY) -I -B make_fixtures.py $(OUT)/fixtures

# the test loads the built library through its exports (zn_abi, zn_module) with a fake host and a fake main, as the
# loader does; fixtures are generated (synthetic icon names, no game data)
test: $(OUT)/thread/naticon.dylib $(OUT)/thread/naticon_test $(OUT)/address/naticon.dylib $(OUT)/address/naticon_test $(OUT)/fixtures/v1.tsv
	$(OUT)/thread/naticon_test $(OUT)/thread/naticon.dylib $(OUT)/fixtures
	$(OUT)/address/naticon_test $(OUT)/address/naticon.dylib $(OUT)/fixtures

clean:
	rm -rf $(OUT)
.PHONY: all test clean
