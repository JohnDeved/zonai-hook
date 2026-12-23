"""The SDK: natives, nodes, game data, enums, events, the store, through the socket and the log."""

from __future__ import annotations

import json
import re
import sys
from typing import TYPE_CHECKING

from zonai.check.bow import BOW_FUSED
from zonai.check.util import answer_number, between, counts
from zonai.common import ROOT, run

if TYPE_CHECKING:
    from pathlib import Path

    from zonai.check.play import Play

FRAME_FN, FRAME_WORD = 0x2DAA20, 0xD10103FF  # framework_proc_frame: svc_a's prefix, svc_b's postfix


COUNT_FRAMES = 60  # the frames between two counts
FRAME_COUNTS = range(COUNT_FRAMES - 10, COUNT_FRAMES + 11)  # a frame handler's count over them: once a frame


def count_over(p: Play, frames: int) -> None:
    """Two "svc count"s, the game's frames apart (each logged once the loader ran it)."""
    p.cmd("svc count")
    p.sync()
    p.frames(frames)
    p.cmd("svc count")
    p.sync()


def sdk_phase(p: Play, var: Path) -> None:
    """The loader's services between two test libraries: svc_a provides, svc_b uses; both on one function."""
    p.mark("sdk_in")
    p.cmd(f"reload {var / 'sdk/svc_a.dylib'} {var / 'sdk/svc_b.dylib'}")
    p.sync()
    p.cmd("svc queue")
    p.wait("svc_a: work two ran", 5)
    p.cmd("svc delay")
    p.wait("svc_a: delay on the Mac's main thread", 5)
    p.frames(3)  # the cancelled one's time (20 ms) over
    for line in ("svc call", "svc ping", "patches"):
        p.cmd(line)
    p.sync()
    p.cmd("patch emit")  # a script's game.emit to svc_a (patch.ts), and to another script
    p.wait("svc_a: event svc_ping: from a script", 5)
    p.cmd("svc node")  # the nodes as calls: from C (svc_a), then from a script (tests/scripts/nodes.ts)
    p.wait("svc_a: node pos", 5)
    p.cmd("nodes check")
    p.wait(r"script nodes\.ts: nodes: then \w+", 10)  # its Execute node done (Link landed, or not)
    p.wait(r"script nodes\.ts: nodes: trigger added", 10)  # the Trigger's flag and the Hold's time, frames on
    p.cmd("data check")  # game data as properties (tests/scripts/data.ts)
    p.wait("script data.ts: data: written", 5)  # two frames on: a write is the game's once its frame commits it
    answers = {}
    for q in ("svc hello", *SDK_QUESTIONS, *SDK2_QUESTIONS, *SDK3_QUESTIONS):
        after = p.seq()
        answers[q] = p.ask(q)
        if "pouch.add" in q:  # its write (pouch_changed), then the frame that commits it (a count before: the old one)
            p.event("pouch_changed", after, 5)
            p.frames(2)
    answers |= sdk2_answers(p, answers) | tag_answers(p)
    p.cmd("pouch fake")  # a script's gd.fake read back (tests/scripts/pouch.ts)
    p.wait("pouch: fake", 5)
    (p.out / "sdk.json").write_text(json.dumps(answers, indent=1) + "\n")
    flag = answer_number(answers[f"call gd.get_int {SDK_FLAG}"], "out =")
    if flag is not None:  # the flag as it was
        p.ask(f"call gd.set_int {SDK_FLAG} {flag}")
    count_over(p, COUNT_FRAMES)  # the frame handler's count over that many of the game's frames
    p.mark("sdk_a_out")
    p.cmd("unload svc_a")
    p.cmd("svc call")
    count_over(p, COUNT_FRAMES)  # svc_b's postfix counts on
    p.cmd(f"word {FRAME_FN:x}")
    p.mark("sdk_b_out")
    p.cmd("unload svc_b")
    p.cmd(f"word {FRAME_FN:x}")
    p.mark("sdk_end")


BOW_LINE = re.compile(r"^(\d+) (\S+) (-?\d+)", re.MULTILINE)  # pouch.list Bow: place, name, life


Bow = tuple[int, str, int]  # its place, name, life


