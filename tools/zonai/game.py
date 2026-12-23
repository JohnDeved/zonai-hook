"""A game on a copy of the save: its folder, environment, input and socket; research sessions."""

from __future__ import annotations

import os
import re
import shutil
import socket
import subprocess
import time
from typing import IO, TYPE_CHECKING

from zonai.common import ROOT, run, say
from zonai.install import OLD_HOME, migrate, write_enums, write_gamedata, write_icons, write_names, write_nodes
from zonai.isolation import Copies, copy_in, folders, fresh, inherited, inputs, sealed, strays
from zonai.light import FRAMES_LIMIT_S, LIGHT, hold, measure, rate_unproven, refuse, started_unproven
from zonai.world import ROMFS, made_from, write_world

if TYPE_CHECKING:
    from pathlib import Path


# an installation's own data for its optional libraries, beside a build made of it (update's check): their places'
# names, what entity_source was found to be true of this game
OPTIONAL = ("names.txt", "entity_source.txt")


# ---- check: a scripted session (a copy of a test save, the app's shader cache, the libraries injected) ----
def read_out(app: Path, zonai: Path) -> None:
    """The icons and map data of the app into the session, kept in build/check-data between sessions."""
    romfs = app / ROMFS
    have = ROOT / "build/check-data" / made_from(romfs)[:16]
    have.mkdir(parents=True, exist_ok=True)
    write_icons(have / "icons", romfs)
    write_world(app, have)
    write_world(app, zonai, have)
    if (have / "icons").is_dir():
        copy_in(have / "icons", zonai / "icons")


def prepare(copies: Copies, out: Path, *, prompts: str | None = None, controls: str | None = None) -> None:
    """The session's folder, all its own: settings, the save, the mods, the start versions, the loader, the cache.

    Every input is a disposable copy, or the run ends here with nothing made (zonai.isolation).
    """
    inputs(copies, out)
    app, save, build, romfs_mods = copies
    fresh(out)
    (out / "settings/homebrew/store").mkdir(parents=True)  # totk-homebrew's layout: migrate() moves it
    (out / "settings/homebrew-mods.txt").write_text("none\n")
    (out / "settings" / MIGRATED_SLOT).write_text(MIGRATED_LINE)
    (out / "settings/homebrew/homebrew-values.txt").write_text(MIGRATED_VALUE)
    migrate(out / "settings")
    (out / "migrated").write_text(str(int(migrated(out / "settings"))))  # before the session changes the settings
    if prompts:
        (out / "settings/prompt-icons.txt").write_text(prompts + "\n")
    if controls:
        (out / "settings/controls.txt").write_text(controls.replace("\\n", "\n") + "\n")
    copy_in(save, out / "save")
    copy_in(romfs_mods, out / "romfs-mods")
    shutil.copytree(build / "mods", out / "mods")  # the start versions (keep writes here)
    for name in OPTIONAL:
        if (build / name).is_file():
            shutil.copy2(build / name, out / "settings/zonai" / name)
    write_names(app, out / "settings/zonai/names.txt")
    write_nodes(app, out / "settings/zonai/nodes.txt")
    write_enums(app, out / "settings/zonai/enums.txt")
    write_gamedata(out / "settings/zonai/gamedata.txt")  # game.data's schema
    read_out(app, out / "settings/zonai")
    # its own copy of the loader: a build meanwhile never touches the running one
    shutil.copy2(build / "libzonai.dylib", out / "libzonai.dylib")
    root = app / "Contents/Resources/totk"
    chain = next(p for p in (root / "build/shader-cache").iterdir() if p.name.startswith("rt-"))
    run("cp", "-Rc", chain, out / "cache", check=True)
    for name in ("input.txt", "commands.txt"):
        (out / name).write_text("")


