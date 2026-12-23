#!/usr/bin/env python3.14
"""Build a private campfire overlay: the event (Rest, Repair Gear, Craft Arrows), its talks, the texts the shop screen
shows for it, and the campfires' own goods: an arrow bundle for a bundle of wood, as the game's shops keep theirs.
Only run with explicit source and output directories."""

from __future__ import annotations

import argparse
import re
import struct
import sys
import zlib
from collections.abc import Callable
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/re"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))  # romfs.py, layout.py, msbt.py, evfl.py
import byml
import evfl
import layout
import msbt
import romfs
import romfs_mod
from words import WORDS

FLOWCHART = "Event/EventFlow/DmF_SY_Camp.101.bfevfl.zs"  # EventFlowFileEntry: DmF_SY_Camp's current version
MESSAGES = "EventFlowMsg/DmF_SY_Camp.msbt"
PROMPTS, PROMPT = "LayoutMsg/DoCommand_00.msbt", "0008"  # "Sit": KillTime's only (left the game's own)
PROMPT_LABEL = "0099"  # "Use Campfire": mods/campfire.c gives the prompt this label while on (4 characters, as the
# game's own: the prompt keeps its label in a short game data string, and a longer one was cut there)
OLD_PROMPT_LABELS = ("Zonai_UseCampfire",)  # an earlier install's prompt label, taken out with this one
MESSAGE_ID = "EventFlowMsg/DmF_SY_Camp:"
SIGNAL = "Goron_MiniGame_PayedFee"  # game data the event and menu.c talk through: only the Gorons' mini games' events
# use it, the game's code never does (re/event_signal.py). SimpleIntForMessage is written by every cell of the shop screen
# (menu.c's enum has the same numbers)
ASK, ON_ANSWER = -7310, -7309  # the event's question whether its menu is on, the mod's answer while switched on
PICK, CRAFT_REQUEST = -7321, -7322  # Repair Gear and Craft Arrows: asked again every few frames. Not an earlier build's
# numbers (-7311, -7302): its SDK repaired the equipped weapon and traded without a word
BUSY, DONE = -7323, -7324  # answered: its windows are up; over, back to the menu
PAGE, ANSWER = -7400, -7500  # a page of pages.h asked for (PAGE - its number), and what was chosen in it (ANSWER - it)
CHECKS = 5  # pages asked for in one go: seen in the game, 10 checks in a row work and the 11th ends the whole event;
# a wait of one frame does not part them, the WAIT between two questions does (a repair is asked about for minutes)
WAIT, TRIES = 8, 3  # frames between two questions, and questions in a row without an answer before it gives up
ASK_WAIT = 6  # frames the event waits for the switch's answer before its menu (none: the game's own talk)
# ---- the mod's pages (pages.h): the game's talks with values it reads as it draws them ----
# scratch of the game's shops and messages, never saved (SaveFileIndex -1; Shop_ScrapResultSub is, so it is not here)
NUMBERS = (
    *("SimpleIntForMessage2", "SimpleIntForMessage3", "WellCollectionReward", "Shop_PlacedItemStockNum"),
    *("Shop_SelectItemIndex", "Shop_SelectItemPrice", "Shop_SelectItemStockNum", "Shop_TradeItemNum"),
    *("Shop_TradeItemPaymentMaterialNum", "Shop_TradeItemPaymentMaterialTotalNum", "Shop_TradeItemPrice"),
)
NAMES = (
    "Shop_SelectItemName",
    "Shop_ScrapResultMain",
    "Shop_TradeItemPaymentMaterial",
    "MyHomeBuilder_Shop_SelectItemName",
)
P_CONFIRM, P_BARRED, P_CHANGED, P_REPAIRED, P_NOTHING, P_UNDONE, P_CHECK_GEAR = 0, 4, 10, 11, 13, 14, 15
P_TRADE, P_TRADE_CHANGED, P_NO_WOOD, P_NO_ROOM, P_STOCK_BUSY = 16, 17, 18, 19, 20
P_CRAFTED, P_NOT_CRAFTED, P_CHECK_STOCK = 21, 22, 23
C_BACK, C_REPAIR, C_CRAFT = 2211, 2212, 2213  # choices' labels
# ---- what the shop screen shows (shop.h) ----
SHOP_MESSAGES = "LayoutMsg/ShopMenu_00.msbt"
SHOP_PARAM = "Component/ShopParam/Zonai_Campfire.game__component__ShopParam.bgyml"
FIRES = ("FireWood", "FireWoodFromBundle", "FireWoodFromBundleBurnedByBoostedFire")
FIRE_PACKS = tuple(f"Pack/Actor/{fire}.pack.zs" for fire in FIRES)
GOODS, PAYMENT = "Obj_ArrowBundle_A_01", "Obj_FireWoodBundle"  # "Arrow x5" as Beedle sells it, a wood bundle
YIELD, COST = 5, 1  # craft.h's
ROOM = 4096  # more memory than a file's growth itself, for what the game makes of it


