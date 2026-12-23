"""zn.py check: a scripted session with the libraries, driven by the command and input files, then judged."""

from __future__ import annotations

import json
import math
import os
import re
import shutil
import time
from typing import TYPE_CHECKING, TypedDict

from zonai.check.basic import basic_checks, flight_checks, save_checks, scriptcam_checks
from zonai.check.bow import bow_checks, bow_phase, bow_reload_checks, bow_reload_phase
from zonai.check.fixture import choose, make_ready
from zonai.check.input import input_checks, input_phase
from zonai.check.patches import patches_checks, patches_phase, talk_checks
from zonai.check.play import Play
from zonai.check.recipes import recipes_checks, recipes_phase
from zonai.check.reload import (
    flying_reload_checks,
    panel_checks,
    panel_phase,
    reload_checks,
    reload_phase,
    socket_checks,
    socket_phase,
)
from zonai.check.scripts import (
    PORTS,
    lowlevel_checks,
    lowlevel_phase,
    script_checks,
    script_event_checks,
    scripts_phase,
)
from zonai.check.sdk import sdk_checks, sdk_phase
from zonai.check.survival import survival_checks, survival_phase
from zonai.check.variants import build_variants
from zonai.check.vitals import vitals_checks, vitals_phase
from zonai.common import ROOT, Result, main_binary, run, say
from zonai.game import CHECK_LIMITS, close, prepare, start_game, wait_for_load
from zonai.isolation import footprint, inputs, isolation_checks, strays
from zonai.light import FRAMES_LIMIT_S, light_checks, measure, refuse, started_unproven

if TYPE_CHECKING:
    from pathlib import Path

    from zonai.isolation import Copies

# the phases in the order they run; --only picks some (bowreload needs bow's fuse: bow runs too)
PHASES = (
    "freecam",
    "bow",
    "reload",
    "bowreload",
    "socket",
    "sdk",
    "scripts",
    "patches",
    "lowlevel",
    "input",
    "panel",
    "scriptcam",
    "vitals",
    "survival",  # before recipes: their autosave keeps its meters with the slot
    "recipes",  # last: it moves the player
)
QUICK = ("freecam", "bow")  # without --reload-test or --only
NEEDS = {"bowreload": "bow", "survival": "recipes"}
VARIANTS = {"reload", "sdk"}  # the phases that load the test libraries (built before the game starts)

WORLD_LIMIT_S = 180  # the save applied and the player in its place (the SDK's game_loaded), at most this after the load
FLIGHT_M = 30  # the free camera flown this far before it lets go (the check wants 20)
EYE = "read [g_vr_cam+8]+0x60 3 f64"  # the gameplay camera's eye (game.h: CAMERA_EYE_AT_D), where freecam puts it


def phases_for(only: str | None) -> list[str]:
    """The phases to run, in order: only's (with what they need; "all": every one), else the quick ones."""
    if only == "all":
        return list(PHASES)
    if only:
        wanted = {w.strip() for w in only.split(",") if w.strip()}
        unknown = wanted - set(PHASES)
        if unknown:
            say(f"no phase {', '.join(sorted(unknown))} (phases: {', '.join(PHASES)})", 1)
        wanted |= {NEEDS[w] for w in wanted if w in NEEDS}
        return [p for p in PHASES if p in wanted]
    return list(QUICK)


def wait_for_world(p: Play) -> bool:
    """The save applied and the player in its place (the SDK's game_loaded, any since the start), then the fade.

    The fade: 30 frames, after which pouch.ts reads the bows again (the save check).
    """
    if not p.event("game_loaded", 0, WORLD_LIMIT_S):
        return False
    p.wait("pouch: bows later", 10, since=0)
    return True


def eye(p: Play) -> list[float]:
    """The gameplay camera's eye (x, y, z), or [] while it cannot be read."""
    return [float(v) for v in re.findall(r"^\S+ +(-?[\d.e+-]+)$", p.ask(EYE), re.MULTILINE)[:3]]


