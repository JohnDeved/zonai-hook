"""zn.py update: upstream's latest into the app, backed up, installed and checked; a failure puts it back."""

from __future__ import annotations

import datetime
import os
import shutil
import subprocess
import sys
from pathlib import Path

from zonai import campfire
from zonai.bench import bench
from zonai.check.fixture import choose
from zonai.check.run import QUICK, check
from zonai.common import (
    DATA,
    LIB_HOME,
    LSREGISTER,
    MODS_HOME,
    RUNS,
    UPSTREAM,
    WORK,
    Result,
    game_running,
    info,
    run,
    say,
)
from zonai.game import OPTIONAL
from zonai.install import OLD_HOME, OLD_SETTINGS, install, place
from zonai.isolation import Copies, test_save
from zonai.light import refuse
from zonai.world import FILES, STAMP

# what install writes in <data>/zonai from the app and the repository, beside the libraries: of the app's own version
WRITTEN = (
    "names.txt",
    "nodes.txt",
    "gamedata.txt",
    "durability.txt",
    "sheaths.txt",
    "enums.txt",
    *FILES,
    STAMP,
    "scripts/game.d.ts",
    "scripts/tsconfig.json",
    "icons",
    "bow_fuse/icons",  # where they were before
)


# ---- update ----
def git(*args: str) -> str:
    """A git command in upstream's checkout: its output."""
    return run("git", "-C", UPSTREAM, *args, quiet=True, check=True).stdout.strip()


def backup(app: Path, dest: Path, backups: Path) -> None:
    """The app, the data, the loader and the libraries; only the last three backups kept."""
    dest.mkdir(parents=True)
    run("cp", "-Rc", app, dest / app.name, check=True)
    run("cp", "-Rc", DATA, dest / "TOTK-data", check=True)
    if LIB_HOME.exists():
        shutil.copy2(LIB_HOME, dest / LIB_HOME.name)
    if MODS_HOME.exists():
        shutil.copytree(MODS_HOME, dest / "mods")
    for old in sorted(p for p in backups.iterdir() if p.name.startswith(("update-", "sync-")))[:-3]:
        shutil.rmtree(old, ignore_errors=True)


def files_in(root: Path) -> set[Path]:
    """A folder's files, relative to it; a file's own: Path() (none for nothing there)."""
    return {Path()} if root.is_file() else {p.relative_to(root) for p in root.rglob("*") if p.is_file()}


def put_back(old: Path, new: Path) -> None:
    """A file or a folder's files as the backup has them, the others out again; what is the same is not touched."""
    kept = files_in(old)
    for name in files_in(new) - kept:
        (new / name).unlink()
    for name in kept:
        a, b = old / name, new / name
        if not b.is_file() or a.read_bytes() != b.read_bytes():
            place(a, b)
    new.with_suffix(".new").unlink(missing_ok=True)  # a copy cut short (install's place)
    for folder in [*sorted((p for p in new.rglob("*") if p.is_dir()), reverse=True), new]:  # what is left empty
        if folder.is_dir() and not any(folder.iterdir()) and not (old / folder.relative_to(new)).is_dir():
            folder.rmdir()


def restore_written(dest: Path) -> None:
    """The data install writes (WRITTEN) as the backup has it; a totk-homebrew folder it moved (migrate) back too."""
    was = dest / "TOTK-data"
    for name in WRITTEN:
        put_back(was / "zonai" / name, DATA / "zonai" / name)
    for name in campfire.written(was, DATA):
        put_back(was / name, DATA / name)
    if (was / OLD_HOME).is_dir():
        for name in (OLD_HOME, "zonai", *OLD_SETTINGS, *(s.replace(OLD_HOME, "zonai") for s in OLD_SETTINGS)):
            put_back(was / name, DATA / name)


def restore(app: Path, dest: Path, runs: Path, before: str, text: str, code: int = 1) -> None:
    """The backup back in place (the updated app kept in the run's folder), upstream's checkout as it was."""
    if app.exists():
        run("mv", app, runs / f"updated {app.name}", check=True)
    run("cp", "-Rc", dest / app.name, app, check=True)
    if (dest / LIB_HOME.name).exists():
        place(dest / LIB_HOME.name, LIB_HOME)
    else:
        LIB_HOME.unlink(missing_ok=True)
        LIB_HOME.with_suffix(".new").unlink(missing_ok=True)
    shutil.rmtree(MODS_HOME, ignore_errors=True)
    if (dest / "mods").exists():
        shutil.copytree(dest / "mods", MODS_HOME)
    restore_written(dest)
    run(LSREGISTER, "-f", app)
    git("checkout", "-q", "--detach", before)
    say(f"{text}; the backup is back in place ({dest})", code)


