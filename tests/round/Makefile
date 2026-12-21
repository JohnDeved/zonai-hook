# Build only the renderer and SDK pair, never replace the previous kit.
FLAGS := -arch arm64 -mmacosx-version-min=14.0 -O2 -Wall -Wextra -Werror -I../src/include -I../src/src -I../src/src/sdk
SDK := $(filter-out ../src/src/sdk/shapes.c,$(wildcard ../src/src/sdk/*.c)) $(wildcard ../src/src/lib/*.c)
all: map.dylib sdk.dylib
map.dylib: map.m mask.h ../src/src/renderer/map.h
	xcrun clang $(FLAGS) -fvisibility=hidden -DMAP_PLUGIN -fobjc-arc -dynamiclib -install_name @rpath/map.dylib map.m -framework AppKit -framework Foundation -framework QuartzCore -framework CoreGraphics -o $@
	codesign -s - -f $@
	codesign --verify --strict $@
sdk.dylib: shapes.c $(SDK)
	xcrun clang $(FLAGS) -DZN_LIB='"sdk"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/sdk.dylib $^ -framework CoreFoundation -framework CoreGraphics -framework ImageIO -o $@
	codesign -s - -f $@
	codesign --verify --strict $@
.PHONY: test
test:
	xcrun clang $(FLAGS) round_test.c -framework CoreGraphics -o round-test
	./round-test
