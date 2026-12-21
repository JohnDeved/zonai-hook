# Optional inventory icon remapping for 1.4.3

Build and run the synthetic tests with `make -C optional/naticon all test` on arm64 macOS with Python 3.14.
The Makefile builds naticon.c and its naticon.h surface. naticon_test.c uses make_fixtures.py data with
AddressSanitizer and ThreadSanitizer.

Keep naticon.dylib in the loader's optional directory. In a running session use
`tools/zn load "$Z/optional/naticon.dylib"`, where Z is the absolute path to the zonai data directory.
Check `tools/zn naticon` for `native 1`. The module checks the item cell setup call before redirecting an icon.
It changes the name passed to the game's own icon loader. The game manages texture loading and release.
Only the inventory cells are in scope. Equipping, stock, names and other assets stay under game control.

Supply a local resources/icons.txt with one case-sensitive filename stem per line from the owned
UI/Tex/Icon/*.bntx.zs files. Keep this catalog and all game files out of version control.
Atomically replace resources/icons.tsv with the following tab-separated empty generation first.

```
zonai-icons	1
end	0
```

Append `naticon reload` as a line in the loader's commands.txt. Check the current generation with
`tools/zn naticon`. Replace the bundle with a mapping and repeat the reload.

```
zonai-icons	1
icon	Item_Fruit_A	Item_Ore_A
end	1
```

Close and reopen Materials. Verify a diamond icon, the Apple label and the original count.
An unknown target must increment refusals and leave the previous generation visible.
Append `naticon rollback` to commands.txt and reopen Materials to restore the apple.
A staged change waits while the item page draws. Rollback changes the active generation in memory only.
Remove or replace the mapping file before a future reload. Published names remain valid for the process
lifetime. At 64 generations or 4 MiB of retained storage, restart before adding new generations.
