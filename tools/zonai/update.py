"""zn.py update: upstream's latest into the app, backed up, installed and checked; a failure puts it back."""

from __future__ import annotations

import datetime
import shutil
import sys
from typing import TYPE_CHECKING

from zonai.bench import bench
from zonai.check.run import check
from zonai.common import DATA, LIB_HOME, LSREGISTER, MODS_HOME, RUNS, UPSTREAM, WORK, game_running, info, run, say
from zonai.install import install, place
from zonai.world import FILES, STAMP

if TYPE_CHECKING:
    from pathlib import Path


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


def restore_written(dest: Path) -> None:
    """The data install writes (WRITTEN) as the backup has it; what was not there before the update out again."""
    for name in WRITTEN:
        old, new = dest / "TOTK-data/zonai" / name, DATA / "zonai" / name
        if old.is_file():
            place(old, new)
        else:
            new.unlink(missing_ok=True)


def restore(app: Path, dest: Path, runs: Path, before: str, text: str, code: int = 1) -> None:
    """The backup back in place (the updated app kept in the run's folder), upstream's checkout as it was."""
    if app.exists():
        run("mv", app, runs / f"updated {app.name}", check=True)
    run("cp", "-Rc", dest / app.name, app, check=True)
    if (dest / LIB_HOME.name).exists():
        shutil.copy2(dest / LIB_HOME.name, LIB_HOME)
    else:
        LIB_HOME.unlink(missing_ok=True)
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


def update(app: Path, backups: Path, *, bench_too: bool, force: bool, no_install: bool) -> None:
    """Upstream's latest into the app: backup, update, install, check (and bench); a failure puts the backup back."""
    name = datetime.datetime.now().astimezone().strftime("%Y%m%d-%H%M%S")
    runs, dest = RUNS / f"update-{name}", backups / f"update-{name}"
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
    if not update_runtime(app, runs):
        restore(app, dest, runs, before, f"the app's update failed ({runs / 'update-app.log'})")
    install(app)
    r = check(app, runs / "check", LIB_HOME.parent)
    if not r["passed"]:
        restore(app, dest, runs, before, "the check failed: " + ", ".join(k for k, v in r["checks"].items() if not v))
    a_env: list[str] = []
    if had_lib and (dest / LIB_HOME.name).exists():
        a_env = [f"DYLD_INSERT_LIBRARIES={dest / LIB_HOME.name}", f"ZONAI_MODS={dest / 'mods'}"]
    b_env = [f"DYLD_INSERT_LIBRARIES={LIB_HOME}", f"ZONAI_MODS={MODS_HOME}"]
    if bench_too and not bench(dest / app.name, app, runs / "bench", a_env, b_env):
        restore(app, dest, runs, before, "the benchmark did not pass")
    if no_install:
        restore(app, dest, runs, before, f"upstream {head} passed; --no-install", 0)
    say(f"done: upstream {head} with the library; the backup is {dest}")
