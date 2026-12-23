"""zn.py rehearse: zn.py update as it ships, on clones in one new folder, held there by a macOS sandbox.

Nothing of the installation can be written: the update and all it starts run under sandbox-exec, whose profile lets them
write in the rehearsal's folder alone (and in the real game slot with --play, so that one game runs at a time), write no
preferences, not read the real work folder and checkout they are clones of, not start lsregister and signal nobody else.
Two canaries prove it before anything runs. The app's copy has an ID of its own, never the installed app's.

By default no game is started: the runtime's build and the played check, which run the game's program, are stood in for
(--verdict: how that check, or the install before it, ends). --play does both for real; with --verdict sign or interrupt
the real new runtime is in the app when the install ends, and no game is started.
"""

from __future__ import annotations

import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import TYPE_CHECKING, Any, NamedTuple
from unittest import mock

from zonai import campfire, common, install, isolation, update, world
from zonai.check.fixture import choose
from zonai.check.run import QUICK
from zonai.common import ROOT, game_running, info, run, say

if TYPE_CHECKING:
    from collections.abc import Mapping

APP_ID = "local.zonai-hook.rehearsal"
VERDICTS = ("pass", "fail", "sign", "interrupt")  # the check's two; the install ended by its signature, by Ctrl-C
SOCKET = "r/update-20260101-000000/check/settings/zonai/dev.sock"
SOCKET_MAX = 103  # macOS's longest socket path
NOTHING = "/usr/bin/true"
UPDATE_RUNTIME = """import sys
sys.path.insert(0, sys.argv[1])
import build_app
assert build_app.LSREGISTER.endswith("/lsregister"), "upstream registers the app in another way now"
build_app.LSREGISTER = "/usr/bin/true"
import update_runtime
update_runtime.main(sys.argv[2:])
"""


class Sources(NamedTuple):
    """What is cloned: only read."""

    app: Path
    zonai: Path  # an installation's <data>/zonai, or a copy of one
    save: Path  # a test save's folder (slot_*)
    upstream: Path
    work: Path
    romfs_mods: Path | None = None  # an installed <data>/mods/v143, or a copy: the campfire's files, the button icons


def refuse(what: str) -> None:
    """The end (exit 1), before anything is made."""
    say(f"rehearsal refused: {what}", 1)


def real_places(sources: Sources) -> dict[str, Path]:
    """What the rehearsal's folder may not be, hold or lie in."""
    return {
        **{f"the installation {p}": p for p in isolation.real()},
        **{f"--{k}": p for k, p in sources._asdict().items() if p is not None},
        "the work folder": common.PLAYER / "Developer/TOTK_build",
        "upstream's checkout": common.PLAYER / "Developer/MacNativeGames",
        "the backups": common.PLAYER / "Developer/TOTK-backups",
        "the preferences": common.PLAYER / "Library",
        "this checkout": ROOT,
    }


def check_top(top: Path, sources: Sources) -> None:
    """The end unless top is a new folder apart from everything real, its paths short and plain enough."""
    if top.exists() or top.is_symlink():
        refuse(f"{top} is there already: name a new folder")
    if not top.parent.is_dir():
        refuse(f"{top.parent} is not there")
    if top != Path(os.path.realpath(top)):
        refuse(f"{top} goes through a link: {os.path.realpath(top)}")
    if any(c in str(top) for c in '"\\\n:'):
        refuse(f"{top} has a character the sandbox's profile or a path list cannot hold")
    above = {isolation.identity(p) for p in top.parents}
    for name, place in real_places(sources).items():
        full = Path(os.path.realpath(place))
        if top in full.parents or full in top.parents or (place.exists() and isolation.identity(place) in above):
            refuse(f"{top} and {name} are not apart")
    if len(os.fsencode(top / SOCKET)) > SOCKET_MAX:
        refuse(
            f"{top} is too long for the game's socket: {len(os.fsencode(top / SOCKET)) - SOCKET_MAX} characters less"
        )


def check_sources(sources: Sources) -> None:
    """The end unless each is there and what it should be; the app and the save disposable copies."""
    wants = {
        "app": "Contents/Info.plist",
        "zonai": "names.txt",
        "save": ".",
        "upstream": "update_runtime.py",
        "work": "totk",
    }
    for name, inside in wants.items():
        if not (getattr(sources, name) / inside).exists():
            refuse(f"--{name} {getattr(sources, name)}: no {inside} in it")
    if sources.romfs_mods is not None and not (sources.romfs_mods / "manifest.tsv").is_file():
        refuse(f"--romfs-mods {sources.romfs_mods}: no manifest.tsv in it")
    isolation.apart("--app", sources.app)
    isolation.test_save(sources.save)
    choose(sources.save, QUICK)