def sentences(text: str) -> list[str]:
    """A text's sentences: the game breaks its talks' lines itself, one to a line."""
    return [t.strip() for t in re.findall(r"[^.\u3002]+[.\u3002]?", text) if t.strip()]


def pages(lang: str) -> dict[int, tuple[str, tuple[tuple[int, int], ...]]]:
    """Each page: its text ({nK}: number K, {sK}: item name K) and its choices (label, answer), Back last.

    Only signs the game's own texts have: no arrow, no number sign.
    """
    w = WORDS[lang]
    item, fused = "{s0} ({n0})", "{s0} + {s1} ({n0})"
    worn, whole = f"{w['DURABILITY']}: {{n1}} ... {{n2}}", w["FREE"]
    stock = f"{w['WOOD']}: {{n0}} ... {{n1}} (-{{n4}})\n{w['ARROWS']}: {{n2}} ... {{n3}} (+{{n5}})"
    still = f"{w['WOOD']}: {{n0}}\n{w['ARROWS']}: {{n2}}"
    how_many = w["HOW_MANY"]
    short = f"{w['WOOD']}: {{n0}}   {w['ARROWS']}: {{n2}}"  # one line: a talk has three
    repair, craft = ((C_REPAIR, 1), (C_BACK, 0)), ((C_CRAFT, 1), (C_BACK, 0))
    out: dict[int, tuple[str, tuple[tuple[int, int], ...]]] = {
        P_CHANGED: (w["ITEMS_CHANGED"], ()),
        P_NOTHING: (f"{w['NOT_REPAIRED']}: {item}\n{w['NOTHING']}", ()),
        P_UNDONE: (f"{w['NOT_REPAIRED']}: {item}\n{w['UNDONE']}", ()),
        P_CHECK_GEAR: (f"{item}\n{w['CHECK_GEAR']}", ()),
        P_TRADE: (f"{how_many}\n{still}", craft),
        P_TRADE_CHANGED: (f"{sentences(w['STOCK_CHANGED'])[0]}\n{how_many}\n{short}", craft),
        P_NO_WOOD: (f"{w['NO_WOOD']}\n{still}", ()),
        P_NO_ROOM: (f"{w['NO_ROOM']}\n{still}", ()),
        P_STOCK_BUSY: (f"{w['NOT_CRAFTED']}\n{w['CHECK_STOCK']}", ()),
        P_CRAFTED: (f"{w['CRAFTED']}\n{stock}", ()),
        P_NOT_CRAFTED: (f"{w['NOT_CRAFTED']}: {w['NOTHING']}\n{still}", ()),
        P_CHECK_STOCK: (w["CHECK_STOCK"], ()),
    }
    for f, name in enumerate((item, fused)):
        out[P_CONFIRM + f] = (f"{name}\n{worn}\n{whole}", repair)
        out[P_CONFIRM + f + 2] = (f"{name[:-1]}, {w['EQUIPPED']})\n{worn}\n{whole}", repair)
        out[P_REPAIRED + f] = (f"{w['REPAIRED']}: {name}\n{worn}\n{whole}", ())
    for k, why in enumerate(("FULL", "MASTER", "EXTRA", "DURABILITY_BONUS", "BONUS", "UNKNOWN")):
        out[P_BARRED + k] = (f"{item}\n{w[why]}", ())
    return out


def page_label(page: int) -> str:
    """A page's message label."""
    return f"Zonai_Campfire_P{page:02d}"


NEVER_MIND = 1003  # the event's own "Never mind." (EventFlowMsg/DmF_SY_Camp 1003)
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


def screen_texts(lang: str) -> dict[str, bytes]:
    """The shop screen's texts of ours by label: a repair's durability and cost (shop.h's shop_details)."""
    w = WORDS[lang]
    hits = [number_tag(NUMBERS[i])[:-2] + b"\x01\xcd" for i in (0, 1)]  # as the screen's own numbers end
    none = re.split(r"\s*[:\uff1a]\s*", w["FREE"])[-1]
    return {
        "Zonai_Campfire_Durability": raw_text(w["DURABILITY"]),
        "Zonai_Campfire_Hits": hits[0] + "/".encode("utf-16-le") + hits[1] + b"\0\0",
        "Zonai_Campfire_HitsLeft": hits[0] + b"\0\0",
        "Zonai_Campfire_Cost": raw_text(w["COST"]),
        "Zonai_Campfire_CostNone": raw_text(none[:1].upper() + none[1:]),
    }


