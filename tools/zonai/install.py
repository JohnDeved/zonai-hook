"""Install and remove: the loader, the libraries, the data the SDK reads; totk-homebrew's folder moved once."""

from __future__ import annotations

import plistlib
import re
import shutil
import sys
import tarfile
import tempfile
import time
from pathlib import Path
from typing import TYPE_CHECKING

from zonai import campfire
from zonai.common import DATA, LIB_HOME, LSREGISTER, MODS_HOME, ROOT, TEXT_END, has_campfire, main_binary, run, say
from zonai.world import write_world

if TYPE_CHECKING:
    from collections.abc import Sequence


# ---- install ----
def set_lib(app: Path, value: str | None) -> None:
    """LSEnvironment DYLD_INSERT_LIBRARIES (None: out); signed again as upstream signs, when it changed."""
    path = app / "Contents/Info.plist"
    plist = plistlib.loads(path.read_bytes())
    env = dict(plist.get("LSEnvironment") or {})
    if env.get("DYLD_INSERT_LIBRARIES") == value:
        return
    if value is None:
        env.pop("DYLD_INSERT_LIBRARIES", None)
    else:
        env["DYLD_INSERT_LIBRARIES"] = value
    plist["LSEnvironment"] = env
    path.write_bytes(plistlib.dumps(plist))
    requirement = f'-r=designated => identifier "{plist["CFBundleIdentifier"]}"'
    run("codesign", "--force", "--sign", "-", requirement, app, check=True, quiet=True)
    if run("codesign", "--verify", "--strict", app, quiet=True).returncode:
        say(f"{app}: the signature does not verify", 1)
    run(LSREGISTER, "-f", app)


