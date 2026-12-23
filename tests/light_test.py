"""The light game (tools/zonai/light.py): what check, session and update ask for, refuse and prove, without a game.

The logs here are lines of real 1.4.3 sessions, as they were written: a light one of before the frame lock (60 fps on a
120 Hz display), one of the light game as it is now (the lock, the silence), one at 720p, an uncapped one of bench. A game's process, folder and socket are stood in for.
"""

from __future__ import annotations

import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from typing import TYPE_CHECKING, Any
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import cli, common, game, isolation, light, update  # noqa: E402  (the package is found by the line above)
from zonai.check import run as check_run  # noqa: E402

if TYPE_CHECKING:
    from collections.abc import Callable, Iterator

COPIES = isolation.Copies(Path("A"), Path("S"), Path("B"))
LOCK_LINE = "[totk-gfx] [nvn] 锁帧：30 帧"
OUTPUT = (
    "[totk] 1.4.3 output: 640x360 swapchain; starts at 640x360, the settings panel picks the resolution up to the"
    " swapchain; display-config veneer +0x44f3bd0"
)
SCENE = (
    "[totk] 1.4.3 render resolution patch: scene render size 640x360 (4 instructions at main+0x585e48, value on the"
    " data page)"
)
CONTROLLER = "[totk] 1.4.3 shipping frame controller (TOTK_FPS60=0)"
PACING = "[totk-gfx] [nvn] 出图节拍 120 Hz，间隔模式 game（原版语义）（游戏设的出图间隔 1；跟随显示器）"
SHOWN = "[dm] [nvn-mtl] [overlay] resolution shown: output 640x360, internal {} (0 = not known); drawable viewport 3024x1700"
SILENT = "[totk-audio] TOTK_AUDIO_OFF: mixing without a CoreAudio device (2 channels)"
DEVICE = "[totk-audio] CoreAudio output 48000 Hz stereo (2 channels)"
KEPT_ALIVE = "[dm] [nvn-mtl] [keepalive] 自旋核被游戏提交打断 1 次（共 1 次，这次跑了 0.143 ms）"
LOADED = "[autoload] load started (save:/slot_01/progress.sav opened): done"
SHOWN_60 = (  # update-20261218-212359's check
    "[dm] [nvn-mtl] 上屏节奏（近 600 张，至帧 1223，显示器 120 Hz）：间隔 p50 16.67 / p95 16.67 / 最大 175.00 ms；"
    "多停一次刷新以上 599 次（99.8%）；其中补帧 0 张；系统丢弃 0 张"
)
SHOWN_30 = SHOWN_60.replace("p50 16.67 / p95 16.67", "p50 33.33 / p95 33.33")
PACING_UNCAPPED = "[totk-gfx] [nvn] 出图节拍 240 Hz，间隔模式 game（原版语义）（游戏设的出图间隔 1；不限帧率）"
UNCAPPED = [  # bench: 1080p, uncapped, heard, the GPU kept alive
    KEPT_ALIVE,
    DEVICE,
    OUTPUT.replace("640x360", "1920x1080"),
    SCENE.replace("640x360", "1920x1080"),
    "[totk] 1.4.3 60 FPS: seven verified controller instructions; original game frame-time calculation",
    PACING_UNCAPPED,
    SHOWN.format("1920x1080").replace("output 640x360", "output 1920x1080"),
    LOADED,
    SHOWN_60.replace("p50 16.67", "p50 8.33"),
]
STARTED = [LOCK_LINE, OUTPUT, SCENE, CONTROLLER, SILENT, PACING, SHOWN.format("0x0"), LOADED]
GOOD = [*STARTED, SHOWN.format("640x360"), SHOWN.format("72x72"), SHOWN_30]


def log(lines: list[str]) -> str:
    """A game's log."""
    return "\n".join(lines) + "\n"


def without(line: str) -> str:
    """The good log without a line."""
    assert line in GOOD
    return log([other for other in GOOD if other != line])


def swapped(line: str, new: str) -> str:
    """The good log with a line another."""
    assert line in GOOD
    return log([new if other == line else other for other in GOOD])


def failed(text: str, fps: float | None = 30.0) -> tuple[list[str], str]:
    """The checks that fail on a log (their first words after "light: "), and the reasons."""
    checks, why = light.light_checks(text, fps)
    return [k.split()[1] for k, ok in checks.items() if not ok], "; ".join(why)