def bows_of(listing: str) -> list[Bow]:
    """pouch.list Bow's answer: (place, name, life) each."""
    return [(int(i), name, int(life)) for i, name, life in BOW_LINE.findall(listing)]


def tag_bows(bows: list[Bow], equipped: int | None) -> tuple[Bow, Bow] | None:
    """The bow to tag and the earlier one to take out, None when the pouch has no such two.

    Tagged: the last that can be told from every other (its name and life: of three the same, a tag on the wrong one
    would look right). Taken out: the first before it, not the equipped one, the only one of its name (pouch.remove
    takes it by name).
    """
    looks, names = [b[1:] for b in bows], [b[1] for b in bows]
    out = next((b for b in bows if b[0] != equipped and names.count(b[1]) == 1), None)
    tagged = [b for b in bows if looks.count(b[1:]) == 1 and out is not None and b[0] > out[0]]
    return (tagged[-1], out) if tagged and out is not None else None


def tag_answers(p: Play) -> dict[str, str]:
    """A tag on a bow, followed while an earlier bow leaves the pouch and comes back."""
    listing = p.ask("call pouch.list Bow")
    chosen = tag_bows(bows_of(listing), answer_number(p.ask("call pouch.equipped Bow")))
    if chosen is None:
        return {"tag list": listing}
    tagged, out = chosen
    got = {"tag list": listing, "tagged": f"{tagged[1]} {tagged[2]}"}
    got["tag set"] = p.ask(f"call pouch.tag_set Bow {tagged[0]} check follow")
    p.ask(f"call pouch.remove {out[1]} 1 Sell")
    p.frames(3)  # the frame after: the bows read again
    got["tag out list"], got["tag out"] = p.ask("call pouch.list Bow"), p.ask("call pouch.tag_index Bow check follow")
    p.ask(f"call pouch.add {out[1]} 1")
    p.frames(3)
    got["tag back list"], got["tag back"] = p.ask("call pouch.list Bow"), p.ask("call pouch.tag_index Bow check follow")
    return got


def tag_checks(sk: dict[str, str]) -> dict[str, bool]:
    """The tag on the tagged bow's place after each change (that bow: its name and life)."""
    tagged = tuple(sk.get("tagged", "? -1").split())

    def place_of(listing: str) -> int | None:
        found = [i for i, name, life in bows_of(listing) if (name, str(life)) == tagged]
        return found[0] if len(found) == 1 else None

    out_place, back_place = place_of(sk.get("tag out list", "")), place_of(sk.get("tag back list", ""))
    was = place_of(sk.get("tag list", ""))
    return {
        "pouch tags: set on a bow": sk.get("tag set", "").startswith("= 1"),
        "pouch tags: a bow before it gone, the tag moved with its bow": out_place is not None
        and was is not None
        and answer_number(sk.get("tag out", "")) == out_place == was - 1,
        "pouch tags: that bow back, the tag still on its bow": back_place is not None
        and answer_number(sk.get("tag back", "")) == back_place,
    }


SDK_ITEM, SDK_FLAG = "Item_Enemy_18", "DemonStatue_MeetCount"  # in the check's save: Keese Wings, an int flag


SDK_QUESTIONS = (  # sdk.dylib's natives and nodes, in this order (each runs on the game's main thread)
    f"call pouch.count {SDK_ITEM}",
    f"node QueryGetPouchContentNumByActorName ActorName={SDK_ITEM}",
    f"call pouch.add {SDK_ITEM} 2",
    f"call pouch.count {SDK_ITEM} ",  # (a trailing space: another key) after +2
    f"call pouch.add {SDK_ITEM} -2",
    f"call pouch.count {SDK_ITEM}  ",  # after -2
    f"call gd.get_int {SDK_FLAG}",
    f"call gd.set_int {SDK_FLAG} 41",
    f"call gd.get_int {SDK_FLAG} ",
    "call gd.get_int NoSuchFlag_hb",
    "call actor.name player",
    "call player.pos",
    "node QueryTestGetPlayerActor",
)


