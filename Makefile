# Zonai Hook: the loader (injected at start) and one library per mod file (each reloaded on its own while the game runs).
# Warnings, all errors: -Wall -Wextra and each further one that finds bugs in C and Objective-C (not -Weverything: its
# padding, C89 and C++ compatibility warnings are noise here, and every new clang would add more).
WARN := -Wall -Wextra -Werror \
  -Wshadow-all -Wmissing-prototypes -Wstrict-prototypes -Wmissing-variable-declarations -Wmissing-noreturn \
  -Wconversion -Wenum-float-conversion -Wdouble-promotion -Wcast-qual -Wpointer-arith -Wvla \
  -Wformat=2 -Wcstring-format-directive -Wundef -Wunused-macros -Wreserved-identifier \
  -Wimplicit-fallthrough -Wcomma -Wunreachable-code-aggressive -Wconditional-uninitialized -Wloop-analysis \
  -Wshift-sign-overflow -Wassign-enum -Wnewline-eof -Wextra-semi-stmt -Wgnu-conditional-omitted-operand \
  -Wundeclared-selector -Wstrict-selector-match -Wimplicit-atomic-properties -Wobjc-messaging-id \
  -Wnullable-to-nonnull-conversion
CFLAGS := -arch arm64 -O2 $(WARN) -mmacosx-version-min=14.0 -Iinclude -Isrc
OUT ?= build
API := $(wildcard include/zonai/*)
LIB := $(wildcard src/lib/*.c)
LOADER := src/renderer/map.m $(wildcard src/loader/*.[cm] src/loader/*/*.[cm]) src/hook/hook.c src/hook/scan.c
LIBS := $(patsubst mods/%.c,$(OUT)/mods/%.dylib,$(wildcard mods/*.c)) $(OUT)/mods/sdk.dylib $(OUT)/mods/scripts.dylib
all: $(OUT)/map.dylib $(OUT)/marks-rt.dylib $(OUT)/libzonai.dylib $(LIBS) $(OUT)/zn-re
$(OUT)/libzonai.dylib: $(LOADER) src/renderer/map.h src/renderer/mask.h $(wildcard src/loader/*.h src/loader/*/*.h src/hook/*.h) $(API) Makefile
	@mkdir -p $(OUT)
	xcrun clang $(CFLAGS) -g -fobjc-arc -fvisibility=hidden -dynamiclib -install_name @rpath/libzonai.dylib $(LOADER) \
	  -framework Foundation -framework AppKit -framework GameController -framework QuartzCore -framework Security -o $@ \
	  && codesign -s - -f $@ 2>/dev/null
# a library: its file (and the parts it includes, mods/*.h) and the shared code; no -g, so the same source gives the same
# build (the loader skips an unchanged one)
$(OUT)/mods/%.dylib: mods/%.c $(wildcard mods/*.h) $(LIB) $(API) Makefile
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"$*"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/$*.dylib $< $(LIB) $(MOD_LDFLAGS) -o $@ && codesign -s - -f $@ 2>/dev/null
# the SDK: the game's natives and script nodes for the other libraries (the surface "sdk"; include/zonai/sdk.h)
$(OUT)/mods/sdk.dylib: $(wildcard src/sdk/*) $(LIB) $(API) Makefile
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"sdk"' -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/sdk.dylib $(wildcard src/sdk/*.c) $(LIB) -framework CoreFoundation -framework CoreGraphics -framework ImageIO -o $@ && codesign -s - -f $@ 2>/dev/null
# JavaScript and TypeScript mods (<data>/zonai/scripts) through JavaScriptCore, on the SDK (Sucrase embedded)
$(OUT)/mods/scripts.dylib: $(wildcard src/scripts/*) third_party/sucrase/sucrase.min.js $(LIB) $(API) Makefile
	@mkdir -p $(OUT)/mods
	xcrun clang $(CFLAGS) -DZN_LIB='"scripts"' -fobjc-arc -fvisibility=hidden -dynamiclib -Wl,-dead_strip -install_name @rpath/scripts.dylib $(wildcard src/scripts/*.m) $(LIB) -framework Foundation -framework JavaScriptCore -o $@ && codesign -s - -f $@ 2>/dev/null
# the reference pages and the scripts' typings, made from the sources and the game's lists (docs/c, docs/sdk,
# docs/reference, types/game.d.ts; kept in git: make lint checks them)
docs:
	python3 tools/gen/reference.py
# the game's lists again from a copy of the game app (data/game, kept in git; Python 3.14, a minute), then make docs
APP ?= $(HOME)/Developer/TOTK-next/Tears of the Kingdom.app
game-data:
	python3.14 tools/gen/game.py --app "$(APP)"
	$(MAKE) docs
# include/zonai/game_enums.h again from data/enums.txt and the game (its enum lists, its game data list)
enums:
	python3.14 tools/gen/enums.py header
# the running game: the libraries built, then swapped in as one batch (an unchanged one skipped; FORCE=1: all)
# (the SDK with the optional campfire when the running game's has it; then the SDK's map data, when it is missing or not
# this game's: made, and the SDK and the scripts loaded again)
reload: $(LIBS)
	@python3 tools/zn.py reload$(if $(FORCE), --force)
# ---- the game's main without the game (tools/zn's static commands; offsets are main's) ----
APP ?= /Applications/Tears of the Kingdom.app
MAIN := $(APP)/Contents/Resources/totk/rewritten/v143/main.patched.bin
# main's code as an object (once), for tools/zn dis --static
$(OUT)/main.o:
	@mkdir -p $(OUT)
	printf '.section __TEXT,__text,regular,pure_instructions\n.incbin "%s"\n' "$(MAIN)" > $(OUT)/main.s
	xcrun clang -c -target arm64-apple-macos14 $(OUT)/main.s -o $@
# zn-re: strings, xref --static, callers, func, scan --static
$(OUT)/zn-re: src/re/re.c src/hook/scan.c src/hook/scan.h Makefile
	@mkdir -p $(OUT)
	xcrun clang $(CFLAGS) src/re/re.c src/hook/scan.c -o $@
# main in Ghidra for tools/zn decomp (Ghidra 12: analyzeHeadless and the ghidra CLI on the PATH): imported raw at 0, cut
# into its segments, a function at every bl target, the imports and data/names.txt named. make ghidra: that alone (a
# few minutes); make ghidra-analyze: Ghidra's own analysis too (hours) in a second project that replaces the first
# when done (zn decomp uses the first meanwhile)
GHIDRA := $(OUT)/ghidra
GHIDRA_IMPORT = GHIDRA_HEADLESS_MAXMEM=10G analyzeHeadless $(abspath $(1)) totk -import "$(MAIN)" \
  -processor AARCH64:LE:64:v8A -cspec default -loader BinaryLoader -loader-baseAddr 0 -scriptPath $(CURDIR)/tools/re/ghidra
$(GHIDRA)/totk.gpr:
	@mkdir -p $(GHIDRA)
	$(call GHIDRA_IMPORT,$(GHIDRA)) -noanalysis -postScript TotkSetup.java $(CURDIR)/data/names.txt \
	  > $(GHIDRA)/setup.log 2>&1
ghidra: $(GHIDRA)/totk.gpr
ghidra-analyze:
	rm -rf $(GHIDRA)-full && mkdir -p $(GHIDRA)-full
	$(call GHIDRA_IMPORT,$(GHIDRA)-full) -preScript TotkSetup.java $(CURDIR)/data/names.txt -max-cpu 6 \
	  > $(GHIDRA)-full/analyze.log 2>&1
	-ghidra stop --projects-dir $(abspath $(GHIDRA)) --project totk > /dev/null 2>&1
	rm -rf $(GHIDRA) && mv $(GHIDRA)-full $(GHIDRA)

# the tests: the hook relocator under the address and undefined-behaviour sanitizers, a hook swapped while its site
# runs under the thread sanitizer, the hardware watchpoints (no sanitizer: they take the breakpoint exceptions)
TESTS := $(filter-out $(OUT)/tests/renderer_sdk_test,$(patsubst tests/%.c,$(OUT)/tests/%,$(wildcard tests/*.c)))
SAN_hook_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_race_test := -fsanitize=thread
SAN_sdk_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_pouch_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_repair_test := $(SAN_pouch_test)
SRC_repair_test := src/sdk/repair.c
SAN_icons_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_stowed_gear_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_freecam_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_camera_handoff_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_map_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_shapes_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_entities_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SRC_entities_test := src/sdk/entities.c
SAN_zn_test := -fsanitize=thread
SRC_hook_test := src/hook/hook.c
SRC_race_test := src/hook/hook.c
SRC_watch_test := src/loader/dev/watchpoint.c
SRC_sdk_test := src/sdk/nodes.c src/sdk/calls.c src/sdk/store.c src/sdk/enums.c src/sdk/memory.c src/sdk/vitals.c
SRC_pouch_test := src/sdk/pouch.c src/sdk/store.c src/sdk/enums.c
SRC_icons_test := src/sdk/icons.c src/sdk/enums.c -framework CoreFoundation -framework CoreGraphics -framework ImageIO
# camera_handoff_test: follow_cam's half and freecam's (the same file with HANDOFF_FREECAM), each a unit of its own as
# two libraries are (their statics share names)
SRC_camera_handoff_test := $(OUT)/tests/camera_handoff_freecam.o
$(OUT)/tests/camera_handoff_freecam.o: tests/camera_handoff_test.c $(API) $(wildcard mods/*.[ch]) Makefile
	@mkdir -p $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(SAN_camera_handoff_test) -DHANDOFF_FREECAM -c $< -o $@
$(OUT)/tests/camera_handoff_test: $(OUT)/tests/camera_handoff_freecam.o
test: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; $$t || exit 1; done
	python3 -B tests/world_test.py
	python3 -B tests/light_test.py
	python3 -B tests/isolation_test.py
	python3 -B tests/checks_test.py
	python3 -B tests/rehearsal_test.py
	python3 -B tests/packaging_test.py
$(OUT)/tests/%: tests/%.c $(wildcard src/hook/*) $(API) $(wildcard src/loader/dev/watchpoint.*) $(wildcard src/sdk/*) $(wildcard mods/*.[ch]) Makefile
	@mkdir -p $(OUT)/tests
	xcrun clang $(CFLAGS) -g $(SAN_$*) $< $(SRC_$*) -o $@

# ---- development: make format, make lint (the tools: brew install llvm shellcheck shfmt; make dev-tools) ----
LLVM := $(shell brew --prefix llvm 2>/dev/null)/bin
VENV := .venv/bin
SDK := $(shell xcrun --show-sdk-path)
PY := tools/zn.py $(wildcard tools/zonai/*.py tools/zonai/check/*.py) tools/re/romfs.py $(wildcard tools/gen/*.py)
STYLED := $(wildcard include/zonai/*.h src/*/*.[chm] src/*/*/*.[chm] mods/*.[ch] tests/*.c tests/mods/*.c)
CODE := $(filter %.c %.m,$(STYLED))
# mypy: --strict, unreachable code, and the optional error codes
MYPY := --strict --python-version 3.9 --warn-unreachable $(addprefix --enable-error-code=,ignore-without-code \
  redundant-expr redundant-self truthy-bool truthy-iterable possibly-undefined explicit-override mutable-override \
  narrowed-type-not-subtype exhaustive-match unused-awaitable deprecated)
dev-tools:
	python3.14 -m venv .venv && $(VENV)/pip install -q -r tools/requirements-dev.txt
	@test -x $(LLVM)/clang-tidy && command -v shellcheck shfmt >/dev/null || echo "also: brew install llvm shellcheck shfmt"
format:
	$(LLVM)/clang-format -i $(STYLED)
	$(VENV)/ruff format -q $(PY) && $(VENV)/ruff check -q --fix $(PY)
	shfmt -w -i 2 -ci -bn -sr tools/zn tools/vendor-sucrase.sh
lint: lint-format lint-c lint-py lint-sh lint-ts lint-size lint-templates lint-docs deadcode
# the docs: the made pages current, every switch in docs/using.md, every folder README naming its files, no dead link
lint-docs:
	python3 tools/gen/reference.py --check
# the TypeScript and what is left of JavaScript (package.json; npm ci first): oxlint and oxfmt with the oxc-standard
# preset, tsc over each folder's tsconfig.json and the new-script template, prelude.inc current with prelude.ts
lint-ts: node_modules
	npm run --silent lint:check
	npm run --silent typecheck
	node tools/build.ts --check
	@mkdir -p $(OUT)/templates/scripts
	@sed 's/{{name}}/template_check/g; s/{{title}}/Template check/g' tools/zonai/templates/script.ts \
	  > $(OUT)/templates/scripts/template_check.ts
	@printf '{"extends": "../../../src/scripts/tsconfig.base.json", "include": ["*.ts", "../../../types/game.d.ts"]}\n' \
	  > $(OUT)/templates/scripts/tsconfig.json
	node_modules/.bin/tsc -p $(OUT)/templates/scripts
node_modules: package.json package-lock.json
	npm ci
	@touch $@
# all of it for the scripts' side: lint-ts, the tests without the game, the parity with the public SDK
.PHONY: scripts-check
scripts-check: lint-ts scripts-parity-test
	npm test --silent
lint-format:
	$(LLVM)/clang-format --dry-run --Werror $(STYLED)
	$(VENV)/ruff format --check -q $(PY)
	shfmt -d -i 2 -ci -bn -sr tools/zn tools/vendor-sucrase.sh
lint-c: $(OUT)/compile_commands.json
	$(LLVM)/clang-tidy -p $(OUT) --quiet $(CODE)
lint-py:
	$(VENV)/ruff check -q $(PY)
	$(VENV)/mypy $(MYPY) tools/zn.py tools/zonai tools/gen/docs.py tools/gen/gamedocs.py tools/gen/reference.py tools/gen/game_build.py
	$(VENV)/mypy $(subst 3.9,3.14,$(MYPY)) tools/re/romfs.py tools/gen/nodes.py tools/gen/gdschema.py tools/gen/catalogs.py tools/gen/game.py tools/gen/enums.py tools/gen/game_build.py
	$(VENV)/vulture --min-confidence 60 --ignore-names find_clock,actions,queries $(PY)
lint-sh:
	shellcheck tools/zn tools/vendor-sucrase.sh
# complexity <= 15, <= 80 lines, <= 7 parameters (a "#lizard forgives" with the reason exempts one); no duplicate blocks
lint-size:
	$(VENV)/lizard -C 15 -L 80 -a 7 -w -l cpp -l objectivec -l python src mods tests $(PY)
	@! $(VENV)/lizard -Eduplicate -l cpp -l objectivec -l python src mods tests $(PY) | grep -A12 '^Duplicate block'
	@for f in $(STYLED) $(PY); do n=$$(wc -l < $$f); [ $$n -le 900 ] || { echo "$$f: $$n lines (900 at most: split it)"; exit 1; }; done
# zn.py new's templates build as written
lint-templates:
	@mkdir -p $(OUT)/templates
	@sed 's/{{name}}/template_check/g; s/{{title}}/Template check/g' tools/zonai/templates/mod.c > $(OUT)/templates/template_check.c
	xcrun clang $(CFLAGS) -DZN_LIB='"template_check"' -fsyntax-only $(OUT)/templates/template_check.c
# a global symbol defined in one object and referenced by none (the libraries' API and Objective-C metadata aside)
deadcode:
	@rm -rf $(OUT)/obj && mkdir -p $(OUT)/obj
	@for f in $(filter src/% mods/%,$(CODE)); do xcrun clang $(CFLAGS) $$(test "$${f##*.}" = m && echo -fobjc-arc) -c $$f \
	  -o $(OUT)/obj/$$(echo $$f | tr / _).o || exit 1; done
	@nm -g -j --defined-only $(OUT)/obj/*.o | sort -u > $(OUT)/obj/defined
	@nm -u -j $(OUT)/obj/*.o | sort -u > $(OUT)/obj/used
	@comm -23 $(OUT)/obj/defined $(OUT)/obj/used | grep -vE '^_(zn_abi|zn_module|zn_stop|zn_save|main)$$|^_+OBJC_|^___(copy|destroy)_helper_block|^___destructor_|^___block_descriptor|^ltmp' > $(OUT)/obj/unused || true
	@if [ -s $(OUT)/obj/unused ]; then echo "defined, used nowhere:"; cat $(OUT)/obj/unused; exit 1; fi
# clang-tidy's flags: the build's own
$(OUT)/compile_commands.json: Makefile
	@mkdir -p $(OUT)
	@{ printf '['; sep=''; for f in $(CODE); do case $$f in *.m) x=-fobjc-arc;; *) x=;; esac; \
	  printf '%s\n{"directory": "%s", "file": "%s", "command": "clang %s %s -isysroot %s -c %s"}' \
	    "$$sep" "$(CURDIR)" "$$f" "$(CFLAGS)" "$$x" "$(SDK)" "$$f"; sep=','; done; printf '\n]\n'; } > $@
.PHONY: all reload docs game-data lint-ts enums test ghidra ghidra-analyze dev-tools format lint lint-format lint-c lint-py lint-sh lint-size lint-templates lint-docs deadcode

MAP_FLAGS := $(CFLAGS) -fobjc-arc -fvisibility=hidden -framework AppKit -framework QuartzCore -framework Foundation
$(OUT)/map.dylib: src/renderer/map.m src/renderer/map.h src/renderer/mask.h $(API) Makefile
	@mkdir -p $(@D)
	xcrun clang $(MAP_FLAGS) -dynamiclib -DMAP_PLUGIN $(MAP_DEFINES) -install_name @rpath/map.dylib $< -o $@
	codesign -s - -f $@

# the marks' runtime as a plugin (src/loader/rt/marks_rt.m, also built into the loader): <data>/zonai/marks-rt.dylib
MARKS_RT_SRC := src/loader/rt/marks_rt.m src/loader/ui/marks_rt.h src/renderer/map.h $(API)
$(OUT)/marks-rt.dylib: $(MARKS_RT_SRC) Makefile
	@mkdir -p $(@D)
	xcrun clang $(MAP_FLAGS) -dynamiclib -DMARKS_RT_PLUGIN $(MARKS_RT_DEFINES) -install_name @rpath/marks-rt.dylib $< -o $@
	codesign -s - -f $@

# a test data dir's runtime-allow.txt (verify.m): the cdhash of each signed image named, a line each
ALLOW_LIST = for f in $(1); do codesign -dvvv $$f 2>&1 | sed -n 's/^CDHash=//p'; done > "$(2)/runtime-allow.txt"; \
	chmod 600 "$(2)/runtime-allow.txt"

TEST_SHELL := src/loader/rt/marks_rt.m src/loader/verify.m src/renderer/map.m -framework Security
.PHONY: renderer-test
renderer-test: $(OUT)/map.dylib
	$(MAKE) OUT=$(OUT)/rev2 MAP_DEFINES="-DMAP_REVISION=2 -DMAP_STROKE=4" $(OUT)/rev2/map.dylib
	$(MAKE) OUT=$(OUT)/bad MAP_DEFINES="-DMAP_ABI=99" $(OUT)/bad/map.dylib
	xcrun clang $(MAP_FLAGS) tests/renderer_test.m $(TEST_SHELL) -o $(OUT)/renderer-test
	@set -e; temp=$$(mktemp -d "$(CURDIR)/$(OUT)/test.XXXXXX"); mkdir "$$temp/gen"; \
	  $(call ALLOW_LIST,$< $(OUT)/rev2/map.dylib $(OUT)/bad/map.dylib,$$temp); \
	  $(OUT)/renderer-test "$$temp" $< $(OUT)/rev2/map.dylib $(OUT)/bad/map.dylib

# the marks' shell and runtime through the loader's own entry points (tests/marks_runtime_test.m, the real sources),
# under the thread sanitizer, against signed fixtures: runtimes (v2, v3, a failing check, a refusing prepare, another
# ABI, another state layout, an unlisted one, a tampered copy of v2) and renderers (rev 3, rev 2, another ABI, one that
# throws). Each run in a fresh data dir under $(OUT).
FIX_FLAGS := $(MAP_FLAGS) -g -fsanitize=thread
RT_FIXTURES := rt-v2:-DMARKS_RT_REVISION=2 rt-v3:-DMARKS_RT_REVISION=3 \
	rt-checkfail:-DMARKS_RT_REVISION=7\ -DMARKS_RT_CHECK_FAILS rt-refuse:-DMARKS_RT_REVISION=8\ -DMARKS_RT_REFUSE \
	rt-abi2:-DMARKS_RT_REVISION=5\ -DMARKS_RT_ABI=2 rt-state2:-DMARKS_RT_REVISION=6\ -DMARKS_RT_STATE=2 \
	rt-unlisted:-DMARKS_RT_REVISION=9
MAP_FIXTURES := map:-DMAP_REVISION=3 map-v2:-DMAP_REVISION=2 map-bad:-DMAP_ABI=99
ALLOWED := rt-v2 rt-v3 rt-checkfail rt-refuse rt-abi2 rt-state2 map map-v2 map-bad map-throw
.PHONY: marks-runtime-test
marks-runtime-test:
	@set -e; mkdir -p $(OUT); fix=$$(mktemp -d "$(CURDIR)/$(OUT)/rtfix.XXXXXX"); \
	  for v in $(RT_FIXTURES); do n=$${v%%:*}; d=$${v#*:}; \
	    xcrun clang $(FIX_FLAGS) -dynamiclib -DMARKS_RT_PLUGIN $$d -install_name @rpath/marks-rt.dylib \
	      src/loader/rt/marks_rt.m -o $$fix/$$n.dylib; codesign -s - -f $$fix/$$n.dylib 2>/dev/null; done; \
	  for v in $(MAP_FIXTURES); do n=$${v%%:*}; d=$${v#*:}; \
	    xcrun clang $(FIX_FLAGS) -dynamiclib -DMAP_PLUGIN $$d -install_name @rpath/map.dylib src/renderer/map.m \
	      -o $$fix/$$n.dylib; codesign -s - -f $$fix/$$n.dylib 2>/dev/null; done; \
	  xcrun clang $(FIX_FLAGS) -dynamiclib -install_name @rpath/map.dylib tests/map_throw_fixture.m \
	    -o $$fix/map-throw.dylib; codesign -s - -f $$fix/map-throw.dylib 2>/dev/null; \
	  cp $$fix/rt-v2.dylib $$fix/rt-tampered.dylib; \
	  python3 -I -c 'import sys; p=sys.argv[1]; b=bytearray(open(p,"rb").read()); b[0x1000]^=0xff; \
	    open(p,"wb").write(b)' $$fix/rt-tampered.dylib; \
	  xcrun clang $(FIX_FLAGS) tests/marks_runtime_test.m src/loader/ui/marks.m $(TEST_SHELL) \
	    -o $$fix/marks-runtime-test; \
	  data=$$(mktemp -d "$(CURDIR)/$(OUT)/test.XXXXXX"); mkdir "$$data/gen"; \
	  $(call ALLOW_LIST,$(patsubst %,$$fix/%.dylib,$(ALLOWED)),$$data); \
	  $$fix/marks-runtime-test "$$data" "$$fix"

# the staged kit (KIT, default $(OUT)/kit-combined) through the new loader's startup path, on a copy of next/zonai
KIT ?= $(OUT)/kit-combined
.PHONY: kit-test
kit-test:
	xcrun clang $(MAP_FLAGS) tests/kit_test.m src/loader/ui/marks.m $(TEST_SHELL) -o $(OUT)/kit-test
	@set -e; d=$$(mktemp -d "$(CURDIR)/$(OUT)/kitrun.XXXXXX"); mkdir "$$d/gen"; \
	  cp -p $(KIT)/next/zonai/map.dylib $(KIT)/next/zonai/runtime-allow.txt "$$d/"; \
	  (cd $(KIT) && shasum -a 256 -c SHA256SUMS >/dev/null) && $(OUT)/kit-test "$$d"

# The renderer stays pinned. The extended SDK is checked by renderer-sdk-test and the ABI test.
ROUND_MAP_SHA := cca894684a602764db9834438c991e39b863293678190f6ad6baeda3c439e500
.PHONY: round-test
round-test:
	@set -e; mkdir -p $(OUT); r=$$(mktemp -d "$(CURDIR)/$(OUT)/round.XXXXXX"); \
	  mkdir -p $$r/round $$r/src/src; cp -R include $$r/src/include; cp -R src/sdk src/lib src/renderer $$r/src/src/; \
	  cp src/game_build.h $$r/src/src/; \
	  cp src/renderer/map.m src/renderer/mask.h src/sdk/shapes.c tests/round/Makefile tests/round/round_test.c $$r/round/; \
	  $(MAKE) -s -C $$r/round map.dylib sdk.dylib >/dev/null 2>&1; $(MAKE) -s -C $$r/round test; \
	  echo "$(ROUND_MAP_SHA)  $$r/round/map.dylib" | shasum -a 256 -c; \
	  codesign --verify --strict $$r/round/sdk.dylib

# the scripts' side of the public contract, offline (tests/parity/README.md): every native, event and typing against its
# source, contract.txt against the headers, and the map examples over the renderer's own library. WORLD: the installed
# game's own map files (tools/gen/world.py <folder>) instead of the made-up ones; PREPARED: data to compare them with
WORLD ?= tests/parity/world
PREPARED ?=
.PHONY: scripts-parity-test
scripts-parity-test: $(OUT)/mods/scripts.dylib node_modules
	$(MAKE) -f optional/bulk_markers/build.mk bulk-markers
	@rm -rf $(OUT)/parity && mkdir -p $(OUT)/parity/data/scripts
	xcrun clang -arch arm64 -g -O1 -mmacosx-version-min=14.0 -Iinclude -Isrc -Wall -Wextra -Werror -fobjc-arc \
	  tests/parity/runtime_test.m tests/parity/switch_store.m src/loader/settings.m src/sdk/rails.c src/sdk/overlays.c \
	  -framework Foundation -o $(OUT)/parity/runtime_test
	$(OUT)/parity/runtime_test $(OUT)/mods/scripts.dylib $(OUT)/optional/bulk_markers.dylib \
	  $(CURDIR)/$(OUT)/parity $(CURDIR) $(WORLD)
	node tests/parity/check.ts $(OUT)/parity $(PREPARED)
	node tools/build.ts
	@rm -rf $(OUT)/parity-js && mkdir -p $(OUT)/parity-js/data/scripts
	$(OUT)/parity/runtime_test $(OUT)/mods/scripts.dylib $(OUT)/optional/bulk_markers.dylib \
	  $(CURDIR)/$(OUT)/parity-js $(CURDIR) $(WORLD) $(CURDIR)/$(OUT)/scripts
	cmp $(OUT)/parity/dragon_routes.tsv $(OUT)/parity-js/dragon_routes.tsv
	cmp $(OUT)/parity/missing_armor.tsv $(OUT)/parity-js/missing_armor.tsv

# quest.track and quest.clear in the built sdk.dylib, asked as the socket asks them, over a fake game (tests/quest). QUESTS:
# the installed game's own quests.txt (tools/gen/cooking.py) instead of one made from the names and steps in data/game
QUESTS ?= $(OUT)/quest/offline/made.txt
.PHONY: quest-test
quest-test: $(OUT)/mods/sdk.dylib
	@rm -rf $(OUT)/quest && mkdir -p $(OUT)/quest/offline $(OUT)/quest/kit
	@awk '!/^#/ { r = $$1 " Mini " ($$1 !~ /_MiniGame$$/); for (i = 4; i <= NF; i++) r = r " " $$i ($$i == "Ready" ? ":-" : ":t"); \
	  print r }' data/game/challenges.txt > $(OUT)/quest/offline/made.txt
	cp $(QUESTS) $(OUT)/quest/offline/quests.txt
	cp data/game/nodes.txt $(OUT)/quest/offline/nodes.txt
	cp $< $(OUT)/quest/kit/
	xcrun clang -arch arm64 -g -Iinclude -fsanitize=address,undefined -fno-sanitize-recover=all tests/quest/mock.c -o $(OUT)/quest/mock
	cd $(OUT)/quest && python3 -B $(CURDIR)/tests/quest/regression.py && python3 -B $(CURDIR)/tests/quest/track.py

.PHONY: renderer-sdk-test
renderer-sdk-test: $(OUT)/mods/sdk.dylib
	xcrun clang -Iinclude tests/renderer_sdk_test.c -o $(OUT)/renderer-sdk-test
	cp $< $(OUT)/sdk-second.dylib
	$(OUT)/renderer-sdk-test $< $(OUT)/sdk-second.dylib