@contextlib.contextmanager
def ends(test: unittest.TestCase) -> Iterator[io.StringIO]:
    """A block that ends the program with status 1, and what it said."""
    said = io.StringIO()
    with contextlib.redirect_stdout(said), test.assertRaises(SystemExit) as end:
        yield said
    test.assertEqual(end.exception.code, 1)


class Policy(unittest.TestCase):
    """What a light game is started with, and what stops it."""

    def setUp(self) -> None:
        """A session's folder and a caller's environment of a shell's own."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name)
        self.out = self.top / "out"
        (self.out / "settings").mkdir(parents=True)
        for part in ("rewritten/v143", "build"):
            (self.top / "Game.app/Contents/Resources/totk" / part).mkdir(parents=True)
        self.app = self.top / "Game.app"
        clean = mock.patch.dict(os.environ, {"HOME": "/Users/x", "PATH": "/usr/bin"}, clear=True)
        clean.start()
        self.addCleanup(clean.stop)

    def start(self, extra: dict[str, str] | None = None, *, light_game: bool = True) -> dict[str, str]:
        """start_game's environment, its process stood in for."""
        with mock.patch.object(game.subprocess, "Popen") as popen:
            game.start_game(self.app, self.out, io.StringIO(), extra, light=light_game)
        env: dict[str, str] = popen.call_args.kwargs["env"]
        return env

    def test_profile(self) -> None:
        """640x360, the game's 30 fps controller, no uncapped clock, no GPU keep-alive: not 720p, not 1080p."""
        self.assertEqual(
            light.LIGHT,
            {
                "TOTK_RENDER_RES": "640x360",
                "TOTK_OUTPUT_RES": "640x360",
                "TOTK_FPS60": "0",
                "TOTK_UNCAPPED": "0",
                "TOTK_GPU_KEEPALIVE": "0",
                "TOTK_AUDIO_OFF": "1",
            },
        )
        env = self.start()
        self.assertEqual({k: env[k] for k in light.LIGHT}, light.LIGHT)

    def test_lock(self) -> None:
        """The frame lock is in the session's settings, beside the controls.txt the game is given."""
        env = self.start(dict(game.RESEARCH_LIMITS))
        lock = Path(env["TOTK_CONTROLS"]).parent / "graphics-frame.txt"
        self.assertEqual(lock.read_text(), "lock-30\n")
        self.assertEqual(lock.parent, self.out / "settings")
        self.assertEqual(env["TOTK_SLOT_EXPECT_S"], "10800")  # a session's own limits still go through

    def test_silent(self) -> None:
        """Silent by the game's own environment alone: no volume set, no other program, the player's files as they were."""
        data = self.top / "data"
        (data / "zonai").mkdir(parents=True)
        for name in ("graphics-frame.txt", "graphics-output.txt", "zonai/zonai-values.txt"):
            (data / name).write_text("the player's\n")
        before = {p: (p.read_bytes(), p.stat().st_mtime_ns) for p in data.rglob("*") if p.is_file()}
        own = dict(os.environ)
        other = AssertionError("another program")
        with (
            mock.patch.multiple(common, DATA=data, PLAYER_DATA=data),
            mock.patch.object(game, "run", side_effect=other),
            mock.patch.object(game.subprocess, "run", side_effect=other),
            mock.patch.object(os, "system", side_effect=other),
        ):
            env = self.start()
        self.assertEqual(env["TOTK_AUDIO_OFF"], "1")
        self.assertEqual(dict(os.environ), own)  # what a normal game started from here would get
        self.assertEqual({p: (p.read_bytes(), p.stat().st_mtime_ns) for p in data.rglob("*") if p.is_file()}, before)
        self.assertEqual([p.name for p in self.out.rglob("*") if p.is_file()], ["graphics-frame.txt"])

    def test_full(self) -> None:
        """--full: 1080p, no lock, nothing refused."""
        os.environ["TOTK_MFX"] = "1"
        env = self.start({"TOTK_UNCAPPED_HZ": "240"}, light_game=False)
        self.assertEqual(env["TOTK_RENDER_RES"], "1920x1080")
        self.assertNotIn("TOTK_FPS60", env)
        self.assertNotIn("TOTK_AUDIO_OFF", env)
        self.assertEqual((env["TOTK_MFX"], env["TOTK_UNCAPPED_HZ"]), ("1", "240"))
        self.assertFalse((self.out / "settings/graphics-frame.txt").exists())

    def test_refused(self) -> None:
        """A variable that would undo the light game, the caller's or the code's: the end, said by name, no start."""
        for name, value in (
            ("TOTK_RENDER_RES", "1280x720"),
            ("TOTK_OUTPUT_RES", "1920x1080"),
            ("TOTK_FPS60", "1"),
            ("TOTK_UNCAPPED", "1"),
            ("TOTK_GPU_KEEPALIVE", "1"),
            ("TOTK_AUDIO_OFF", "0"),
            ("TOTK_MFX", "1"),
            ("TOTK_MFX_UPSCALE", "1"),
            ("TOTK_UNCAPPED_HZ", "240"),
            ("DM_PRESENT_HZ", "0"),
            ("DM_PRESENT_INTERVAL", "display"),
            ("TOTK_REALTIME", "0"),
            ("TOTK_DRAWABLE_SCALE", "4"),
            ("TOTK_SHADOW_SCALE", "8"),
        ):
            for own in (True, False):
                with (
                    self.subTest(name=name, own=own),
                    mock.patch.dict(os.environ, {name: value} if own else {}),
                    ends(self) as said,
                ):
                    self.start(None if own else {name: value})
                self.assertIn(f"{name}={value}", said.getvalue())
                self.assertIn("--full", said.getvalue())

    def test_allowed(self) -> None:
        """The light values themselves, and variables that change none of it, are no reason to stop."""
        os.environ.update(light.LIGHT, TOTK_SURVEY="1", TOTK_FS_LOG="1")
        self.assertEqual(self.start()["TOTK_FS_LOG"], "1")

    def test_entry_points(self) -> None:
        """Check, session and update refuse before they touch a folder; with --full, check and session do not."""
        os.environ["TOTK_RENDER_RES"] = "1280x720"
        made = self.top / "made"
        calls: dict[str, Callable[[], Any]] = {
            "check": lambda: check_run.check(isolation.Copies(self.app, made, made), made),
            "session": lambda: game.session(isolation.Copies(self.app, made, made), made),
            "update": lambda: update.update(self.app, made, made, bench_too=False, force=True, no_install=False),
        }
        with (
            mock.patch.object(check_run, "inputs", side_effect=AssertionError("made")),
            mock.patch.object(game, "prepare", side_effect=AssertionError("made")),
            mock.patch.object(update, "RUNS", made),
            mock.patch.object(update, "git", side_effect=AssertionError("git")),
        ):
            for name, call in calls.items():
                with self.subTest(name=name), ends(self) as said:
                    call()
                self.assertIn("TOTK_RENDER_RES=1280x720", said.getvalue())
            with self.assertRaisesRegex(AssertionError, "made"):
                check_run.check(isolation.Copies(self.app, made, made), made, full=True)
            with self.assertRaisesRegex(AssertionError, "made"):
                game.session(isolation.Copies(self.app, made, made), made, full=True)
        self.assertFalse(made.exists())

    def test_command_line(self) -> None:
        """check and session are light unless --full is said."""
        for cmd in ("check", "session"):
            words = [cmd, "--app", "A", "--out", "O", "--save", "S"]
            self.assertFalse(cli.parser().parse_args(words).full)
            self.assertTrue(cli.parser().parse_args([*words, "--full"]).full)


