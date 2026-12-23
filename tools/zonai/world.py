"""The map data behind the SDK's rail, place and item natives: made by itself, by whatever puts the SDK in.

rails.txt, places.txt and finds.txt, read by tools/gen/world.py (Python 3.14) out of the installed game, and world.json:
what they were made from and what they were then. zn.py install (so update too) and make reload make them where they are
missing, damaged, or of another game or reader; a session takes the installed ones. Made whole or not at all: what was
there stays until the new ones are complete, and stays when they cannot be made.
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import sys
import tempfile
from pathlib import Path

from zonai.common import DATA, ROOT, run, say

FILES, STAMP = ("rails.txt", "places.txt", "finds.txt"), "world.json"
ROMFS = "Contents/Resources/totk/extracted/v143/romfs"  # in the app (tools/re/romfs.py's)
READERS = ("tools/gen/world.py", "tools/gen/catalogs.py", "tools/re/romfs.py")  # a change of theirs: made again
PYTHONS = (  # beside the one that runs this and the PATH's: Homebrew's, python.org's
    "/opt/homebrew/bin/python3.14",
    "/usr/local/bin/python3.14",
    "/Library/Frameworks/Python.framework/Versions/3.14/bin/python3.14",
)
NO_PYTHON = "it needs Python 3.14 (brew install python@3.14, or python.org's installer)"


def made_from(romfs: Path) -> str:
    """What the data depends on, as one hash: the readers and the game's files (their index, the image's size)."""
    h = hashlib.sha256()
    for path in (*(ROOT / name for name in READERS), romfs / "runtime-index.bin"):
        h.update(hashlib.sha256(path.read_bytes()).digest())
    h.update(str((romfs / "romfs.bin").stat().st_size).encode())
    return h.hexdigest()


def stamp(home: Path, source: str) -> dict[str, object]:
    """world.json's content for the files as they are now."""
    return {"from": source, "files": {name: hashlib.sha256((home / name).read_bytes()).hexdigest() for name in FILES}}


def current(home: Path, source: str) -> bool:
    """The folder's data is whole and of this source."""
    try:
        return bool(json.loads((home / STAMP).read_text(encoding="utf-8")) == stamp(home, source))
    except (OSError, ValueError):
        return False


def reader_python() -> str | None:
    """A Python that can read the game's files (compression.zstd: 3.14 or later)."""
    for python in (sys.executable, shutil.which("python3.14"), *PYTHONS):
        if python and Path(python).exists() and not run(python, "-c", "import compression.zstd", quiet=True).returncode:
            return python
    return None


def read_game(romfs: Path, out: Path) -> str:
    """The three files out of the game into a folder: "", or why not."""
    python = reader_python()
    if python is None:
        return NO_PYTHON
    say("reading the game's map files (dragon routes, places, chests): a minute or two, only when they changed")
    # nice: with make reload the game is running beside it
    r = run("nice", python, ROOT / READERS[0], out, "--romfs", romfs, quiet=True)
    if r.returncode:
        return (r.stderr.strip().splitlines() or [f"the reader ended with {r.returncode}"])[-1]
    empty = [name for name in FILES if not (out / name).is_file() or not (out / name).stat().st_size]
    return f"the game's files gave no {', '.join(empty)}" if empty else ""


def renew(romfs: Path, home: Path, have: Path | None) -> tuple[bool, str]:
    """Current data into home, from have when it is there: whether anything was put there, and why not."""
    source = made_from(romfs)
    if current(home, source):
        return False, ""
    home.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".world-", dir=home) as folder:
        new = Path(folder)
        if have is not None and current(have, source):
            for name in FILES:
                shutil.copyfile(have / name, new / name)
        elif why := read_game(romfs, new):
            return False, why
        (new / STAMP).write_text(json.dumps(stamp(new, source), indent=1) + "\n", encoding="utf-8")
        for name in (*FILES, STAMP):  # the stamp last: cut short before it, the next run makes them again
            (new / name).replace(home / name)
    return True, ""


def write_world(app: Path, home: Path, have: Path | None = None) -> bool:
    """The map data in a data folder, where it is not as it should be; whether it is new. Never ends an install."""
    try:
        made, why = renew(app / ROMFS, home, have)
    except OSError as e:
        made, why = False, str(e)
    if why:
        kept = all((home / name).is_file() for name in FILES)
        left = "the ones from before stay" if kept else "game.rail, game.place and game.item answer nothing"
        say(f"no new map data (dragon routes, places, chests): {why}")
        say(f"  {left}; with that put right, the same command again makes it")
    return made


def live_world(app: Path) -> None:
    """The same beside the running game (make reload); then the SDK, which reads it at its start, and the scripts."""
    sock = os.environ.get("ZONAI_SOCK")  # as tools/zn has it: a session's, else the installed game's
    if write_world(app, Path(sock).parent if sock else DATA / "zonai"):
        run(ROOT / "tools/zn", "reload!", *(ROOT / "build/mods" / f"{lib}.dylib" for lib in ("sdk", "scripts")))
