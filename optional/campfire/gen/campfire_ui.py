#!/usr/bin/env python3.14
"""Build a private campfire event overlay for equipped gear and five-arrow bundles.
Only run with explicit source and output directories."""
from __future__ import annotations

import argparse
import struct
import sys
from collections.abc import Callable
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/re"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))  # romfs.py, layout.py, msbt.py, evfl.py
import evfl
import layout
import msbt
import romfs
import romfs_mod

FLOWCHART = "Event/EventFlow/DmF_SY_Camp.101.bfevfl.zs"  # EventFlowFileEntry: DmF_SY_Camp's current version
MESSAGES = "EventFlowMsg/DmF_SY_Camp.msbt"
PROMPTS, PROMPT = "LayoutMsg/DoCommand_00.msbt", "0008"  # "Sit": KillTime's only (left the game's own)
PROMPT_LABEL = "0099"  # "Use Campfire": mods/campfire.c gives the prompt this label while on (4 characters, as the
# game's own: the prompt keeps its label in a short game data string, and a longer one was cut there)
OLD_PROMPT_LABELS = ("Zonai_UseCampfire",)  # an earlier install's prompt label, taken out with this one
MESSAGE_ID = "EventFlowMsg/DmF_SY_Camp:"
SIGNAL = "SimpleIntForMessage"  # game data the event and mods/campfire.c talk through
REQUEST = -7311  # SimpleIntForMessage while the event waits for a repair (mods/campfire.c's REQUEST)
ASK, ON_ANSWER = -7310, -7309  # the event's question whether its menu is on, the mod's answer while switched on
WAIT = 10  # frames the event waits for the mod's answer (it answers the next frame, the game applies it the one after)
ASK_WAIT = 6  # frames the event waits for the switch's answer before its menu (none: the game's own talk)
CRAFT_REQUEST, CRAFTED, NO_WOOD, NO_ROOM = -7302, -7303, -7304, -7305  # Craft Arrows: asked, and mods/campfire.c's
# answers (a wood made into 5 arrows by the game's pouch, no wood, no room for 5 more arrows)
NEVER_MIND = 1003  # the event's own "Never mind." (EventFlowMsg/DmF_SY_Camp 1003)
GEAR_CHOICES = (2003, 2004, 2005)
GEAR_REQUESTS = (REQUEST, -7313, -7314)
GEAR_LABELS = {
    "en": ("Melee weapon", "Bow", "Shield"),
    "de": ("Nahkampfwaffe", "Bogen", "Schild"),
    "fr": ("Arme de mêlée", "Arc", "Bouclier"),
    "es": ("Arma cuerpo a cuerpo", "Arco", "Escudo"),
    "it": ("Arma da mischia", "Arco", "Scudo"),
    "nl": ("Slagwapen", "Boog", "Schild"),
    "pt": ("Arma corpo a corpo", "Arco", "Escudo"),
    "ru": ("Оружие ближнего боя", "Лук", "Щит"),
    "ja": ("近接武器", "弓", "盾"),
    "ko": ("근접 무기", "활", "방패"),
    "cn": ("近战武器", "弓", "盾"),
    "tw": ("近戰武器", "弓", "盾"),
}
CHOICES = (2000, 2001, 2002)  # Rest, Repair Gear, Craft Arrows
REST, REPAIR, CRAFT, LEAVE = range(4)  # the menu's choices, by EventQueryTalkChoice4's answer