def check_play(verdict: str, *, play: bool) -> None:
    """The end when the real thing cannot be done so, or not now."""
    if play and verdict == "fail":
        refuse("a played check ends as it ends: --play goes with pass, sign and interrupt")
    if play and game_running():
        refuse("a game is running")


def profile(top: Path, sources: Sources, *, play: bool) -> str:
    """The sandbox's rules (SBPL; the last that matches holds)."""

    def within(*paths: Path) -> str:
        return " ".join(f'(subpath "{os.path.realpath(p)}")' for p in paths)

    slot = common.PLAYER_DATA / isolation.SLOT
    rules = [
        "(version 1)",
        "(allow default)",
        "(deny file-write*)",
        f'(allow file-write* {within(top)} (subpath "/dev"))',
        *([f"(allow file-write* {within(slot)})"] if play else []),
        "(deny user-preference-write)",
        f"(deny file-read* {within(sources.upstream, sources.work)})",
        '(deny process-exec (regex #"/lsregister$") (literal "/usr/bin/open"))',  # by its name: its folders are links
        '(deny mach-lookup (global-name "com.apple.lsd.modifydb"))',
        "(deny appleevent-send)",
        "(deny signal)",
        "(allow signal (target same-sandbox))",  # its own game, in a session of its own
    ]
    return "\n".join(rules) + "\n"


def clone(src: Path, dest: Path) -> None:
    """A folder as an APFS clone, its times kept."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    run("cp", "-Rcp", src, dest, check=True)


def settle_links(top: Path, moved: Mapping[Path, Path]) -> None:
    """Links into what was cloned go to the clones; one into the player's home beside them ends the rehearsal."""
    home = os.path.realpath(common.PLAYER)
    for e in isolation.entries(top):
        if not e.is_symlink():
            continue
        link, to = Path(e.path), Path(e.path).readlink()
        for src, dest in moved.items():
            if to.is_absolute() and (to == src or src in to.parents):
                link.unlink()
                link.symlink_to(dest / to.relative_to(src))
                break
        aim = os.path.realpath(link)
        if home in {aim, *map(str, Path(aim).parents)} and top not in Path(aim).parents:
            refuse(f"{link} goes to {aim}")


def rehomed(value: Any, top: Path) -> Any:  # noqa: ANN401 (a plist's values)
    """A plist's value with every path into the player's home one in the rehearsal's folder."""
    if isinstance(value, dict):
        return {k: rehomed(v, top) for k, v in value.items()}
    if isinstance(value, list):
        return [rehomed(v, top) for v in value]
    if isinstance(value, str) and str(common.PLAYER) in value:
        return value.replace(str(common.PLAYER), str(top / "elsewhere"))
    return value


def alone(top: Path) -> None:
    """The end when a file of the clones is another's too, or their app or checkout names the player's home."""
    for e in isolation.entries(top):
        if e.is_file(follow_symlinks=False) and e.stat(follow_symlinks=False).st_nlink != 1:
            refuse(f"{e.path} is another file too")
    for path in (top / "Game.app/Contents/Info.plist", top / "upstream/.git/config"):
        if path.is_file() and str(common.PLAYER).encode() in path.read_bytes():
            refuse(f"{path} names {common.PLAYER}")
    if (top / "upstream/.git/worktrees").exists():
        refuse("upstream's clone has the real checkout's worktrees")


def own_app(app: Path, top: Path) -> None:
    """The app's copy with an ID, a loader and build folders of its own, signed again."""
    path = app / "Contents/Info.plist"
    d = rehomed(plistlib.loads(path.read_bytes()), top)  # as where new shaders go
    d["CFBundleIdentifier"] = APP_ID
    d["CFBundleName"] = d["CFBundleDisplayName"] = "Zonai rehearsal"
    d["MNGSourceRepo"], d["MNGWorkFolder"] = str(top / "upstream"), str(top / "work")
    lib = top / "home" / isolation_data() / "zonai/libzonai.dylib"
    d["LSEnvironment"] = {**(d.get("LSEnvironment") or {}), "DYLD_INSERT_LIBRARIES": str(lib)}
    path.write_bytes(plistlib.dumps(d))
    run("codesign", "--force", "--sign", "-", f'-r=designated => identifier "{APP_ID}"', app, check=True, quiet=True)


def isolation_data() -> Path:
    """The data folder's place in a home."""
    return common.PLAYER_DATA.relative_to(common.PLAYER)


