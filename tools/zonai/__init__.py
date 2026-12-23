r"""Install, check, benchmark and update Zonai Hook: its loader and mod libraries.

The running game itself: make reload and tools/zn (the loader's developer socket); the player: the Zonai Hook panel
(key 9) and menu.

  install [--app A] [--campfire] [--remove]   build; the loader and all libraries into <data>/zonai (the start versions:
                                 zonai/mods/<lib>.dylib), the loader in the app's Info.plist
  check --app A --out DIR [--build DIR] [--prompts playstation] [--controls "south = a\neast = b"] [--reload-test]
                                 a scripted session with the libraries: every mod in, the free camera flying (and back),
                                 a bow fused (its cost taken once, none over shots; the save needs a bow and materials);
                                 --reload-test: one library reloaded while it flies, 20 in a row, an unchanged one
                                 skipped, a refused one, a mod library added and unloaded, the free camera unloaded
                                 while flying, keep / start, a path with a space, latest, an old-ABI library refused,
                                 the panel, the developer socket (read, dis, trace, watch, window), the bow fuse
                                 reloaded, unloaded (its sites the game's own) and back (its fuse kept)
  session --app A --out DIR [--build DIR] [--mods LIB,...]
                                 a game for research on a copy of the save (3 h at most, 30 min idle): tools/zn
                                 (ZONAI_SOCK=DIR/settings/zonai/dev.sock), buttons with tools/zn pad
  update [--bench] [--force] [--no-install] [--app A] [--backups DIR]
                                 upstream's latest into the app: backup, update_runtime.py, install, check (and bench);
                                 any failure puts the backup back; --no-install: try it, then put the backup back
  rehearse --top NEW --app A --zonai DIR --save SAVE --upstream DIR --work DIR
           [--romfs-mods DIR] [--verdict pass|fail|sign|interrupt] [--play]
                                 update on clones in one new folder, in a macOS sandbox that lets it write there alone;
                                 the runtime's build and the check stood in for (--verdict: how they end), no game;
                                 --play: both for real, one silent light game
  bench --a A --b B [--a-env K=V] [--b-env K=V]   A B B A on a fixed route; fails when B is slower than the noise
  new mod <name> | new script <name> [--scripts DIR]
                                 a mod (mods/<name>.c) or a script (<data>/zonai/scripts/<name>.ts) that works as is
"""