class Proof(unittest.TestCase):
    """What the log and the frames counted have to show."""

    def test_light(self) -> None:
        """A light game passes, a window never seen (no pictures shown) and a slower game too."""
        self.assertEqual(failed(log(GOOD)), ([], ""))
        self.assertEqual(failed(without(SHOWN_30), 29.4), ([], ""))
        self.assertEqual(failed(log(GOOD), 17.0), ([], ""))
        self.assertEqual(light.started_unproven(log(STARTED)), [])

    def test_before_the_lock(self) -> None:
        """The light game as it was: the right size, the game's controller, and 60 fps on a 120 Hz display."""
        was = [{SHOWN_30: SHOWN_60, SILENT: DEVICE}.get(line, line) for line in GOOD if line != LOCK_LINE]
        parts, why = failed(log(was), 60.0)
        self.assertEqual(parts, ["the", "at", "silent,"])
        for part in ("30 fps lock: not in the log", "60.0 fps measured, not 30", "16.67 ms apart at 120 Hz"):
            self.assertIn(part, why)

    def test_size(self) -> None:
        """Another size anywhere (the output, its start, the scene, the pictures, the world drawn): not light."""
        for line, new, said in (
            (OUTPUT, OUTPUT.replace("640x360", "1280x720"), "the output: 1280x720"),
            (OUTPUT, OUTPUT.replace("starts at 640x360", "starts at 1280x720"), "the output: 1280x720"),
            (SCENE, SCENE.replace("640x360", "1280x720"), "the scene: 1280x720"),
            (SHOWN.format("640x360"), SHOWN.format("1280x720"), "the scene drawn: 1280x720"),
            (SHOWN.format("0x0"), SHOWN.format("0x0").replace("640x360", "3024x1700"), "shown: 3024x1700"),
        ):
            with self.subTest(said=said):
                parts, why = failed(swapped(line, new))
                self.assertEqual(parts, ["output"])
                self.assertIn(said, why)

    def test_size_not_there(self) -> None:
        """A log without a size proves none: the window's or a portrait's does not stand in for it."""
        for line in (OUTPUT, SCENE, SHOWN.format("640x360")):
            with self.subTest(line=line):
                self.assertEqual(failed(without(line))[0], ["output"])

    def test_policy(self) -> None:
        """Another controller, lock or pacing, or a log without one."""
        for text, said in (
            (without(CONTROLLER), "controller: not in the log"),
            (without(LOCK_LINE), "lock: not in the log"),
            (swapped(LOCK_LINE, LOCK_LINE.replace("30", "60")), "lock: 60 fps"),
            (log([*GOOD, "[totk-gfx] [nvn] 锁帧：关"]), "lock: 30 fps, then off"),
            (without(PACING), "pacing: not in the log"),
            (swapped(PACING, PACING_UNCAPPED), "pacing: game, 不限帧率"),
            (swapped(PACING, PACING.replace("game（原版语义）", "display（每节拍一帧，剪口）")), "pacing: display"),
        ):
            with self.subTest(said=said):
                parts, why = failed(text)
                self.assertEqual(parts, ["the"])
                self.assertIn(said, why)

    def test_sound(self) -> None:
        """An audio device opened, or silence not said: not silent, whatever else is light."""
        for text, said in (
            (swapped(SILENT, DEVICE), "an audio device was opened"),
            (swapped(SILENT, DEVICE.replace("stereo (2", "5.1 surround (6")), "an audio device was opened"),
            (log([*GOOD, DEVICE]), "an audio device was opened"),
            (without(SILENT), "off is not in the log"),
        ):
            with self.subTest(said=said):
                self.assertEqual(failed(text), (["silent,"], f"the sound: {said}"))
                self.assertIn(f"the sound: {said}", light.started_unproven(text))

    def test_keep_alive(self) -> None:
        """The GPU keep-alive at work or started, or nothing drawn to tell by."""
        started = "[dm] [nvn-mtl] GPU 保活：独立队列上持续跑短自旋核（每个约 1000 µs）"  # its format string's start
        for line in (KEPT_ALIVE, started):
            self.assertEqual(failed(log([*GOOD, line])), (["no"], "the GPU keep-alive: on"))
        blind = log([line for line in GOOD if "resolution shown" not in line])
        self.assertIn("no", failed(blind)[0])
        self.assertIn("nothing drawn", failed(blind)[1])

    def test_rate(self) -> None:
        """Too fast, never measured, or pictures made up: not 30 fps, whatever the size and the lock say."""
        for text, fps, said in (
            (log(GOOD), 60.0, "60.0 fps measured"),
            (log(GOOD), 33.0, "33.0 fps measured"),
            (without(SHOWN_30), None, "not measured"),
            (swapped(SHOWN_30, SHOWN_60), 30.0, "16.67 ms apart"),
            (swapped(SHOWN_30, SHOWN_30.replace("补帧 0", "补帧 300")), 30.0, "300 made up"),
        ):
            with self.subTest(said=said):
                parts, why = failed(text, fps)
                self.assertEqual(parts, ["at"])
                self.assertIn(said, why)

    def test_displays(self) -> None:
        """30 fps on displays it divides and others, against 60 fps on the same."""
        for hz, median_30, median_60 in (
            (60, 33.33, 16.67),
            (100, 30.0, 20.0),
            (120, 33.33, 16.67),
            (144, 34.72, 13.89),
        ):
            for median, ok in ((median_30, True), (median_60, False)):
                line = SHOWN_30.replace("120 Hz", f"{hz} Hz").replace("p50 33.33", f"p50 {median:.2f}")
                with self.subTest(hz=hz, median=median):
                    self.assertEqual(failed(swapped(SHOWN_30, line))[0], [] if ok else ["at"])

    def test_title_not_judged(self) -> None:
        """The pictures shown before the load say nothing of the check."""
        self.assertEqual(failed(log([SHOWN_60, *GOOD])), ([], ""))

    def test_uncapped(self) -> None:
        """bench's game (1080p, uncapped, heard) and an empty log fail all five."""
        for text in (log(UNCAPPED), ""):
            self.assertEqual(failed(text, None)[0], ["output", "the", "at", "silent,", "no"])

    def test_measure(self) -> None:
        """Frames over seconds, from a frame's end; none counted, no game or no time is no measure."""
        for seconds, fps in ((3.0, 30.0), (1.5, 60.0)):
            asked: list[str] = []
            ticks = iter((10.0, 10.0 + seconds))

            def ask(line: str, asked: list[str] = asked) -> str:
                asked.append(line)
                return f"frames {line.split()[1]}\nok\n"

            self.assertEqual(light.measure(ask, lambda ticks=ticks: next(ticks)), fps)
            self.assertEqual([a.split()[:2] for a in asked], [["frames", "1"], ["frames", "90"]])
        self.assertIsNone(light.measure(lambda _: "error: frames: 12 of 90 in 60.0 s\n"))
        self.assertIsNone(light.measure(lambda _: "error: [Errno 2] No such file or directory"))
        self.assertIsNone(light.measure(lambda _: "ok\n", lambda: 1.0))