# each language's texts: the prompt, the menu, its three choices, then the answers ({n}: the repaired count)
KEYS = (
    "prompt",
    "menu",
    "rest",
    "repair",
    "craft",
    "repaired",
    "fine",
    "off",
    "no_wood",
    "full",
    "crafted",
    "craft_off",
)
TEXTS = {
    "en": (
        "Use Campfire",
        "What would you like to do?",
        "Rest",
        "Repair Gear",
        "Craft 5 Arrows",
        "Gear repaired: {n}",
        "Your gear doesn't need any repairs.",
        "Your gear can't be repaired right now.",
        "You don't have any wood.",
        "You need room for 5 arrows.",
        "You crafted 5 arrows from 1 wood.",
        "Arrows can't be crafted right now.",
    ),
    "de": (
        "Lagerfeuer nutzen",
        "Was möchtest du tun?",
        "Ausruhen",
        "Ausrüstung reparieren",
        "5 Pfeile herstellen",
        "Ausrüstung repariert: {n}",
        "Deine Ausrüstung muss nicht repariert werden.",
        "Die Ausrüstung kann gerade nicht repariert werden.",
        "Du hast kein Holzbündel.",
        "Du brauchst Platz für 5 Pfeile.",
        "Aus 1 Holzbündel hast du 5 Pfeile hergestellt.",
        "Pfeile können gerade nicht hergestellt werden.",
    ),
    "fr": (
        "Utiliser le feu",
        "Que voulez-vous faire{sp}?",
        "Se reposer",
        "Réparer l'équipement",
        "Fabriquer 5 flèches",
        "Équipement réparé{sp}: {n}",
        "Votre équipement n'a pas besoin d'être réparé.",
        "Impossible de réparer l'équipement pour le moment.",
        "Vous n'avez pas de fagot de bois.",
        "Il faut de la place pour 5 flèches.",
        "Vous avez fabriqué 5 flèches avec 1 fagot de bois.",
        "Impossible de fabriquer des flèches pour le moment.",
    ),
    "es": (
        "Usar la hoguera",
        "¿Qué quieres hacer?",
        "Descansar",
        "Reparar el equipo",
        "Fabricar 5 flechas",
        "Equipo reparado: {n}",
        "Tu equipo no necesita reparaciones.",
        "Ahora no se puede reparar el equipo.",
        "No tienes ningún montón de leña.",
        "Necesitas espacio para 5 flechas.",
        "Has fabricado 5 flechas con 1 montón de leña.",
        "Ahora no se pueden fabricar flechas.",
    ),
    "it": (
        "Usa il falò",
        "Cosa vuoi fare?",
        "Riposa",
        "Ripara l'equipaggiamento",
        "Crea 5 frecce",
        "Equipaggiamento riparato: {n}",
        "Il tuo equipaggiamento non ha bisogno di riparazioni.",
        "Al momento non è possibile riparare l'equipaggiamento.",
        "Non hai fasci di legna.",
        "Serve spazio per 5 frecce.",
        "Hai creato 5 frecce con 1 fascio di legna.",
        "Al momento non è possibile creare frecce.",
    ),
    "nl": (
        "Kampvuur gebruiken",
        "Wat wil je doen?",
        "Rusten",
        "Uitrusting repareren",
        "5 pijlen maken",
        "Uitrusting gerepareerd: {n}",
        "Je uitrusting hoeft niet gerepareerd te worden.",
        "Je uitrusting kan nu niet gerepareerd worden.",
        "Je hebt geen houtbundel.",
        "Je hebt ruimte nodig voor 5 pijlen.",
        "Je hebt 5 pijlen gemaakt van 1 houtbundel.",
        "Er kunnen nu geen pijlen gemaakt worden.",
    ),
    "ru": (
        "У костра",  # noqa: RUF001 (Russian: a Cyrillic U)
        "Что будем делать?",
        "Отдохнуть",
        "Починить снаряжение",
        "Сделать 5 стрел",
        "Починено предметов: {n}",
        "Снаряжение не нуждается в починке.",
        "Сейчас починить снаряжение нельзя.",
        "У вас нет дров.",  # noqa: RUF001 (Russian: a Cyrillic U)
        "Нужно место для 5 стрел.",
        "Из 1 вязанки дров сделаны 5 стрел.",
        "Сейчас сделать стрелы нельзя.",
    ),
    "pt": (
        "Usar fogueira",
        "O que você quer fazer?",
        "Descansar",
        "Consertar equipamento",
        "Fazer 5 flechas",
        "Equipamentos consertados: {n}",
        "Seu equipamento não precisa de conserto.",
        "Não é possível consertar o equipamento agora.",
        "Você não tem madeira.",
        "Você precisa de espaço para 5 flechas.",
        "Você fez 5 flechas com 1 madeira.",
        "Não é possível fazer flechas agora.",
    ),
    "ja": (
        "たき火を使う",
        "なにをしよう？",  # noqa: RUF001 (Japanese: its own question mark, as the game's texts)
        "ひまをつぶす",
        "装備を修理する",
        "矢を5本作る",
        "{n}個の装備を修理した",
        "修理が必要な装備はない",
        "いまは 装備を修理できない",
        "薪の束を 持っていない",
        "矢を5本持てる空きが必要だ",
        "薪の束 1つで 矢を5本 作った",
        "いまは 矢を作れない",
    ),
    "ko": (
        "모닥불 사용",
        "무엇을 할까?",
        "시간 때우기",
        "장비 수리",
        "화살 5개 만들기",
        "장비 {n}개를 수리했다",
        "수리할 장비가 없다",
        "지금은 장비를 수리할 수 없다",
        "장작 묶음이 없다",
        "화살 5개를 넣을 공간이 필요하다",
        "장작 묶음 1개로 화살 5개를 만들었다",
        "지금은 화살을 만들 수 없다",
    ),
    "cn": (
        "使用篝火",
        "你想做什么？",  # noqa: RUF001 (Chinese: its own question mark, as the game's texts)
        "消磨时间",
        "修理装备",
        "制作5支箭",
        "修理了{n}件装备。",
        "没有需要修理的装备。",
        "现在无法修理装备。",
        "没有木柴捆。",
        "需要能容纳5支箭的空间。",
        "用1个木柴捆制作了5支箭。",
        "现在无法制作箭。",
    ),
    "tw": (
        "使用篝火",
        "你想做什麼？",  # noqa: RUF001 (Chinese: its own question mark, as the game's texts)
        "消磨時間",
        "修理裝備",
        "製作5支箭",
        "修理了{n}件裝備。",
        "沒有需要修理的裝備。",
        "現在無法修理裝備。",
        "沒有木柴捆。",
        "需要能容納5支箭的空間。",
        "用1個木柴捆製作了5支箭。",
        "現在無法製作箭。",
    ),
}
LANGUAGES = {  # a message pack's language (its name's first four letters) to its texts
    **dict.fromkeys(("USen", "EUen"), "en"),
    **dict.fromkeys(("USfr", "EUfr"), "fr"),
    **dict.fromkeys(("USes", "EUes"), "es"),
    "EUde": "de",
    "EUit": "it",
    "EUnl": "nl",
    "EUru": "ru",
    "USpt": "pt",
    "JPja": "ja",
    "KRko": "ko",
    "CNzh": "cn",
    "TWzh": "tw",
}
LABELS = {  # the answers' labels in EventFlowMsg/DmF_SY_Camp
    "menu": "Zonai_Campfire_Menu",
    "repaired": "Zonai_Campfire_Repaired",
    "fine": "Zonai_Campfire_RepairNone",
    "off": "Zonai_Campfire_RepairOff",
    "no_wood": "Zonai_Campfire_NoWood",
    "full": "Zonai_Campfire_ArrowsFull",
    "crafted": "Zonai_Campfire_Crafted",
    "craft_off": "Zonai_Campfire_CraftOff",
}


