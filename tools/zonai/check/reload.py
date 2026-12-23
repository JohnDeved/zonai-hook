"""The reload tests and the developer socket: reloads while flying, refusals, keep / start / latest, unloads."""

from __future__ import annotations

import json
import re
import threading
import time
from typing import TYPE_CHECKING

from zonai.check.util import between, generation, u32_read
from zonai.check.variants import CART_SITE, CART_WORD
from zonai.game import ask_socket

if TYPE_CHECKING:
    from pathlib import Path

    from zonai.check.play import Play

TRACE_HITS = 5  # the socket trace's hits


RELOADS = 5  # forced reloads of one library in a row


WATCH_LINES = 3  # the socket watch: the value, off, on


B_OPCODE = 5  # bits 31..26 of a branch (b)


CAMERA_WORD = 0xF9401108  # main+0x62882c: ldr x8, [x8, #0x10], the game's own


def socket_checks(out: Path) -> dict[str, bool]:
    """The developer socket's answers (socket.json): read, dis, window, trace, watch."""
    sk: dict[str, str] = json.loads((out / "socket.json").read_text()) if (out / "socket.json").exists() else {}
    trace = sk.get("trace main+0x62882c 5 5", "")
    m = re.search(r": (\d+) hits", trace)
    hits = int(m[1]) if m else 0
    return {
        "socket read and dis: the hook's branch, through a pointer, the game's words": (
            ((u32_read(sk, "read main+0x628828 1 u32") >> 26) & 0x3F) == B_OPCODE
            and sk.get("read main+0x628828 1 u32", "").endswith("ok\n")
            and sk.get("read [g_vr_cam+8] 32", "").endswith("ok\n")
            and f"{CAMERA_WORD:08x}" in sk.get("dis main+0x62882c 4", "")
        ),
        "socket trace: 5 hits with a backtrace, the site its own again": (
            hits >= TRACE_HITS and "  bt main+" in trace and u32_read(sk, "read main+0x62882c 1 u32") == CAMERA_WORD
        ),
        "socket watch: a switch going off and on": len(re.findall(r"\+\d+\.\d+ s ", sk.get("watch", "")))
        >= WATCH_LINES,
    }


def flying_reload_checks(text: str) -> dict[str, bool]:
    """The free camera's library reloaded while it flies (the freecam phase)."""
    first = between(text, "flight", "landed")
    return {
        "one library reloaded while it flies, the flight going on (freecam generation 2, the others not)": (
            "[zonai] freecam: generation 2 in" in first
            and not re.search(r"\] (korok|cart_surf|prompts|bow|bow_fuse): generation 2 in", first)
            and first.count("freecam: on at") == 1
        ),
    }


def reload_checks(text: str, out: Path) -> dict[str, bool]:
    """The reload tests, each phase between its "mark" lines; freecam's generations counted from the phase's start."""
    refused, unloaded, keep, land = (
        between(text, "refused", "added"),
        between(text, "unloaded", "old"),
        between(text, "keep", "land"),
        between(text, "land", "latest"),
    )
    latest, added = between(text, "latest", "reloads_end"), between(text, "added", "unloaded")
    g = generation(text, "freecam", "five")
    return {
        "forced reloads in a row: freecam's generation 5 on": (
            f"freecam: generation {g + RELOADS} in" in between(text, "five", "unchanged")
        ),
        "an unchanged library skipped": "korok: unchanged, skipped" in between(text, "unchanged", "refused"),
        "a broken cart_surf refused, its running veneer kept": (
            "cart_surf: generation 2 refused" in refused
            and bool(re.search(rf"main\+{CART_SITE:#x} (?!{CART_WORD:08x})[0-9a-f]{{8}}", refused))
            and f"main+{CART_SITE:#x}: the game" not in refused
        ),
        "a mod library added live, its hook running": "test_mod: generation 1 in" in added
        and "test_mod: hook ran" in added,
        "a mod out while its parent's install failed": "test_child out: its parent test_parent is out" in added,
        "unloaded: its site the game's own again": (
            "main+0x62882c: the game's own again" in unloaded and f"main+0x62882c {CAMERA_WORD:08x}" in unloaded
        ),
        "an old-ABI library refused": "old: refused (built for the loader before Zonai Hook (ABI 2)"
        in between(text, "old", "keep"),
        "keep / start round trip": (
            "korok: generation 2 kept as the start version" in keep
            and "korok: unchanged, skipped" in keep
            and (out / "mods/.previous/korok.dylib").is_file()
        ),
        "the free camera unloaded while flying lands first": (
            "freecam: off at" in land
            and "freecam: unloaded" in land
            and land.index("freecam: off at") < land.index("freecam: unloaded")
            and f"freecam: generation {g + RELOADS + 1} in" in land
        ),
        "a reload from a path with a space": f"freecam: generation {g + RELOADS + 2} in" in latest
        and "dev builds/freecam.dylib" in latest,
        "latest: back to the dev build after the start version": (
            f"freecam: generation {g + RELOADS + 3} in, 3 of 3 mods (start version)" in latest
            and f"freecam: generation {g + RELOADS + 4} in" in latest
        ),
    }


