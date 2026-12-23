"""zn.py's commands and options."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import zonai
from zonai.bench import bench, bench_one
from zonai.check.run import check
from zonai.common import APP, BACKUPS, ROOT, RUNS, Result, game_running, say
from zonai.game import session
from zonai.install import install
from zonai.isolation import Copies
from zonai.new import new
from zonai.rehearsal import VERDICTS, Sources, inside, rehearse
from zonai.reload import live_world, reload
from zonai.update import update

REHEARSE = "the update on clones in one new folder, in a sandbox; no game without --play"


def rehearse_options(p: argparse.ArgumentParser) -> None:
    """The options of rehearse."""
    p.add_argument("--top", type=Path, required=True, help="the new folder (a short path)")
    p.add_argument("--app", type=Path, required=True, help="a test copy of the app: cloned")
    p.add_argument("--zonai", type=Path, required=True, help="an installed <data>/zonai or a copy: cloned")
    p.add_argument("--save", type=Path, required=True, help="a test save's folder (slot_*): cloned")
    p.add_argument("--upstream", type=Path, required=True, help="upstream's checkout: cloned, never written")
    p.add_argument("--work", type=Path, required=True, help="the app's work folder: cloned, never written")
    p.add_argument("--romfs-mods", type=Path, help="an installed <data>/mods/v143 or a copy: cloned (default: none)")
    p.add_argument("--verdict", choices=VERDICTS, default="pass", help="how the stand-in for the check or install ends")
    p.add_argument(
        "--play", action="store_true", help="the runtime's build and the played check for real (starts a game)"
    )


def parser() -> argparse.ArgumentParser:
    """The commands and their options."""
    ap = argparse.ArgumentParser(description=zonai.__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("install")
    p.add_argument("--app", type=Path, default=APP)
    p.add_argument("--remove", action="store_true")
    p.add_argument("--campfire", action="store_true", help="with the optional campfire (kept by every later install)")
    for name in ("check", "session"):  # a game on a test copy
        p = sub.add_parser(name)
        p.add_argument("--app", type=Path, required=True)
        p.add_argument("--out", type=Path, required=True)
        p.add_argument("--build", type=Path, default=ROOT / "build")
        p.add_argument("--save", type=Path, required=True, help="a test save's folder (slot_*): copied, never written")
        p.add_argument("--romfs-mods", type=Path, help="a copy of RomFS mods to play with (default: none)")
        p.add_argument(
            "--full",
            action="store_true",
            help="1080p and uncapped, for work on graphics or speed (default: light, 640x360 at 30 fps, enforced)",
        )
        if name == "session":
            p.add_argument("--mods", help='only these libraries, comma-separated ("": none)')
        if name == "check":
            p.add_argument("--prompts")
            p.add_argument("--controls")
            p.add_argument("--reload-test", action="store_true", help="every phase")
            p.add_argument("--only", help="these phases, comma-separated (map, freecam, bow, reload, bowreload, ...)")
    p = sub.add_parser("update")
    p.add_argument("--app", type=Path, default=APP)
    p.add_argument("--save", type=Path, required=True, help="a test save's folder for the check (slot_*)")
    p.add_argument("--bench", action="store_true")
    p.add_argument("--force", action="store_true")
    p.add_argument("--no-install", action="store_true")
    p.add_argument("--backups", type=Path, default=BACKUPS)
    rehearse_options(sub.add_parser("rehearse", help=REHEARSE))
    p = sub.add_parser("reload")  # make reload
    p.add_argument("--app", type=Path, default=APP)
    p.add_argument("--force", action="store_true", help="the unchanged libraries too")
    p = sub.add_parser("world")  # its last step alone
    p.add_argument("--app", type=Path, default=APP)
    p = sub.add_parser("new")
    p.add_argument("kind", choices=("mod", "script"))
    p.add_argument("name")
    p.add_argument("--scripts", type=Path, help="the scripts' folder (default: <data>/zonai/scripts)")
    p = sub.add_parser("bench")
    p.add_argument("--a", type=Path, required=True)
    p.add_argument("--b", type=Path, required=True)
    p.add_argument("--out", type=Path, default=RUNS / "bench")
    p.add_argument("--a-env", action="append", default=[])
    p.add_argument("--b-env", action="append", default=[])
    return ap


def report(r: Result) -> None:
    """A check's outcome on stdout: each check, the phases' seconds, the waits that ran out; its exit status."""
    for k, v in r["checks"].items():
        print(f"{'ok  ' if v else 'FAIL'} {k}")
    seconds, waits_ran_out = r.get("seconds", {}), r.get("waits_ran_out", [])
    print("seconds:", ", ".join(f"{k} {v}" for k, v in seconds.items()))
    for pattern in waits_ran_out:
        print(f"waited in vain for: {pattern}")
    for why in r.get("not_light", []):
        print(f"not light: {why}")
    for why in r.get("not_isolated", []):
        print(f"not isolated: {why}")
    say("passed" if r["passed"] else "FAILED", 0 if r["passed"] else 1)


def live(a: argparse.Namespace) -> int:
    """What goes into the running game: its exit status."""
    return live_world(a.app) if a.cmd == "world" else reload(a.app, force=a.force)


def main() -> None:
    """The command line (and the benchmark's child process)."""
    if sys.argv[1:2] == ["_bench_one"]:
        app, out, upstream = sys.argv[2:5]
        bench_one(app, out, upstream, sys.argv[5:])
        sys.exit(0)
    if sys.argv[1:2] == ["_rehearse"]:  # rehearse's own, in its sandbox
        inside(Path(sys.argv[2]), sys.argv[3], play=sys.argv[4] == "play")
        return
    a = parser().parse_args()
    if a.cmd in {"world", "reload"}:  # beside the running game
        sys.exit(live(a))
    if a.cmd == "new":
        new(a.kind, a.name, a.scripts)
        return
    if a.cmd == "rehearse":
        rehearse(a.top, Sources(a.app, a.zonai, a.save, a.upstream, a.work, a.romfs_mods), a.verdict, play=a.play)
        return
    if a.cmd != "bench" and game_running():
        say("a game is running: close it first", 1)
    if a.cmd == "install":
        install(a.app, remove=a.remove, camp=a.campfire)
    elif a.cmd == "check":
        report(
            check(
                Copies(a.app, a.save, a.build, a.romfs_mods),
                a.out,
                prompts=a.prompts,
                controls=a.controls,
                only=a.only or ("all" if a.reload_test else None),
                full=a.full,
            )
        )
    elif a.cmd == "session":
        session(Copies(a.app, a.save, a.build, a.romfs_mods), a.out, mods=a.mods, full=a.full)
    elif a.cmd == "update":
        update(a.app, a.backups, a.save, bench_too=a.bench, force=a.force, no_install=a.no_install)
    else:
        sys.exit(0 if bench(a.a, a.b, a.out, a.a_env, a.b_env) else 1)
