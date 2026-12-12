"""zn.py bench: A B B A on a fixed camera route; B fails when it is slower than the noise."""

from __future__ import annotations

import importlib
import json
import math
import sys
import tempfile
from pathlib import Path
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from collections.abc import Iterable, Sequence
from zonai.common import DATA, ROOT, UPSTREAM, run, say

# ---- bench: four orbits over towns, a flight over Hyrule Field (start heights measured); upstream's bench_run.py ----
Point = tuple[float, float, float]


Frame = dict[str, object]


Scene = dict[str, object]


def look(eye: Sequence[float], at: Sequence[float]) -> list[float]:
    """The unit vector from eye to at."""
    return [round(c / math.dist(at, eye), 5) for c in (at[0] - eye[0], at[1] - eye[1], at[2] - eye[2])]


def keyframe(t: float, eye: Sequence[float], fwd: list[float]) -> Frame:
    """bench_run's keyframe: at t seconds, the camera at eye looking along fwd (50 degrees)."""
    return {
        "time": t,
        "pos": [round(v, 2) for v in eye],
        "forward": fwd,
        "up": [0, 1, 0],
        "fov": round(math.radians(50), 5),
    }


def orbit(name: str, c: Point, r: float, h: float) -> Scene:
    """Once around c (radius r, h above it) in 40 s, looking 10 m above it."""
    eyes = [
        [c[0] + r * math.cos(math.radians(45 * i)), c[1] + h, c[2] + r * math.sin(math.radians(45 * i))]
        for i in range(9)
    ]
    frames = [keyframe(40 * i / 8, e, look(e, [c[0], c[1] + 10, c[2]])) for i, e in enumerate(eyes)]
    return {"name": name, "player_start": list(c), "keyframes": frames}


def fly(name: str, s: Point, a: tuple[float, float], b: tuple[float, float], h: float) -> Scene:
    """From a to b (x, z) in 40 s, h above the start s, looking ahead."""
    frames: list[Frame] = []
    for u in [i / 8 for i in range(9)]:
        e = [a[0] + (b[0] - a[0]) * u, s[1] + h, a[1] + (b[1] - a[1]) * u]
        frames.append(keyframe(40 * u, e, look(e, [e[0] + b[0] - a[0], s[1], e[2] + b[1] - a[1]])))
    return {"name": name, "player_start": list(s), "keyframes": frames}


def route() -> list[Scene]:
    """The benchmark's scenes."""
    return [
        orbit("Kakariko", (1817.0, 218.4, 988.0), 150, 55),
        orbit("Korok Forest", (411.0, 249.8, -2171.0), 130, 70),
        orbit("Hateno", (3545.0, 252.9, 2090.0), 180, 60),
        orbit("Plains", (865.0, 115.5, 811.1), 140, 45),
        fly("Hyrule Field", (339.0, 145.8, 1095.0), (339.0, 1095.0), (60.0, 760.0), 45),
    ]


def bench_one(app: str, out: str, upstream: str, env: Iterable[str]) -> None:
    """In a child process (bench_run exits on failure): its scene hours ours, its clock finder (1.2.1's) off."""
    sys.path.insert(0, str(Path(upstream) / "games/totk/scripts"))
    bench_run: Any = importlib.import_module("bench_run")  # upstream's, from its checkout

    def no_clock(*_args: object, **_kwargs: object) -> None:
        return None

    bench_run.SCENE_HOUR.update({"Hateno": 15, "Hyrule Field": 10, "Plains": 12})
    bench_run.find_clock = no_clock
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", suffix=".json", delete=False) as f:
        json.dump(route(), f)
    base_env = ["TOTK_UNCAPPED_HZ=240", f"TOTK_ROMFS_MODS={DATA / 'mods/v143'}", "TOTK_IGNORE_USER_INPUT=1"]
    sys.argv = ["bench_run.py", "--app", app, "--out", out, "--route-file", f.name, "--scenes", "all", "--save", "own"]
    sys.argv += [x for e in [*base_env, *env] for x in ("--env", e)]
    bench_run.main()


A_FPS, A_LOW = 0.92, 0.8  # B passes with at least these parts of A's average and 1 % low frame rates


def bench(
    a: Path,
    b: Path,
    out: Path,
    a_env: Sequence[str] = (),
    b_env: Sequence[str] = (),
    upstream: Path = UPSTREAM,
) -> bool:
    """A B B A on the route: B passes unless it is slower than the noise allows."""
    out.mkdir(parents=True, exist_ok=True)
    total: dict[str, list[dict[str, float]]] = {"A": [], "B": []}
    for label, app, env in [("A1", a, a_env), ("B1", b, b_env), ("B2", b, b_env), ("A2", a, a_env)]:
        say(f"benchmark {label}: {app}")
        if run(sys.executable, ROOT / "tools/zn.py", "_bench_one", app, out / label, upstream, *env).returncode:
            say(f"benchmark {label} failed ({out / label})", 2)
        report = json.loads((out / label / "report.json").read_text())
        total[label[0]].append(next(r for r in report if r["segment"] == "Total"))

    def avg(side: str, key: str) -> float:
        return sum(r[key] for r in total[side]) / len(total[side])

    passed = avg("B", "avg_fps") >= A_FPS * avg("A", "avg_fps") and avg("B", "low_1") >= A_LOW * avg("A", "low_1")
    side_a = f"A {avg('A', 'avg_fps'):.1f} FPS (1% low {avg('A', 'low_1'):.1f})"
    side_b = f"B {avg('B', 'avg_fps'):.1f} (1% low {avg('B', 'low_1'):.1f})"
    say(f"route: {side_a}, {side_b}: {'passed' if passed else 'B is slower than the noise allows'}")
    return passed