def session_env(out: Path, *, light: bool = True) -> dict[str, str]:
    """The scripted session's environment: its own folders, a fixed resolution (light: small), scripted input only.

    light: refused (exit 1) when the caller's own environment would undo it (zonai.light).
    """
    if light:
        refuse(os.environ)
    env: dict[str, object] = {
        **inherited(os.environ),
        **folders(out),
        "TOTK_SHARED_FONTS": "extracted/firmware/shared-fonts",
        "TOTK_INPUT_FILE": out / "input.txt",
        "TOTK_SHADER_CONTRIB": out / "contrib.txt",
        "TOTK_SLOT_OWNER": "zonai",
        "TOTK_SLOT_PURPOSE": "zonai check",
        "TOTK_AUTOLOAD": 1,
        "TOTK_GPU_ALLOW_SUBMIT": 1,
        "TOTK_GPU_WIDEN": 1,
        "TOTK_GPU_BLOCKRT": 1,
        "TOTK_GPU_MIDCLEAR": 1,
        "TOTK_RENDER_RES": "1920x1080",
        "TOTK_OUTPUT_RES": "1920x1080",
        "TOTK_IGNORE_USER_INPUT": 1,
        "ZONAI_INPUT": out / "commands.txt",
        "ZONAI_LOG": out / "zonai.log",
        "DYLD_INSERT_LIBRARIES": out / "libzonai.dylib",
        "ZONAI_MODS": out / "mods",
    }
    env.pop("TOTK_SURVEY", None)
    if light:
        env |= LIGHT
    return {k: str(v) for k, v in env.items()}


def send(path: Path, line: str, wait: float = 0.0) -> None:
    """A line for the game's input file or the loader's command file, then a wait."""
    with path.open("a", encoding="utf-8") as f:
        f.write(line + "\n")
    time.sleep(wait)


# upstream holds the title back until every startup shader is ready, and says how far it is ("warm-up: done n / all",
# in Chinese). An app at a new place starts without Metal's cache, which goes by the place, as the copy an update checks
# does: longer than any fixed wait
WARMED = re.compile(r"\u9884\u70ed\u8fdb\u5ea6\uff1a\u5df2\u5904\u7406 (\d+) / (\d+)")
LOAD_LIMIT_S, WARM_LIMIT_S = 900, 5400  # without any progress; with it, at most


def wait_for_load(
    proc: subprocess.Popen[bytes], log: Path, limit: float = LOAD_LIMIT_S, most: float = WARM_LIMIT_S
) -> bool:
    """The save loading: within limit seconds, counted again whenever the startup shaders go on; most at the longest."""
    start = seen = time.time()
    warmed = -1
    while True:
        text = log.read_text(encoding="utf-8", errors="replace")
        if "[autoload] load started" in text:
            return True
        now = time.time()
        done = max((int(m[1]) for m in WARMED.finditer(text)), default=-1)
        if done > warmed:
            if warmed < 0 and done >= 0:
                say("the game prepares its shaders first (an app's first start at this place: up to half an hour)")
            warmed, seen = done, now
        if proc.poll() is not None or now - seen > limit or now - start > most:
            return False
        time.sleep(min(1, limit))


def close(proc: subprocess.Popen[bytes], out: Path) -> None:
    """The game asked to close; killed after 30 s."""
    if proc.poll() is None:
        send(out / "input.txt", "close")
        try:
            proc.wait(30)
        except subprocess.TimeoutExpired:
            proc.kill()


MIGRATED_SLOT, MIGRATED_LINE = "homebrew/store/slot_99.txt", "check\tmigrated\t1\n"
MIGRATED_VALUE = "check.migrated = 1\n"  # a live value of the old folder's


def migrated(settings: Path) -> bool:
    """The session's folder, made in totk-homebrew's layout, moved to Zonai Hook's (backed up)."""
    slot = settings / MIGRATED_SLOT.replace(OLD_HOME, "zonai")
    return (
        not (settings / OLD_HOME).exists()
        and (settings / "zonai-mods.txt").read_text() == "none\n"
        and slot.is_file()
        and slot.read_text() == MIGRATED_LINE
        and (settings / "zonai/zonai-values.txt").read_text() == MIGRATED_VALUE
        and any((settings / "backups").glob("homebrew-*.tar.gz"))
    )