SDK2_QUESTIONS = (  # round 2: paths, enums, text, nodes over frames
    "call pouch.list Bow",
    "call gd.get_string Pouch.Bow.Content[0].Name",
    "call gd.size Pouch.Bow.Content",
    "call gd.get_enum Pouch.Bow.Content[0].Effect.Type",
    "call enums.value PouchCategory Bow",
    "enums PouchCategory",
    "node QueryBSAGetActionVerbID ActionVerb=Run",
    "call msg.text ActorMsg/PouchContent Item_Enemy_18_Name",
    f"call pouch.remove {SDK_ITEM} 9999 Use",
    'call node.start ExecuteCctWaitUntilLanding "" player',
)


SDK3_QUESTIONS = (  # round 3: the natives the mods use
    "call pouch.item Bow 0",
    "call pouch.list Material",
    f"call pouch.index Material {SDK_ITEM}",
    f"call pouch.count_now {SDK_ITEM}",
    "call player.equip_user",
    "call gd.record Pouch.Bow.Content[0].Name",
)


def sdk3_checks(sk: dict[str, str]) -> dict[str, bool]:
    """Round 3's natives (SDK3_QUESTIONS), against round 2's answers."""
    a = [sk.get(q, "") for q in SDK3_QUESTIONS]
    first_bow = re.search(r"^0 (\S+) (\d+)", sk.get("call pouch.list Bow", ""), re.MULTILINE)
    item_index = re.search(rf"^(\d+) {SDK_ITEM} ", a[1], re.MULTILINE)
    count = answer_number(sk.get(f"call pouch.count {SDK_ITEM}", ""))
    return {
        "sdk pouch.item: the first bow's name and count, as pouch.list has them": bool(first_bow)
        and f"out = {first_bow[1] if first_bow else '?'}\nout = {first_bow[2] if first_bow else '?'}\n" in a[0],
        "sdk pouch.index: an item's place, as pouch.list has it": bool(item_index)
        and answer_number(a[2]) == int(item_index[1] if item_index else -2),
        "sdk pouch.count_now: the committed count": count is not None and answer_number(a[3]) == count,
        "sdk player.equip_user and gd.record: found": bool(re.match(r"= 0x[0-9a-f]{6,}", a[4]))
        and bool(re.match(r"= 0x[0-9a-f]{6,}", a[5])),
    }


def menu(p: Play, event: str, button: str = "plus") -> str:
    """A button for the pause menu until its event comes (menu_open, menu_close), then the events' state.

    A press while the menu loads a tab is lost: it is pressed again, three times at most.
    """
    for tries in range(3):
        after = p.seq()
        p.ask(f"pad {button} 0.25")
        if p.event(event, after, 2.5, note=tries == 2):  # noqa: PLR2004  the last try's
            break
    return p.ask("events")


def sdk2_answers(p: Play, answers: dict[str, str]) -> dict[str, str]:
    """The answers that need others': a started node's state, a spawn, the pause menu, the bow's tag and store."""
    got: dict[str, str] = {}
    started = answer_number(answers['call node.start ExecuteCctWaitUntilLanding "" player'])
    got["node.state"] = p.until(f"call node.state {started}", r": (success|failure), done", 10) if started else ""
    pos = re.search(r"^out = (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)$", answers.get("call player.pos", ""), re.MULTILINE)
    if pos:
        x, y, z = (float(v) for v in pos.groups())
        got["actor.spawn"] = p.ask(f"call actor.spawn Item_Fruit_A {x + 1.5:.2f},{y + 1:.2f},{z:.2f}")
        got["actor.find"] = p.until("call actor.find Item_Fruit_A", r"^= 0x[0-9a-f]+", 10)
    got["menu open"] = menu(p, "menu_open")
    got["refresh open"] = p.until("call menu.refresh", r"^= 1", 3)  # once the menu has drawn an item's details
    got["menu closed"] = menu(p, "menu_close")
    for _ in range(3):  # out of the menu, whatever it showed
        if "pause menu: open" in got["menu closed"]:
            got["menu closed"] = menu(p, "menu_close", "b")
    got["refresh closed"] = p.ask("call menu.refresh")
    got |= icon_answers(p)
    zonai = p.out / "zonai.log"
    fused = BOW_FUSED.findall(zonai.read_text(encoding="utf-8", errors="replace")) if zonai.exists() else []
    if fused:  # its fuse: a tag on its bow, and that tag in the store
        place, material = fused[-1][1], fused[-1][2]
        got["tag"] = p.ask(f"call pouch.tag_get Bow {place} bow_fuse") + f"material {material}"
        stand_in = f"Pouch.Bow.Content[{place}].Combined"  # bow_fuse's stand-in attachment, through the SDK's gdfields
        got["stand-in"] = p.ask(f"call gd.get_string {stand_in}.Name") + p.ask(f"call gd.get_bool {stand_in}.IsValid")
        got["store"] = p.ask(f"call store.get sdk tag.1.{place}.bow_fuse") + f"material {material}"
    return got


