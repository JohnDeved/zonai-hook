# src/scripts: scripts.dylib

The scripts library runs JavaScript and TypeScript mods: each `.js` or `.ts` file directly in `<data>/zonai/scripts`
in a JavaScriptCore context of its own, on the SDK's natives and nodes (`sdk.dylib`, through its surface `sdk`). The
scripts are evaluated while the library installs, so what a script registers at its top level (handlers, patches,
values) is staged like a C mod's. A change to any script or module in the folder (looked at every 60 frames) has the
library installed again (`again scripts`), and every script runs anew. It registers one mod, the switch `scripts`.

`make` builds it as `build/mods/scripts.dylib`, with Sucrase (`third_party/sucrase/sucrase.min.js`) embedded for
TypeScript and modules. Writing scripts: [your first script](../../docs/js/getting-started.md),
[TypeScript](../../docs/js/typescript.md), [the scripts' API](../../docs/js/api.md).

| File | What it does |
| --- | --- |
| `context.m` | the scripts' contexts and the `game` object: `game.on`, `game.later`, `game.value`, `game.modSwitch`, `game.patch`, `game.offsets`, `game.dualsense` (the DualSense handlers), `game.note`, `console.log`, and the prelude (`prelude.ts`) run in each; the events handed to the game's main thread; the Scripts switch honoured; errors reported as `<file>:<line>: <message>` |
| `switches.m` | `game.switch` and its `onChange`, and `game.value`'s `onChange`: the loader's slots compared with what each script was told, in C, once a frame on the game's main thread; JavaScript runs only for a change, the start and Scripts going off among them; nothing after a "stop" |
| `timers.m` | when `game.after`'s timers and a started node's `then` run: the soonest of all scripts compared with the clock, in C, once a frame; JavaScript (`prelude.ts`) runs only once it is due |
| `input.m` | `game.pad` (the controller taken, read with its analog triggers, buttons held back), `game.input.free` and `active`, `game.prompts.onDraw`, `game.buttons` and `game.keys`, `game.keep` (objects kept across installs, as JSON in the loader's kept memory, written at `ZN_STOP`), and the `key`, `tick` and `command` events |
| `marks.m` | `game.marks`: dots and polygons over the picture, checked, every script's kept by its name and handed to the loader as the library's one set |
| `zonai_inputs.inc` | `zonai.h`'s button and key names for `game.buttons` and `game.keys`, made by `tools/gen/docs.py` (`make docs`) |
| `game_offsets.inc` | `game.h`'s named offsets and constants for `game.offsets`, made by `tools/gen/docs.py` (`make docs`; `make lint` checks it is current) |
| `bridge.m` | the bridge to the game: the SDK's natives as `game.<area>.<name>` and `game.call`'s functions (arguments and outs placed by `natives.def`'s signatures through `src/lib/natives_call.h`; where each may run: a handler on the game's main thread, "(the game's threads)" in a patch too, "(any thread)" anywhere), and the nodes as calls (`game.query`, `game.oneshot`, `game.execute`, `game.seq`, `game.node`: each value in its own type through the SDK's surface `"nodes"`) |
| `gamedata.m` | `game.data`: game data as properties, from the schema (`<data>/zonai/gamedata.txt`): each path classed once as the `gd` natives reach it, and the proxy reading and writing through them |
| `patches.m` | `game.patch`: the trampolines (32 for all scripts), one `ctx` a patch reading the call running now, the handles (`enabled` off: no JavaScript at all; `calls`; `left`: over its rate, 2,000 a second or `{rate}` up to 20,000), `word` and `nop` |
| `reach.m` | past the natives: `game.mem`'s other types (`i8`..`i64`, `cstr`, `vec3`, `read`, `write`), `game.sym`, `game.upstream`, `game.call`, `game.shared` (one object a name for every script), `game.emit` and `game.on`'s other events (the libraries', through `h->emit` / `h->on_event`) |
| `files.m` | the scripts' files: found, compiled, evaluated each in its context, watched (a change installs the library again), modules (`require` of `./` and `../` paths inside the folder), the "ready" event at the first frame, and the library's `ZN_MOD` and `ZN_STOP` (the "stop" handlers, `game.keep`'s objects kept, the controller given back) |
| `thread.m` | the scripts' own thread: every line of JavaScript runs there, never on one of the game's threads (JavaScriptCore's collector cannot scan the stacks upstream moves them to). A thread with JavaScript to run (a handler on the game's main thread, a patch on the thread it hit) waits for it there, making the game calls it asks for (natives, nodes, `game.call`) meanwhile through a box of its own; a patch hit inside such a call runs there through the same box |
| `typescript.m` | TypeScript and modules through Sucrase, run in a context of its own: types taken out, `import` / `export` made `require` / `exports`, every line kept; a syntax error as `file:line: message` |
| `scripts_int.h` | what the library's files share: the limits (`PATCHES`, `RATE`, `WATCH_FRAMES`, the natives' argument counts), the shared state and functions |
| `game.base.d.ts` | the typings written by hand (`game.node`, `game.on`, `game.value`, `game.patch`, the patch context, ...); `tools/gen/docs.py --dts` adds the generated part (natives, events, enums, nodes, `GameData`, the catalogs) to make `game.d.ts` |
| `prelude.ts` | JavaScript over the natives, written in TypeScript: `game.enum`, the node namespaces, `game.after`, `game.vec`, `game.pouch.items`, `game.map.overlay`, `game.map.icon_add` with a height, ... |
| `prelude.inc` | made from `prelude.ts` (`npm run build`; `make lint-ts` checks it is current): its types taken out, as the C strings `context.m` evaluates in every script's context |
| `tsconfig.json` | the compiler options for `prelude.ts` |
| `tsconfig.base.json` | the compiler options for scripts: the `tsconfig.json` that `zn.py install` writes into the scripts' folder, and the one `examples/scripts` and `tests/scripts` extend |