# ---- the messages ----
def number_tag(name: str) -> bytes:
    """The game's tag for a game data int in a talk ({2.14}: its name, then ff ff 00 cd, as the talks have it)."""
    raw = name.encode("utf-16-le")
    return struct.pack("<5H", 0x0E, 2, 14, 2 + len(raw) + 4, len(raw)) + raw + b"\xff\xff\x00\xcd"


def raw_text(text: str) -> bytes:
    """A text as a message's raw text, {n} as the repaired count's tag."""
    head, _, tail = text.partition("{n}")
    body = head.encode("utf-16-le") + (number_tag(SIGNAL) + tail.encode("utf-16-le") if _ else b"")
    return body + b"\0\0"


def texts(pack: str) -> dict[str, str]:
    """A message pack's texts by key, in its language (English for one not listed)."""
    lang = Path(pack).name[:4]
    sp = " " if lang == "EUfr" else ""  # Europe's French spaces its "?" and ":", America's does not
    return {k: t.replace("{sp}", sp) for k, t in zip(KEYS, TEXTS[LANGUAGES.get(lang, "en")])}


def labels() -> list[str]:
    """Every label this mod adds to EventFlowMsg/DmF_SY_Camp (DoCommand_00's PROMPT_LABEL besides)."""
    return [f"{c:04d}" for c in (*CHOICES, *GEAR_CHOICES)] + list(LABELS.values())


def with_messages(pack: str, data: bytes, aligns: dict[str, int]) -> bytes:
    """A message pack with the mod's messages and prompt, in its language (aligns: the game's pack's)."""
    files, _, start = layout.sarc_read(data)
    t = texts(pack)
    m = msbt.read(files[MESSAGES])
    for choice, key in zip(CHOICES, ("rest", "repair", "craft")):
        m.add(f"{choice:04d}", raw_text(t[key]))
    for choice, text in zip(GEAR_CHOICES, GEAR_LABELS[LANGUAGES.get(Path(pack).name[:4], "en")]):
        if str(choice) in m.labels():
            raise ValueError("Gear choice collision")
        m.add(str(choice), raw_text(text))
    for key, label in LABELS.items():
        m.add(label, raw_text(t[key]))
    files[MESSAGES] = msbt.write(m)
    prompts = msbt.read(files[PROMPTS])
    prompts.add(PROMPT_LABEL, raw_text(t["prompt"]))
    files[PROMPTS] = msbt.write(prompts)
    return layout.sarc_write(files, aligns, start)