def name_tag(name: str) -> bytes:
    """The game's tag for an item's name by the actor name in a game data string in a talk ({2.11})."""
    raw = name.encode("utf-16-le")
    return struct.pack("<5H", 0x0E, 2, 11, 2 + len(raw) + 2, len(raw)) + raw + b"\xff\xff"


def page_text(text: str) -> bytes:
    """A page's or a choice's text as a message's raw text."""
    out = b""
    for part in re.split(r"(\{[ns]\d+\})", text):
        if m := re.fullmatch(r"\{([ns])(\d+)\}", part):
            out += number_tag(NUMBERS[int(m[2])]) if m[1] == "n" else name_tag(NAMES[int(m[2])])
        else:
            out += part.encode("utf-16-le")
    return out + b"\0\0"


def choice_texts(lang: str) -> dict[int, str]:
    """The mod's choices' texts."""
    w = WORDS[lang]
    return {
        C_BACK: w["BACK"],
        C_REPAIR: w["DO_REPAIR"],
        C_CRAFT: w["DO_CRAFT"],
    }


def raw_text(text: str) -> bytes:
    """A text as a message's raw text, {n} as the repaired count's tag."""
    head, _, tail = text.partition("{n}")
    body = head.encode("utf-16-le") + (number_tag("SimpleIntForMessage") + tail.encode("utf-16-le") if _ else b"")
    return body + b"\0\0"


def texts(pack: str) -> dict[str, str]:
    """A message pack's texts by key, in its language (English for one not listed)."""
    lang = Path(pack).name[:4]
    sp = " " if lang == "EUfr" else ""  # Europe's French spaces its "?" and ":", America's does not
    return {k: t.replace("{sp}", sp) for k, t in zip(KEYS, TEXTS[LANGUAGES.get(lang, "en")])}


def labels() -> list[str]:
    """Every label this mod adds to EventFlowMsg/DmF_SY_Camp (DoCommand_00's PROMPT_LABEL besides)."""
    return [f"{c:04d}" for c in (*CHOICES, *choice_texts("en"))] + [
        *LABELS.values(),
        *(page_label(p) for p in pages("en")),
    ]


def with_messages(pack: str, data: bytes, aligns: dict[str, int]) -> bytes:
    """A message pack with the mod's messages and prompt, in its language (aligns: the game's pack's)."""
    files, _, start = layout.sarc_read(data)
    t = texts(pack)
    m = msbt.read(files[MESSAGES])
    for choice, key in zip(CHOICES, ("rest", "repair", "craft")):
        m.add(f"{choice:04d}", raw_text(t[key]))
    for key, label in LABELS.items():
        m.add(label, raw_text(t[key]))
    lang = LANGUAGES.get(Path(pack).name[:4], "en")
    added = {f"{c}": text for c, text in choice_texts(lang).items()}
    added |= {page_label(p): text for p, (text, _) in pages(lang).items()}
    for label, text in added.items():
        if label in m.labels():
            raise ValueError("label collision " + label)
        m.add(label, page_text(text))
    files[MESSAGES] = msbt.write(m)
    screen = msbt.read(files[SHOP_MESSAGES])
    for label, raw in screen_texts(lang).items():
        if label in screen.labels():
            raise ValueError("label collision " + label)
        screen.add(label, raw)
    files[SHOP_MESSAGES] = msbt.write(screen)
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
    screen = msbt.read(files[SHOP_MESSAGES])
    for label in screen_texts("en"):
        screen.remove(label)
    files[SHOP_MESSAGES] = msbt.write(screen)
    prompts = msbt.read(files[PROMPTS])
    for label in (PROMPT_LABEL, *OLD_PROMPT_LABELS):
        prompts.remove(label)
    prompts.add(PROMPT, msbt.read(layout.sarc_read(base)[0][PROMPTS]).text(PROMPT))  # an older install's "Sit" back
    files[PROMPTS] = msbt.write(prompts)
    return layout.sarc_write(files, aligns, start)


# ---- the campfires' goods ----
def actor_file(name: str) -> byml.Node:
    """An actor as the game's shops name one."""
    return byml.text(f"Work/Actor/{name}.engine__actor__ActorParam.gyml")


def goods() -> byml.Node:
    """The campfires' goods: one row, paid in material (the game shows those as what is needed and what is owned).

    No price, stock or currency display, so nothing speaks of Rupees.
    """
    pay = byml.table(Actor=actor_file(PAYMENT), Num=byml.number(COST))
    row = byml.table(
        Actor=actor_file(GOODS), PaymentList=byml.array(pay), PriceOffset=byml.number(0), StockNum=byml.number(99)
    )
    off = dict.fromkeys(("IsNeedNumDisplay", "IsNeedPrice", "IsNeedStockNum"), byml.flag(v=False))
    return byml.table(GoodsList=byml.array(row), ListTitle=byml.text("TradeList"), **off)


