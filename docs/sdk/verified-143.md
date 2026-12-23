# Map, journal tracking, inventory and optional text on 1.4.3

Build with `make all` and `make -C optional/natext all`. The SDK table keeps version 1 and the existing map offsets. Slot 78 is reserved and returns zero. Use the matching scripts library and SDK. Load the new loader only at startup.

## Local resources

Generate the quest and ingredient tables from an owned 1.4.3 RomFS directory containing the runtime index and image. Keep the output outside version control.

```sh
python3.14 -B tools/gen/cooking.py "$ROMFS" build/local
```

The paths below are relative to the Zonai data directory. Install the loader, signed map.dylib, mods/sdk.dylib and mods/scripts.dylib as a unit with the game closed. Keep existing names and include the version-specific entries from data/names.txt through the usual names generator. Verify the map signature with codesign --verify --strict before adding its CDHash to runtime-allow.txt (mode 0600). Only allow reviewed builds. The built-in runtime is sufficient. The optional marks-rt.dylib requires its own verified CDHash before a runtime reload.

Place build/local/quests.txt at quests.txt and the two generated modules under scripts/lib. Copy examples/scripts/materials.js and cooking.js into scripts, and examples/scripts/lib/inventory.js and cooking.js into scripts/lib. Preserve unrelated mods and resources.

## Commands

* `tools/zn quests` lists journal entries. `tools/zn call quest.tracked` returns the current stable ID, step and visible text. With menus closed, `tools/zn call quest.clear ID` accepts only the exact tracked ID. 0 means refused, 1 confirmed, 2 pending, and -1 uncertain. `tools/zn call quest.track ID EXPECTED` selects an open quest the same way, answering with the same numbers: EXPECTED is the ID quest.tracked just gave, or none for no marker, and 1 with nothing sent when ID is tracked already. In scripts: `game.quest.track(id, game.quest.tracked()?.id ?? "none")`, in a handler. Read tracking again on later frames. Never retry on a pending response or timeout. Compare journal steps and confirm the marker disappeared.
* The script commands `inventory list`, `inventory search apple` and `cooking preview Item_Fruit_A*5` log results without selecting or consuming anything. The recipe preview is an estimate, with explicit flags for uncertain effects.
* The map natives are documented in include/zonai/natives.def. Group temporary points and polygons by owner and clear only that owner. `renderer status` and `runtime status` report active revisions. Use reload, rollback or good on each module independently. A pan at a fixed zoom should give the same placements across switches.
* Keep optional/natext.dylib outside mods until explicitly loaded. Provide the local message index as resources/messages.txt. No text replacement is active on load. An opted-in developer supplies resources/bundle.tsv in the format in optional/natext/fixtures/v1.tsv, selects the actual language with `natext language CODE`, then uses `natext reload` and reopens the relevant menu. Use `natext rollback` and reopen to check restoration. `natext language off` returns to native messages. The test fixtures belong only in the test tree.

## Regression checks

Run `make test`, `make renderer-test`, `make renderer-sdk-test`, `make round-test`, `make marks-runtime-test` and `make -C optional/natext test`. For kit-test use a private directory with next/zonai/map.dylib, its runtime-allow.txt and SHA256SUMS, then pass KIT as an absolute path.

The following checks run in a temporary directory with generated local tables. Use an arm64 Mac with Node and Python 3.14.

```sh
set -e
qa=$(mktemp -d)
mkdir -p "$qa"/{tests,offline,kit,examples/scripts/lib,third_party/sucrase}
cp build/local/quests.txt "$qa/offline/"
cp build/mods/sdk.dylib "$qa/kit/"
cp tests/quest/regression.py "$qa/"
clang -Iinclude -fsanitize=address,undefined -fno-sanitize-recover=all tests/quest/mock.c -o "$qa/mock"
cp tests/cooking.test.mjs "$qa/tests/"
cp third_party/sucrase/sucrase.min.js "$qa/third_party/sucrase/"
cp examples/scripts/{materials,cooking}.js "$qa/examples/scripts/"
cp examples/scripts/lib/{inventory,cooking}.js build/local/scripts/lib/*-data.js "$qa/examples/scripts/lib/"
(cd "$qa" && python3.14 -B regression.py && node --test tests/cooking.test.mjs)
```
