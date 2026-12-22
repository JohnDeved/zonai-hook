# TypeScript

Scripts can be TypeScript (`.ts`) as well as JavaScript (`.js`), and either can import modules. This page covers what
is supported, how a file becomes JavaScript, the module rules, the editor's configuration and the known limits. A first
script: [your first script](getting-started.md); the `game` object: [the scripts' API](api.md).

## What is supported

| In a `.ts` file | What happens |
| --- | --- |
| type annotations, `interface`, `type`, `declare`, generics, `as`, `satisfies`, `!`, `abstract` | taken out |
| `enum` and `const enum` | made into objects (both kinds, as plain enums) |
| class parameter properties (`constructor(private x: number)`) | made into assignments |
| `import` / `export`, `import type` | `require` / `exports`; type-only imports and unused ones taken out |
| `namespace` with values | taken out with its contents: see [limits](#limits) |
| everything else JavaScript has | left as it is, for JavaScriptCore to run |

A `.js` file runs as it is written, unless it has a line starting with `import` or `export`: then its imports and
exports are made into `require` and `exports` the same way.

## How it works

The scripts library embeds [Sucrase](https://github.com/alangpierce/sucrase) 3.35.1 (`third_party/sucrase`, bundled by
`tools/vendor-sucrase.sh`). When the scripts install, each `.ts` file, and each `.js` file with `import` or `export`,
goes through it: the `typescript` transform (for `.ts`) and the `imports` transform. Newer JavaScript syntax is not
lowered; JavaScriptCore runs it.

Sucrase only removes types. It does not check them: a script with a type error runs. The editor checks them
([below](#the-editor)), and `make lint-ts` does for the repository's own scripts.

Every line stays where it was, so the line of an error is the file's own: a runtime error at line 12 of `thrown.ts`
is reported as `thrown.ts:12: Error: ...`. A compiled file starts with `"use strict"`, so it runs in strict mode; a
plain `.js` file runs as written.

Sucrase runs in a JavaScriptCore context of its own, made the first time a file needs it; with only plain `.js`
scripts it is never loaded.

## Modules

A script imports other files of the scripts folder by a relative path:

```ts
import { where } from "./lib/format";
import { onceEvery } from "./lib/every.ts";
```

- Only `./` and `../` paths, and only files inside `<data>/zonai/scripts`. A bare name (`import x from "lodash"`) is
  an error at that line: `import lodash: no such file (./ or ../ in the scripts' folder)`. There is no npm and no
  `node_modules`.
- A path is tried as written, then with `.ts`, `.js`, `/index.ts` and `/index.js`. Declaration files (`.d.ts`) are
  never loaded.
- Only the files directly in the scripts folder are scripts. Files in subfolders are modules only: `lib/` is the usual
  place for them.
- A module runs once per script that imports it, in that script's context, the first time it is imported. Two scripts
  importing one module each get their own copy; nothing is shared between scripts. In an import cycle, a module sees
  the exports made so far.
- A module's own errors name its own file and line (`lib/format.ts:4: ...`). A module that does not compile makes
  the import throw with the reason.
- Editing a module, like editing a script, installs the scripts again.
- In a `.ts` file, an import whose names are never used is taken out (as TypeScript does), and its module does not
  run. An import for a module's side effects only is kept when written as `import "./lib/setup";`.

## Names and errors

| What | What happens |
| --- | --- |
| `a.js` and `a.ts` both in the folder | the first by name (`a.js`) runs; `a.ts` is left out with a red note `a.ts: left out, another script is named a too` (their `game.value` keys would be one) |
| a syntax error in a `.ts` file, or in a `.js` file with `import` / `export` | a red note and a log line `file.ts:<line>: <message>`; that file is left out, the others run |
| a syntax error in a plain `.js` file | a red note `file.js:<line>: SyntaxError: ...`; nothing of that file runs |
| an error while a script runs | a red note and a log line `file.ts:<line>: Error: <message>`, at the file's own line |
| `game.d.ts`, any `*.d.ts` | not a script, not a module: skipped |

The first three, and an error at a script's top level, happen while the scripts install: the loader's own note for the
install follows at once and takes the red note's place. The log (`<data>/zonai/zonai.log`, `tools/zn log 40`) keeps
them.

In the editor, a `.js` file beside a `.ts` file of the same name is not checked (TypeScript takes it for the `.ts`
file's output), while Zonai Hook runs the `.js` file and leaves the `.ts` one out. Give scripts distinct names.

## The editor

`tools/zn.py install` writes two files into `<data>/zonai/scripts` (with `tools/gen/docs.py --dts`):

- `game.d.ts`: the whole API, typed. The part written by hand is `src/scripts/game.base.d.ts`; the rest is made from
  `include/zonai/natives.def`, `include/zonai/events.def` and the installed game's data in `<data>/zonai`: its enums
  (`enums.txt`), its script nodes (`nodes.txt`) and its game data names (`gamedata.txt`).
- `tsconfig.json`: `src/scripts/tsconfig.base.json`'s options, for the files `*.ts`, `*.js` and `lib/**/*`.

Open the folder in Visual Studio Code. Its bundled TypeScript reads `tsconfig.json`; nothing needs to be installed.
Both files are written again by each install, so changes made to them there do not last.

The game's names are typed too: the nodes (`game.query.GetResidentPlayerPos`), game data (`game.data`'s paths, an
enum's members), and the catalogs a native takes (an item in `game.pouch.count`, an actor in `game.actor.find`, a
message file in `game.msg.text`, a place in `game.patch` and `game.sym`). The editor completes them, and a misspelt
literal is an error:

```ts
game.pouch.count("Item_Enemy_1B"); // error: not an ItemName
const name: string = pick(); // a string from a variable passes (the game answers 0 for an unknown one)
game.pouch.count(name);
```

The options and why:

| Option | Why |
| --- | --- |
| `"strict": true`, `"checkJs": true`, `"allowJs": true` | every check, for `.js` files too |
| `"moduleDetection": "force"` | each file is its own scope, as each script has its own context: two scripts can both declare `let last` |
| `"isolatedModules": true` | only what can be compiled one file at a time, as Sucrase does |
| `"module": "ESNext"`, `"moduleResolution": "Bundler"`, `"allowImportingTsExtensions": true` | imports as the scripts library resolves them: without an extension, or with `.ts` |
| `"target": "ES2022"`, `"lib": ["ES2022"]` | the language's own built-ins only: no browser globals (no `window`, `document`, `setTimeout`), as a script has none |
| `"types": []` | no Node.js globals (such as `process`), as a script has none |
| `"noEmit": true` | the editor only checks; the game compiles |

## Limits

- **Namespaces with values are dropped.** Sucrase takes `namespace Util { export const two = 2; }` out whole, so
  `Util` does not exist when the script runs. Use a module or a plain object. A `declare namespace` (types only) is
  fine.
- **Columns may be off.** A syntax error's message carries Sucrase's line and column: the line is right, the column
  may not be.
- **No top-level `await`.** A script is not an ES module, so `await` at its top level is a syntax error. Do the work in
  handlers.
- **No packages, no Node.js.** Only relative imports inside the scripts folder; no file or network access; no
  `setTimeout`: use `game.after` / `game.cancel`, `"frame"` handlers and `game.later` ([the API](api.md)).
- **Only `.js` and `.ts`.** `.tsx`, `.mts`, `.mjs` and the like are not picked up; JSX is not supported.

## Type-checking the repository's scripts

```sh
npm ci              # once: TypeScript, oxlint and oxfmt, their versions pinned
npm run typecheck   # the examples, the check's scripts, the tests, the prelude
make lint-ts        # that, the lint and the format, and the new-script template (part of make lint)
```

Each checked folder has a `tsconfig.json` that extends `src/scripts/tsconfig.base.json` and includes the repository's
typings, `types/game.d.ts` (`make docs` writes it from the sources and `data/game`).
[Contributing](../contributing.md#typescript) has the rest.
