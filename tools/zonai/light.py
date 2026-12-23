"""The light game of the automated checks (check, session): 640x360 at 30 fps, silent; asked for, held, then proven.

The one place that says what light is. LIGHT is its environment; hold() sets upstream's own frame lock in the session's
settings; refuse() stops a run whose environment would undo it; the rest proves it: the game's log says the sizes, the
lock and the pacing applied, and measure() times the game's own frames. --full is the way out for work on graphics or
speed: nothing here applies to it, nor to bench, nor to the app as the player starts it.

TOTK_AUDIO_OFF makes this one process silent: upstream then mixes without opening an audio device. The Mac's volume and
the player's settings are never touched.

TOTK_FPS60=0 and TOTK_UNCAPPED=0 alone are no 30 fps: the game then shows a picture every second refresh, which a
120 Hz display makes 60 fps (measured: 16.67 ms). The lock holds 30 whatever the display.
"""

from __future__ import annotations

import re
import time
from typing import TYPE_CHECKING

from zonai.common import say

if TYPE_CHECKING:
    from collections.abc import Callable, Mapping
    from pathlib import Path

SIZE = "640x360"
FPS = 30
LIGHT = {
    "TOTK_RENDER_RES": SIZE,
    "TOTK_OUTPUT_RES": SIZE,
    "TOTK_FPS60": "0",
    "TOTK_UNCAPPED": "0",
    "TOTK_GPU_KEEPALIVE": "0",
    "TOTK_AUDIO_OFF": "1",
}
LOCK_FILE, LOCK = "graphics-frame.txt", f"lock-{FPS}\n"  # upstream reads it beside controls.txt as the game starts

# upstream's variables that change the size, the frame rate or the load past LIGHT and the lock (TOTK_MFX: the lock's
# file is not read at all); a name's start for a family
UNDOING = (
    "TOTK_MFX",
    "TOTK_VR_",
    "TOTK_UNCAPPED_",
    "TOTK_REALTIME",
    "TOTK_DRAWABLE_SCALE",
    "TOTK_ASPECT",
    "TOTK_FIXED_RES",
    "TOTK_SHADOW_SCALE",
    "TOTK_LOD_SCALE",
    "TOTK_FAR_SCALE",
    "TOTK_GPU_KEEPALIVE_",
    "DM_PRESENT_",
    "DM_DETCLOCK",
)

FRAMES, FRAMES_LIMIT_S = 90, 60  # the frames timed (3 s at 30 fps), and how long they may take
MOST_FPS = FPS * 1.05  # the frames timed: over this is not FPS (their first and last may be cut short)


def undoing(env: Mapping[str, str]) -> list[str]:
    """The variables of env that would undo the light game, each as NAME=value."""
    return [f"{k}={v}" for k, v in sorted(env.items()) if (v != LIGHT[k] if k in LIGHT else k.startswith(UNDOING))]


def refuse(env: Mapping[str, str]) -> None:
    """The end (exit 1), before anything is made or started, when env would undo the light game."""
    found = undoing(env)
    if found:
        say(f"the light game ({SIZE}, {FPS} fps) would not be light with {', '.join(found)}: unset them, or --full", 1)


def hold(settings: Path) -> None:
    """The frame lock in the session's own settings folder (never the player's)."""
    (settings / LOCK_FILE).write_text(LOCK, encoding="utf-8")


# ---- the proof: what the game's log says was applied ----
OUTPUT = re.compile(r"\] 1\.4\.3 output: (\d+x\d+) swapchain; starts at (\d+x\d+),")
SCENE = re.compile(r"\] 1\.4\.3 render resolution patch: scene render size (\d+x\d+) ")
DRAWN = re.compile(r"\[overlay\] resolution shown: output (\d+x\d+), internal (\d+x\d+) ")
NOT_KNOWN = "0x0"  # the drawn scene's size before the first scene
CONTROLLER = re.compile(r"\] 1\.4\.3 shipping frame controller \(TOTK_FPS60=0\)")
LOCKED = re.compile(r"\[nvn\] 锁帧：(?:(\d+) 帧|关)")  # the frame lock: N frames, or off
PACING = re.compile(r"\[nvn\] 出图节拍 \d+ Hz，间隔模式 (\w+)（.*；(.*)）")  # interval mode; what paces
FOLLOWS = (
    "跟随显示器",
    "固定 60 Hz",
)  # the display's refresh, or 60 Hz without one (not uncapped, not a rate set by hand)
MEASURED = re.compile(  # the last 600 pictures shown: display Hz, the median interval in ms, those made up in between
    r"上屏节奏（近 \d+ 张，至帧 \d+，显示器 (\d+) Hz）：间隔 p50 ([\d.]+) / .*；其中补帧 (\d+) 张"
)
SILENT = "[totk-audio] TOTK_AUDIO_OFF: mixing without a CoreAudio device"
DEVICE = re.compile(r"\[totk-audio\] CoreAudio output \d+ Hz")  # an audio device opened: the game can be heard
# the GPU keep-alive started (upstream always says so, at the first drawing), or at work
KEPT_ALIVE = re.compile(r"\[nvn-mtl\] (?:GPU 保活：独立队列|\[keepalive\]|TOTK_GPU_KEEPALIVE：自旋核)")
LOADED = "[autoload] load started"


