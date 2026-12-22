# Bulk map markers (README.md), a library of its own, from the repository's root:
#   make -f optional/bulk_markers/build.mk bulk-markers | bulk-markers-test | bulk-markers-bench
# Not in "make all": a candidate (README.md). Nothing here installs, loads or starts anything.
include Makefile

BULK := optional/bulk_markers
BULK_SRC := $(addprefix $(BULK)/,store.c labels.c select.c heights.c routes.c hover.c owned.c layers.c view.c frames.c draw.m picture.m overlay.m bulk_markers.m)
BULK_DEPS := $(wildcard $(BULK)/*.[chm]) src/sdk/map.c src/sdk/chevron.h src/sdk/sdk_int.h $(LIB) $(API) Makefile $(BULK)/build.mk
BULK_FRAMEWORKS := -framework AppKit -framework QuartzCore -framework Metal -framework CoreText -framework CoreGraphics \
  -framework ImageIO -framework UniformTypeIdentifiers
BULK_LIB := $(OUT)/optional/bulk_markers.dylib
$(BULK_LIB): $(BULK_DEPS)
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -DZN_LIB='"bulk_markers"' -fobjc-arc -fvisibility=hidden -dynamiclib -Wl,-dead_strip \
	  -install_name @rpath/bulk_markers.dylib $(BULK_SRC) $(LIB) $(BULK_FRAMEWORKS) -o $@
	codesign -s - -f $@
.PHONY: bulk-markers
bulk-markers: $(BULK_LIB)

# the batch and the picking under the sanitizers; BATCHES: real batch files (whole paths) checked too
BATCHES ?=
BULK_PICKED := $(addprefix $(BULK)/,store.c labels.c select.c heights.c routes.c hover.c owned.c frames.c)
.PHONY: bulk-markers-test
bulk-markers-test: $(BULK_LIB)
	@mkdir -p $(OUT)/bulk
	xcrun clang $(CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all $(BULK)/bulk_test.c $(BULK_PICKED) \
	  -o $(OUT)/bulk/test
	$(OUT)/bulk/test $(BATCHES)
	xcrun clang $(CFLAGS) -g -fsanitize=thread $(BULK)/bulk_test.c $(BULK_PICKED) -o $(OUT)/bulk/race
	$(OUT)/bulk/race race
	$(MAKE) -f $(BULK)/build.mk bulk-library-test

# the library as built beside the loader's marks and the SDK's shapes, in an off-screen window; then all of it again
# under the thread sanitizer
BULK_TEST_FLAGS := -arch arm64 -g -O1 -mmacosx-version-min=14.0 -Iinclude -Isrc -Wall -Wextra -Wno-unused-function -fobjc-arc
BULK_SHELL := src/loader/ui/marks.m src/loader/rt/marks_rt.m src/loader/verify.m src/renderer/map.m -framework Security
.PHONY: bulk-library-test
bulk-library-test: $(BULK_LIB)
	@mkdir -p $(OUT)/bulk/files
	xcrun clang $(BULK_TEST_FLAGS) $(BULK)/library_test.m $(BULK_SHELL) $(BULK_FRAMEWORKS) -o $(OUT)/bulk/library-test
	cp $(BULK_LIB) $(OUT)/bulk/second.dylib
	$(OUT)/bulk/library-test $(BULK_LIB) $(OUT)/bulk/second.dylib $(CURDIR)/$(OUT)/bulk/files
	xcrun clang $(CFLAGS) -g -fsanitize=thread -DZN_LIB='"bulk_markers"' -fobjc-arc -fvisibility=hidden -dynamiclib \
	  $(BULK_SRC) $(LIB) $(BULK_FRAMEWORKS) -o $(OUT)/bulk/tsan.dylib
	cp $(OUT)/bulk/tsan.dylib $(OUT)/bulk/tsan-second.dylib
	xcrun clang $(BULK_TEST_FLAGS) -fsanitize=thread $(BULK)/library_test.m $(BULK_SHELL) $(BULK_FRAMEWORKS) -o $(OUT)/bulk/library-tsan
	$(OUT)/bulk/library-tsan $(OUT)/bulk/tsan.dylib $(OUT)/bulk/tsan-second.dylib $(CURDIR)/$(OUT)/bulk/files

# the marks in the game's own picture: a stand-in for the port and the game with their threads and numbers, a real Metal 4
# queue and drawables; the pictures measured. GAME_MAIN: the game's main, only read (its words the library relies on)
GAME_MAIN ?= /Applications/Tears of the Kingdom.app/Contents/Resources/totk/rewritten/v143/main.patched.bin
.PHONY: bulk-picture-test
bulk-picture-test: $(BULK_LIB)
	@mkdir -p $(OUT)/bulk/picture
	xcrun clang $(BULK_TEST_FLAGS) $(BULK)/picture_test.m $(BULK_FRAMEWORKS) -o $(OUT)/bulk/picture-test
	cp $(BULK_LIB) $(OUT)/bulk/second.dylib
	$(OUT)/bulk/picture-test $(BULK_LIB) $(OUT)/bulk/second.dylib $(CURDIR)/$(OUT)/bulk/picture "$(GAME_MAIN)"
	$(MAKE) -f $(BULK)/build.mk $(OUT)/bulk/check_shots
	$(OUT)/bulk/check_shots $(OUT)/bulk/picture/pan | tail -4
	$(OUT)/bulk/check_shots $(OUT)/bulk/picture/pan-and-zoom | tail -4
	rm -rf $(OUT)/bulk/late && mkdir -p $(OUT)/bulk/late && ln $(OUT)/bulk/picture/pan/*.png $(OUT)/bulk/late/
	awk -F'\t' 'NR==1{print;next}{n=$$1; l=$$0; sub(/^[^\t]*\t/,"",l); if(p!="")print n "\t" p; p=l}' \
	  $(OUT)/bulk/picture/pan/shots.tsv >$(OUT)/bulk/late/shots.tsv
	! $(OUT)/bulk/check_shots $(OUT)/bulk/late | tail -4 | tee /dev/stderr | grep "^IN STEP"
	rm -rf $(OUT)/bulk/late $(OUT)/bulk/picture/pan $(OUT)/bulk/picture/pan-and-zoom

# the same under the thread sanitizer (some minutes), and once more with Metal's own checks
.PHONY: bulk-picture-checked
bulk-picture-checked: bulk-picture-test
	@mkdir -p $(OUT)/bulk/picture-tsan-files
	xcrun clang $(CFLAGS) -g -fsanitize=thread -DZN_LIB='"bulk_markers"' -fobjc-arc -fvisibility=hidden -dynamiclib \
	  $(BULK_SRC) $(LIB) $(BULK_FRAMEWORKS) -o $(OUT)/bulk/tsan.dylib
	cp $(OUT)/bulk/tsan.dylib $(OUT)/bulk/tsan-second.dylib
	xcrun clang $(BULK_TEST_FLAGS) -fsanitize=thread $(BULK)/picture_test.m $(BULK_FRAMEWORKS) -o $(OUT)/bulk/picture-tsan
	$(OUT)/bulk/picture-tsan $(OUT)/bulk/tsan.dylib $(OUT)/bulk/tsan-second.dylib $(CURDIR)/$(OUT)/bulk/picture-tsan-files \
	  "$(GAME_MAIN)"
	MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 $(OUT)/bulk/picture-test $(BULK_LIB) $(OUT)/bulk/second.dylib \
	  $(CURDIR)/$(OUT)/bulk/picture-tsan-files "$(GAME_MAIN)"
	rm -rf $(OUT)/bulk/picture-tsan-files

# the live check of the game's pictures: check_shots <folder of "bulk_markers shots">
$(OUT)/bulk/check_shots: $(BULK)/check_shots.m
	@mkdir -p $(@D)
	xcrun clang $(CFLAGS) -fobjc-arc $< -framework AppKit -framework CoreGraphics -o $@
	codesign -s - -f $@

# the drawing read back from the GPU, and pictures (of BATCHES too: game data, kept out of git) in PICTURES
PICTURES ?= $(OUT)/bulk/pictures
BULK_DRAWN := $(addprefix $(BULK)/,store.c labels.c select.c heights.c routes.c hover.c draw.m)
.PHONY: bulk-render-test
bulk-render-test:
	@mkdir -p $(OUT)/bulk $(PICTURES)
	xcrun clang $(BULK_TEST_FLAGS) $(BULK)/render_test.m $(BULK_DRAWN) $(BULK_FRAMEWORKS) -o $(OUT)/bulk/render-test
	MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 $(OUT)/bulk/render-test $(PICTURES) $(BATCHES)

# a frame's cost, today's way against this one, off screen (BENCH_SECONDS a run, BENCH_HIGH pixels)
BENCH_SECONDS ?= 8
BENCH_HIGH ?= 2160
.PHONY: bulk-markers-bench
bulk-markers-bench:
	@mkdir -p $(OUT)/bulk
	xcrun clang $(BULK_TEST_FLAGS) -O2 $(BULK)/bench.m $(BULK_DRAWN) src/renderer/map.m $(BULK_FRAMEWORKS) -o $(OUT)/bulk/bench
	$(OUT)/bulk/bench $(BENCH_SECONDS) $(BENCH_HIGH) $(BATCHES)