def with_goods(data: bytes, aligns: dict[str, int]) -> bytes:
    """A campfire's pack with the goods, its actor (and the one it is made from) owning them.

    Raises:
        ValueError: it already has a shop: not the campfire this mod knows.

    """
    files, _, start = layout.sarc_read(data)
    if any("/ShopParam/" in f for f in files):
        msg = "a campfire with a shop of its own"
        raise ValueError(msg)
    for name in [f for f in files if f.startswith("Actor/")]:
        actor = byml.read(files[name])
        actor.fields["Components"].fields["ShopRef"] = byml.text("?" + SHOP_PARAM)
        files[name] = byml.write(actor)
    files[SHOP_PARAM] = byml.write(goods())
    return layout.sarc_write(files, {**aligns, SHOP_PARAM: 8}, start)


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


TRADE_PAGES = [*range(P_TRADE, P_CHECK_STOCK + 1)]
GEAR_PAGES = [*range(P_CONFIRM, P_CHECK_GEAR + 1)]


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

    def ask(self, request: int, off: str, back: int, shows: list[int]) -> int:
        """The mod's pages for a request, as long as it answers: the first event.

        The request written, WAIT frames, then the answer: BUSY (the shop screen is up, or a repair or trade under
        way), asked again; a page, shown as a talk, its choice written, asked again; DONE, the menu again, ON_ANSWER
        written so that the next request is a new one. No answer TRIES times in a row (the library out, off, or
        refusing): the request taken back, off said. So the event can always end: every talk has its Back last.
        """
        ev = self.ev
        top = self.signal_set(request, evfl.NONE)
        done = self.signal_set(ON_ANSWER, self.menus[back])
        told = {k: self.signal_set(ANSWER - k, self.pause(top)) for k in (0, 1)}
        talks = {p: self.page(p, told) for p in shows}
        nxt = self.signal_set(0, self.say(off, back))
        for _ in range(TRIES):
            for i, p in reversed(list(enumerate(shows))):
                nxt = self.signal_is(PAGE - p, nxt, talks[p])
                if i % CHECKS == 0:  # the event ends when it has too many checks to make at once
                    nxt = self.pause(nxt) if i else nxt
            nxt = self.pause(self.signal_is(BUSY, self.signal_is(DONE, nxt, done), top))
        ev.events[top].next = nxt
        return top

    def pause(self, nxt: int) -> int:
        """WAIT frames, then nxt."""
        return self.ev.add_action("GameSystemActor", "EventWait", {"IsWaitEnd": True, "Frames": WAIT}, nxt)

    def page(self, page: int, told: dict[int, int]) -> int:
        """A page's talk, its choice to the event that tells it: the first event. A choice it does not know is Back."""
        ev, choices = self.ev, pages("en")[page][1]
        if not choices:
            return ev.add_action("SystemTextNPC", "EventTalk", talk(self.text_talk, page_label(page)), told[0])
        pick = ev.add_switch("GameSystemActor", "EventQueryTalkChoice4", {}, {})
        answers = [a for _, a in choices] + [0] * (4 - len(choices))
        ev.events[pick].cases = [(i, told[a]) for i, a in enumerate(answers)]
        labels = tuple(c for c, _ in choices)
        return ev.add_action("SystemTextNPC", "EventTalk", talk(self.choice_talk, page_label(page), labels), pick)

    def join(self) -> None:
        """The menu's choices to their events, and the clock to the menu."""
        ev = self.ev
        ev.events[self.pick].cases = [
            (REST, self.signal_set(0, self.rest)),
            (REPAIR, self.ask(PICK, "off", REPAIR, GEAR_PAGES)),
            (CRAFT, self.ask(CRAFT_REQUEST, "craft_off", CRAFT, TRADE_PAGES)),
            (LEAVE, self.signal_set(0, self.leave)),
        ]
        ev.events[self.clock].next = self.gate()


def flowchart(data: bytes) -> bytes:
    """DmF_SY_Camp with the menu: its clock's event leads to the menu, the menu's Rest to the event's own talk."""
    ev = evfl.Evfl(data)
    Menu(ev).join()
    return ev.build()


