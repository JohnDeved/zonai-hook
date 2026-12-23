# Optional campfire repair and arrow crafting for 1.4.3

This optional SDK build contains the campfire module. Build from the repository root into a separate output directory. The ordinary build remains unchanged.

```sh
make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-test campfire-sdk
python3.14 -B optional/campfire/gen/campfire_ui.py "$DISPOSABLE_ROMFS" "$NEW_OVERLAY"
```

Use a new empty scratch parent for the new overlay directory. Its event and messages are generated locally from the owner's game. Keep the generated files private. Use the matched 1.4.3 names table with the entries from names.txt and g_pouch_mgr. Never load the old standalone campfire library alongside this SDK. Use a fresh disposable profile, the exclusive game slot and separate overlay, loader, SDK, proof, cache, settings, input and socket. No installer or hot swap is included.

`durability.txt` must be in the data folder: without it only equipped items can be repaired. No icons and no hook beyond the prompt's are needed.

## The game's own dialogs

Everything the player sees is a talk of the game's, in the fire's own event. For Repair Gear and Craft 5 Arrows the event writes a request to SimpleIntForMessage and menu.c answers with a page (pages.h). The event shows that page's talk, writes what was chosen, and asks again. BUSY keeps it waiting while a repair or a trade is under way, DONE leads back to the menu, and three questions without an answer end it with "can't be done now". The controller is never taken. **Rest** is the game's own path.

What changes in a talk is read by the game as it draws it, with its own tags: item names `{2.11}` and numbers `{2.14}`, from values its shops and messages use as scratch and never save. menu.c writes them a frame before it offers the page and puts the game's values back afterwards. `Shop_ScrapResultSub` is saved and so not used, and the game itself resets `Shop_ExpectSelectNum` as a talk opens. The event asks for five pages in one go and then waits a frame: the game ends an event that makes more than ten checks in a row. The texts use only signs the game's own texts have in that language (no arrow, no number sign).

A talk stands still: a stock that changes behind it is noticed when something is chosen, not while it is up. The game's item windows are not used: its shop list stayed empty at a fire, and a get window without an item never closes.

## Repair Gear

Melee weapon, Bow or Shield, then that category's items, four to a talk with their names and durability, More and Back. What can be repaired comes first, the equipped item at its top. An item leads to a confirmation with its name, its fusion, its number in the pouch, whether it is equipped, its durability before and after, and that it is free. What cannot be repaired comes after, each with its reason. Back changes nothing anywhere.

Two items of one name and durability look alike in the list; the confirmation tells them apart by fusion and number. The game has no serial for an item, so its identity is its place while the whole category reads the same. It is read again after the list and after the confirmation. Any difference: told, nothing repaired, the list anew.

* An item that is not equipped: only its Life is written, to its maximum in durability.txt. What is equipped is not touched.
* The equipped item: put away with EventPlayerSwitchEquipment, its Life written, the same place equipped again. Its maximum is its actor's.

The result is told only when the whole category reads as before except for that one life. Supported and excluded items are as before. A bow keeps its Bow Fuse (pouch_raised).

## Craft 5 Arrows

A talk with the wood and the arrows now and after one trade: Craft or Back. The trade is only made against the numbers it showed, else the new ones are shown. The receipt has the counts read after it, then the preview again. Without wood or above 994 arrows it says so. A partial trade is reversed; one that stays unclear blocks further trades for the session.

## Interruptions

When the event ends, the mod is switched off or a save loads, a repair of an item still in the pouch is taken back while its place still is what was written, and the HUD's yellow **Stopped** row says how it went. Nothing is written while a save loads. An equipped item may be left put away. An interrupted repair is never resumed and needs a new prompt.

## Tests

`campfire-test`: menu.c, craft.h and repair.c through Use Campfire against a pouch and an event of its own, every success checked as it is told, each step and talk interrupted, and rounds at random. The generator walks every choice of every page. Live: how the talks look (long names in the choices, six choices, B), and everything above once.

The generator is for a fresh private overlay or a private copy. Do not replace an existing shared manifest, language pack or resource table wholesale. Only one campfire provider may be loaded.
