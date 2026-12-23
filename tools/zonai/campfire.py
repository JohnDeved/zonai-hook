"""The optional campfire (optional/campfire) in an installation: its SDK, its places' names, its files among the mods.

It is a second mod inside sdk.dylib, and 20 RomFS files made from the owner's own game: the event, the fires, the texts,
the resource size table (gen/place.py, Python 3.14; other mods' changes in them stay). An installation has it when its
SDK does. Its files are made whole in a folder of their own before anything of the installation changes, then put in
place with manifest.tsv, which alone makes the game load them, and last a stamp: made from what, and as what.
"""

from __future__ import annotations

import hashlib
import json
import shutil
from typing import TYPE_CHECKING

from zonai.common import ROOT, has_campfire, run, say
from zonai.world import NO_PYTHON, ROMFS, made_from, reader_python

if TYPE_CHECKING:
    from pathlib import Path

FOLDER = "optional/campfire"
STAMP = "zonai/romfs/campfire.json"  # in <data>
MODS, ORIGINALS, MANIFEST = "mods/v143", "zonai/romfs/originals", "manifest.tsv"
FILES = ("Event/EventFlow/DmF_SY_Camp.*", "Pack/Actor/FireWood*.pack.zs", "Mals/*.sarc.zs", "System/Resource/*.zs")
SOURCES = ("gen/*.py", "re/*.py", "pages.h")


def digest(path: Path) -> str:
    """A file's sha256."""
    return hashlib.sha256(path.read_bytes()).hexdigest()


def names() -> list[str]:
    """The lines its places add to names.txt."""
    text = (ROOT / FOLDER / "names.txt").read_text(encoding="utf-8")
    return [line for line in text.splitlines() if line.startswith("main+0x")]


def build_sdk() -> Path:
    """The SDK of this checkout with the campfire in it, built; the end (exit 1) when it cannot be."""
    files = ("-f", "Makefile", "-f", f"{FOLDER}/build.mk", "OUT=build/campfire")
    sdk = ROOT / "build/campfire/mods/sdk.dylib"
    if run("make", *files, "campfire-sdk", cwd=ROOT).returncode or not has_campfire(sdk):
        say("the SDK with the campfire does not build", 1)
    return sdk


def source(app: Path) -> str:
    """What its files depend on, but for the other mods: the game's files, the generator."""
    h = hashlib.sha256(made_from(app / ROMFS).encode())
    for pattern in SOURCES:
        for f in sorted((ROOT / FOLDER).glob(pattern)):
            h.update(digest(f).encode())
    return h.hexdigest()


def current(app: Path, data: Path) -> bool:
    """Whether its files are in place, whole and of this game and generator, each with its line in the manifest."""
    try:
        stamp = json.loads((data / STAMP).read_text(encoding="utf-8"))
        lines = (data / MODS / MANIFEST).read_text(encoding="utf-8").splitlines()
        listed = {line.split("\t")[0]: line.split("\t")[2] for line in lines if line.count("\t") >= 2}  # noqa: PLR2004
        return bool(stamp["from"] == source(app) and stamp["files"]) and all(
            digest(data / MODS / name) == want == listed.get(name) for name, want in stamp["files"].items()
        )
    except (OSError, ValueError, KeyError):
        return False


def make(app: Path, data: Path, new: Path) -> list[str]:
    """Its files into a new folder, over what the installation has (only read): their names ([]: all in place).

    The end (exit 1), with nothing changed, when they cannot be made: without them its fires only say it can't be done.
    """
    if current(app, data):
        return []
    python = reader_python()
    if python is None:
        say(f"the campfire's files were not made: {NO_PYTHON}; nothing is installed", 1)
    say("making the campfire's files from the game's (half a minute, only when they changed)")
    place = ROOT / FOLDER / "gen/place.py"
    r = run("nice", python, "-B", place, app / ROMFS, data / MODS, data / ORIGINALS, new, quiet=True)
    made = r.stdout.split()
    if r.returncode or not made or not all((new / "mods" / name).is_file() for name in made):
        why = (r.stderr.strip().splitlines() or [f"the generator ended with {r.returncode}"])[-1]
        say(f"the campfire's files were not made: {why}; nothing is installed", 1)
    return made


def move(src: Path, dest: Path) -> None:
    """A new file renamed over the old, whole."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_name(dest.name + ".new")
    shutil.copyfile(src, part)
    part.replace(dest)


def put(app: Path, data: Path, new: Path, made: list[str]) -> None:
    """The made files in place: the kept originals first, the manifest after the files, the stamp last."""
    if not made:
        return
    (data / STAMP).unlink(missing_ok=True)
    for f in sorted((new / "originals").rglob("*")):
        dest = data / ORIGINALS / f.relative_to(new / "originals")
        if f.is_file() and not dest.exists():
            move(f, dest)
    for name in (*made, MANIFEST):
        move(new / "mods" / name, data / MODS / name)
    stamp = {"from": source(app), "files": {name: digest(data / MODS / name) for name in made}}
    (data / STAMP).write_text(json.dumps(stamp, indent=1) + "\n", encoding="utf-8")


def written(*folders: Path) -> list[str]:
    """What put() may have written, by its name in a data folder: for an update to put back."""
    found = {STAMP, f"{MODS}/{MANIFEST}"}
    for data in folders:
        for top in (MODS, ORIGINALS):
            for pattern in FILES:
                found |= {str(f.relative_to(data)) for f in (data / top).glob(pattern) if f.is_file()}
        found |= {str(f.relative_to(data)) for f in (data / ORIGINALS).rglob("*.none")}
    return sorted(found)
