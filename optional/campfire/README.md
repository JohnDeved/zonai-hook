# Optional campfire repair and arrow crafting for 1.4.3

This optional SDK build contains the campfire module. Build from the repository root into a separate output directory. The ordinary build remains unchanged.

```sh
make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-test campfire-sdk
python3.14 -B optional/campfire/gen/campfire_ui.py "$DISPOSABLE_ROMFS" "$NEW_OVERLAY"
```

Use a new empty scratch parent for the new overlay directory. Its event and messages are generated locally from the owner's game. Keep the generated files private. Use the matched 1.4.3 names table with the entries from names.txt and g_pouch_mgr. Never load the old standalone campfire library alongside this SDK. Use a fresh disposable profile, the exclusive game slot and separate overlay, loader, SDK, proof, cache, settings, input and socket. No installer or hot swap is included.

The windows need the game's own icons of weapons, bows, shields and their fusions as PNGs in `<data>/zonai/icons` (a name is shown without one): `tools/zn romfs icons <dir> '^Weapon_'`. The installer decodes bows and materials only. `durability.txt` must be there too: without it only equipped items can be repaired.

## How the event and the windows work together

The event (gen/campfire_ui.py) owns the menu. **Rest** is the game's own path, untouched. For the other two it writes a request to SimpleIntForMessage every 8 frames. While menu.c answers BUSY, its window is up and the controller is taken (`take_pad`), so nothing reaches the game. DONE leads back to the menu. Three questions without an answer and the event says it cannot be done now, so it always ends. When the questions stop for 120 frames the window goes and the controller is the game's again. The request numbers are new: an older SDK does not answer them (it repaired whatever was equipped), and this SDK does not answer an older event.

The windows (draw.c, overlay.m) are pictures over the game, as the loader's HUD and panel are. The game's own get window (`EventOpenGetUIByActorName`) and its shop are not used: neither has been verified outside its own actors, and the get window has no place for a cost or for durability before and after.

## Repair Gear

**Use Campfire → Repair Gear** lists every melee weapon, bow and shield in the pouch, a tab each (L/R or left/right), what can be repaired first. The cursor starts on an equipped item that can be repaired, if there is one. A row has the item, its fusion (under the name when both are long), its number in the pouch (which one of several alike), whether it is equipped, and its durability. Up and down repeat while held and stop at the ends, a new press goes around, a tab turns once a press. A repairs that item and nothing else. On one that cannot be repaired there is no Repair button and the line below says why. B leaves without a change. It is free.

The game has no serial for an item, so the identity is its place while the whole category reads the same. When A is pressed the category is read again. Any difference from the list on the screen (another item, another life, another one equipped) refuses the repair, and the list is shown anew.

* An item that is not equipped: only its Life is written, to its maximum in durability.txt. What is equipped is not touched.
* The equipped item: put away with EventPlayerSwitchEquipment, its Life written, the same place equipped again (as before). Its maximum is its actor's.

The result appears after the item read the same for 45 frames (and an equipped one 60 more in hand), and only when the whole category reads as before except for that one life. Then the list again.

Supported as before: equipment without a bonus, fused melee weapons and shields included, and unfused melee weapons with AttackUpPlus. The Master Sword, a fusion with hits left (ExtraLife), durability bonuses, other bonuses, a bonus with a fusion, and items without a known maximum are listed last with the reason. A bow keeps its Bow Fuse: before, a raised life made the pouch's tags take it for another bow and drop the fuse (pouch_raised).

## Craft 5 Arrows

**Use Campfire → Craft 5 Arrows** shows what one trade would do, before anything changes: the wood now and after it, its cost of 1, the arrows now and after it. A trades, B leaves without a change. Without wood, or above 994 arrows, it says so and offers no trade. The stock is read again every frame. A change is shown and needs a new press.

The trade itself is as it was: both count views checked, a pair of pouch operations, and two matching reads of both deltas before it counts as done. The receipt has the counts read after it. A partial change is reversed and called not crafted. A result still not clear after 90 ticks blocks further trades for the session. After the receipt comes the preview again with the new stock.

## The look, without a restart

`<data>/zonai/campfire_look.txt` changes sizes, spacing, place, colours and words of the windows. There is none by default and none is needed: the built-in look is `campfire_look.txt` here, every key in it. A file says only what it changes:

```
zonai-campfire-look 1
; a remark
scale 1.1
color.good #A0FFB0
word.de.REPAIR Ausrüstung flicken
end
```

It is read when a window is opened from the campfire's menu, and only then. While one is up nothing changes, the results and the list that follow included. So write the file, go back to the menu, and choose again. Write it whole (a new file renamed over it). A file without its last line `end`, with an unknown or repeated key, a value out of its range (look.h has them), parts that do not fit or text that cannot be read on its ground is refused as a whole. The last good look stays and the log says which line. Without the file the built-in look is back.

`tools/zn campfire_look` says what is in use and why a file is not, `... show` prints the look in use as a file, `... rollback` brings the one before back with the next window; the file then stays out until it says something else, or until a restart.

The look is data for the drawing. Nothing in it reaches the buttons, the cost, the items, the counts or the checks (menu.c, craft.h, repair.c), and reading it allocates nothing and writes nothing. Look at one before using it: `make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-look LOOK=<file> ICONS=<icons> SHOW=<folder>` checks it and draws every window with it.

## Interruptions

A failure never shows a success. When the event ends, the mod is switched off or a save loads, the window goes. A repair of an item still in the pouch is then taken back while its place still is what was written, and the HUD's yellow **Stopped** row says how it went. An equipped item may be left unequipped. An interrupted repair is never resumed and needs a new prompt. There is no recovery guarantee across process termination, save loads, a changed inventory or after the native re-equip has been dispatched.

## Tests

`campfire-test` runs offline: menu_test (every success checked against the pouch in the frame it is shown, each step interrupted, and rounds at random; menu.c, craft.h and repair.c through Use Campfire against a pouch, an event and a controller of its own), draw_test (the windows menu_test had up, long names and small pictures, drawn into `tests/windows`; `ICONS=<folder>` for the icons), route_test (the controller through the loader's own takers.m: nothing reaches the game while a window is up, and it is given back however the window ends), look_test (the look file: round trip, wrong ones, rollback, no allocation) and overlay_test (the window host). The generator checks each path of the event against a stand-in for menu.c. Live: Rest, each repair path, a bow with a Bow Fuse, both ends of the trade, and the controller given back after every window.

The generator is for a fresh private overlay. Do not replace an existing shared manifest, language pack or resource table wholesale. Its message packs are the last build's, so over that one only the event file changes. Only one campfire provider may be loaded.
