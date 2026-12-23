"""A check's or session's game kept apart from the player's: everything it reads or writes is a disposable copy.

The one place that says so. The app, the save, the RomFS mods and the build are the caller's copies, named by the
caller; one that is, holds or lies in the real installation (the app in /Applications, the data folder) ends the run
before anything is made: by the files' identity, so a link, a hard link or another spelling does not pass. The profile
is new and empty, the save lies outside it (upstream's DM_SAVE, which its cloud sync never sees). What is slow to read
out of the game (icons, map data) is kept in the build folder, never in the installation.

The game slot stays the real one: upstream's lock that lets one game run at a time on the Mac.

strays() reads from the log where the game's folders were; footprint() is the installation's files before and after.
"""

from __future__ import annotations

import os
import re
import shutil
import stat
from pathlib import Path
from typing import TYPE_CHECKING, NamedTuple

from zonai import common
from zonai.common import ROOT, run, say

if TYPE_CHECKING:
    from collections.abc import Iterator, Mapping

MARK = ".zonai-session"  # in a session's folder: made by us, so ours to make anew
SLOT = "game-slot"
OWNED = ("TOTK_", "DM_", "ZONAI", "OOT_", "DYLD_")  # upstream's, the loader's and the injection's variables
DROPPED = ("DM_SAVE", "TOTK_CLOUD_SAVE_", "ZONAI", "DYLD_")  # those a session decides itself: the caller's never pass


class Copies(NamedTuple):
    """What a session is made of, each the caller's disposable copy."""

    app: Path
    save: Path  # a save's folder (slot_*)
    build: Path  # the loader and mods/
    romfs_mods: Path | None = None


def real() -> tuple[Path, ...]:
    """The installation: the player's data folder and app, with another HOME (a rehearsal) that one's data too."""
    return tuple(dict.fromkeys((common.DATA, common.PLAYER_DATA, common.APP)))


def slot() -> Path:
    """The Mac's one game slot, wherever HOME is."""
    return common.PLAYER_DATA / SLOT


def identity(path: Path) -> tuple[int, int] | None:
    """A file's or folder's device and inode, links followed; None when there is none."""
    try:
        s = path.stat()
    except OSError:
        return None
    return s.st_dev, s.st_ino


def touches(path: Path) -> Path | None:
    """The part of the installation that path is, lies in or holds; None when it is apart from all of it."""
    full = Path(os.path.realpath(path))
    above = {identity(p) for p in (full, *full.parents)} - {None}
    me = identity(full)
    for place in real():
        home = Path(os.path.realpath(place))
        if home in {full, *full.parents} or full in home.parents:
            return place
        if identity(home) in above or (me is not None and me in {identity(p) for p in home.parents}):
            return place
    return None


def refuse(what: str) -> None:
    """The end (exit 1): an input is not a disposable one."""
    say(f"not isolated: {what}", 1)


def apart(name: str, path: Path) -> None:
    """The end when path is not apart from the installation."""
    place = touches(path)
    if place is not None:
        refuse(f"{name} {path} is, holds or lies in the real {place}")


def entries(folder: Path) -> Iterator[os.DirEntry[str]]:
    """Every file, folder and link under a folder, links not followed.

    Yields:
        Each as os.scandir has it.

    """
    with os.scandir(folder) as found:
        for e in found:
            yield e
            if e.is_dir(follow_symlinks=False):
                yield from entries(Path(e.path))


def whole_copy(name: str, folder: Path) -> None:
    """The end when a file of folder is another's too: a hard link, or a link out of the folder."""
    top = os.path.realpath(folder)
    for e in entries(folder):
        if e.is_symlink():
            if os.path.commonpath((top, os.path.realpath(e.path))) != top:
                refuse(f"{name}: {e.path} is a link out of the copy")
        elif not e.is_dir(follow_symlinks=False):
            s = e.stat(follow_symlinks=False)
            if not stat.S_ISREG(s.st_mode) or s.st_nlink != 1:
                refuse(f"{name}: {e.path} is not a file of the copy's own")


def test_save(save: Path) -> None:
    """The end unless save is a copy of a save's folder."""
    apart("--save", save)
    if not any(save.glob("slot_*/progress.sav")):
        refuse(f"--save {save} holds no slot_*/progress.sav (a copy of a save's folder)")
    whole_copy("--save", save)


def out_apart(out: Path, others: Mapping[str, Path]) -> None:
    """The end when --out is one of the inputs, holds or lies in one, or holds the checkout or the home folder."""
    full = Path(os.path.realpath(out))
    for name, path in others.items():
        other = Path(os.path.realpath(path))
        if full == other or full in other.parents or other in full.parents:
            refuse(f"--out {out} and {name} {path} are not apart")
    for path in (ROOT, Path.home()):
        if full in {path.resolve(), *path.resolve().parents}:
            refuse(f"--out {out} is or holds {path}")


def ours(out: Path) -> None:
    """The end when --out holds files no session made: it is emptied for the next one."""
    if out.exists() and not (out / MARK).is_file() and (not out.is_dir() or any(out.iterdir())):
        refuse(f"--out {out} holds files no session made: name a new folder")