def fly(p: Play, start: list[float], metres: float) -> None:
    """Forward and up until the camera is metres from start (or 10 s)."""
    p.key("down 13")
    p.key("down 49")
    end = time.time() + 10
    while time.time() < end:
        now = eye(p)
        if len(now) == len(start) == 3 and math.dist(now, start) > metres:  # noqa: PLR2004
            break
        p.frames(6)
    p.key("up 13")
    p.key("up 49")


def freecam_phase(p: Play) -> None:
    """The free camera flown (its library reloaded while it flies), then let go."""
    p.mark("flight")
    p.cmd("freecam")
    p.wait("freecam: driving the gameplay camera", 10)
    start = eye(p)
    fly(p, start, FLIGHT_M / 2)
    p.cmd(f"reload! {p.out / 'mods/freecam.dylib'}")  # one library, while it flies
    p.sync()
    fly(p, start, FLIGHT_M)
    p.cmd("freecam")
    p.wait("freecam: off at", 10)
    p.mark("landed")


def scriptcam_phase(p: Play) -> None:
    """The free camera as a script (examples/scripts/freecam.ts), the C one switched off.

    Flown, the scripts installed again while it flies (its flight in game.keep), then let go; the switches as they were
    after.
    """
    p.mark("scriptcam")
    p.cmd("set freecam 0")
    p.cmd("set freecam.on 1")
    p.cmd("freecam script")
    p.wait("script freecam.ts: driving the gameplay camera", 10)
    start = eye(p)
    fly(p, start, FLIGHT_M / 2)
    p.cmd("again scripts")
    p.wait(r"scripts: generation \d+ in", 10)
    fly(p, start, FLIGHT_M)
    p.cmd("freecam script")
    p.wait("script freecam.ts: off at", 10)
    p.cmd("set freecam.on 0")
    p.cmd("set freecam 1")
    p.mark("scriptcam_end")


def drive(p: Play, phases: list[str], var: Path) -> None:
    """Each phase in order, timed."""
    steps = {
        "freecam": lambda: freecam_phase(p),
        "bow": lambda: bow_phase(p),
        "reload": lambda: reload_phase(p, var),
        "bowreload": lambda: bow_reload_phase(p),
        "socket": lambda: socket_phase(p),
        "sdk": lambda: sdk_phase(p, var),
        "scripts": lambda: scripts_phase(p),
        "patches": lambda: patches_phase(p),
        "lowlevel": lambda: lowlevel_phase(p),
        "input": lambda: input_phase(p),
        "panel": lambda: panel_phase(p),
        "scriptcam": lambda: scriptcam_phase(p),
        "vitals": lambda: vitals_phase(p),
        "survival": lambda: survival_phase(p),
        "recipes": lambda: recipes_phase(p),
    }
    for name in phases:
        p.keepalive()
        t0 = time.time()
        steps[name]()
        p.timings[name] = round(time.time() - t0, 1)


def judge(text: str, out: Path, phases: list[str]) -> dict[str, bool]:
    """The checks of the phases that ran."""
    by_phase = {
        "freecam": lambda: flight_checks(text) | flying_reload_checks(text),
        "bow": lambda: bow_checks(text, out),
        "reload": lambda: reload_checks(text, out),
        "bowreload": lambda: bow_reload_checks(text),
        "socket": lambda: socket_checks(out),
        "sdk": lambda: sdk_checks(text, out) | script_event_checks(text) | talk_checks(text),
        "scripts": lambda: script_checks(text),
        "patches": lambda: patches_checks(text),
        "lowlevel": lambda: lowlevel_checks(text, out),
        "input": lambda: input_checks(text),
        "panel": lambda: panel_checks(text),
        "scriptcam": lambda: scriptcam_checks(text),
        "vitals": lambda: vitals_checks(text, out),
        "survival": lambda: survival_checks(text, out),
        "recipes": lambda: recipes_checks(text),
    }
    checks: dict[str, bool] = {}
    for name in phases:
        checks |= by_phase[name]()
    return checks