def without_messages(base: bytes, data: bytes, aligns: dict[str, int]) -> bytes:
    """A message pack with the mod's messages taken out and the prompt as base has it (the pack the mods build on)."""
    files, _, start = layout.sarc_read(data)
    m = msbt.read(files[MESSAGES])
    for label in labels():
        m.remove(label)
    files[MESSAGES] = msbt.write(m)
    prompts = msbt.read(files[PROMPTS])
    for label in (PROMPT_LABEL, *OLD_PROMPT_LABELS):
        prompts.remove(label)
    prompts.add(PROMPT, msbt.read(layout.sarc_read(base)[0][PROMPTS]).text(PROMPT))  # an older install's "Sit" back
    files[PROMPTS] = msbt.write(prompts)
    return layout.sarc_write(files, aligns, start)


# ---- the flowchart ----
def find(ev: evfl.Evfl, what: str, test: Callable[[evfl.Event], bool]) -> int:
    """The one event test holds for.

    Raises:
        EvflError: none, or several: not the flowchart this mod knows.

    """
    found = [i for i, e in enumerate(ev.events) if test(e)]
    if len(found) != 1:
        msg = f"DmF_SY_Camp: {len(found)} events for {what}, one expected: not the flowchart this mod knows"
        raise evfl.EvflError(msg)
    return found[0]


def uses(ev: evfl.Evfl, e: evfl.Event, name: str) -> bool:
    """Whether an event is an action or a switch of this name."""
    if e.kind not in {evfl.ACTION, evfl.SWITCH}:
        return False
    a = ev.actors[e.actor]
    return (a.actions if e.kind == evfl.ACTION else a.queries)[e.item] == name


def says(ev: evfl.Evfl, e: evfl.Event, label: str) -> bool:
    """Whether an event is a talk of this message of the event's own."""
    return uses(ev, e, "EventTalk") and ev.params(e.params).get("MessageId") == MESSAGE_ID + label


def talk(
    base: dict[str, evfl.Value], label: str, choices: tuple[int, ...] = (), default: int = 0
) -> dict[str, evfl.Value]:
    """A talk's parameters: the event's own talk's, with this message and these choices (default: the cursor's)."""
    p = dict(base, MessageId=MESSAGE_ID + label, ChoiceNumber=len(choices), ChoiceDefaultNo=default, ChoiceCancelNo=0)
    for k in range(4):
        p[f"ChoiceLabel{k + 1}"] = choices[k] if k < len(choices) else 0
    return p