# ---- check: the files judged without the game ----
class Mod:
    """The game data and menu.c as the event sees them: what a query answers after what was written."""

    def __init__(
        self, busy: tuple[tuple[int, ...], ...] = (), first: int = 0, *, on: bool = True, dies: bool = False
    ) -> None:
        """Busy: each request's answers in turn before DONE: a page's number, or -1 for BUSY (dies: then never again)."""
        self.signal, self.busy, self.first, self.on, self.dies = 0, list(busy), first, on, dies
        self.left: list[int] | None = None
        self.told: list[int] = []

    def write(self, value: int) -> None:
        """The event writes SimpleIntForMessage; menu.c answers within the wait."""
        self.signal = value
        if value == ASK and self.on:
            self.signal = ON_ANSWER
        elif value == ON_ANSWER:
            self.left = None
        elif ANSWER - 1 <= value <= ANSWER:
            self.told.append(ANSWER - value)
        elif value in {PICK, CRAFT_REQUEST}:
            if self.left is None:
                self.left = list(self.busy.pop(0)) if self.busy else None
            if self.left:
                page = self.left.pop(0)
                self.signal = BUSY if page < 0 else PAGE - page
            elif self.left is not None and not self.dies:
                self.signal = DONE

    def answer(self, query: str, p: dict[str, evfl.Value]) -> int:
        """A query's answer."""
        if query == "EventQueryIsGameDataInt":
            return int(self.signal == p.get("Value"))
        return self.first if query == "EventQueryIsGameDataBool" else 0


def walk(ev: evfl.Evfl, picks: list[int], mod: Mod, stops: dict[int, str]) -> list[str]:
    """The event's path from its entry, as the event would take it.

    Each talk (its label; a choice's cursor and pick), each pouch and game data action, till a stop (the game's own
    rest, its end) or the event's end.

    Raises:
        EvflError: a fork, or a path that does not end.

    """
    trace: list[str] = []
    i, chosen, left = ev.entries[0].main, -1, list(picks)
    for _ in range(len(ev.events) * 200):
        if i in stops or i == evfl.NONE:
            return [*trace, stops.get(i, "end")]
        e = ev.events[i]
        if e.kind == evfl.SWITCH:
            query = ev.actors[e.actor].queries[e.item]
            value = chosen if query.startswith("EventQueryTalkChoice") else mod.answer(query, ev.params(e.params))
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
                value = p.get("Num", p.get("Value"))
                trace.append(f"{p.get('Actor', p.get('GameDataName'))} {value}")
                if p.get("GameDataName") == SIGNAL and isinstance(value, int):
                    mod.write(value)
        i = e.next
    msg = "a path that does not end"
    raise evfl.EvflError(msg)


MENU = LABELS["menu"]
ASKED, TAKEN_BACK, AGAIN = f"{SIGNAL} {ASK}", f"{SIGNAL} 0", f"{SIGNAL} {ON_ANSWER}"
PICKING, CRAFTING = f"{SIGNAL} {PICK}", f"{SIGNAL} {CRAFT_REQUEST}"
REST_PATH, END = "the game's rest", "the game's end"
PL = page_label


def told(k: int) -> str:
    """The trace of an answer written."""
    return f"{SIGNAL} {ANSWER - k}"