def make(top: Path, sources: Sources) -> None:
    """The rehearsal's folder: clones, their links settled, the app with an ID of its own."""
    top.mkdir(mode=0o700)
    (top / isolation.MARK).write_text("a zn.py rehearsal's folder: disposable\n", encoding="utf-8")
    for name in ("tmp", "r", "home/Developer"):
        (top / name).mkdir(parents=True)
    clone(sources.app, top / "Game.app")
    clone(sources.zonai, top / "home" / isolation_data() / "zonai")
    (top / "home" / isolation_data() / "zonai/dev.sock").unlink(missing_ok=True)
    if sources.romfs_mods is not None:
        clone(sources.romfs_mods, top / "home" / isolation_data() / "mods/v143")
    clone(sources.save, top / "save")
    clone(sources.upstream, top / "upstream")
    shutil.rmtree(top / "upstream/.git/worktrees", ignore_errors=True)  # its records of the real checkout's others
    clone(sources.work, top / "work")
    (top / "checkout").mkdir()
    for item in ROOT.iterdir():
        if item.name not in {".git", ".claude"}:
            clone(item, top / "checkout" / item.name)
    settle_links(top, {sources.upstream: top / "upstream", sources.work: top / "work", ROOT: top / "checkout"})
    own_app(top / "Game.app", top)
    alone(top)


def environment(top: Path) -> dict[str, str]:
    """The update's whole environment: nothing of the caller's but the tools' places."""
    keep = {k: os.environ[k] for k in ("PATH", "LANG", "USER", "LOGNAME", "DEVELOPER_DIR") if k in os.environ}
    home = str(top / "home")
    return {
        **keep,
        "HOME": home,
        "CFFIXED_USER_HOME": home,  # Foundation's NSHomeDirectory does not read HOME
        "TMPDIR": str(top / "tmp"),
        "PYTHONDONTWRITEBYTECODE": "1",
    }


# ---- inside the sandbox ----
def held(top: Path) -> None:
    """The end unless the sandbox holds (no file beside top, no lsregister) and every place is the clones' own."""
    canary = top.with_name(f".{top.name}.canary")
    try:
        canary.write_text("written from inside", encoding="utf-8")
    except PermissionError:
        pass
    else:
        refuse(f"the sandbox does not hold: {canary} could be written")
    try:
        subprocess.run([common.LSREGISTER, "-h"], check=False, capture_output=True)
    except PermissionError:
        pass
    else:
        refuse("the sandbox does not hold: lsregister could be started")
    for name in ("DATA", "LIB_HOME", "MODS_HOME", "UPSTREAM", "WORK", "RUNS", "BACKUPS", "ROOT"):
        place = Path(os.path.realpath(getattr(common, name)))
        if top not in place.parents:
            refuse(f"{name} is {place}, not in {top}")
    if top in common.PLAYER_DATA.parents:
        refuse(f"the player's data folder is taken to be {common.PLAYER_DATA}: the guards would compare with the clone")
    if info(top / "Game.app").get("CFBundleIdentifier") != APP_ID:
        refuse("the app's copy has not the rehearsal's ID")


def real_runtime(app: Path, runs: Path) -> bool:
    """Upstream's update_runtime.py as it is, but it tells macOS nothing of the app."""
    python = info(app).get("MNGBuildPython") or sys.executable
    args = (python, "-c", UPDATE_RUNTIME, common.UPSTREAM, app, "--work", common.WORK)
    with (runs / "update-app.log").open("w") as f:
        done = run(*args, cwd=common.UPSTREAM, log=f).returncode == 0
    return done and info(app).get("CFBundleIdentifier") == APP_ID


def new_runtime(app: Path, _runs: Path) -> bool:
    """In its place: an Info.plist as a new runtime's, the loader's entry gone."""
    path = app / "Contents/Info.plist"
    d = plistlib.loads(path.read_bytes())
    d["ZonaiRehearsal"] = "new runtime"
    (d.get("LSEnvironment") or {}).pop("DYLD_INSERT_LIBRARIES", None)
    path.write_bytes(plistlib.dumps(d))
    return True


def stand_ins(verdict: str) -> list[Any]:
    """Patches in place of what runs the game's program: the new runtime, and the check, which ends as asked."""

    def check(copies: isolation.Copies, out: Path) -> dict[str, Any]:
        isolation.inputs(copies, out)  # as the played check begins
        return {"passed": verdict == "pass", "checks": {"stand-in": verdict == "pass"}}

    return [mock.patch.multiple(update, update_runtime=new_runtime, check=check, game_running=lambda: False)]


