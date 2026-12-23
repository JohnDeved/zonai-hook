"""What every part shares: the folders, running programs, saying things, the game's main."""

from __future__ import annotations

import os
import plistlib
import pwd
import re
import subprocess
import sys
from pathlib import Path
from typing import IO, Any, TypedDict

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "gen"))
import game_build

ROOT, HOME = Path(__file__).resolve().parents[2], Path.home()


APP = Path("/Applications/Tears of the Kingdom.app")


UPSTREAM, WORK = HOME / "Developer/MacNativeGames", HOME / "Developer/TOTK_build"


DATA = HOME / "Library/Application Support/MacNativeGames/TOTK"


PLAYER = Path(pwd.getpwuid(os.getuid()).pw_dir)  # the home folder itself, whatever HOME says (a rehearsal's is another)


PLAYER_DATA = PLAYER / "Library/Application Support/MacNativeGames/TOTK"


LIB_HOME = DATA / "zonai/libzonai.dylib"


MODS_HOME = DATA / "zonai/mods"


BACKUPS, RUNS = HOME / "Developer/TOTK-backups", HOME / "Developer/TOTK-sync-runs"


LSREGISTER = "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"


MOD_SOURCES = ("mods/*.c", "src/sdk/*.c", "src/scripts/*.m")  # the files with ZN_MOD registrations


def mod_keys() -> list[str]:
    """Every switch the libraries register: their ZN_MOD lines' keys, in their order."""
    found: list[tuple[int, str]] = []
    for pattern in MOD_SOURCES:
        for f in sorted(ROOT.glob(pattern)):
            found += [
                (int(o), k) for o, k in re.findall(r'^ZN_MOD\(\s*\w+,\s*(\d+),\s*"(\w+)"', f.read_text(), re.MULTILINE)
            ]
    return [k for _, k in sorted(found)]


MODS = mod_keys()


LIBRARIES = {
    "sdk",
    "scripts",
    *(f.stem for f in (ROOT / "mods").glob("*.c")),
}  # the repository's own, as make builds them


CAMPFIRE = b"Campfire menu: Rest, Repair Gear and Craft Arrows"  # its switch's title (optional/campfire/menu.c)


def has_campfire(sdk: Path) -> bool:
    """Whether an sdk.dylib is the optional build with the campfire's mod in it (optional/campfire/build.mk)."""
    return sdk.is_file() and CAMPFIRE in sdk.read_bytes()


class Outcome(TypedDict):
    """A check's outcome: passed or not, and each check."""

    app: str
    passed: bool
    checks: dict[str, bool]


class Result(Outcome, total=False):
    """A check's outcome, as result.json has it."""

    phases: list[str]  # the phases that ran
    slot: str  # the test save's slot they ran on
    seconds: dict[str, float]  # each phase's, the load's and the whole run's
    waits_ran_out: list[str]  # the log lines waited for in vain
    fps: float | None  # the frames a second measured in the world (light)
    not_isolated: list[str]  # what the game had or changed outside its session's folder (zonai.isolation)
    not_light: list[str]  # what the log lacks or has otherwise of the light game (zonai.light)


def run(
    *args: object,
    check: bool = False,
    cwd: Path | None = None,
    quiet: bool = False,
    log: IO[str] | None = None,
) -> subprocess.CompletedProcess[str]:
    """A program and its arguments (each as text); quiet: its output kept in the result; log: its output there."""
    out = subprocess.PIPE if quiet else log
    return subprocess.run([str(x) for x in args], check=check, cwd=cwd, stdout=out, stderr=out, text=True)


def info(app: Path) -> dict[str, Any]:
    """The app's Info.plist."""
    plist: dict[str, Any] = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    return plist


def game_running() -> bool:
    """A game (the app or a scripted session) is running."""
    return run("pgrep", "-q", "-f", "build/totk-native|MacOS/TOTK").returncode == 0


def say(text: str, code: int | None = None) -> None:
    """A line for the user; with a code, the end (that exit status)."""
    print(f"[zn] {text}", flush=True)
    if code is not None:
        sys.exit(code)


TEXT_END = game_build.TEXT_END  # main's code ends here (then its data)


def main_binary(app: Path) -> Path:
    """The app's game code (main.patched.bin: its file offsets are main's)."""
    root = app / "Contents/Resources/totk/rewritten"
    version = next(p.name for p in sorted(root.iterdir()) if p.is_dir())
    return root / version / "main.patched.bin"