SCENARIOS: list[tuple[str, list[int], Mod, list[str]]] = [  # what, the picks, the mod, the whole path
    ("on, Rest: the game's own", [REST], Mod(), [ASKED, f"{MENU} 0>0", TAKEN_BACK, REST_PATH]),
    ("on, Never mind: the game's end", [LEAVE], Mod(), [ASKED, f"{MENU} 0>3", TAKEN_BACK, END]),
    ("off: no menu, the game's own talk", [], Mod(on=False), [ASKED, TAKEN_BACK, REST_PATH]),
    (
        "Repair Gear: the grid, an item, confirmed, under way, the result, the grid, Back",
        [REPAIR, 0, LEAVE],
        Mod(((-1, -1, P_CONFIRM, -1, -1, -1, P_REPAIRED, -1),)),
        [
            *[ASKED, f"{MENU} 0>1", *[PICKING] * 3, f"{PL(P_CONFIRM)} 0>0", told(1)],
            *[*[PICKING] * 4, PL(P_REPAIRED), told(0), PICKING, PICKING, AGAIN, f"{MENU} 1>3", TAKEN_BACK, END],
        ],
    ),
    (
        "Craft Arrows: the list, how many, crafted, the receipt, the list, how many, Back, the list, Back",
        [CRAFT, 0, 1, REST],
        Mod(((-1, P_TRADE, -1, P_CRAFTED, -1, P_TRADE, -1),)),
        [
            *[ASKED, f"{MENU} 0>2", CRAFTING, CRAFTING, f"{PL(P_TRADE)} 0>0", told(1)],
            *[CRAFTING, CRAFTING, PL(P_CRAFTED), told(0), CRAFTING, CRAFTING, f"{PL(P_TRADE)} 0>1", told(0)],
            *[CRAFTING, CRAFTING, AGAIN, f"{MENU} 2>0", TAKEN_BACK, REST_PATH],
        ],
    ),
    (
        "Repair Gear unanswered (the library out, or refusing): the request taken back",
        [REPAIR, LEAVE],
        Mod(),
        [ASKED, f"{MENU} 0>1", PICKING, TAKEN_BACK, LABELS["off"], f"{MENU} 1>3", TAKEN_BACK, END],
    ),
    (
        "Repair Gear, the library gone with a talk up: the event goes on",
        [REPAIR, 1, LEAVE],
        Mod(((-1, P_CONFIRM),), dies=True),
        [
            *[ASKED, f"{MENU} 0>1", PICKING, PICKING, f"{PL(P_CONFIRM)} 0>1", told(0)],
            *[PICKING, TAKEN_BACK, LABELS["off"], f"{MENU} 1>3", TAKEN_BACK, END],
        ],
    ),
    (
        "Craft Arrows unanswered: the request taken back",
        [CRAFT, LEAVE],
        Mod(),
        [ASKED, f"{MENU} 0>2", CRAFTING, TAKEN_BACK, LABELS["craft_off"], f"{MENU} 2>3", TAKEN_BACK, END],
    ),
    (
        "the grid up for minutes",
        [REPAIR, LEAVE],
        Mod(((-1,) * 900,)),
        [ASKED, f"{MENU} 0>1", *[PICKING] * 901, AGAIN, f"{MENU} 1>3", TAKEN_BACK, END],
    ),
    *(
        (
            f"page {p}: choice {i} tells {a}",
            [REPAIR if p in GEAR_PAGES else CRAFT, *([i] if pages("en")[p][1] else []), LEAVE],
            Mod(((p,),)),
            [
                *[ASKED, f"{MENU} 0>{1 if p in GEAR_PAGES else 2}", PICKING if p in GEAR_PAGES else CRAFTING],
                *[f"{PL(p)} 0>{i}" if pages("en")[p][1] else PL(p), told(a)],
                *[
                    PICKING if p in GEAR_PAGES else CRAFTING,
                    AGAIN,
                    f"{MENU} {1 if p in GEAR_PAGES else 2}>3",
                    TAKEN_BACK,
                    END,
                ],
            ],
        )
        for p in sorted(pages("en"))
        for i, a in enumerate(
            [a for _, a in pages("en")[p][1]] + ([0] * (4 - len(pages("en")[p][1])) if pages("en")[p][1] else [0])
        )
    ),
    (
        "the first time: the game's hint, then the menu",
        [LEAVE],
        Mod(first=1),
        ["Comment_00", "FireWood_First True", ASKED, f"{MENU} 0>3", TAKEN_BACK, END],
    ),
    (
        "the first time, off: the game's hint, then its own talk",
        [],
        Mod(first=1, on=False),
        ["Comment_00", "FireWood_First True", ASKED, TAKEN_BACK, REST_PATH],
    ),
]


def checks_in_a_row(ev: evfl.Evfl, at: int) -> int:
    """The most game data checks the event makes from here before it waits or does anything else."""
    e = ev.events[at]
    if e.kind != evfl.SWITCH or not uses(ev, e, "EventQueryIsGameDataInt"):
        return 0
    return 1 + max(checks_in_a_row(ev, c) for _, c in e.cases)


def c_pages(header: str) -> list[int]:
    """Every page pages.h can ask for, from its own enum."""
    at: dict[str, int] = {}
    n = -1
    body = re.sub(r"/\*.*?\*/", "", header[header.index("enum Page {") + 11 : header.index("P_COUNT")], flags=re.S)
    for name, value in re.findall(r"(P_\w+)(?:\s*=\s*(\d+))?", body):
        n = int(value) if value else n + 1
        at[name] = n
    more = {"P_CONFIRM": 4, "P_BARRED": 6, "P_REPAIRED": 2}
    return sorted(at[k] + i for k in at for i in range(more.get(k, 1)))