def ends(verdict: str) -> list[Any]:
    """The patch that ends the install for this verdict: at its signature, or by Ctrl-C near its end."""

    def unsigned(*args: object, **options: Any) -> subprocess.CompletedProcess[str]:  # noqa: ANN401 (run's own)
        return run("/usr/bin/false") if args[:2] == ("codesign", "--verify") else run(*args, **options)

    if verdict == "sign":
        return [mock.patch.object(install, "run", unsigned)]
    if verdict == "interrupt":
        return [mock.patch.object(install, "write_typings", side_effect=KeyboardInterrupt)]
    return []


def inside(top: Path, verdict: str, *, play: bool) -> None:
    """The update itself, in the sandbox, with the clones' folders."""
    places: dict[str, Any] = {"UPSTREAM": top / "upstream", "WORK": top / "work", "RUNS": top / "r"}
    patches = [
        mock.patch.multiple(common, **places, BACKUPS=top / "backups"),
        mock.patch.multiple(update, **places, LSREGISTER=NOTHING),
        mock.patch.object(install, "LSREGISTER", NOTHING),
    ]
    patches += [mock.patch.object(update, "update_runtime", real_runtime)] if play else stand_ins(verdict)
    patches += ends(verdict)
    for p in patches:
        p.start()
    held(top)
    say("the sandbox holds")
    update.update(top / "Game.app", top / "backups", top / "save", bench_too=False, force=True, no_install=False)


# ---- outside: what it left ----
def state(top: Path) -> dict[str, str]:
    """All an update that failed must leave as it was: the data folder, the app's own files, upstream's commit."""
    found = {}
    data = top / "home" / isolation_data()
    for p in sorted(data.rglob("*")):
        if p.is_file():
            found[str(p.relative_to(data))] = hashlib.sha256(p.read_bytes()).hexdigest()
    app = top / "Game.app"
    for p in (app / "Contents/Info.plist", app / "Contents/_CodeSignature/CodeResources", common.main_binary(app)):
        found[str(p.relative_to(top))] = hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "none"
    head = run("git", "-C", top / "upstream", "rev-parse", "HEAD", quiet=True, check=True).stdout.strip()
    return {**found, "upstream": head, "campfire": str(common.has_campfire(data / "zonai/mods/sdk.dylib"))}


def own_names(top: Path) -> list[str]:
    """The optional libraries' lines in the clone's names.txt."""
    ours = {
        line.split()[1] for line in (ROOT / "data/names.txt").read_text().splitlines() if line.startswith("main+0x")
    }
    return install.own_names(top / "home" / isolation_data() / "zonai/names.txt", ours)


def outer(sources: Sources) -> dict[str, tuple[int, ...]]:
    """Every file the rehearsal must not change: the installation, the sources, the app's preferences."""
    found: dict[str, tuple[int, ...]] = dict(isolation.footprint())
    prefs = common.PLAYER / "Library/Preferences"
    files = [Path(e.path) for src in sources if src for e in isolation.entries(src) if e.is_file(follow_symlinks=False)]
    for p in [*files, *(prefs / f"{name}.plist" for name in ("org.macnativegames.totk", APP_ID))]:
        try:
            s = p.lstat()
        except FileNotFoundError:
            continue
        found[str(p)] = (s.st_size, s.st_mtime_ns, s.st_ino)
    return found


def judge(top: Path, code: int, before: Mapping[str, str], names: list[str], *, passes: bool | None) -> dict[str, bool]:
    """The checks on what the update left (passes None: with --play, as its own exit says)."""
    after, app, data = state(top), top / "Game.app", top / "home" / isolation_data()
    good = code == 0 if passes is None else passes
    checks = {
        "the update ended as asked": passes is None or code == (0 if passes else 1),
        "the optional libraries' names are there, as they were": own_names(top) == names,
        "the campfire is in the SDK as before, or as before not": before["campfire"] == after["campfire"],
        "the quests are there": (data / "zonai/quests.txt").is_file(),
        "the app's signature is whole": run("codesign", "--verify", "--strict", app, quiet=True).returncode == 0,
        "the app's ID is the rehearsal's": info(app).get("CFBundleIdentifier") == APP_ID,
    }
    if not good:
        differs = sorted(k for k in {*before, *after} if before.get(k) != after.get(k))
        checks[f"everything as before the update{': not ' + ', '.join(differs[:8]) if differs else ''}"] = not differs
        return checks
    main = run("git", "-C", top / "upstream", "rev-parse", "origin/main", quiet=True, check=True).stdout.strip()
    loader = (info(app).get("LSEnvironment") or {}).get("DYLD_INSERT_LIBRARIES")
    if after["campfire"] == "True":
        checks["the campfire's files are whole, listed and of this game"] = campfire.current(app, data)
    checks["the quests and the map data are whole and of this game"] = world.current(
        data / "zonai", world.made_from(app / world.ROMFS)
    )
    checks["upstream's newest"] = after["upstream"] == main
    checks["the app loads the clone's loader"] = loader == str(top / "home" / isolation_data() / "zonai/libzonai.dylib")
    return checks