def icon_answers(p: Play) -> dict[str, str]:
    """An item's icon as a texture (0 till loaded); a captured icon composed (its file comes) and dropped (it goes)."""
    got = {"icon texture": p.until("call icon.texture Item_Enemy_18", r"^= 0x[0-9a-f]+", 5)}
    got["icon"] = p.ask("call icon.compose Weapon_Bow_105 Item_Enemy_18 Bow -1")
    number = answer_number(got["icon"])
    if number is None or number < 0:
        return got
    path = p.out / f"profile/cache/0/icon/Bow_{number:03d}.png"
    for _ in range(50):  # the picture is made on the SDK's own queue: a frame or two
        if path.is_file():
            break
        p.frames(2)
    got["icon made"] = str(path.is_file())
    got["icon drop"] = p.ask(f"call icon.drop Bow {number}")
    for _ in range(50):
        if not path.is_file():
            break
        p.frames(2)
    got["icon gone"] = str(not path.is_file())
    return got


def romfs_msg() -> str:
    """The romfs' text for Item_Enemy_18 (tools/re/romfs.py), to set the msg native's answer against."""
    msg = run(
        sys.executable if sys.version_info >= (3, 14) else "python3.14",
        ROOT / "tools/re/romfs.py",
        "msg",
        "^Item_Enemy_18_Name$",
        quiet=True,
    )
    return msg.stdout if msg.returncode == 0 else ""


def menu_icon_checks(sk: dict[str, str]) -> dict[str, bool]:
    """menu.refresh with the menu open and closed; an item's icon as a texture; a captured icon made and dropped."""
    return {
        "sdk menu.refresh: taken while the pause menu is open, not once it closed": sk.get(
            "refresh open", ""
        ).startswith("= 1")
        and sk.get("refresh closed", "").startswith("= 0"),
        "sdk icon.texture: an item's icon loaded as a texture": bool(
            re.search(r"^= 0x[0-9a-f]+", sk.get("icon texture", ""), re.MULTILINE)
        ),
        "sdk icon.compose and icon.drop: a captured icon's file made, then gone": sk.get("icon made") == "True"
        and sk.get("icon drop", "").startswith("= 1")
        and sk.get("icon gone") == "True",
    }


def sdk2_checks(sk: dict[str, str]) -> dict[str, bool]:
    """Round 2's natives (SDK2_QUESTIONS and sdk2_answers)."""
    a = [sk.get(q, "") for q in SDK2_QUESTIONS]
    first_bow = re.search(r"^0 (\S+) ", a[0], re.MULTILINE)
    text = re.search(r"= (.+)$", sk.get("romfs msg", ""), re.MULTILINE)
    tag, store = sk.get("tag", ""), sk.get("store", "")
    stand_in = sk.get("stand-in", "")
    fused = {  # only when the bow phase fused a bow
        "bow fuse: its fuse a tag on its bow (pouch.tag_get), in the SDK's store": tag.split("material ")[-1]
        in tag.split("material ")[0]
        and store.split("material ")[-1] in store.split("material ")[0],
        "bow fuse: its stand-in attachment's name (and no captured icon), answered through the SDK's gdfields": (
            f"out = {tag.split('material ')[-1].strip()}\n" in stand_in and "out = 0\n" in stand_in
        ),
    }
    return (fused if tag else {}) | {
        "sdk paths: Pouch.Bow.Content[0].Name is pouch.list Bow's first": bool(first_bow)
        and f"out = {first_bow[1] if first_bow else '?'}\n" in a[1],
        "sdk paths: the bows' array size (14) and an enum by its member's name": a[2].startswith("= 14")
        and bool(re.search(r"^out = \w+$", a[3], re.MULTILINE)),
        "sdk enums: a member's value, an enum's members": "out = 1" in a[4] and "Bow = 1" in a[5],
        "sdk nodes: an enum input by its member's name (Run: 4)": "ID = 4" in a[6],
        "sdk text: a message as the romfs has it": bool(text) and f"\n{text[1] if text else '?'}\n" in a[7],
        "sdk pouch: more than there is not taken": a[8].startswith("= 0"),
        "sdk nodes: an Execute node over frames, run to its end (its result the node's own)": bool(
            re.search(r": (success|failure), done after \d+ frames", sk.get("node.state", ""))
        ),
        "sdk actors: one spawned by the player, found by its name": sk.get("actor.spawn", "").startswith("= 1")
        and bool(re.match(r"= 0x[0-9a-f]+", sk.get("actor.find", ""))),
        "sdk events: the pause menu open, then closed": "pause menu: open" in sk.get("menu open", "")
        and "pause menu: closed" in sk.get("menu closed", ""),
    }