def start_game(
    app: Path,
    out: Path,
    game_log: IO[str],
    extra: dict[str, str] | None = None,
    *,
    light: bool = True,
) -> subprocess.Popen[bytes]:
    """The app's game on the session's folder, its output into game_log.

    extra: more environment. light: LIGHT and the frame lock, which neither the caller's environment nor extra may undo.
    """
    if light:
        refuse(extra or {})
        hold(out / "settings")
    root = app / "Contents/Resources/totk"
    version = next(p.name for p in sorted((root / "rewritten").iterdir()) if p.is_dir())
    env = {**session_env(out, light=light), **(extra or {})}
    sealed(env, out)
    return subprocess.Popen(
        [root / "build/totk-native", f"rewritten/{version}", "boot"],
        cwd=root,
        env=env,
        stdout=game_log,
        stderr=subprocess.STDOUT,
        start_new_session=True,
    )


# a research game's limits: upstream closes a scripted game after its expected time (+60 s) or when idle (no line in its
# input file; the socket's commands do not count)
# a check's: its shaders may take WARM_LIMIT_S before its first input, its phases the rest; the check closes it itself
CHECK_LIMITS = {"TOTK_SLOT_EXPECT_S": str(WARM_LIMIT_S + 1800), "TOTK_AGENT_IDLE_S": str(WARM_LIMIT_S)}
RESEARCH_LIMITS = {"TOTK_SLOT_EXPECT_S": "10800", "TOTK_AGENT_IDLE_S": "1800"}


def session(copies: Copies, out: Path, *, mods: str | None = None, full: bool = False) -> None:
    """A game for research that stays up until it closes: tools/zn on its socket, buttons with tools/zn pad.

    mods: only these libraries (comma-separated, e.g. "bow_fuse"; "" none), so their hooks leave trace stubs free.
    full: as the player runs it; else light. A game whose log does not show it isolated (and light) is closed again.
    """
    if not full:
        refuse(os.environ)  # before the folder is made anew
    out = out.resolve()
    prepare(copies, out)
    limits = dict(RESEARCH_LIMITS)
    if mods is not None:
        keep = {m for m in mods.split(",") if m}
        for lib in (out / "mods").glob("*.dylib"):
            if lib.stem not in keep:
                lib.unlink()
        limits["ZONAI_STUBS"] = "4096"  # the small space's stubs for traces (about 50 sites)
    log, sock = out / "game.log", out / "settings/zonai/dev.sock"
    with log.open("w") as game_log:
        proc = start_game(copies.app, out, game_log, limits, light=not full)
        try:
            if not wait_for_load(proc, log):
                say("the save did not load", 1)
            text = log.read_text(encoding="utf-8", errors="replace")
            wrong = strays(text, out) + ([] if full else started_unproven(text))
            if not full and not wrong:
                wrong = rate_unproven("", measure(lambda line: ask_socket(sock, line, FRAMES_LIMIT_S + 5)))
            if wrong:
                say(f"not the game asked for: {'; '.join(wrong)}", 1)
            say(f"up: export ZONAI_SOCK={sock}; tools/zn pad zr+up 2 (buttons)")
            layout = re.search(r"guest layout: (.*)", text)
            say(
                f"the game's memory: {layout.group(1) if layout else 'not logged'} (tools/zn find ... in <from> <size>)"
            )
            say(f'quit: printf "close\\n" >> {out / "input.txt"}')
            proc.wait()
        finally:  # a failed or interrupted session leaves no game behind
            close(proc, out)


def ask_socket(path: Path, line: str, wait: float = 30) -> str:
    """One request to the developer socket: its whole answer."""
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(wait)
    try:
        s.connect(str(path))
        s.sendall((line + "\n").encode())
        data = b""
        while chunk := s.recv(65536):
            data += chunk
        return data.decode(errors="replace")
    except OSError as e:
        return f"error: {e}"
    finally:
        s.close()
