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
LOADER := $(wildcard src/loader/*.[cm] src/loader/*/*.[cm]) src/hook/hook.c src/hook/scan.c
LIBS := $(patsubst mods/%.c,$(OUT)/mods/%.dylib,$(wildcard mods/*.c)) $(OUT)/mods/sdk.dylib $(OUT)/mods/scripts.dylib
all: $(OUT)/libzonai.dylib $(LIBS) $(OUT)/zn-re
$(OUT)/libzonai.dylib: $(LOADER) $(wildcard src/loader/*.h src/loader/*/*.h src/hook/*.h) $(API) Makefile
	@mkdir -p $(OUT)
	xcrun clang $(CFLAGS) -g -fobjc-arc -fvisibility=hidden -dynamiclib -install_name @rpath/libzonai.dylib $(LOADER) \
	  -framework Foundation -framework AppKit -framework GameController -o $@ && codesign -s - -f $@ 2>/dev/null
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
reload: $(LIBS)
	@tools/zn reload$(if $(FORCE),!) $(abspath $(LIBS))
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
TESTS := $(patsubst tests/%.c,$(OUT)/tests/%,$(wildcard tests/*.c))
SAN_hook_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_race_test := -fsanitize=thread
SAN_sdk_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_pouch_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_icons_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_stowed_gear_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_freecam_test := -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_camera_handoff_test := -fsanitize=address,undefined -fno-sanitize-recover=all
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
# the examples, the check's scripts and the template type-checked against types/game.d.ts by the TypeScript VS Code
# has (no npm); skipped, saying why, without node or that TypeScript
TYPESCRIPT_JS ?= /Applications/Visual Studio Code.app/Contents/Resources/app/extensions/node_modules/typescript/lib/typescript.js
lint-ts:
	@if ! command -v node > /dev/null || [ ! -f "$(TYPESCRIPT_JS)" ]; then echo "lint-ts: skipped (no node or TYPESCRIPT_JS)"; \
	else mkdir -p $(OUT)/templates/scripts \
	  && sed 's/{{name}}/template_check/g; s/{{title}}/Template check/g' tools/zonai/templates/script.ts \
	    > $(OUT)/templates/scripts/template_check.ts \
	  && printf '{"extends": "../../../src/scripts/tsconfig.base.json", "include": ["*.ts", "../../../types/game.d.ts"]}\n' \
	    > $(OUT)/templates/scripts/tsconfig.json \
	  && node tools/tscheck.js "$(TYPESCRIPT_JS)" examples/scripts tests/scripts $(OUT)/templates/scripts; fi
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
