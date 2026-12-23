"""zn.py rehearse (tools/zonai/rehearsal.py), without a game: what it refuses, and its real sandbox over made-up files.

The sandbox is macOS's own: small programs run under the profile the rehearsal writes, against a made-up home, sources and
slot beside the rehearsal's folder. The update over whole clones is what zn.py rehearse itself does.
"""

from __future__ import annotations

import contextlib
import io
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import cli, common, isolation, rehearsal, update  # noqa: E402  (the package is found by the line above)
from zonai.check import basic  # noqa: E402

NORMAL_ID = "org.macnativegames.totk"
KILL = """import os, subprocess, sys
own = subprocess.Popen(["sleep", "30"], start_new_session=True)
own.kill()
print("own", own.wait())
try:
    os.kill(int(sys.argv[1]), 15)
    print("other killed")
except PermissionError:
    print("other refused")
"""


def write(path: Path, text: str = "x") -> Path:
    """A file, its folders made."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


class Base(unittest.TestCase):
    """A made-up home and installation, the sources, and a place for the rehearsal."""

    def setUp(self) -> None:
        """All of it in a short folder (the game's socket needs one)."""
        folder = tempfile.TemporaryDirectory(prefix="zt.", dir="/private/tmp")
        self.addCleanup(folder.cleanup)
        self.base = Path(folder.name)
        self.player = self.base / "player"
        self.data = self.player / "Library/Application Support/MacNativeGames/TOTK"
        write(self.data / "zonai/names.txt", "main+0x10 theirs 0x01020304\n")
        write(self.data / "profile/save", "the player's")
        (self.data / "game-slot").mkdir()
        self.app = self.base / "Applications/Game.app"
        self.sources = rehearsal.Sources(
            self.make_app(self.base / "copies/Test.app"),
            self.data / "zonai",
            self.base / "copies/save",
            self.player / "Developer/MacNativeGames",
            self.player / "Developer/TOTK_build",
        )
        write(self.make_app(self.app) / "Contents/x")
        write(self.sources.save / "slot_00/progress.sav")
        write(self.sources.upstream / "update_runtime.py")
        write(self.sources.work / "totk/venv/python")
        self.top = self.base / "r"
        for patch in (
            mock.patch.multiple(common, PLAYER=self.player, PLAYER_DATA=self.data, DATA=self.data, APP=self.app),
            mock.patch.object(rehearsal, "choose", lambda *_: "slot_00"),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def make_app(self, app: Path) -> Path:
        """An app that names the real loader, checkout and work folder."""
        write(app / "Contents/Info.plist")
        plist = {
            "CFBundleIdentifier": NORMAL_ID,
            "CFBundleExecutable": "Game",
            "MNGWorkFolder": "/real/work",
            "MNGSourceRepo": "/real/repo",
            "MNGContributionFolder": f"{self.player}/Documents/contribution",
            "Deep": [{"a": f"file://{self.player}/x"}],
            "LSEnvironment": {"DYLD_INSERT_LIBRARIES": "/real/lib", "OTHER": "1"},
        }
        (app / "Contents/Info.plist").write_bytes(plistlib.dumps(plist))
        (app / "Contents/MacOS").mkdir()
        shutil.copyfile("/usr/bin/true", app / "Contents/MacOS/Game")
        (app / "Contents/MacOS/Game").chmod(0o755)
        return app

    def refused(self, *said: str, top: Path | None = None, **sources: Path) -> None:
        """The rehearsal ends with status 1, saying so, before the folder is made."""
        out = io.StringIO()
        at, had = top or self.top, (top or self.top).exists()
        with contextlib.redirect_stdout(out), self.assertRaises(SystemExit) as end:
            rehearsal.rehearse(at, self.sources._replace(**sources), "pass", play=False)
        self.assertEqual(end.exception.code, 1)
        for part in said:
            self.assertIn(part, out.getvalue())
        self.assertEqual(at.exists(), had)


class Refusals(Base):
    """What ends it before anything is made."""

    def test_folder(self) -> None:
        """A folder that is, holds or lies in something real; one that is there, behind a link, or too long."""
        for top in (
            self.data / "r",
            self.app / "r",
            self.sources.work / "r",
            self.sources.upstream / "r",
            self.sources.save / "r",
            self.sources.app / "r",
            self.player / "Library/r",
        ):
            with self.subTest(top=top):
                self.refused("are not apart", top=top)
        (self.player / "Developer/TOTK-backups").mkdir()
        self.refused("the backups are not apart", top=self.player / "Developer/TOTK-backups/r")
        self.refused("is there already", top=self.base)
        self.refused("is not there", top=self.base / "none/r")
        (self.base / "link").symlink_to(self.data)
        self.refused("goes through a link", top=self.base / "link/r")
        self.refused("too long", top=self.base / ("r" * 60))
        self.refused("a character", top=self.base / 'r")(allow file-write*')

    def test_sources(self) -> None:
        """The installed app, the player's save, or a source that is not one."""
        self.refused("--app", "the real", app=self.app)
        write(self.data / "profile/slot_00/progress.sav")
        self.refused("--save", "the real", save=self.data / "profile")
        self.refused("--work", "no totk in it", work=self.base / "copies")
        self.refused("--romfs-mods", "no manifest.tsv", romfs_mods=self.base / "copies")
        self.refused("--upstream", "no update_runtime.py", upstream=self.base / "copies")

    def test_play(self) -> None:
        """A played check cannot be told to fail; beside a running game nothing begins."""
        out = io.StringIO()
        for verdict, running, said in (("fail", False, "ends as it ends"), ("pass", True, "a game is running")):
            with (
                mock.patch.object(rehearsal, "game_running", lambda r=running: r),
                contextlib.redirect_stdout(out),
                self.assertRaises(SystemExit),
            ):
                rehearsal.rehearse(self.top, self.sources, verdict, play=True)
            self.assertIn(said, out.getvalue())
            self.assertFalse(self.top.exists())

    def test_ends(self) -> None:
        """Only sign and interrupt end the install, with the real runtime and without."""
        self.assertEqual([len(rehearsal.ends(v)) for v in rehearsal.VERDICTS], [0, 0, 1, 1])

    def test_no_defaults(self) -> None:
        """The real work folder and checkout are never taken unasked."""
        for left_out in ("--top", "--app", "--zonai", "--save", "--upstream", "--work"):
            args = ["rehearse"]
            for name in ("--top", "--app", "--zonai", "--save", "--upstream", "--work"):
                args += [name, "/x"] if name != left_out else []
            with (
                self.subTest(left_out),
                contextlib.redirect_stderr(io.StringIO()) as said,
                self.assertRaises(SystemExit),
            ):
                cli.parser().parse_args(args)
            self.assertIn(left_out, said.getvalue())
        a = cli.parser().parse_args([*args, "--work", "/x"])
        self.assertFalse(a.play)  # no game unasked


class Clones(Base):
    """What is made."""

    def test_app(self) -> None:
        """The copy's own ID, loader, checkout and work folder; its signature whole; the source as it was."""
        before = (self.sources.app / "Contents/Info.plist").read_bytes()
        app = self.base / "own.app"
        rehearsal.clone(self.sources.app, app)
        rehearsal.own_app(app, self.top)
        d = common.info(app)
        self.assertEqual(d["CFBundleIdentifier"], rehearsal.APP_ID)
        self.assertNotIn(NORMAL_ID, (app / "Contents/Info.plist").read_text())
        for place in (d["MNGWorkFolder"], d["MNGSourceRepo"], d["LSEnvironment"]["DYLD_INSERT_LIBRARIES"]):
            self.assertTrue(place.startswith(f"{self.top}/"), place)
        self.assertEqual(d["LSEnvironment"]["OTHER"], "1")
        self.assertEqual(subprocess.run(["codesign", "--verify", "--strict", app], check=False).returncode, 0)
        self.assertEqual((self.sources.app / "Contents/Info.plist").read_bytes(), before)

    def test_home(self) -> None:
        """No path into the player's home is left in it, wherever it is."""
        app = self.base / "own.app"
        rehearsal.clone(self.sources.app, app)
        rehearsal.own_app(app, self.top)
        d = common.info(app)
        self.assertNotIn(str(self.player), repr(d))
        self.assertTrue(d["MNGContributionFolder"].startswith(f"{self.top}/"))
        self.assertTrue(d["Deep"][0]["a"].startswith(f"file://{self.top}/"))

    def test_alone(self) -> None:
        """A clone that shares a file, names the home, or knows the real checkout's worktrees ends it."""
        app = self.make_app(self.top / "Game.app")
        rehearsal.own_app(app, self.top)
        write(self.top / "upstream/.git/config", "[remote]\n")
        rehearsal.alone(self.top)

        def refused(said: str) -> None:
            out = io.StringIO()
            with contextlib.redirect_stdout(out), self.assertRaises(SystemExit):
                rehearsal.alone(self.top)
            self.assertIn(said, out.getvalue())

        shared = self.top / "shared"
        os.link(self.sources.work / "totk/venv/python", shared)
        refused("is another file too")
        shared.unlink()
        write(self.top / "upstream/.git/config", f"url = {self.player}/x")
        refused("names")
        write(self.top / "upstream/.git/config", "[remote]\n")
        write(self.top / "upstream/.git/worktrees/other/gitdir")
        refused("worktrees")

    def test_links(self) -> None:
        """A link into a source goes to its clone; one elsewhere in the home ends it; the tools' stay."""
        self.top.mkdir()
        (self.top / "work/totk").mkdir(parents=True)
        link = self.top / "venv"
        link.symlink_to(self.sources.work / "totk")
        tool = self.top / "tool"
        tool.symlink_to("/usr/bin/true")
        moved = {self.sources.work: self.top / "work"}
        rehearsal.settle_links(self.top, moved)
        self.assertEqual((link.readlink(), tool.readlink()), (self.top / "work/totk", Path("/usr/bin/true")))
        for aim in (self.data, self.player / "Developer/none", self.sources.upstream):
            (self.top / "bad").symlink_to(aim)
            with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(SystemExit):
                rehearsal.settle_links(self.top, moved)
            (self.top / "bad").unlink()

    def test_environment(self) -> None:
        """Nothing of the caller's but the tools' places; both homes the clone's."""
        with mock.patch.dict(os.environ, {"TOTK_AUDIO_OFF": "0", "DYLD_INSERT_LIBRARIES": "/x", "HOME": "/real"}):
            env = rehearsal.environment(self.top)
        self.assertEqual({env["HOME"], env["CFFIXED_USER_HOME"]}, {str(self.top / "home")})
        self.assertFalse([k for k in env if k.startswith(("TOTK_", "DYLD_", "DM_", "ZONAI", "GIT_"))])


class Sandbox(Base):
    """The profile, held by macOS itself."""

    def under(self, *args: object, play: bool = False) -> subprocess.CompletedProcess[str]:
        """A program under it."""
        self.top.mkdir(exist_ok=True)
        rules = write(self.top / "sandbox.sb", rehearsal.profile(self.top, self.sources, play=play))
        command = ["/usr/bin/sandbox-exec", "-f", *map(str, (rules, *args))]
        return subprocess.run(command, check=False, capture_output=True, text=True)

    def test_writes(self) -> None:
        """Only its own folder; the game slot with --play alone."""
        self.assertEqual(self.under("/usr/bin/touch", self.top / "mine").returncode, 0)
        slot = self.data / "game-slot/lock"
        for place in (
            self.data / "zonai/names.txt",
            self.data / "profile/new",
            self.app / "Contents/new",
            self.sources.app / "Contents/new",
            self.sources.work / "new",
            self.sources.upstream / "new",
            self.base / "beside",
            slot,
        ):
            with self.subTest(place=place):
                there = place.exists()
                self.assertNotEqual(self.under("/usr/bin/touch", place).returncode, 0)
                self.assertEqual(place.exists(), there)
        self.assertNotEqual(self.under("/bin/rm", "-f", self.data / "profile/save").returncode, 0)
        self.assertEqual((self.data / "profile/save").read_text(), "the player's")
        (self.top / "out").symlink_to(self.data)
        self.assertNotEqual(self.under("/usr/bin/touch", self.top / "out/through-a-link").returncode, 0)
        self.assertEqual(self.under("/usr/bin/touch", slot, play=True).returncode, 0)
        self.assertNotEqual(self.under("/usr/bin/touch", self.data / "zonai/new", play=True).returncode, 0)

    def test_sources_unread(self) -> None:
        """The real work folder and checkout cannot be read: a path left over fails, instead of being used."""
        self.assertNotEqual(self.under("/bin/cat", self.sources.work / "totk/venv/python").returncode, 0)
        self.assertNotEqual(self.under("/bin/ls", self.sources.upstream).returncode, 0)

    def test_macos(self) -> None:
        """No lsregister by any path, no open, no preferences."""
        for tool in (common.LSREGISTER, os.path.realpath(common.LSREGISTER), "/usr/bin/open"):
            said = self.under(tool, "-h")
            self.assertIn("Operation not permitted", said.stderr, tool)
        name = f"{rehearsal.APP_ID}.test{os.getpid()}"  # its own: one written would stay for the next run
        self.addCleanup(subprocess.run, ["defaults", "delete", name], check=False, capture_output=True)
        self.under("/usr/bin/defaults", "write", name, "a", "1")
        self.assertNotEqual(subprocess.run(["defaults", "read", name], check=False, capture_output=True).returncode, 0)

    def test_signals(self) -> None:
        """Its own game can be ended, nobody else's process."""
        other = subprocess.Popen(["sleep", "30"])
        self.addCleanup(other.wait)
        self.addCleanup(other.kill)
        said = self.under(sys.executable, "-c", KILL, other.pid).stdout
        self.assertEqual(said.split("\n")[:2], ["own -9", "other refused"])
        self.assertIsNone(other.poll())

    def test_canaries(self) -> None:
        """Without the sandbox, or with a place outside, it ends before the update."""
        self.top.mkdir()
        canary = self.base / f".{self.top.name}.canary"
        out = io.StringIO()
        with contextlib.redirect_stdout(out), self.assertRaises(SystemExit):
            rehearsal.held(self.top)
        self.assertIn("the sandbox does not hold", out.getvalue())
        canary.unlink()
        for name in ("DATA", "WORK", "UPSTREAM", "RUNS"):
            out = io.StringIO()
            names = ("DATA", "LIB_HOME", "MODS_HOME", "UPSTREAM", "WORK", "RUNS", "BACKUPS", "ROOT")
            inside = {n: self.top / n for n in names if n != name}
            with (
                self.subTest(name),
                mock.patch.multiple(common, **{**inside, name: self.player / "x"}),
                mock.patch.object(Path, "write_text", side_effect=PermissionError),
                mock.patch.object(rehearsal.subprocess, "run", side_effect=PermissionError),
                contextlib.redirect_stdout(out),
                self.assertRaises(SystemExit),
            ):
                rehearsal.held(self.top)
            self.assertIn(f"{name} is", out.getvalue())


class LaunchServices(unittest.TestCase):
    """What macOS may know after it, on a dump's blocks."""

    BLOCK = """bundle id:                  {} (0x2790)
path:                       {} (0x3b5c)
identifier:                 {}
reg date:                   2026-12-19 03:01 (POSIX {}, 4days ago)
"""

    def apps(self, *blocks: tuple[str, str, str]) -> dict[str, tuple[str, str]]:
        """A dump with these apps (path, ID, time), read."""
        line = "\n" + "-" * 80 + "\n"
        return rehearsal.known("Checking data\n" + line + line.join(self.BLOCK.format("A B", *b) for b in blocks))

    def test_told(self) -> None:
        """The copy by its own ID; not by the normal one, and no other app new, gone or taken in again."""
        top, normal = Path("/private/tmp/zr"), ("/Applications/Tears of the Kingdom.app", NORMAL_ID, "17")
        before = self.apps(normal)
        self.assertEqual(before, {normal[0]: (NORMAL_ID, "17")})
        mine, wrong = (
            ("/private/tmp/zr/Game.app", rehearsal.APP_ID, "20"),
            ("/private/tmp/zr/Game.app", NORMAL_ID, "20"),
        )
        for after, others, own in (
            ([normal], True, True),
            ([normal, mine], True, True),
            ([normal, wrong], True, False),
            ([(*normal[:2], "20"), mine], False, True),
            ([mine], False, True),
            ([normal, ("/private/tmp/zr2/Game.app", rehearsal.APP_ID, "20")], False, True),
        ):
            with self.subTest(after=after):
                self.assertEqual(list(rehearsal.told_macos(top, before, self.apps(*after)).values()), [others, own])

    def test_real(self) -> None:
        """This Mac's own list can be read."""
        self.assertIn("com.apple.finder", {app[0] for app in rehearsal.macos_apps().values()})


class Guards(Base):
    """With HOME elsewhere the checks' guards still know the real installation and the one slot."""

    def test_both(self) -> None:
        """The clone's data folder and the player's are both refused; the slot stays the Mac's."""
        clone = self.top / "home/data"
        clone.mkdir(parents=True)
        with mock.patch.object(common, "DATA", clone):
            self.assertEqual(isolation.touches(self.data / "profile"), self.data)
            self.assertEqual(isolation.touches(clone / "x"), clone)
            self.assertEqual(isolation.folders(self.top)["TOTK_GAME_SLOT_DIR"], str(self.data / "game-slot"))
            self.assertIn(str(self.data / "profile/save"), isolation.footprint())
            log = f"[totk] host save storage (DM_SAVE): {self.top}/save\n[totk] fs mount save: -> {self.top}/save\n"
            self.assertEqual(isolation.strays(log + f"slot {self.data}/game-slot\n", self.top), [])
            self.assertTrue(isolation.strays(log + f"read {self.data}/zonai/x\n", self.top))


class Optional(Base):
    """The update's played check on an installation with optional libraries."""

    LINE = "[zonai] mods: {} of {} in, {} switched on, {} libraries (started)\n"

    def whole(self, n: int, of: int, said: str, extra: tuple[str, ...] = ("entity_source",), sdk: bytes = b"x") -> bool:
        """The check that every mod is in, on such a start."""
        out = self.base / "session"
        shutil.rmtree(out, ignore_errors=True)
        names = [*sorted(common.LIBRARIES), *extra]
        for name in names:
            write(out / f"mods/{name}.dylib")
        (out / "mods/sdk.dylib").write_bytes(sdk)
        write(out / "migrated", "1")
        text = "".join(f"[zonai] {m} in\n" for m in common.MODS) + said + self.LINE.format(n, of, n, len(names))
        checks = basic.basic_checks(text, out, loaded=True)
        return next(v for k, v in checks.items() if k.startswith("every mod in"))

    def test_counts(self) -> None:
        """Each optional library's mods are counted, all in; one that is out or silent fails, as an unnamed one."""
        n, of = len(common.MODS) - 1, len(common.MODS)  # ps_prompts needs its RomFS mod
        there = "[zonai] entity_source: generation 1 in, {} of {} mods (start version)\n"
        self.assertTrue(self.whole(n, of, "", extra=()))
        self.assertTrue(self.whole(n + 1, of + 1, there.format(1, 1)))
        self.assertTrue(self.whole(n + 2, of + 2, there.format(2, 2)))
        for case in (
            (n, of + 1, there.format(0, 1)),
            (n + 1, of + 2, there.format(1, 2)),
            (n, of, ""),
            (n + 1, of + 1, ""),
        ):
            with self.subTest(case=case):
                self.assertFalse(self.whole(*case))
        self.assertFalse(self.whole(n - 1, of, "", extra=()))
        self.assertFalse(self.whole(n + 1, of + 1, there.format(1, 1), extra=()))

    def test_campfire(self) -> None:
        """An SDK with the campfire in it has a mod more; one that is not in, or not counted, fails; without it as ever."""
        n, of = len(common.MODS) - 1, len(common.MODS)
        there = "[zonai] entity_source: generation 1 in, 1 of 1 mods (start version)\n"
        self.assertIn(common.CAMPFIRE.decode(), (REPO / "optional/campfire/menu.c").read_text())
        for sdk, said, one, ok in (
            (common.CAMPFIRE, "[zonai] campfire in\n", 1, True),
            (common.CAMPFIRE, "[zonai] campfire in\n", 0, False),
            (common.CAMPFIRE, "", 1, False),
            (b"plain", "[zonai] campfire in\n", 1, False),
            (b"plain", "", 0, True),
        ):
            with self.subTest(sdk=sdk, said=said, one=one):
                self.assertEqual(self.whole(n + 1 + one, of + 1 + one, there + said, sdk=sdk), ok)

    def test_names(self) -> None:
        """The check's copy has the installation's names.txt, for the optional libraries' own."""
        seen: list[str] = []

        def check(copies: isolation.Copies, _out: Path) -> dict[str, object]:
            seen.append((copies.build / "names.txt").read_text())
            return {"passed": True, "checks": {}}

        write(self.data / "zonai/mods/sdk.dylib")
        lib = write(self.data / "zonai/libzonai.dylib")
        runs = self.base / "runs"
        runs.mkdir()
        parts = {"DATA": self.data, "LIB_HOME": lib, "MODS_HOME": lib.parent / "mods", "check": check}
        with mock.patch.multiple(update, **parts):
            self.assertEqual(update.check_failed(self.sources.app, self.sources.save, runs), "")
        self.assertEqual(seen, ["main+0x10 theirs 0x01020304\n"])


if __name__ == "__main__":
    unittest.main()
