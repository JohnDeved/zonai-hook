"""zn.py reload (make reload): what was built into the running game as one batch, then its map data.

The SDK goes in as the game has it: with the campfire when the running one has it (the campfire is a second mod inside
sdk.dylib, optional/campfire; the ordinary build in its place would take it out without a word).
"""

from __future__ import annotations

import os
import re
from pathlib import Path

from zonai.campfire import build_sdk
from zonai.common import DATA, LIBRARIES, MODS_HOME, ROOT, has_campfire, run, say
from zonai.world import write_world


def running_campfire() -> bool:
    """Whether the running game's SDK has the campfire (in or out, on or off), or it starts with one that does.

    The end (exit 1), with nothing loaded, when no game answers: then it is not known.
    """
    r = run(ROOT / "tools/zn", "state", quiet=True)
    if r.returncode or not re.search(r"^state\s+\w+:", r.stdout, re.MULTILINE):
        say(f"no running game answers ({(r.stdout + r.stderr).strip()[:200] or 'nothing'}): nothing loaded", 1)
    sock = os.environ.get("ZONAI_SOCK")  # as tools/zn has it: a session's, else the installed game's
    start = Path(sock).resolve().parents[2] / "mods" if sock else MODS_HOME
    return bool(re.search(r"^state\s+campfire:", r.stdout, re.MULTILINE)) or has_campfire(start / "sdk.dylib")


def running_sdk() -> Path:
    """The SDK to put into the running game: the ordinary one, or this checkout's with the campfire."""
    return build_sdk() if running_campfire() else ROOT / "build/mods/sdk.dylib"


def live_world(app: Path, sdk: Path | None = None) -> int:
    """The map data beside the running game; when it is new the SDK, which reads it at its start, and the scripts."""
    sock = os.environ.get("ZONAI_SOCK")
    if not write_world(app, Path(sock).parent if sock else DATA / "zonai"):
        return 0
    return run(ROOT / "tools/zn", "reload!", sdk or running_sdk(), ROOT / "build/mods/scripts.dylib").returncode


def reload(app: Path, *, force: bool) -> int:
    """The libraries into the running game (force: unchanged ones too), then the map data: the exit status."""
    sdk = running_sdk()
    built = [sdk if name == "sdk" else ROOT / f"build/mods/{name}.dylib" for name in sorted(LIBRARIES)]
    return run(ROOT / "tools/zn", "reload!" if force else "reload", *built).returncode or live_world(app, sdk)