def play(app: Path, p: Play, phases: list[str], var: Path, *, full: bool) -> tuple[bool, float | None]:
    """The game started, its phases driven, closed: whether the save loaded, and the frame rate measured (light).

    A game whose log says it is not isolated, or not light, is closed before its phases; one that fails, in any case.
    """
    log, fps, t0 = p.out / "game.log", None, time.time()
    with log.open("w") as game_log:
        proc = start_game(app, p.out, game_log, CHECK_LIMITS, light=not full)
        loaded = False
        try:
            loaded = wait_for_load(proc, log)
            p.timings["load"] = round(time.time() - t0, 1)
            text = log.read_text(encoding="utf-8", errors="replace")
            wrong = strays(text, p.out) + ([] if full else started_unproven(text))
            world = loaded and not wrong and wait_for_world(p)
            p.timings["world"] = round(time.time() - t0, 1)
            if world:
                fps = None if full else measure(lambda line: p.ask(line, FRAMES_LIMIT_S + 5))
                drive(p, phases, var)
        finally:
            close(proc, p.out)
    p.timings["total"] = round(time.time() - t0, 1)
    return loaded, fps


class Why(TypedDict):
    """Why a run was not isolated, or not light."""

    not_isolated: list[str]
    not_light: list[str]


def held_checks(
    text: str, out: Path, before: dict[str, tuple[int, int, int]], fps: float | None, *, full: bool
) -> tuple[dict[str, bool], Why]:
    """What every run is held to: isolated, and light unless full; with the reasons."""
    isolated, not_isolated = isolation_checks(text, out, before)
    light, not_light = ({}, []) if full else light_checks(text, fps)
    return isolated | light, {"not_isolated": not_isolated, "not_light": not_light}


def put_scripts(scripts: Path) -> None:
    """The check's scripts and modules (tests/scripts), the C mods ported to scripts beside them."""
    shutil.copytree(ROOT / "tests/scripts", scripts, dirs_exist_ok=True)
    for port in PORTS:
        shutil.copy2(ROOT / "examples/scripts" / port, scripts / port)


def check(
    copies: Copies,
    out: Path,
    *,
    prompts: str | None = None,
    controls: str | None = None,
    only: str | None = None,
    full: bool = False,
) -> Result:
    """A scripted session with the libraries and some phases: its checks, in out/result.json.

    copies: the app, the test save, the build and the RomFS mods (zonai.isolation: the installation's are refused). The
    save's newest slot that has what the phases need is played (zonai.check.fixture).
    only: the phases, comma-separated ("all": every one; None: freecam, bow). full: the game as the player runs it
    (1080p, uncapped); else light (zonai.light: 640x360 at 30 fps, which is all the checks need), and the check fails
    unless the game's log shows that it was.
    """
    if not full:
        refuse(os.environ)  # before the folder is made anew
    out = out.resolve()
    phases = phases_for(only)
    inputs(copies, out)  # refused before the save is read
    slot = choose(copies.save, phases)
    before = footprint()
    prepare(copies, out, prompts=prompts, controls=controls)
    make_ready(out / "save", slot)
    # the script's camera off (key 0 is the C one's), survival off till its phase (its HUD, its drain)
    (out / "settings/zonai-mods.txt").write_text("freecam.on+survival.on\n")
    var = build_variants(out) if VARIANTS & set(phases) else out / "variants"  # before the game: its time is dear
    enums_ok = run(ROOT / "tools/gen/enums.py", "check", "--main", main_binary(copies.app)).returncode == 0
    put_scripts(out / "settings/zonai/scripts")
    p = Play(out)
    loaded, fps = play(copies.app, p, phases, var, full=full)
    text = (out / "game.log").read_text(encoding="utf-8", errors="replace")
    checks = basic_checks(text, out, loaded=loaded) | save_checks(text)
    checks["enums: game_enums.h and game.h's offsets are the game's"] = enums_ok
    checks |= judge(text, out, phases)
    held, why = held_checks(text, out, before, fps, full=full)
    checks |= held
    result: Result = {
        "app": str(copies.app),
        "passed": all(checks.values()),
        "checks": checks,
        "phases": phases,
        "slot": slot,
        "seconds": p.timings,
        "waits_ran_out": p.timeouts,
        "fps": None if fps is None else round(fps, 2),
        **why,
    }
    (out / "result.json").write_text(json.dumps(result, indent=1) + "\n")
    return result