def check_flowchart(game: bytes) -> dict[str, bool]:
    """The built flowchart: each scenario's path, the game's own events kept, every index within the file."""
    ev, old = evfl.Evfl(flowchart(game)), evfl.Evfl(game)
    menu = Menu(evfl.Evfl(game))
    stops = {menu.rest: "the game's rest", menu.leave: "the game's end"}
    out = {}
    for what, picks, mod, path in SCENARIOS:
        trace = walk(ev, picks, mod, stops)
        out[what] = trace == path
        if not out[what]:
            print(f"  {what}: {trace[:40]}")
    rows, was = evfl.event_rows(ev)[: len(old.events)], evfl.event_rows(old)
    ask = ev.events[menu.clock].next
    was[menu.clock] = (*was[menu.clock][:2], ask, *was[menu.clock][3:])
    asks = uses(ev, ev.events[ask], "EventTriggerSetGameDataInt") and ev.params(ev.events[ask].params)["Value"] == ASK
    out["the game's own events as they were (the clock to the switch's question)"] = rows == was and asks
    out["the game's actors as they were (new actions after theirs)"] = all(
        a.actions[: len(b.actions)] == b.actions and a.queries[: len(b.queries)] == b.queries
        for a, b in zip(ev.actors, old.actors)
    )
    c = " ".join((Path(__file__).resolve().parents[1] / "menu.c").read_text().split())  # however it is laid out
    out["menu.c has the same numbers"] = (
        f"ASK = {ASK}, MENU = {ON_ANSWER}, PICK = {PICK}, CRAFT = {CRAFT_REQUEST}, BUSY = {BUSY}, DONE = {DONE}" in c
    )
    h = (Path(__file__).resolve().parents[1] / "pages.h").read_text()
    out["pages.h has the same pages, values and answers"] = (
        c_pages(h) == sorted(pages("en"))
        and all(f'"{x}"' in h for x in (*NUMBERS, *NAMES))
        and re.findall(r'"(\w+)"', h[h.index("number_paths") : h.index("static struct")]) == [*NUMBERS, *NAMES]
        and (f"PAGE_CODE = {PAGE}, ANSWER_CODE = {ANSWER}, ANSWERS = 2" in " ".join(h.split()))
    )
    shop, craft = ((Path(__file__).resolve().parents[1] / f).read_text() for f in ("shop.h", "craft.h"))
    out["shop.h shows the screen's texts, and craft.h trades what the campfire's goods say"] = (
        all(f'"{x}"' in shop for x in screen_texts("en"))
        and f"YIELD_ARROWS = {YIELD}, COST_WOOD = {COST}," in " ".join(craft.split())
        and f'"{PAYMENT}"' in craft
        and all(f'"{x}"' in shop for x in FIRES)
    )
    out["never more than 8 checks in one go"] = max(checks_in_a_row(ev, i) for i in range(len(ev.events))) <= 8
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
            labels = [p.get(f"ChoiceLabel{k + 1}") for k in range(count if isinstance(count, int) else 0)]
            out |= {f"{c:04d}" for c in labels if isinstance(c, int)}
    return out