class Menu:
    """The menu added to a DmF_SY_Camp flowchart: its events made from the leaves up, each one's next made first."""

    def __init__(self, ev: evfl.Evfl) -> None:
        """The flowchart's own events the menu joins: its rest talk, its clock before it, its Never mind's end."""
        self.ev = ev
        self.rest = find(ev, "the rest talk", lambda e: says(ev, e, "Comment_01"))
        hint = find(ev, "the hint talk", lambda e: says(ev, e, "Comment_00"))
        self.clock = find(ev, "the clock", lambda e: uses(ev, e, "EventTriggerSetDisplayTime") and e.next == self.rest)
        self.leave = dict(ev.events[ev.events[self.rest].next].cases)[LEAVE]
        self.choice_talk, self.text_talk = ev.params(ev.events[self.rest].params), ev.params(ev.events[hint].params)
        self.pick = ev.add_switch("GameSystemActor", "EventQueryTalkChoice4", {}, {})
        self.menus = [  # the cursor on Rest, Repair Gear, Craft Arrows
            ev.add_action(
                "SystemTextNPC",
                "EventTalk",
                talk(self.choice_talk, LABELS["menu"], (*CHOICES, NEVER_MIND), d),
                self.pick,
            )
            for d in range(3)
        ]

    def say(self, key: str, back: int) -> int:
        """A talk of one of the answers, then the menu again (its cursor on back)."""
        return self.ev.add_action("SystemTextNPC", "EventTalk", talk(self.text_talk, LABELS[key]), self.menus[back])

    def signal_is(self, value: int, no: int, yes: int) -> int:
        """A switch on SimpleIntForMessage being value."""
        p: dict[str, evfl.Value] = {"GameDataName": SIGNAL, "Index": -1, "Value": value}
        return self.ev.add_switch("GameDataActor", "EventQueryIsGameDataInt", p, {0: no, 1: yes})

    def signal_set(self, value: int, nxt: int) -> int:
        """SimpleIntForMessage set to value, then nxt."""
        p: dict[str, evfl.Value] = {"GameDataName": SIGNAL, "Index": -1, "Value": value}
        return self.ev.add_action("GameDataActor", "EventTriggerSetGameDataInt", p, nxt)

    def gate(self) -> int:
        """The switch asked as the event starts: its first event.

        ASK written, ASK_WAIT frames, then answered (ON_ANSWER): the menu; unanswered: SimpleIntForMessage put back
        to 0 and the event's own rest talk, as the game has it.
        """
        answered = self.signal_is(ON_ANSWER, self.signal_set(0, self.rest), self.menus[REST])
        wait = self.ev.add_action("GameSystemActor", "EventWait", {"IsWaitEnd": True, "Frames": ASK_WAIT}, answered)
        return self.signal_set(ASK, wait)

    def equipment(self) -> int:
        pick = self.ev.add_switch("GameSystemActor", "EventQueryTalkChoice4", {}, {})
        self.ev.events[pick].cases = [(i, self.repair(v)) for i, v in enumerate(GEAR_REQUESTS)]
        self.ev.events[pick].cases.append((LEAVE, self.menus[REPAIR]))
        params = talk(self.choice_talk, LABELS["menu"], (*GEAR_CHOICES, NEVER_MIND), 0)
        return self.ev.add_action("SystemTextNPC", "EventTalk", params, pick)

    def repair(self, request: int) -> int:
        """Only an explicit 1 means success. Allow the native weapon actor to settle."""
        off = self.signal_set(0, self.say("off", REPAIR))
        done = self.signal_is(1, off, self.say("repaired", REPAIR))
        wait = off
        for _ in range(48):
            check = self.signal_is(request, done, wait)
            wait = self.ev.add_action("GameSystemActor", "EventWait", {"IsWaitEnd": True, "Frames": 8}, check)
        return self.signal_set(request, wait)

    def craft(self) -> int:
        """Craft Arrows: its first event.

        CRAFT_REQUEST written, WAIT frames, then mods/campfire.c's answer said: CRAFTED (a wood made into 5 arrows by
        the game's pouch), NO_WOOD, NO_ROOM; none: the request taken back, it cannot be done now.
        """
        unanswered = self.signal_set(0, self.say("craft_off", CRAFT))
        room = self.signal_is(NO_ROOM, unanswered, self.say("full", CRAFT))
        wood = self.signal_is(NO_WOOD, room, self.say("no_wood", CRAFT))
        made = self.signal_is(CRAFTED, wood, self.say("crafted", CRAFT))
        wait = self.ev.add_action("GameSystemActor", "EventWait", {"IsWaitEnd": True, "Frames": WAIT}, made)
        return self.signal_set(CRAFT_REQUEST, wait)

    def join(self) -> None:
        """The menu's choices to their events, and the clock to the menu."""
        ev = self.ev
        ev.events[self.pick].cases = [
            (REST, self.rest),
            (REPAIR, self.equipment()),
            (CRAFT, self.craft()),
            (LEAVE, self.leave),
        ]
        ev.events[self.clock].next = self.gate()


def flowchart(data: bytes) -> bytes:
    """DmF_SY_Camp with the menu: its clock's event leads to the menu, the menu's Rest to the event's own talk."""
    ev = evfl.Evfl(data)
    Menu(ev).join()
    return ev.build()


# ---- check: the files judged without the game ----
Answer = Callable[[str, "dict[str, evfl.Value]"], int]  # a query's answer from its name and parameters


def walk(ev: evfl.Evfl, picks: list[int], answer: Answer, stops: dict[int, str]) -> list[str]:
    """The event's path from its entry, as the event would take it.

    Each talk (its label; a choice's cursor and pick), each pouch and game data action, till a stop (the game's own
    rest, its end) or the event's end.

    Raises:
        EvflError: a fork, or a path that does not end.

    """
    trace: list[str] = []
    i, chosen, left = ev.entries[0].main, -1, list(picks)
    for _ in range(len(ev.events) * 4):
        if i in stops or i == evfl.NONE:
            return [*trace, stops.get(i, "end")]
        e = ev.events[i]
        if e.kind == evfl.SWITCH:
            query = ev.actors[e.actor].queries[e.item]
            value = chosen if query.startswith("EventQueryTalkChoice") else answer(query, ev.params(e.params))
            i = dict(e.cases)[value]
            continue
        if e.kind == evfl.FORK:
            msg = "a fork before the menu"
            raise evfl.EvflError(msg)
        if e.kind == evfl.ACTION:
            a, p = ev.actors[e.actor], ev.params(e.params)
            if a.actions[e.item] == "EventTalk":
                label = str(p["MessageId"]).rsplit(":", 1)[-1]
                chosen = left.pop(0) if p["ChoiceNumber"] else -1
                trace.append(f"{label} {p['ChoiceDefaultNo']}>{chosen}" if p["ChoiceNumber"] else label)
            elif a.name == "GameDataActor":
                trace.append(f"{p.get('Actor', p.get('GameDataName'))} {p.get('Num', p.get('Value'))}")
        i = e.next
    msg = "a path that does not end"
    raise evfl.EvflError(msg)


