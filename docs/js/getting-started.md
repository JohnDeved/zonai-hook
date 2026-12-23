# Your first script

A script is a JavaScript or TypeScript file that Zonai Hook runs inside the game; it can be changed while the game runs.
This page walks through one: where it goes, how to see it run, a value in the panel, a typed version, the editor, a
module of your own, and how to find out what went wrong. The whole API is in [the scripts' API](api.md), how TypeScript
is handled in [TypeScript](typescript.md), and finished examples in
[examples/scripts](../../examples/scripts/README.md).

## Before you start

- Zonai Hook is installed ([install](../install.md)): `tools/zn.py install` puts the loader and the libraries in place,
  among them `sdk` (the game calls) and `scripts` (the scripts' host).
- `<data>` is `~/Library/Application Support/MacNativeGames/TOTK`. Scripts live in `<data>/zonai/scripts`.
- `tools/zn.py install` also writes `game.d.ts` and `tsconfig.json` into that folder, for the editor.

## How scripts run

Each `.js` or `.ts` file directly in `<data>/zonai/scripts` is a script, and each runs in a JavaScriptCore context of
its own: its globals are its own. Files in subfolders, such as `lib/`, are not run; they are modules a script can
import.

The scripts run when the `scripts` library installs: when the game starts, and again whenever a script or module in
the folder is added, changed or removed. The folder is looked at every 60 frames, so a saved change is in within about
a second. Each time, every script runs again from its first line, with fresh variables.

A script's top level registers what it needs: event handlers (`game.on`), patches (`game.patch.*`) and panel values
(`game.value`). These are staged with the library like a C mod's patches. Calls into the game go in the handlers,
which run on the game's main thread ([threads](../threads.md)).

Keep calls into the game out of the top level. At the game's start the SDK library and the scripts library go in
together, in one batch, and the SDK's natives answer only once that batch is in: a native called at a script's top
level during that first install gets 0 or `undefined` (an enum such as `game.enum.PouchCategory` is `undefined`).
Later installs, after an edit, have the SDK in already, so the same line would work then and fail at the next start.

## A first script

Save this as `<data>/zonai/scripts/hello.js` while the game runs:

```js
// hello.js: Link's position in a note every 30 seconds.
console.log("hello.js is in");

function note() {
  game.after(30 * 1000, note); // the next one
  const pos = game.player.pos();
  if (pos) {
    game.note(`Link at ${pos.map((v) => v.toFixed(0)).join(", ")}`);
  }
}
game.on("ready", note);
```

`console.log` writes a line to the log. `"ready"` comes once, at the script's first frame; `game.after` runs a function
once so many milliseconds have passed, so `note` asks for its own next turn, and nothing of the script runs in between.
`game.player.pos()` is one of the SDK's natives and returns `[x, y, z]`, or `undefined` while there is no player (before
a save is loaded); `game.note` shows a line over the game. There is a `"frame"` event too, once a frame: for what really
changes each frame, not for waiting, and not for asking a switch or a value, whose `onChange` tells of a change.

## Seeing it run

Within a second of saving, the loader's green note for the install shows at the bottom of the game window
(`Zonai installed again: scripts gen 2 · ...`), and then the first note with Link's position, at the
script's first frame. Another follows every 30 seconds.

The log, `<data>/zonai/zonai.log`, has the library's lines:

```sh
tail -f "$HOME/Library/Application Support/MacNativeGames/TOTK/zonai/zonai.log"
```

Among them, in this order:

```text
14:02:11 scripts: changed, installed again
14:02:11 script hello.js: hello.js is in
14:02:11 scripts: 1 script, 0 patches
```

followed by the loader's line for the library's new generation (`scripts: generation <n> in, ...`).

From the repository, `tools/zn follow 60` prints the log as it is written and `tools/zn log 40` its last lines (both
through the running game's socket: [the developer socket](../reference/socket.md)).

## When something goes wrong

An error in a script is a red note over the game, `<file>:<line>: <message>`, and a log line
`scripts: <file>:<line>: <message>`. Calling `game.player.pos()` at the top level, on line 2, gives:

```text
hello.js:2: Error: game.player.pos: on the game's thread only (in a handler)
```

The other scripts run on. A script that throws at its top level keeps what it registered before the line that threw;
a handler that throws is reported each time and stays registered. Fix the file and save it: the scripts run again.

An error at the top level, a syntax error, or a script left out happens while the library installs, and the loader's
note for the install comes right after and takes the red note's place. Read those in the log (`tools/zn log 40`).

## A value in the panel

`game.value` makes a live number the player can change in the Zonai Hook panel. It returns a function that reads the
value as it is now:

```js
const every = game.value("seconds", "Hello: a note every (s)", 5, 600, 30);
let next = 0;

function note() {
  game.cancel(next);
  next = game.after(every() * 1000, note);
  const pos = game.player.pos();
  if (pos) {
    game.note(`Link at ${pos.map((v) => v.toFixed(0)).join(", ")}`);
  }
}
every.onChange(note);
```

Its `onChange` calls `note` with the number at the script's first frame, then each time the player changes it: a new
time counts at once.

The panel (key 9; [using the mods](../using.md)) lists it on its Values page with its title, under the scripts
library. Its key is the script's name and the value's: `hello.seconds`. A change is kept in
`<data>/zonai/zonai-values.txt` across starts. It can be set from a shell too:

```sh
tools/zn value hello.seconds 10
```

## A typed version

The same script in TypeScript. Put it in place of `hello.js` (two scripts with one name are not both run: the second
is left out with a note):

```ts
// hello.ts: Link's position and the Keese Wings in the pouch, in a note every so many seconds.
const every: () => number = game.value("seconds", "Hello: a note every (s)", 5, 600, 30);

function where(pos: Vec3): string {
  return pos.map((v) => v.toFixed(0)).join(", ");
}

function note(): void {
  game.after(every() * 1000, note); // the next one
  const pos = game.player.pos();
  const wings: number = game.pouch.count("Item_Enemy_18");
  if (pos) {
    game.note(`Link at ${where(pos)}, ${wings} Keese Wings`);
  }
}
game.on("ready", note);
```

The types are taken out when the file loads; they are not checked there. The editor checks them.

`tools/zn.py new script <name>` writes a script like this one, `<data>/zonai/scripts/<name>.ts`, from
`tools/zonai/templates/script.ts`. A name is lower case letters, digits and `_`, starting with a letter; one that is
taken is refused. The script works as written, and `new` can be run while the game runs.

## Opening the folder in VS Code

Open `<data>/zonai/scripts` as a folder in Visual Studio Code:

```sh
open -a "Visual Studio Code" "$HOME/Library/Application Support/MacNativeGames/TOTK/zonai/scripts"
```

VS Code's own TypeScript reads `tsconfig.json` and `game.d.ts` there; nothing needs to be installed. It completes the
whole `game` object: the natives with their parameters, the game's enum members, script node names with their inputs
and outputs, game data paths and event names. It marks type errors as you type, in `.js` files too. `game.d.ts` is
written again by each `tools/zn.py install`, so do not edit it.

## A module of your own

Code shared between scripts goes in a module under `lib/`. `lib/` is not run as a script; a script imports from it
with a relative path:

```ts
// lib/format.ts: helpers the scripts import (lib/ is not run as a script).

/** A position as "x, y, z" in whole units. */
export function where(pos: Vec3): string {
  return pos.map((v) => v.toFixed(0)).join(", ");
}
```

```ts
// hello.ts
import { where } from "./lib/format";

const every = game.value("seconds", "Hello: a note every (s)", 5, 600, 30);

function note(): void {
  game.after(every() * 1000, note); // the next one
  const pos = game.player.pos();
  if (pos) {
    game.note(`Link at ${where(pos)}`);
  }
}
game.on("ready", note);
```

A module runs once for each script that imports it, in that script's context: two scripts importing one module each
get their own copy. Editing a module installs the scripts again, like editing a script.
[TypeScript](typescript.md#modules) has the rules.

## Debugging

- `console.log(...)` writes one log line, `script <file>: <parts joined by spaces>`. Each part is turned into text as
  JavaScript's `String()` does, so an object prints as `[object Object]`: use `JSON.stringify`.

  ```ts
  game.on("pouch_changed", (e) => {
    console.log("pouch_changed", JSON.stringify(e)); // {"category":"Material","index":3,...}
    console.log(e.item, e.old, "->", e.new); // Item_Enemy_18 12 -> 13
  });
  ```

- `game.note(text)` shows a line over the game for about three seconds; `game.note(text, true)` shows it in red. A
  note made at the top level is replaced at once by the loader's note for the install (and at the game's start, before
  its window shows, it is not shown at all); `note: <text>` is in the log either way.
- `tools/zn call <area>.<name> [args]` runs a native from a shell, on the game's main thread, to see what it answers
  before a script uses it: `tools/zn call pouch.count Item_Enemy_18`. `tools/zn natives` lists them,
  `tools/zn enums PouchCategory` shows an enum's members, `tools/zn nodes Pouch` the script nodes matching.
- `tools/zn state` shows the libraries (the scripts library's generation goes up each time it installs again) and the
  live values.
- To take a script out, move it out of the folder (or rename it to another extension): the scripts install again
  without it. `tools/zn unload scripts` takes every script out until the game's next start.

## Next

- [The scripts' API](api.md): every part of `game`, the threads, the limits.
- [TypeScript](typescript.md): what is supported, modules, the editor's configuration.
- [The examples](../../examples/scripts/README.md): the pouch, a patch with the per-save store, a module.
- [Events](../sdk/events.md), [natives](../sdk/natives.md), [places](../reference/places.md): the lists.