class Sessions(unittest.TestCase):
    """check and session on a game stood in for: its log written, its socket answered."""

    def setUp(self) -> None:
        """A folder, and a caller's environment without upstream's variables."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = (Path(folder.name) / "out").resolve()
        clean = mock.patch.dict(os.environ, {"HOME": "/Users/x"}, clear=True)
        clean.start()
        self.addCleanup(clean.stop)

    def prepare(self, *_args: object, **_options: object) -> None:
        """The session's folder."""
        (self.out / "settings/zonai").mkdir(parents=True)

    def game(self, lines: list[str]) -> Callable[..., mock.Mock]:
        """start_game: a log of these lines."""

        def start(_app: Path, _out: Path, game_log: Any, *_args: object, **_options: object) -> mock.Mock:  # noqa: ANN401
            game_log.write(log(lines))
            game_log.flush()
            return mock.Mock()

        return start

    def check(self, lines: list[str], fps: float | None, *, full: bool = False) -> tuple[Any, mock.Mock]:
        """check's result on such a game with its own checks stood in for, and the phases' driver."""
        parts: dict[str, Any] = {
            "prepare": self.prepare,
            "start_game": self.game(lines),
            "wait_for_load": lambda *_: True,
            "wait_for_world": lambda *_: True,
            "close": lambda *_: None,
            "main_binary": lambda app: app,
            "run": lambda *_args, **_options: mock.Mock(returncode=0),
            "basic_checks": lambda *_args, **_options: {},
            "save_checks": lambda *_: {},
            "judge": lambda *_: {},
            "measure": lambda _ask: fps,
            "footprint": dict,
            "inputs": lambda *_: None,
            "choose": lambda *_: "slot_00",
            "make_ready": lambda *_: [],
            "isolation_checks": lambda *_: ({}, []),
            "strays": lambda *_: [],
        }
        with mock.patch.multiple(check_run, **parts), mock.patch.object(check_run, "drive") as drive:
            return check_run.check(COPIES, self.out, only="bow", full=full), drive

    def test_check(self) -> None:
        """A light game passes; its result has the five checks and no reason."""
        r, drive = self.check(GOOD, 30.0)
        self.assertTrue(r["passed"], r)
        self.assertEqual(sum(k.startswith("light: ") for k in r["checks"]), 5)
        self.assertEqual(r["fps"], 30.0)
        self.assertEqual(r["not_light"], [])
        drive.assert_called_once()

    def test_check_not_light(self) -> None:
        """A game too large by its log is closed before a phase, one too fast fails; the reason is reported."""
        r, drive = self.check([line.replace("640x360", "1280x720") for line in GOOD], 30.0)
        self.assertFalse(r["passed"])
        drive.assert_not_called()
        said = io.StringIO()
        with contextlib.redirect_stdout(said), self.assertRaises(SystemExit) as end:
            cli.report(r)
        self.assertEqual(end.exception.code, 1)
        self.assertIn("FAIL light: output and scene at 640x360", said.getvalue())
        self.assertIn("not light: the output: 1280x720, not 640x360", said.getvalue())

    def test_check_too_fast(self) -> None:
        """The lock in the log, 60 fps in the game: the check fails."""
        r, _ = self.check(GOOD, 60.0)
        self.assertEqual(
            [k for k, ok in r["checks"].items() if not ok], ["light: at most 30 frames a second, as measured"]
        )

    def test_check_full(self) -> None:
        """--full: an uncapped game is not held to the light one's checks."""
        r, drive = self.check(UNCAPPED, None, full=True)
        self.assertTrue(r["passed"], r)
        self.assertFalse([k for k in r["checks"] if k.startswith("light")])
        drive.assert_called_once()

    def test_session(self) -> None:
        """A session that is not light is closed and ends with the reason; a light or a full one stays."""
        for lines, fps, full, stays in (
            (STARTED, 30.0, False, True),
            (UNCAPPED, None, True, True),
            (UNCAPPED, 30.0, False, False),
            (STARTED, 60.0, False, False),
            (STARTED, None, False, False),
        ):
            with (
                self.subTest(fps=fps, full=full, stays=stays),
                tempfile.TemporaryDirectory() as folder,
                mock.patch.multiple(
                    game,
                    prepare=lambda *_: None,
                    start_game=self.game(lines),
                    wait_for_load=lambda *_: True,
                    measure=lambda _ask, fps=fps: fps,
                    strays=lambda *_: [],
                ),
                mock.patch.object(game, "close") as close,
            ):
                if stays:
                    with contextlib.redirect_stdout(io.StringIO()):
                        game.session(COPIES, Path(folder), full=full)
                else:
                    with ends(self) as said:
                        game.session(COPIES, Path(folder), full=full)
                    self.assertIn("not the game asked for", said.getvalue())
                close.assert_called_once()  # after the player's own close too: a game gone is left alone