def answers(signal: int = 0, craft: int = CRAFTED, first: int = 0, *, on: bool = True) -> Answer:
    """A scenario's answers to the event's queries.

    SimpleIntForMessage after a repair's wait (signal) and after a craft's (craft: mods/campfire.c's answer), the
    hint, the switch (on: the mod answers the event's ASK).
    """

    def answer(query: str, p: dict[str, evfl.Value]) -> int:
        value = p.get("Value")
        if query == "EventQueryIsGameDataInt" and value == ON_ANSWER:
            return int(on)
        if query == "EventQueryIsGameDataInt" and value in {CRAFTED, NO_WOOD, NO_ROOM}:
            return int(craft == value)
        return {"EventQueryIsGameDataInt": int(signal == value), "EventQueryIsGameDataBool": first}.get(query, 0)

    return answer


MENU = LABELS["menu"]
REQUESTED, ASKED, TAKEN_BACK = f"{SIGNAL} {REQUEST}", f"{SIGNAL} {ASK}", f"{SIGNAL} 0"
CRAFTING = f"{SIGNAL} {CRAFT_REQUEST}"
SCENARIOS: list[tuple[str, list[int], Answer, list[str]]] = [  # what, the picks, the answers, the whole path
    ("Cancel category", [REPAIR, LEAVE, LEAVE], answers(),
     [ASKED, f"{MENU} 0>1", f"{MENU} 0>3", f"{MENU} 1>3", "the game's end"]),
    *((f"Gear {i}", [REPAIR, i, LEAVE], answers(signal=1),
       [ASKED, f"{MENU} 0>1", f"{MENU} 0>{i}", f"{SIGNAL} {v}", LABELS["repaired"], f"{MENU} 1>3", "the game's end"])
      for i, v in enumerate(GEAR_REQUESTS[1:], 1)),
    ("on, Rest: the game's own", [REST], answers(), [ASKED, f"{MENU} 0>0", "the game's rest"]),
    ("on, Never mind: the game's end", [LEAVE], answers(), [ASKED, f"{MENU} 0>3", "the game's end"]),
    (
        "off: no menu, the game's own talk",
        [],
        answers(on=False),
        [ASKED, TAKEN_BACK, "the game's rest"],
    ),
    (
        "Repair Gear, one repaired",
        [REPAIR, 0, LEAVE],
        answers(signal=1),
        [ASKED, f"{MENU} 0>1", f"{MENU} 0>0", REQUESTED, LABELS["repaired"], f"{MENU} 1>3", "the game's end"],
    ),
    (
        "Repair Gear, rejected",
        [REPAIR, 0, LEAVE],
        answers(signal=0),
        [ASKED, f"{MENU} 0>1", f"{MENU} 0>0", REQUESTED, TAKEN_BACK, LABELS["off"], f"{MENU} 1>3", "the game's end"],
    ),
    (
        "Repair Gear unanswered (the library out): the request taken back",
        [REPAIR, 0, LEAVE],
        answers(signal=REQUEST),
        [ASKED, f"{MENU} 0>1", f"{MENU} 0>0", REQUESTED, TAKEN_BACK, LABELS["off"], f"{MENU} 1>3", "the game's end"],
    ),
    (
        "Craft Arrows, twice",
        [CRAFT, CRAFT, LEAVE],
        answers(),
        [
            ASKED,
            f"{MENU} 0>2",
            CRAFTING,
            LABELS["crafted"],
            f"{MENU} 2>2",
            CRAFTING,
            LABELS["crafted"],
            f"{MENU} 2>3",
            "the game's end",
        ],
    ),
    (
        "Craft Arrows, no wood",
        [CRAFT, REST],
        answers(craft=NO_WOOD),
        [ASKED, f"{MENU} 0>2", CRAFTING, LABELS["no_wood"], f"{MENU} 2>0", "the game's rest"],
    ),
    (
        "Craft Arrows, no room",
        [CRAFT, LEAVE],
        answers(craft=NO_ROOM),
        [ASKED, f"{MENU} 0>2", CRAFTING, LABELS["full"], f"{MENU} 2>3", "the game's end"],
    ),
    (
        "Craft Arrows unanswered (the library out): the request taken back",
        [CRAFT, LEAVE],
        answers(craft=CRAFT_REQUEST),
        [ASKED, f"{MENU} 0>2", CRAFTING, TAKEN_BACK, LABELS["craft_off"], f"{MENU} 2>3", "the game's end"],
    ),
    (
        "the first time: the game's hint, then the menu",
        [LEAVE],
        answers(first=1),
        ["Comment_00", "FireWood_First True", ASKED, f"{MENU} 0>3", "the game's end"],
    ),
    (
        "the first time, off: the game's hint, then its own talk",
        [],
        answers(first=1, on=False),
        ["Comment_00", "FireWood_First True", ASKED, TAKEN_BACK, "the game's rest"],
    ),
]