def inputs(copies: Copies, out: Path) -> None:
    """The end, before anything is made, unless each input is a disposable one, there and apart from the others."""
    given = {"--app": copies.app, "--build": copies.build, "--save": copies.save}
    if copies.romfs_mods is not None:
        given["--romfs-mods"] = copies.romfs_mods
    for name, path in {**given, "--out": out}.items():
        apart(name, path)
    for name, path in given.items():
        if not path.is_dir():
            refuse(f"{name} {path} is not there")
    test_save(copies.save)
    for name in given.keys() & {"--app", "--romfs-mods"}:
        whole_copy(name, given[name])
    out_apart(out, given)
    ours(out)


def fresh(out: Path) -> None:
    """A session's folder, new (one a session made before is emptied; any other ends the run)."""
    apart("--out", out)
    ours(out)
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    (out / MARK).write_text("a zn.py session's folder: the next one with this --out empties it\n", encoding="utf-8")
    for name in ("profile", "proof"):
        (out / name).mkdir()


def copy_in(src: Path | None, dest: Path) -> None:
    """A folder's files into the session (none: an empty folder), as its own."""
    if src is None:
        dest.mkdir()
    else:
        run("cp", "-Rcp", src, dest, check=True)


def folders(out: Path) -> dict[str, str]:
    """The variables that keep the game's folders in out: the only ones it is given."""
    return {
        "TOTK_PROFILE_DIR": str(out / "profile"),
        "DM_SAVE": str(out / "save"),
        "TOTK_CLOUD_SAVE_DIR": "0",
        "TOTK_ROMFS_PROOF_DIR": str(out / "proof"),
        "TOTK_ROMFS_MODS": str(out / "romfs-mods"),
        "TOTK_SHADER_CACHE": str(out / "cache"),
        "TOTK_CONTROLS": str(out / "settings/controls.txt"),
        "TOTK_GAME_SLOT_DIR": str(slot()),
    }


def inherited(env: Mapping[str, str]) -> dict[str, str]:
    """The caller's environment without what a session decides itself."""
    return {k: v for k, v in env.items() if not k.startswith(DROPPED)}


def sealed(env: Mapping[str, str], out: Path) -> None:
    """The end when a variable for the game names the installation (the slot apart), or its folders are not out's."""
    own = folders(out)
    for name, value in sorted(env.items()):
        if name in own:
            if value != own[name]:
                refuse(f"{name}={value} is not the session's own")
        elif name.startswith(OWNED):
            for part in value.split(":"):
                if part.startswith(("/", "~")):
                    apart(name, Path(part).expanduser())
    missing = sorted(set(own) - set(env))
    if missing:
        refuse(f"the session has no {', '.join(missing)}")


# ---- the proof ----
MOUNT = re.compile(r"\[totk\] fs mount (\w+): -> (/.*)")
SAVE = re.compile(r"\[totk\] host save storage(?: \(DM_SAVE\))?: (/.*)")
SYNC = re.compile(r"\[cloud-save\] (?!off)(.*)")


def strays(text: str, out: Path) -> list[str]:
    """Where the log says the game's own folders were outside the session, or does not say."""
    saves, mounts = SAVE.findall(text), MOUNT.findall(text)
    wrong = [f"the save: {s}" for s in saves if s != str(out / "save")]
    wrong += [f"{name}: {path}" for name, path in mounts if out not in Path(path).parents]
    wrong += [f"cloud sync: {line}" for line in SYNC.findall(text)]
    if not saves:
        wrong.append("the save: its folder is not in the log")
    if "save" not in dict(mounts):
        wrong.append("the save's mount: not in the log")
    data = {str(common.DATA), str(common.PLAYER_DATA)}
    wrong += [
        f"the log names {line.strip()[:200]}"
        for line in text.splitlines()
        if any(d in line for d in data) and str(slot()) not in line
    ]
    return wrong


def footprint() -> dict[str, tuple[int, int, int]]:
    """Every file of the installation: its size, time and inode (the game slot apart)."""
    found = {}
    for place in real():
        if place.is_dir():
            for e in entries(place):
                if not e.is_dir(follow_symlinks=False) and not e.path.startswith(f"{slot()}{os.sep}"):
                    try:
                        s = e.stat(follow_symlinks=False)
                    except FileNotFoundError:  # gone since it was listed
                        continue
                    found[e.path] = (s.st_size, s.st_mtime_ns, s.st_ino)
    return found


def changed(before: Mapping[str, tuple[int, int, int]]) -> list[str]:
    """The installation's files that are new, gone or others than before."""
    now = footprint()
    return sorted(p for p in {*before, *now} if before.get(p) != now.get(p))


def isolation_checks(
    text: str, out: Path, before: Mapping[str, tuple[int, int, int]]
) -> tuple[dict[str, bool], list[str]]:
    """The isolation's checks, and why each failed one did."""
    stray, other = strays(text, out), changed(before)
    return {
        "isolated: the save, the profile and every mount in the session's folder": not stray,
        "isolated: the installed app, data and mods as they were": not other,
    }, [*stray, *(f"changed: {p}" for p in other[:20])]