def native_checks(sk: dict[str, str]) -> dict[str, bool]:
    """sdk.dylib's natives and node runs (sdk_phase's SDK_QUESTIONS)."""
    a = [sk.get(q, "") for q in SDK_QUESTIONS]
    count, node_num = answer_number(a[0]), answer_number(a[1], "Num =")
    after_add, after_remove = answer_number(a[3]), answer_number(a[5])
    flag_set = answer_number(a[8], "out =")
    return (
        {
            "sdk natives: pouch.count is the game's own node's answer": count is not None and count == node_num,
            "sdk natives: pouch.add +2, then -2": (
                count is not None and after_add == count + 2 and after_remove == count and a[2].startswith("= 1")
            ),
            "sdk natives: a game data int set and read back": a[7].startswith("= 1") and flag_set == 41,  # noqa: PLR2004
            "sdk natives: a game data name the game does not have is not found": a[9].startswith("= 0"),
            "sdk natives: the player's actor by name": "out = Player" in a[10],
            "sdk natives: the player's position": bool(
                re.search(r"^out = -?[\d.]+ -?[\d.]+ -?[\d.]+$", a[11], re.MULTILINE)
            ),
            "sdk nodes: a class with member objects is refused": "member objects" in a[12]
            and a[12].startswith("error"),
        }
        | sdk2_checks(sk)
        | sdk3_checks(sk)
    )


def timers_ok(on: str) -> bool:
    """svc_a's timers: the game's main thread's a frame or more on, the Mac's 30 ms or more after, one cancelled."""
    return (
        bool(re.search(r"svc_a: delay ran on the frame's thread, [1-9]\d* frames on", on))
        and bool(re.search(r"svc_a: delay on the Mac's main thread ran after (3\d|[4-9]\d|\d{3,}) ms", on))
        and "svc_a: delays 1 1, cancelled 1" in on
    )