def check_flowchart(game: bytes) -> dict[str, bool]:
    """The built flowchart: each scenario's path, the game's own events kept, every index within the file."""
    ev, old = evfl.Evfl(flowchart(game)), evfl.Evfl(game)
    menu = Menu(evfl.Evfl(game))
    stops = {menu.rest: "the game's rest", menu.leave: "the game's end"}
    out = {}
    for what, picks, answer, path in SCENARIOS:
        trace = walk(ev, picks, answer, stops)
        out[what] = trace == path
        if not out[what]:
            print(f"  {what}: {trace}")
    rows, was = evfl.event_rows(ev)[: len(old.events)], evfl.event_rows(old)
    ask = ev.events[menu.clock].next
    was[menu.clock] = (*was[menu.clock][:2], ask, *was[menu.clock][3:])
    asks = uses(ev, ev.events[ask], "EventTriggerSetGameDataInt") and ev.params(ev.events[ask].params)["Value"] == ASK
    out["the game's own events as they were (the clock to the switch's question)"] = rows == was and asks
    out["the game's actors as they were (new actions after theirs)"] = all(
        a.actions[: len(b.actions)] == b.actions and a.queries[: len(b.queries)] == b.queries
        for a, b in zip(ev.actors, old.actors)
    )
    n = len(ev.events)
    out["every next and case an event"] = all(
        (e.next == evfl.NONE or e.next < n) and all(c < n for _, c in e.cases) for e in ev.events
    )
    return out


def talk_labels(ev: evfl.Evfl) -> set[str]:
    """Every label of DmF_SY_Camp's messages the flowchart's talks show (their messages and choices)."""
    out = set()
    for e in ev.events:
        if uses(ev, e, "EventTalk"):
            p = ev.params(e.params)
            out.add(str(p["MessageId"]).rsplit(":", 1)[-1])
            count = p["ChoiceNumber"]
            labels = [p[f"ChoiceLabel{k + 1}"] for k in range(count if isinstance(count, int) else 0)]
            out |= {f"{c:04d}" for c in labels if isinstance(c, int)}
    return out


def check_messages(rom: romfs.Rom, shown: set[str]) -> dict[str, bool]:
    """Each language's pack, judged.

    Every message the flowchart shows there, the prompt, the mod taken out the game's own again, and beside
    bow_fuse_ui.py's message either one taken out leaving the other.
    """
    import bow_fuse_ui  # noqa: PLC0415 (the other RomFS mod sharing the packs: only the check builds its part)

    out = {}
    for pack in packs(rom):
        lang, game = Path(pack).name[:4], rom.read(pack)
        aligns = layout.sarc_read(game)[1]
        built = with_messages(pack, game, aligns)
        files = layout.sarc_read(built)[0]
        have = msbt.read(files[MESSAGES]).labels()
        prompts, game_prompts = msbt.read(files[PROMPTS]), msbt.read(layout.sarc_read(game)[0][PROMPTS])
        prompt = prompts.text(PROMPT_LABEL) == raw_text(texts(pack)["prompt"])
        prompt = prompt and prompts.text(PROMPT) == game_prompts.text(PROMPT)  # "Sit" the game's own
        repaired = number_tag(SIGNAL) in msbt.read(files[MESSAGES]).text(LABELS["repaired"])
        out[f"{lang}: every message the menu shows, its prompt (the game's Sit kept), the count's tag"] = (
            shown <= set(have) and prompt and repaired
        )
        out[f"{lang}: taken out, the game's pack again"] = without_messages(game, built, aligns) == game
        fused = bow_fuse_ui.pack(pack, game, aligns)
        both = with_messages(pack, fused, aligns)
        out[f"{lang}: beside the bow fuse's, either taken out leaves the other"] = (
            without_messages(game, both, aligns) == fused and bow_fuse_ui.strip(both, aligns) == built
        )
    return out