def place(src: Path, dest: Path) -> None:
    """A new file renamed over the old: a running game keeps the one it mapped."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dest.with_suffix(".new"))
    dest.with_suffix(".new").replace(dest)


ICONS = DATA / "zonai/icons"  # the SDK's sources for captured icons (icon.compose): bows and their materials
OLD_ICONS = DATA / "zonai/bow_fuse/icons"  # where they were before the SDK made them


BOW_ICON_ACTORS = r"^(?!Armor_)(?!Weapon_(?!Bow_))"  # the bows and everything a bow can be fused with


def write_icons(folder: Path, romfs: Path | None = None) -> None:
    """The game's bow and material icons as PNGs for the SDK's icon.compose (those missing; romfs.py, Python 3.14)."""
    source = ("--romfs", romfs) if romfs else ()
    if run(ROOT / "tools/zn", "romfs", "icons", folder, BOW_ICON_ACTORS, *source, quiet=True).returncode:
        say("the icons were not made (the SDK's icon.compose has no sources)")


def bow_icons() -> None:
    """The installed game's icons. The folder bow_fuse had them in becomes the SDK's, so they are not decoded again."""
    if OLD_ICONS.is_dir() and not ICONS.exists():
        OLD_ICONS.replace(ICONS)
    write_icons(ICONS)


def own_names(dest: Path, ours: set[str]) -> list[str]:
    """The lines of an installed names.txt that name places data/names.txt does not: put there for an optional library.

    As they are, their words too: the loader refuses one whose word is not this game's.
    """
    if not dest.is_file():
        return []
    lines = dest.read_text(encoding="utf-8").splitlines()
    return [line for line in lines if (m := re.match(r"main\+0x[0-9a-f]+ (\S+)", line)) and m.group(1) not in ours]


def write_names(app: Path, dest: Path, more: Sequence[str] = ()) -> None:
    """data/names.txt for the loader's sym: each code entry with its word in this game's main (checked at load).

    What an optional library's names.txt added to the installed one stays, at the end; more: such lines, where missing.
    """
    code = main_binary(app).read_bytes()
    lines = ["# data/names.txt as zn.py wrote it: main+0x<offset> <name> [<the word there in this game's main>]"]
    ours: set[str] = set()
    for line in (ROOT / "data/names.txt").read_text().splitlines():
        m = re.match(r"main\+0x([0-9a-f]+) (\S+)", line)
        if m:
            off = int(m.group(1), 16)
            word = f" {int.from_bytes(code[off : off + 4], 'little'):#010x}" if off < TEXT_END else ""
            lines.append(f"main+{off:#x} {m.group(2)}{word}")
            ours.add(m.group(2))
    own = own_names(dest, ours)
    there = ours | {line.split()[1] for line in own}
    if own := [*own, *(line for line in more if line.split()[1] not in there)]:
        lines += ["# not in data/names.txt: kept from before", *own]
    dest.parent.mkdir(parents=True, exist_ok=True)
    new = dest.with_suffix(".new")
    new.write_text("\n".join(lines) + "\n", encoding="utf-8")
    new.replace(dest)


def write_nodes(app: Path, dest: Path) -> None:
    """The game's script nodes for the SDK's node invoker (tools/gen/nodes.py, Python 3.14)."""
    if run(ROOT / "tools/gen/nodes.py", "--main", main_binary(app), "-o", dest, quiet=True).returncode:
        say("the node schema was not made (the SDK's node natives fail)")


def write_gamedata(dest: Path) -> None:
    """Game data's schema for scripts and tools/zn call gd.*, and the mods' catalogs beside it: the repository's.

    The schema: data/game/gamedata.txt (tools/gen/gdschema.py). The catalogs (tools/gen/catalogs.py): each weapon's,
    bow's and shield's durability new, for mods/durability.c (data/game/durability.txt); each weapon's and bow's
    scabbards and quivers, for mods/stowed_gear.c (data/game/sheaths.txt).
    """
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / "data/game/gamedata.txt", dest)
    for catalog in ("durability.txt", "sheaths.txt"):
        shutil.copyfile(ROOT / "data/game" / catalog, dest.parent / catalog)


def write_enums(app: Path, dest: Path) -> bool:
    """The game's named enums for scripts and the socket (tools/gen/enums.py); whether the mods' names are its own."""
    if run(ROOT / "tools/gen/enums.py", "data", "-o", dest, "--main", main_binary(app), quiet=True).returncode:
        say("the enums were not made (enums.txt: no enum names in scripts and the socket)")
    return run(ROOT / "tools/gen/enums.py", "check", "--main", main_binary(app)).returncode == 0


def write_typings(scripts: Path) -> None:
    """The scripts' typings for an editor: game.d.ts and tsconfig.json in their folder (tools/gen/docs.py --dts)."""
    home = scripts.parent
    args = ["--nodes", home / "nodes.txt", "--enums", home / "enums.txt", "--gamedata", home / "gamedata.txt"]
    if run(sys.executable, ROOT / "tools/gen/docs.py", "--dts", scripts, *args, quiet=True).returncode:
        say("the scripts' typings were not made (game.d.ts)")


OLD_HOME, OLD_SETTINGS = "homebrew", ("homebrew-mods.txt",)  # the names before Zonai Hook (beside the folder)
OLD_VALUES = "homebrew-values.txt"  # the live values, in the folder


def merge(src: Path, dest: Path) -> None:
    """Src's files into dest where dest has none (dest's own win), src emptied."""
    dest.mkdir(parents=True, exist_ok=True)
    for item in src.iterdir():
        target = dest / item.name
        if item.is_dir() and not item.is_symlink() and target.is_dir():
            merge(item, target)
        elif not target.exists():
            item.rename(target)
    shutil.rmtree(src)


