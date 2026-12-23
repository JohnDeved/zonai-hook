#!/usr/bin/env python3.14
"""The campfire's files for an installation's RomFS mods, built on what other mods have there; written to a new folder.

place.py <the app's romfs> <the mods folder> <the kept originals> <a new folder>: the mods folder is only read. The new
folder gets mods/ (the campfire's files and the whole manifest.tsv) and originals/ (those files as they were before: what
is not kept yet). tools/zonai/campfire.py puts both in place. It ends with an error, and nothing is to be placed, when a
file of another mod's would lose anything.
"""

from __future__ import annotations

import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "re"), str(HERE.parents[2] / "tools/re")]
import campfire_ui as ui
import layout
import msbt
import romfs
import romfs_mod


def copy(name: str, src: Path, dest: Path) -> None:
    """A file, when there is one, to the same place in another folder."""
    if (src / name).is_file():
        (dest / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src / name, dest / name)


def lost(before: bytes, after: bytes) -> list[str]:
    """What of a message pack's own texts a build changed or left out ([]: nothing)."""
    old, new = layout.sarc_read(before)[0], layout.sarc_read(after)[0]
    shared = (ui.MESSAGES, ui.PROMPTS, ui.SHOP_MESSAGES)
    out = [name for name in old if name not in shared and old[name] != new.get(name)]
    ours = {*ui.labels(), *ui.screen_texts("en"), ui.PROMPT_LABEL, *ui.OLD_PROMPT_LABELS, ui.PROMPT}
    for name in shared:
        was, now = msbt.read(old[name]), msbt.read(new[name])
        out += [
            f"{name} {label}"
            for label in was.labels()
            if label not in ours and (label not in now.labels() or was.text(label) != now.text(label))
        ]
    return out


def made_from_the_game(mod: romfs_mod.RomfsMod, files: ui.Files, path: str) -> bool:
    """Whether a file is this mod's built on the game's own: an earlier placing's whose original was not kept."""
    there = mod.mods / path
    if not there.is_file() or not files.is_ours(path, mod.decode(path, there.read_bytes())[0]):
        return False
    return mod.decode(path, there.read_bytes())[0] == ui.Files(mod.rom).build(path, mod.rom.read(path))


def main() -> None:
    """The command line."""
    game, mods, originals, new = (Path(a) for a in sys.argv[1:5])
    rom = romfs.Rom(game)
    checks = ui.check_flowchart(rom.read(ui.FLOWCHART))
    if not all(checks.values()):
        sys.exit(f"the event is not as it should be: {[k for k, ok in checks.items() if not ok]}")
    paths = [ui.FLOWCHART, *ui.FIRE_PACKS, *ui.packs(rom)]
    for name in (*paths, romfs_mod.TABLE, "manifest.tsv"):
        copy(name, mods, new / "mods")
        copy(name, originals, new / "originals")
        copy(str(Path(name).with_suffix(".none")), originals, new / "originals")
    (new / "mods").mkdir(parents=True, exist_ok=True)
    files = ui.Files(rom)
    mod = romfs_mod.RomfsMod(rom, new / "mods", ui.Files.is_ours, files.strip, new / "originals")
    files.base = mod.base
    for path in paths:
        none = mod.originals / Path(path).with_suffix(".none")
        if not (mod.originals / path).is_file() and not none.is_file() and made_from_the_game(mod, files, path):
            none.parent.mkdir(parents=True, exist_ok=True)
            none.write_text("the mods folder had none\n")
    mod.keep(paths)
    sizes = {}
    for path in paths:
        there = mod.mods / path
        before = mod.decode(path, there.read_bytes())[0] if there.is_file() else rom.read(path)
        if path == ui.FLOWCHART:  # the event is this mod's alone
            data, dictionary = rom.read(path), layout.unzstd(rom, rom.raw(path))[1]
        else:
            data, dictionary = mod.source(path)
        built = files.build(path, data)
        if path.startswith("Mals/") and (gone := lost(before, built)):
            sys.exit(f"{path} would lose another mod's: {', '.join(gone[:5])}")
        mod.put(path, built, dictionary)
        sizes[path] = len(built)
    mod.sizes(sizes)
    table, dictionary = mod.decode(romfs_mod.TABLE, (mod.mods / romfs_mod.TABLE).read_bytes())
    mod.put(romfs_mod.TABLE, ui.room_for_goods(table, rom, rom.read(romfs_mod.TABLE)), dictionary)
    print("\n".join([*paths, romfs_mod.TABLE]))


if __name__ == "__main__":
    main()