def panel_checks(text: str) -> dict[str, bool]:
    """The panel driven by commands: its pages, a value changed, the history."""
    panel = between(text, "panel", "panel_end")
    lines = (
        "panel: open, page Mods",
        "panel: open, page Values",
        "state value freecam.speed = 14",
        "panel: open, page History",
        "panel: closed",
    )
    return {"the panel: mods, values (one changed), history": all(x in panel for x in lines)}


def socket_phase(p: Play) -> None:
    """The developer socket: read, dis, window, trace, then a watch while a switch goes off and on."""
    p.mark("socket")
    questions = (
        "read main+0x628828 1 u32",
        "read [g_vr_cam+8] 32",
        "dis main+0x62882c 4",
        "trace main+0x62882c 5 5",
        "read main+0x62882c 1 u32",
    )
    answers = {q: p.ask(q) for q in questions}

    def watched() -> None:
        answers["watch"] = ask_socket(p.sock, "watch sw:cart_surf u32 2 60")

    t = threading.Thread(target=watched)
    t.start()
    time.sleep(0.2)  # the watch's connection made (the socket answers one request at a time: no frames to wait on)
    p.cmd("set cart_surf 0")
    p.wait(r"cart_surf off", 2)
    p.cmd("set cart_surf 1")
    p.wait(r"cart_surf on", 2)
    t.join()
    (p.out / "socket.json").write_text(json.dumps(answers, indent=1) + "\n")


def reload_phase(p: Play, var: Path) -> None:
    """Each reload test after a "mark" line in the log, the next once the loader has run it (and seen its effect)."""
    mods = p.out / "mods"
    p.mark("five")
    for _ in range(RELOADS):
        p.cmd(f"reload! {mods / 'freecam.dylib'}")
    p.sync(60)
    p.mark("unchanged")
    p.cmd(f"reload {mods / 'korok.dylib'}")
    p.mark("refused")
    p.cmd(f"reload {var / 'bad/cart_surf.dylib'}")
    p.cmd(f"word {CART_SITE:x}")
    p.mark("added")
    p.cmd(f"reload {var / 'test/test_mod.dylib'}")
    p.wait("test_mod: hook ran", 20)
    p.mark("unloaded")
    p.cmd("unload test_mod")
    p.cmd("word 62882c")
    p.mark("old")
    p.cmd(f"reload {var / 'old/old.dylib'}")
    p.mark("keep")
    p.cmd(f"reload! {var / 'dev/korok-1.dylib'}")
    p.cmd("keep korok")
    p.cmd("start korok")
    p.mark("land")
    p.cmd("freecam")
    p.wait("freecam: on at", 10)
    p.cmd("unload freecam")
    p.wait("freecam: unloaded", 10)
    p.cmd("start freecam")
    p.mark("latest")
    p.cmd(f"reload {var / 'dev builds/freecam.dylib'}")
    p.cmd("start freecam")
    p.cmd("latest freecam")
    p.mark("reloads_end")


PANEL_VALUE = "Start speed"  # freecam.speed's title: found by it, wherever the mods' other values put it
VALUE_ROW = r"panel: open, page Values, row (\d+) of (\d+): ([^\r\n]*)\r?\n"


def to_value(p: Play, title: str) -> bool:
    """The panel's Values page moved down to the row with a title: whether it is there."""
    last = 0
    while True:
        since = p.size()
        p.cmd("panel down")
        m = p.found(VALUE_ROW, since) if p.wait(VALUE_ROW, 5, since) else None
        if m is not None and m[3].startswith(title):
            return True
        if m is None or int(m[1]) <= last:  # no answer, or the end: the cursor stays or goes to the top again
            p.timeouts.append(f"panel: a value {title}")
            return False
        last = int(m[1])


def panel_phase(p: Play) -> None:
    """The panel by commands: its pages, a value changed with right, the state, closed."""
    p.mark("panel")
    for line, seen in (
        ("panel open", r"panel: open, page Mods"),
        ("panel down", r"panel: open, page Mods, row"),
        ("panel down", r"panel: open, page Mods, row"),
        ("panel page 1", r"panel: open, page Values"),
    ):
        p.cmd(line)
        p.wait(seen, 5)  # the panel draws on the Mac's main thread, then logs what it shows
    if to_value(p, PANEL_VALUE):
        p.cmd("panel right")  # one step: 12 to 14
        p.wait(rf"page Values, row \d+ of \d+: {PANEL_VALUE} .*14\.0", 5)
    for line, seen in (
        ("state", r"state value freecam\.speed"),
        ("panel page 2", r"panel: open, page History"),
        ("panel close", r"panel: closed"),
    ):
        p.cmd(line)
        p.wait(seen, 5)
    p.mark("panel_end")