def migrate(data: Path) -> bool:
    """totk-homebrew's folder and settings to Zonai Hook's names, once, backed up first; whether there was one.

    <data>/homebrew (the store, scripts, icons, the live values) into <data>/zonai, the settings renamed, all first in
    <data>/backups/homebrew-<time>.tar.gz.
    """
    old, new = data / OLD_HOME, data / "zonai"
    if not old.is_dir():
        return False
    backups = data / "backups"
    backups.mkdir(exist_ok=True)
    tar = backups / f"homebrew-{time.strftime('%Y%m%d-%H%M%S')}.tar.gz"
    with tarfile.open(tar, "w:gz") as t:
        for name in (OLD_HOME, *OLD_SETTINGS):
            if (data / name).exists():
                t.add(data / name, arcname=name)
    merge(old, new)
    for folder, name in ((data, OLD_SETTINGS[0]), (new, OLD_VALUES)):
        if (folder / name).is_file() and not (folder / name.replace(OLD_HOME, "zonai")).exists():
            (folder / name).replace(folder / name.replace(OLD_HOME, "zonai"))
    for stale in [*new.glob("libtotk-homebrew*.dylib"), new / "homebrew.log"]:
        stale.unlink(missing_ok=True)
    say(f"{old} -> {new}: Zonai Hook's names (the old folder and settings backed up in {tar})")
    return True


def built_libraries(*, camp: bool) -> list[Path]:
    """What make built; with the campfire, this checkout's SDK with it in the ordinary one's place."""
    sdk = campfire.build_sdk() if camp else ROOT / "build/mods/sdk.dylib"
    return [sdk if f.name == sdk.name else f for f in sorted((ROOT / "build/mods").glob("*.dylib"))]


def install(app: Path, *, remove: bool = False, camp: bool = False) -> None:
    """The loader and every library as the start versions, the loader in the app's Info.plist (remove: out).

    camp: with the optional campfire, its files among the RomFS mods; an installation that has it keeps it anyway.
    """
    if remove:
        set_lib(app, None)
        say(f"{app}: the library is out")
        return
    camp = camp or has_campfire(MODS_HOME / "sdk.dylib")
    if run("make", cwd=ROOT).returncode:
        say("the library does not build", 1)
    libraries = built_libraries(camp=camp)
    with tempfile.TemporaryDirectory(prefix="zonai-campfire-") as folder:
        new = Path(folder) / "new"
        made = campfire.make(app, DATA, new) if camp else []  # it ends here, with nothing changed, when it cannot
        migrate(DATA)
        place(ROOT / "build/libzonai.dylib", LIB_HOME)
        campfire.put(app, DATA, new, made)
    for f in libraries:
        place(f, MODS_HOME / f.name)
    bow_icons()
    write_names(app, DATA / "zonai/names.txt", campfire.names() if camp else [])
    write_nodes(app, DATA / "zonai/nodes.txt")
    write_gamedata(DATA / "zonai/gamedata.txt")
    write_world(app, DATA / "zonai")
    if not write_enums(app, DATA / "zonai/enums.txt"):
        say("include/zonai/game_enums.h or game.h is not this game's (above): the mods may read the wrong places")
    write_typings(DATA / "zonai/scripts")
    set_lib(app, str(LIB_HOME))
    say(f"{app}: loads {LIB_HOME} and the libraries in {MODS_HOME} at its next start")


def build_lib(src: Path, out: Path) -> bool:
    """A library from one mod file and the shared code (a variant for tests)."""
    files = [str(src), *sorted(str(f) for f in (ROOT / "src/lib").glob("*.c"))]
    flags = ["-arch", "arm64", "-O2", "-Wall", "-Wextra", "-Werror", "-mmacosx-version-min=14.0", "-fvisibility=hidden"]
    flags.append(f'-DZN_LIB="{out.stem}"')  # its log lines' name
    built = run(
        "xcrun",
        "clang",
        *flags,
        "-dynamiclib",
        "-Wl,-dead_strip",
        f"-I{ROOT / 'include'}",
        f"-I{ROOT / 'src'}",
        *files,
        "-o",
        out,
    )
    return built.returncode == 0 and run("codesign", "-s", "-", "-f", out, quiet=True).returncode == 0