def member(rom: romfs.Rom, pack: str, name: str) -> bytes:
    """A pack's member's bytes (b"" for none)."""
    data = rom.read(pack)
    at = romfs.sarc_members(data).get(name)
    return data[at[0] : at[1]] if at else b""


def check_fires(rom: romfs.Rom) -> dict[str, bool]:
    """The fires that start the event, judged.

    The world's and those a player lights from wood (and a cooking pot over one) start DmF_SY_Camp, their prompt
    KillTime's (LayoutMsg/DoCommand_00 0008, the only one main shows it for).
    """
    out = {}
    killtime = "Attention/ClientParam/FireWood_KillTime.game__attention__ClientParam.bgyml"
    for actor in ("FireWood", "FireWoodFromBundle", "FireWoodFromBundleBurnedByBoostedFire"):
        pack = f"Pack/Actor/{actor}.pack.zs"
        starts = b"DmF_SY_Camp" in member(rom, pack, "AI/FireWood.root.ainb")
        out[f"{actor}: its AI starts DmF_SY_Camp, its prompt KillTime's"] = starts and b"KillTime" in member(
            rom, pack, killtime
        )
    cook = member(rom, "Pack/AI.Global.Product.140.pack.zs", "AI/CookingRequestEvent.module.ainb")
    out["a cooking pot over a fire: CookingRequestEvent starts DmF_SY_Camp"] = b"DmF_SY_Camp" in cook
    return out


def check(rom: romfs.Rom) -> int:
    """Everything judged, a line each (ok or FAIL): 0 when all is right, else 1."""
    game = rom.read(FLOWCHART)
    results = {
        **check_flowchart(game),
        **check_messages(rom, talk_labels(evfl.Evfl(flowchart(game)))),
        **check_fires(rom),
    }
    for what, ok in results.items():
        print(f"{'ok  ' if ok else 'FAIL'} {what}")
    bad = sum(not ok for ok in results.values())
    print(f"campfire_ui: {len(results) - bad} of {len(results)} right")
    return 1 if bad else 0


# ---- the files ----
def packs(rom: romfs.Rom) -> list[str]:
    """The game's message packs, one a language."""
    return sorted(p for p in rom.files if p.startswith("Mals/") and p.endswith(".sarc.zs"))


class Files:
    """The mod's files built from the game's (rom) and what the mods folder has."""

    def __init__(self, rom: romfs.Rom, base: Callable[[str], bytes] | None = None) -> None:
        """The game's RomFS; base: the file the mods build on (RomfsMod.base: the kept original, else the game's)."""
        self.rom, self.base = rom, base or rom.read
        self.bases: dict[str, bytes] = {}

    def base_of(self, path: str) -> bytes:
        """A pack the mods build on (read once)."""
        if path not in self.bases:
            self.bases[path] = self.base(path)
        return self.bases[path]

    def aligns(self, path: str) -> dict[str, int]:
        """A pack's members' alignments, as its base has them."""
        return layout.sarc_read(self.base_of(path))[1]

    def strip(self, path: str, data: bytes) -> bytes | None:
        """A message pack without the mod's messages (the flowchart is not shared: None)."""
        return None if path == FLOWCHART else without_messages(self.base_of(path), data, self.aligns(path))

    @staticmethod
    def is_ours(path: str, data: bytes) -> bool:
        """Whether a file already has the mod's change."""
        if path == FLOWCHART:
            return (MESSAGE_ID + LABELS["menu"]).encode() in data
        files = layout.sarc_read(data)[0]
        return MESSAGES in files and LABELS["menu"] in msbt.read(files[MESSAGES]).labels()

    def build(self, path: str, data: bytes) -> bytes:
        """A file with the mod's change."""
        return flowchart(data) if path == FLOWCHART else with_messages(path, data, self.aligns(path))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("romfs", type=Path)
    ap.add_argument("out", type=Path)
    args = ap.parse_args()
    rom = romfs.Rom(args.romfs)
    checks = check_flowchart(rom.read(FLOWCHART))
    print(checks)
    if not all(checks.values()):
        raise ValueError("flow verification failed")
    args.out.mkdir()
    mod = romfs_mod.RomfsMod(rom, args.out, Files.is_ours, None, args.out.parent / "originals")
    files = Files(rom, mod.base)
    paths = [FLOWCHART, *packs(rom)]
    sizes = {}
    for path in paths:
        data, dictionary = mod.source(path)
        built = files.build(path, data)
        mod.put(path, built, dictionary)
        sizes[path] = len(built)
    mod.sizes(sizes)
    print(len(paths), "event and message files")


if __name__ == "__main__":
    main()