def update_runtime(app: Path, runs: Path) -> bool:
    """Upstream's update_runtime.py on the app (its output in the run's update-app.log)."""
    venv = UPSTREAM / "games/totk/.venv"
    # a link left dangling by a deleted work folder stays: update_runtime makes its target again
    if not venv.exists() and not venv.is_symlink():
        venv.symlink_to(WORK / "totk/.venv")
    python = info(app).get("MNGBuildPython") or sys.executable
    with (runs / "update-app.log").open("w") as f:
        return run(python, UPSTREAM / "update_runtime.py", app, "--work", WORK, cwd=UPSTREAM, log=f).returncode == 0


def check_copy(app: Path, save: Path, runs: Path) -> Result:
    """The check on the updated app and the libraries as installed: on copies of them, never on the installation."""
    copy, build = runs / "app" / app.name, runs / "build"
    for folder in (copy.parent, build):
        folder.mkdir()
    run("cp", "-Rc", app, copy, check=True)
    run("cp", "-Rc", MODS_HOME, build / "mods", check=True)
    shutil.copy2(LIB_HOME, build / LIB_HOME.name)
    for name in OPTIONAL:
        if (DATA / "zonai" / name).is_file():
            shutil.copy2(DATA / "zonai" / name, build / name)
    mods = runs / "romfs-mods"
    if (DATA / "mods/v143").is_dir():
        run("cp", "-Rcp", DATA / "mods/v143", mods, check=True)
    r = check(Copies(copy, save, build, mods if mods.is_dir() else None), runs / "check")
    if r["passed"]:
        shutil.rmtree(copy.parent)
    return r


def check_failed(app: Path, save: Path, runs: Path) -> str:
    """The check's outcome on the updated app: "", or what failed (a check that is refused or cannot copy fails)."""
    try:
        r = check_copy(app, save, runs)
    except (SystemExit, OSError, subprocess.CalledProcessError) as e:
        return f"the check could not run ({e})"
    if r["passed"]:
        return ""
    why = [k for k, v in r["checks"].items() if not v] + r.get("not_isolated", []) + r.get("not_light", [])
    return f"the check failed: {', '.join(why)}"


def attempt(app: Path, save: Path, runs: Path, dest: Path, *, had_lib: bool, bench_too: bool) -> str:
    """The new runtime, the install, the check (and the benchmark) on the backed-up app: "", or what failed."""
    if not update_runtime(app, runs):
        return f"the app's update failed ({runs / 'update-app.log'})"
    install(app)
    if failed := check_failed(app, save, runs):
        return failed
    a_env: list[str] = []
    if had_lib and (dest / LIB_HOME.name).exists():
        a_env = [f"DYLD_INSERT_LIBRARIES={dest / LIB_HOME.name}", f"ZONAI_MODS={dest / 'mods'}"]
    b_env = [f"DYLD_INSERT_LIBRARIES={LIB_HOME}", f"ZONAI_MODS={MODS_HOME}"]
    if bench_too and not bench(dest / app.name, app, runs / "bench", a_env, b_env):
        return "the benchmark did not pass"
    return ""


def update(app: Path, backups: Path, save: Path, *, bench_too: bool, force: bool, no_install: bool) -> None:
    """Upstream's latest into the app: backup, update, install, check (and bench); a failure puts the backup back."""
    name = datetime.datetime.now().astimezone().strftime("%Y%m%d-%H%M%S")
    runs, dest = RUNS / f"update-{name}", backups / f"update-{name}"
    refuse(os.environ)  # its check is light: known before anything of the app changes
    test_save(save)
    choose(save, QUICK)  # and one its check can be judged on
    runs.mkdir(parents=True)
    if game_running():
        say("a game is running: close it first", 1)
    if git("status", "--porcelain", "--untracked-files=no"):
        say(f"{UPSTREAM} has changes of its own", 1)
    before = git("rev-parse", "HEAD")
    git("fetch", "-q", "origin")
    new = int(git("rev-list", "--count", "HEAD..origin/main"))
    if not new and not force:
        say("up to date with upstream (--force updates and checks anyway)", 0)
    git("checkout", "-q", "--detach", "origin/main")
    head = git("rev-parse", "--short=7", "HEAD")
    say(f"{new} upstream commits: {head}")
    had_lib = "DYLD_INSERT_LIBRARIES" in (info(app).get("LSEnvironment") or {})
    backup(app, dest, backups)
    try:
        why = attempt(app, save, runs, dest, had_lib=had_lib, bench_too=bench_too)
    except SystemExit:  # the install's own end: the build, the signature (it said which)
        why = "the update stopped (above)"
    except KeyboardInterrupt:
        why = "interrupted"
    except Exception as e:  # noqa: BLE001  (whatever it is, the app is half updated)
        why = f"the update stopped ({type(e).__name__}: {e})"
    if why:
        restore(app, dest, runs, before, why)
    if no_install:
        restore(app, dest, runs, before, f"upstream {head} passed; --no-install", 0)
    say(f"done: upstream {head} with the library; the backup is {dest}")