def check_messages(rom: romfs.Rom, shown: set[str]) -> dict[str, bool]:
    """Each language's pack, judged.

    Every message the flowchart shows there, the prompt, the mod taken out the game's own again, also from a pack
    that has bow_fuse_ui.py's message.
    """
    sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/gen"))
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
        repaired = number_tag("SimpleIntForMessage") in msbt.read(files[MESSAGES]).text(LABELS["repaired"])
        out[f"{lang}: every message the menu shows, its prompt (the game's Sit kept), the count's tag"] = (
            shown <= set(have) and prompt and repaired
        )
        screen = msbt.read(files[SHOP_MESSAGES])
        old = msbt.read(layout.sarc_read(game)[0][SHOP_MESSAGES])
        out[f"{lang}: the shop screen's own texts as they were, ours beside them"] = all(
            screen.text(x) == old.text(x) for x in old.labels()
        ) and set(screen.labels()) == {*old.labels(), *screen_texts("en")}
        out[f"{lang}: taken out, the game's pack again"] = without_messages(game, built, aligns) == game
        fused = bow_fuse_ui.pack(pack, game)
        both = layout.sarc_read(with_messages(pack, fused, aligns))[0]
        theirs = layout.sarc_read(fused)[0]
        out[f"{lang}: beside the bow fuse's: its files as it made them, ours taken out leaves it"] = all(
            both[f] == theirs[f] for f in theirs if f not in {MESSAGES, PROMPTS, SHOP_MESSAGES}
        ) and without_messages(game, with_messages(pack, fused, aligns), aligns) == layout.sarc_write(
            theirs, aligns, layout.sarc_read(fused)[2]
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
        game = rom.read(pack)
        files, aligns, _ = layout.sarc_read(game)
        built, laid, _ = layout.sarc_read(with_goods(game, aligns))
        own = [f for f in files if f.startswith("Actor/")]
        same = all(built[f] == files[f] for f in files if f not in own) and set(built) == {*files, SHOP_PARAM}
        for f in own:
            now, was = byml.read(built[f]), byml.read(files[f])
            ref = now.fields["Components"].fields.pop("ShopRef").text
            same = same and ref == "?" + SHOP_PARAM and byml.key_of(now) == byml.key_of(was)
        out[f"{actor}: owns the goods, nothing else of it changed"] = same and all(
            laid[f] % aligns[f] == 0 for f in files
        )
    table = rom.read(romfs_mod.TABLE)
    grown = room_for_goods(table, rom, table)
    count, now = struct.unpack_from("<I", table, 14)[0], struct.unpack_from("<I", grown, 14)[0]
    was_, is_ = (dict(struct.iter_unpack("<II", t[22 : 22 + 8 * n])) for t, n in ((table, count), (grown, now)))
    changed = {c for c in is_ if is_[c] != was_.get(c)}
    inner = {f for p in FIRE_PACKS for f in layout.sarc_read(rom.read(p))[0] if f.startswith("Actor/")}
    out["memory: only the fires' own files get more, the goods theirs"] = (
        changed == {zlib.crc32(f.encode()) for f in (*inner, SHOP_PARAM)}
        and all(is_[c] > was_.get(c, 0) + ROOM - 1 for c in changed)
        and grown[22 + 8 * now :] == table[22 + 8 * count :]
        and list(is_) == sorted(is_)
        and now == count + 1
    )
    out["the goods: read as the game's own shops are"] = romfs.Byml8(byml.write(goods())).document() == {
        "GoodsList": [
            {
                "Actor": f"Work/Actor/{GOODS}.engine__actor__ActorParam.gyml",
                "PaymentList": [{"Actor": f"Work/Actor/{PAYMENT}.engine__actor__ActorParam.gyml", "Num": COST}],
                "PriceOffset": 0,
                "StockNum": 99,
            }
        ],
        "IsNeedNumDisplay": False,
        "IsNeedPrice": False,
        "IsNeedStockNum": False,
        "ListTitle": "TradeList",
    } and all(f"Pack/Actor/{x}.pack.zs" in rom.files for x in (GOODS, PAYMENT))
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


def room_for_goods(table: bytes, rom: romfs.Rom, table_game: bytes) -> bytes:
    """The resource size table with room for what the fires' packs hold more.

    The game gives a file inside a pack the memory its own entry says, too: without it the actor's grown file is read
    past its end of memory (seen in the game: a crash as the first fire loads). Entries only ever grow.

    Raises:
        ValueError: an actor's file without an entry, or the table not as the game reads it.

    """
    for pack in FIRE_PACKS:
        game = rom.read(pack)
        files, aligns, _ = layout.sarc_read(game)
        built = layout.sarc_read(with_goods(game, aligns))[0]
        for name in [f for f in files if f.startswith("Actor/")]:
            entry = layout.restbl_get(table_game, name)
            if entry is None:
                msg = f"no size for {name}"
                raise ValueError(msg)
            need = entry + 4 * (len(built[name]) - len(files[name])) + ROOM
            table = layout.restbl_set(table, name, max(need, layout.restbl_get(table, name) or 0))
    crc, size = zlib.crc32(SHOP_PARAM.encode()), len(byml.write(goods())) + 4 * ROOM
    count = struct.unpack_from("<I", table, 14)[0]
    rows = dict(struct.iter_unpack("<II", table[22 : 22 + 8 * count]))
    if list(rows) != sorted(rows) or len(rows) != count:
        msg = "the resource size table is not sorted"
        raise ValueError(msg)
    rows[crc] = max(size, rows.get(crc, 0))
    body = b"".join(struct.pack("<II", *row) for row in sorted(rows.items()))
    return table[:14] + struct.pack("<I", len(rows)) + table[18:22] + body + table[22 + 8 * count :]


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
        return (
            None if path in {FLOWCHART, *FIRE_PACKS} else without_messages(self.base_of(path), data, self.aligns(path))
        )

    @staticmethod
    def is_ours(path: str, data: bytes) -> bool:
        """Whether a file already has the mod's change."""
        if path in FIRE_PACKS:
            return SHOP_PARAM in layout.sarc_read(data)[0]
        if path == FLOWCHART:
            return (MESSAGE_ID + LABELS["menu"]).encode() in data
        files = layout.sarc_read(data)[0]
        return MESSAGES in files and LABELS["menu"] in msbt.read(files[MESSAGES]).labels()

    def build(self, path: str, data: bytes) -> bytes:
        """A file with the mod's change."""
        if path in FIRE_PACKS:
            return with_goods(data, self.aligns(path))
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
    paths = [FLOWCHART, *FIRE_PACKS, *packs(rom)]
    sizes = {}
    for path in paths:
        data, dictionary = mod.source(path)
        built = files.build(path, data)
        mod.put(path, built, dictionary)
        sizes[path] = len(built)
    mod.sizes(sizes)
    table, dictionary = mod.source(romfs_mod.TABLE)
    mod.put(romfs_mod.TABLE, room_for_goods(table, rom, rom.read(romfs_mod.TABLE)), dictionary)
    print(len(paths), "event, campfire and message files")


if __name__ == "__main__":
    main()