def known(text: str) -> dict[str, tuple[str, str]]:
    """The apps in a Launch Services dump: each one's path, ID and when macOS took it in."""
    found = {}
    for block in re.split(r"^-{40,}$", text, flags=re.MULTILINE):
        parts = [
            re.search(pattern, block, re.MULTILINE)
            for pattern in (r"^path:\s+(.*?)(?: \(0x\w+\))?$", r"^identifier:\s+(\S+)", r"^reg date:.*?POSIX (\d+)")
        ]
        if parts[0] and parts[1]:
            found[parts[0][1]] = (parts[1][1], parts[2][1] if parts[2] else "")
    return found


def macos_apps() -> dict[str, tuple[str, str]]:
    """The apps macOS knows (Launch Services' list, only read)."""
    listed = subprocess.run([common.LSREGISTER, "-dump"], check=True, capture_output=True, text=True, errors="replace")
    return known(listed.stdout)


def told_macos(
    top: Path, before: Mapping[str, tuple[str, str]], after: Mapping[str, tuple[str, str]]
) -> dict[str, bool]:
    """What macOS may learn of a rehearsal: a started app it takes in by itself, so the copy, by its own ID alone."""
    inside = {path: app for path, app in after.items() if path.startswith(f"{top}/")}
    outside = {path: app for path, app in after.items() if path not in inside}
    return {
        "macOS knows every other app as before": outside == {k: v for k, v in before.items() if k not in inside},
        "macOS knows the copies by the rehearsal's ID alone": all(app[0] == APP_ID for app in inside.values()),
    }


def forget(top: Path) -> bool:
    """The copies macOS took in out of its list again: whether none is left."""
    for path in [p for p in macos_apps() if p.startswith(f"{top}/")]:
        subprocess.run([common.LSREGISTER, "-u", path], check=False, capture_output=True)
    return not any(p.startswith(f"{top}/") for p in macos_apps())


def tell(checks: Mapping[str, bool], others: list[str]) -> None:
    """The checks, and what else changed, on stdout."""
    for k, v in checks.items():
        print(f"{'ok  ' if v else 'FAIL'} {k}")
    for p in others[:20]:
        print(f"changed: {p}")


def rehearse(top: Path, sources: Sources, verdict: str, *, play: bool) -> None:
    """The whole rehearsal: refusals, clones, the update in its sandbox, what it left; top/rehearsal.json, the exit."""
    sources = Sources(*(None if p is None else Path(os.path.realpath(p)) for p in sources))  # type: ignore[arg-type]
    check_top(top, sources)
    check_sources(sources)
    check_play(verdict, play=play)
    untouched = outer(sources)
    apps = macos_apps()
    make(top, sources)
    names, before = own_names(top), state(top)
    rules = top / "sandbox.sb"
    rules.write_text(profile(top, sources, play=play), encoding="utf-8")
    inner = [sys.executable, top / "checkout/tools/zn.py", "_rehearse", top, verdict, "play" if play else "stand-in"]
    say(f"{'the update for real' if play else f'the update, the check stood in for ({verdict})'} in {top}")
    done = subprocess.run(
        ["/usr/bin/sandbox-exec", "-f", *map(str, [rules, *inner])],
        check=False,
        env=environment(top),
        cwd=top / "checkout",
        stdin=subprocess.DEVNULL,
    )
    checks = judge(
        top, done.returncode, before, names, passes=None if play and verdict == "pass" else verdict == "pass"
    )
    now = outer(sources)
    others = sorted(p for p in {*untouched, *now} if untouched.get(p) != now.get(p))
    checks["no file of the installation, the sources or the preferences changed"] = not others
    checks |= told_macos(top, apps, macos_apps())
    checks["macOS has the copies no longer"] = forget(top)
    checks["the canary beside the folder was not written"] = not top.with_name(f".{top.name}.canary").exists()
    if play and verdict == "pass":
        checks["the update passed its played check"] = done.returncode == 0
    tell(checks, others)
    passed = all(checks.values())
    result = {"passed": passed, "verdict": verdict, "play": play, "exit": done.returncode, "checks": checks}
    (top / "rehearsal.json").write_text(json.dumps({**result, "names": names, "changed": others}, indent=1) + "\n")
    say(f"{'passed' if passed else 'FAILED'}; {top} is yours to delete", 0 if passed else 1)