def sdk_checks(text: str, out: Path) -> dict[str, bool]:
    """The loader's services (sdk_phase)."""
    on, a_out, b_out = (
        between(text, "sdk_in", "sdk_a_out"),
        between(text, "sdk_a_out", "sdk_b_out"),
        between(text, "sdk_b_out", "sdk_end"),
    )
    sk: dict[str, str] = json.loads((out / "sdk.json").read_text()) if (out / "sdk.json").exists() else {}
    sk["romfs msg"] = romfs_msg() if sk else ""
    frames = counts(on, r"svc_a: frames (\d+),")
    prefixes, postfixes = counts(on, r"svc_a: frames \d+, prefixes (\d+)"), counts(on, r"svc_b: postfixes (\d+)")
    later = counts(a_out, r"svc_b: postfixes (\d+)")
    return {
        "sdk: sym and find agree on the frame function": f"svc_a: sym main+{FRAME_FN:#x}, find main+{FRAME_FN:#x}"
        in on,
        "sdk: game-thread work ran in order on the frame's thread": on.find("svc_a: work one ran on the frame's thread")
        < on.find("svc_a: work two ran on the frame's thread")
        and "svc_a: work one ran on the frame's thread" in on,
        "sdk: a frame handler once a frame": len(frames) > 1 and frames[-1] - frames[-2] in FRAME_COUNTS,
        "sdk gd.fake: a script's int and string fields read back as faked, then the game's own": bool(
            re.search(r"pouch: fake 1 (-?\d+) -> 77 Weapon_Bow_001 -> \1 (?!Weapon_Bow_001\b)\S+", text)
        ),
        "sdk: timers (delay) on the game's main thread a frame on, on the Mac's in time, one cancelled": timers_ok(on)
        and "a cancelled delay ran" not in text,
        "sdk: a surface call to another library": "svc_b: test.add(2, 3) = 5" in on,
        "sdk: an event to another library": "svc_a: event svc_ping: hello" in on,
        "sdk: a socket request answered by a library": sk.get("svc hello", "").startswith("svc_a: svc hello: frames ")
        and sk.get("svc hello", "").endswith("ok\n"),
        "sdk: two libraries chained on one function (prefix, postfix)": (
            f"patches main+{FRAME_FN:#x} hook: svc_a/svc_a, svc_b/svc_b (postfix)" in on
            and bool(prefixes)
            and prefixes[-1] > 0
            and bool(postfixes)
            and postfixes[-1] > 0
        ),
        "sdk: the provider out, its surface answers 0 and the other's postfix goes on": (
            "svc_b: test.add(2, 3) = 0" in a_out
            and len(later) > 1
            and later[-1] > later[0]
            and f"main+{FRAME_FN:#x} {FRAME_WORD:08x}" not in a_out
        ),
        "sdk: both out, the function the game's own again": f"main+{FRAME_FN:#x} {FRAME_WORD:08x}" in b_out,
        **native_checks(sk),
        **tag_checks(sk),
        **menu_icon_checks(sk),
        **node_call_checks(on),
    }


NODE_C = re.compile(
    r"svc_a: node pos -?\d+ -?\d+ -?\d+ valid 1 read 1, name Weapon_Bow_001 1, "
    r"a vec3 as an int 0 \(QueryGetResidentPlayerPos: Pos is of another type\)"
)


def node_call_checks(on: str) -> dict[str, bool]:
    """The nodes as calls (the surface "nodes"): svc_a's from C, tests/scripts/nodes.ts' from a script."""
    js = "script nodes.ts: nodes: "
    return {
        "sdk nodes as calls, C: a vec3 and a bool read, a string in and out, a vec3 read as an int refused": bool(
            NODE_C.search(on)
        ),
        "sdk nodes as calls, scripts: Pos as [x, y, z] where game.player.pos is, IsValid, ok": (
            f"{js}pos true near true valid true ok true" in on
        ),
        "sdk nodes as calls, scripts: an enum by member, a string out, one with spaces in, game.node, game.seq": (
            f'{js}enum 4, string "Weapon_Bow_001", spaced "" true, node true true, seq true' in on
        ),
        "sdk nodes as calls, scripts: no such node, a missing input, a wrong type or member, a refused class thrown": (
            f"{js}no such: game.query.NoSuchThing: no such node" in on
            and f"{js}no input: game.query.BSAGetActionVerbID: Nope is not one of its inputs" in on
            and f"{js}wrong type: game.query.BSAGetActionVerbID: ActionVerb takes a member's name or a number" in on
            and f"{js}no member: QueryBSAGetActionVerbID: ActionVerb takes a member of ActionVerb" in on
            and f"{js}refused: QueryBancGetCurrentNormalizedBancName: it has member objects" in on
        ),
        "sdk nodes as calls, scripts: game.execute's then, once the node is done": bool(
            re.search(rf"{re.escape(js)}then (success|failure)", on)
        ),
        "sdk nodes, the kinds found by shape: a misspelt Query, a Trigger's flag, a Hold held till stopped": bool(
            re.search(rf"{re.escape(js)}misspelt query true \d\.\d\d, trigger true, hold once: \S+ a Hold node", on)
        )
        and bool(re.search(rf"{re.escape(js)}trigger added 3, hold held ([01]?\d|2[0-3]):[0-5]?\d, stopped 1", on)),
        "sdk game.data: a bow's life as gd reads it, the bows' array, a flag and an enum written back": bool(
            GAME_DATA.search(on)
        ),
    }


GAME_DATA = re.compile(
    r"script data\.ts: data: life same true, length 14, names (\d+) = \1, enum \w+ kept true, keys true, "
    r"unknown undefined, struct write threw\n(?:.*\n)*?.*script data\.ts: data: written true, put back true"
)