def size_unproven(text: str) -> list[str]:
    """What the log lacks, or has otherwise, for pictures and scene of SIZE."""
    out = OUTPUT.findall(text)
    seen = {
        "the output": [size for pair in out for size in pair],
        "the scene": SCENE.findall(text),
        "the pictures shown": [output for output, _ in DRAWN.findall(text)],
    }
    wrong = []
    for what, sizes in seen.items():
        others = sorted(set(sizes) - {SIZE})
        if others:
            wrong.append(f"{what}: {', '.join(others)}, not {SIZE}")
        elif not sizes:
            wrong.append(f"{what}: no size in the log")
    return wrong


def drawn_unproven(text: str) -> list[str]:
    """What the log lacks, or has otherwise, for the world drawn at SIZE (a portrait or the like is drawn smaller)."""
    most_w, most_h = (int(n) for n in SIZE.split("x"))
    drawn = {scene for _, scene in DRAWN.findall(text)} - {NOT_KNOWN}
    larger = [s for s in sorted(drawn) if int(s.split("x")[0]) > most_w or int(s.split("x")[1]) > most_h]
    if larger:
        return [f"the scene drawn: {', '.join(larger)}, not {SIZE}"]
    return [] if SIZE in drawn else [f"the scene drawn: never {SIZE} in the log"]


def policy_unproven(text: str) -> list[str]:
    """What the log lacks, or has otherwise, for the game's own controller under a lock at FPS."""
    wrong = []
    if not CONTROLLER.search(text):
        wrong.append("the game's own 30 fps controller: not in the log")
    locks = LOCKED.findall(text)
    if not locks:
        wrong.append(f"the {FPS} fps lock: not in the log")
    elif set(locks) != {str(FPS)}:
        wrong.append(f"the {FPS} fps lock: {', then '.join(f'{n} fps' if n else 'off' for n in locks)}")
    pacing = PACING.findall(text)
    if not pacing:
        wrong.append("the pacing: not in the log")
    wrong += [f"the pacing: {mode}, {by}" for mode, by in pacing if mode != "game" or by not in FOLLOWS]
    return wrong


def silence_unproven(text: str) -> list[str]:
    """What the log lacks, or has otherwise, for a game that never opened an audio device."""
    if DEVICE.search(text):
        return ["the sound: an audio device was opened"]
    return [] if SILENT in text else ["the sound: off is not in the log"]


def idle_unproven(text: str) -> list[str]:
    """What the log lacks, or has otherwise, for a game that drew without the GPU keep-alive."""
    if KEPT_ALIVE.search(text):
        return ["the GPU keep-alive: on"]
    return [] if DRAWN.search(text) else ["the GPU keep-alive: nothing drawn in the log, so not known"]


def shortest(hz: int) -> float:
    """The shortest median interval (ms) FPS gives on a display of hz.

    A display whose refresh FPS divides shows every picture equally long; another (100 Hz) one refresh more or less.
    """
    return 1000 / FPS - (1 if hz % FPS == 0 else 1000 / hz)


def measure(ask: Callable[[str], str], clock: Callable[[], float] = time.monotonic) -> float | None:
    """The game's own frames a second now, timed through the developer socket; None when it does not count them.

    ask: one request to the socket, its answer. The game counts these frames whether its window is seen or not.
    """
    if not ask(f"frames 1 {FRAMES_LIMIT_S}").rstrip().endswith("ok"):  # from a frame's end
        return None
    start = clock()
    counted = ask(f"frames {FRAMES} {FRAMES_LIMIT_S}").rstrip().endswith("ok")
    took = clock() - start
    return FRAMES / took if counted and took > 0 else None


def rate_unproven(text: str, fps: float | None) -> list[str]:
    """What is missing or otherwise for at most FPS frames a second: as measured, and by the pictures in the log.

    The log has a line each 600 pictures shown (none while the window is covered): those since the load may not differ.
    """
    wrong = []
    if fps is None:
        wrong.append("the frame rate: not measured (the developer socket counted no frames)")
    elif fps > MOST_FPS:
        wrong.append(f"the frame rate: {fps:.1f} fps measured, not {FPS}")
    for hz, median, made_up in MEASURED.findall(text[max(text.find(LOADED), 0) :]):
        if int(hz) <= 0 or float(median) < shortest(int(hz)):
            wrong.append(f"the pictures shown: {median} ms apart at {hz} Hz, {FPS} fps is {1000 / FPS:.2f}")
        if int(made_up):
            wrong.append(f"the pictures shown: {made_up} made up by interpolation")
    return wrong


def started_unproven(text: str) -> list[str]:
    """What the log should say by the time the save loads and does not (the world is drawn, and timed, later)."""
    return size_unproven(text) + policy_unproven(text) + silence_unproven(text) + idle_unproven(text)


def light_checks(text: str, fps: float | None) -> tuple[dict[str, bool], list[str]]:
    """The light game's checks (fps: measure's), and why each failed one did."""
    size, policy = size_unproven(text) + drawn_unproven(text), policy_unproven(text)
    rate, sound, idle = rate_unproven(text, fps), silence_unproven(text), idle_unproven(text)
    return {
        f"light: output and scene at {SIZE}": not size,
        f"light: the game's own frame controller, locked at {FPS} fps": not policy,
        f"light: at most {FPS} frames a second, as measured": not rate,
        "light: silent, no audio device opened": not sound,
        "light: no GPU keep-alive": not idle,
    }, [*size, *policy, *rate, *sound, *idle]