class Waiting(unittest.TestCase):
    """How long a check waits for the save, on a log that grows as the port writes it."""

    def wait(self, steps: list[str], *, ends: bool = False) -> bool:
        """The log gets a step each time it is looked at; a wait of 0.05 s without progress, 1 s at most."""
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / "game.log"
            log.write_text("")
            left = list(steps)

            class Game:
                """The game: writes on while it is asked for."""

                @staticmethod
                def poll() -> int | None:
                    """Its exit, once all is said."""
                    if left:
                        with log.open("a") as f:
                            f.write(left.pop(0) + "\n")
                        return None
                    return 0 if ends else None

            with contextlib.redirect_stdout(io.StringIO()):
                return game.wait_for_load(Game(), log, 0.05, 1)

    def test_warm(self) -> None:
        """Shaders that go on give it time, however long; the save then loads."""
        line = "[dm] 预热进度：已处理 {} / 33549 项，着色器 1 / 18837"
        steps = [line.format(n * 1024) for n in range(1, 9)]
        self.assertTrue(self.wait([*steps, "[autoload] load started"]))
        self.assertFalse(self.wait([*[""] * 8, "[autoload] load started"]))  # the same time without a word
        self.assertFalse(self.wait([*[steps[0]] * 8, "[autoload] load started"]))  # or standing still

    def test_ends(self) -> None:
        """A game that is gone, and one that goes on for ever."""
        self.assertFalse(self.wait(["x"], ends=True))
        line = "预热进度：已处理 {} / 9 项"
        self.assertFalse(self.wait([line.format(n) for n in range(999)]))

    def test_declared(self) -> None:
        """The port closes a scripted game over its declared time, or idle: a check declares what it may really take."""
        limits = {k: int(v) for k, v in game.CHECK_LIMITS.items()}
        self.assertGreaterEqual(limits["TOTK_AGENT_IDLE_S"], game.WARM_LIMIT_S)
        self.assertGreater(limits["TOTK_SLOT_EXPECT_S"], game.WARM_LIMIT_S + 900)
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(check_run, "start_game") as start:
            start.side_effect = OSError("not here")
            with self.assertRaises(OSError):
                check_run.play(Path("app"), mock.Mock(out=Path(folder)), [], Path("var"), full=False)
        self.assertIn(game.CHECK_LIMITS, start.call_args.args)


if __name__ == "__main__":
    unittest.main()
