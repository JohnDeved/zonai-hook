# Zonai Hook

Mods for MacNativeGames' Tears of the Kingdom 1.4.3 on the Mac, changed and added **while the game runs**. A loader
injected at the game's start keeps every patch and swaps a mod library's new build in on `make reload`; mods are
written in C, or as scripts in JavaScript or TypeScript that reload the moment they are saved. Upstream's runtime stays
as it is.

| Switch (the Zonai Hook panel, `zonai-mods.txt`) | Mod |
| --- | --- |
| `freecam`, `freecam_map`, `freecam_world` | A free camera (key 0 / touchpad): fly and look with the sticks; the minimap follows it and the world loads around it |
| `cart_surf` | No shield wear surfing on carts, sleds and ice |
| `korok_map`, `korok_minimap` | Every Korok on the map and minimap, the found ones checked |
| `ps_prompts` | PlayStation buttons where the button icon mod draws them |
| `bow_trigger` | The DualSense's R2 bowstring builds up as Link draws |
| `bow_fuse` | A material fused to a bow: every arrow from that bow gets it free, saved with the game |
| `sdk` | The SDK for the other mods: the game's script nodes as typed calls (its logic graphs' triggers and held nodes too), game data, the game's events by name, natives, a per-save store |
| `scripts` | Scripts in `<data>/zonai/scripts` (`.js` or `.ts`), reloaded when one changes |

How to use each one: [docs/using.md](docs/using.md). Example scripts to copy in, among them
[survival.ts](examples/scripts/survival.ts): hunger, thirst and rest in a HUD, filled by eating, drinking and sleeping,
slowing Link and taking hearts when they run low (the game's own nodes, its life and stamina, its eat event, the store):
[examples/scripts](examples/scripts/README.md).

## Quick start

On a Mac with Apple silicon, macOS 14 or later, the game installed and Xcode's command line tools
([everything it needs](docs/install.md)):

```sh
git clone https://github.com/JohnDeved/zonai-hook && cd zonai-hook
make                          # the loader and every mod library
python3 tools/zn.py install   # with the game closed; then start the game
```

The Zonai Hook panel opens with key 9 (or a touchpad hold). `python3 tools/zn.py install --remove` takes it out again.

## A mod in a few lines

A script, saved into `<data>/zonai/scripts/where.ts` while the game runs (`<data>` is
`~/Library/Application Support/MacNativeGames/TOTK`; VS Code completes and checks it, nothing to install):

```ts
const every = game.value("seconds", "Where: a note every (s)", 5, 600, 60);

function note() {
  game.after(every() * 1000, note); // the next one
  const pos = game.player.pos();
  if (pos) {
    game.note(`Link at ${pos.map((v) => v.toFixed(0)).join(", ")}`);
  }
}
game.on("ready", note);
```

A C mod (`mods/cart_surf.c`, shortened): two sites on named places in the game's code, swapped in with `make reload`:

```c
static void at_wear(ZNContext *c) {
    if (*on && GAME(uint8_t, c->x[0] + WEAPON_FUSED) && (GAME(uint32_t, c->x[0] + WEAPON_FLAGS) & WEAPON_SLIPPERY)) {
        zn_set_q_f(c, 0, 0); /* the surf wear ratio the game just loaded into s0: none */
    }
}

static const ZNSite SITES[] = {ZN_AFTER("shield_surf_wear_load", at_wear) /* ... */};

ZN_MOD(cart_surf, 20, "cart_surf", "No shield wear surfing on carts, sleds, ice", "Shield surfing", NULL) {
    on = h->sw("cart_surf");
    return ZN_SITES(SITES);
}
```

`python3 tools/zn.py new script <name>` or `new mod <name>` starts one that works as it is.

## Documentation

[docs/](docs/README.md): installing, the mods, your first script and your first C mod, the scripts' API and
TypeScript, patching the game, the SDK (script nodes, natives, events, game data, the store), [what a mod can do in
the game](docs/game.md) with checked recipes, threads, troubleshooting, the reverse-engineering workflow and tools,
contributing, and the generated references: the host API, every native, event, named place and socket command, and
the game's own (every script node, game data value, enum, actor, pouch item, message, location, event and what its
flowchart's actors do, animation command, UI screen and quest). Each source folder has a README saying which file does
what.

## Development

```sh
make             # build;  make reload: the changed libraries into the running game
make test        # unit tests under the sanitizers
make lint        # formats, clang-tidy, ruff and mypy, TypeScript, sizes, the docs (make dev-tools first)
make docs        # the generated reference pages and types/game.d.ts
make game-data   # the game's own lists (data/game) again from a copy of the app (APP=...), then make docs
python3 tools/zn.py check --app <a copy of the app> --save <a test save> --out <dir> --reload-test   # the live checks on a test copy
```

[docs/contributing.md](docs/contributing.md) has the rest. TypeScript is compiled in the game by
[Sucrase](https://github.com/alangpierce/sucrase) (MIT), vendored in `third_party/sucrase` with its licenses.
