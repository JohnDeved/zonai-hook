"""The basic checks: every mod in, the free camera flying and letting go, the old data folder moved."""

from __future__ import annotations

import math
import re
from typing import TYPE_CHECKING

from zonai.check.util import between
from zonai.common import LIBRARIES, MODS, has_campfire

if TYPE_CHECKING:
    from pathlib import Path

FAILURE = (
    r"(?m)^\[totk\] FAIL|fatal error|Assertion failed|not 1\.4\.3's (?!bd46f401)|no veneer space|no stub space"
    r"|no 1\.4\.3 main|outside an install"
)  # bd46f401: the refusal test's own


FLIGHT_M = 20  # the free camera's flight: at least this far


ICON_FONT = "Font/Font.Nin_NX_NVN.bfarc.zs"  # the button icon mod, among the session's RomFS mods (ps_prompts needs it)


def others_in(text: str, libraries: set[str]) -> int | None:
    """How many mods the optional libraries have, all of them in (None: one is not, or its library says nothing)."""
    total = 0
    for name in libraries - LIBRARIES:
        m = re.search(rf"\[zonai\] {re.escape(name)}: generation 1 in, (\d+) of (\d+) mods \(start version\)", text)
        if not m or m[1] != m[2] or m[1] == "0":
            return None
        total += int(m[1])
    return total


def basic_checks(text: str, out: Path, *, loaded: bool) -> dict[str, bool]:
    """The session: the old folder moved, the save loaded, every mod in (an optional library's too), no failure."""
    expected = [m for m in MODS if m != "ps_prompts" or (out / "romfs-mods" / ICON_FONT).is_file()]
    inside = ["campfire"] if has_campfire(out / "mods/sdk.dylib") else []  # a second mod in the SDK's own library
    expected += inside
    libraries = {f.stem for f in (out / "mods").glob("*.dylib")}
    others = others_in(text, libraries)
    n, of = len(expected) + (others or 0), len(MODS) + len(inside) + (others or 0)
    summary = f"[zonai] mods: {n} of {of} in, {n} switched on, {len(libraries)} libraries (started)"
    missing = [m for m in expected if f"[zonai] {m} in" not in text]
    whole = others is not None and not missing and summary in text
    return {
        "the old data folder moved to Zonai Hook's (backed up)": (out / "migrated").read_text() == "1",
        "save loaded": loaded,
        f"every mod in{' (not: ' + ', '.join(missing) + ')' if missing else ''}": whole,
        "no failure line": not re.search(FAILURE, text),
        "upstream draws its own prompts through the hook": "prompts itself" in text,
    }


def save_checks(text: str) -> dict[str, bool]:
    """The save's load (tests/scripts/pouch.ts): game_loaded once, after store_loaded, with the pouch whole."""
    loaded = re.findall(r"pouch: game_loaded (\d+) bows (\S*)", text)
    store = text.find("pouch: store_loaded")
    return {
        "game_loaded: once, after store_loaded, the bows there": len(loaded) == 1
        and bool(loaded[0][1])
        and -1 < store < text.find("pouch: game_loaded"),
        "game_loaded: the pouch whole then (the bows the same 30 frames later)": "pouch: bows later the same" in text,
    }


SCRIPT_ON = re.compile(r"script freecam\.ts: on at (\S+) (\S+) (\S+)")
SCRIPT_OFF = re.compile(
    r"script freecam\.ts: off at (\S+) (\S+) (\S+) \(the minimap followed (\d+) times, the world streamed (\d+)\)"
)


def scriptcam_checks(text: str) -> dict[str, bool]:
    """The free camera as a script (the scriptcam phase): flown, kept flying across an install, let go."""
    part = between(text, "scriptcam", "scriptcam_end")
    on, off = SCRIPT_ON.search(part), SCRIPT_OFF.search(part)
    flew = (
        on is not None
        and off is not None
        and math.dist(map(float, on.groups()), map(float, off.groups()[:3])) > FLIGHT_M
    )
    return {
        "script free camera (freecam.ts) drives the camera": "script freecam.ts: driving the gameplay camera" in part,
        "script free camera flew > 20 m and let go": flew,
        "script free camera: the scripts installed again while it flies, the flight going on (game.keep)": bool(
            re.search(r"scripts: generation \d+ in", part)
        )
        and part.count("script freecam.ts: on at") == 1,
        "script free camera: its minimap and world streaming patches ran while it flew": off is not None
        and int(off[4]) > 0
        and int(off[5]) > 0,
    }


def flight_checks(text: str) -> dict[str, bool]:
    """The free camera flying and letting go (the freecam phase)."""
    flight = text.split("[zonai] mark flight", maxsplit=1)[-1]
    on = re.search(r"freecam: on at (\S+) (\S+) (\S+)", flight)
    off = re.search(r"freecam: off at (\S+) (\S+) (\S+)", flight)
    flew = False
    if on and off:
        flew = math.dist(map(float, on.groups()), map(float, off.groups())) > FLIGHT_M
    return {
        "free camera drives the camera": "freecam: driving the gameplay camera" in flight,
        "free camera flew > 20 m and let go": flew,
    }
