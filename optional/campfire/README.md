# Optional campfire repair and arrow crafting for 1.4.3

This optional SDK build contains the campfire module. Build from the repository root into a separate output directory. The ordinary build remains unchanged.

```sh
make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-test campfire-sdk
python3.14 -B optional/campfire/gen/campfire_ui.py "$DISPOSABLE_ROMFS" "$NEW_OVERLAY"
```

Use a new empty scratch parent for the new overlay directory. Its event and messages are generated locally from the owner's game. Keep the generated files private. Use the matched 1.4.3 names table with the entries from names.txt and g_pouch_mgr. Never load the old standalone campfire library alongside this SDK. Use a fresh disposable profile, the exclusive game slot and separate overlay, loader, SDK, proof, cache, settings, input and socket. In an installation `tools/zn.py install --campfire` does all of it (`gen/place.py`, over what other mods have there), later installs and updates keep it, and `make reload` loads this SDK when the running game has it.

`durability.txt` must be in the data folder: without it only equipped items can be repaired. No hook beyond the prompt's is needed.

## The game's own shop screen

Rest, Repair Gear and Craft Arrows are the event's own menu; nothing else is a choice in a talk but Yes and Back. Both features use the screen of the game's shops, ShopMenu_00 (shop.h):

* **Craft Arrows**: the buy list (Beedle's). One row, Arrow x5. On the right the game shows its picture, what it needs (Wood Bundle, owned/needed) and the arrows owned.
* **Repair Gear**: the grid of owned items (Mubs's), with the tabs Bows, Shields and Weapons. On the right the game shows the item; its price box holds the durability left and most, the box beside it the cost (none, as before). What cannot be repaired is grey, but not while the cursor is on it: then its details show, and A says why.

None of the game's shop events run, so it never buys, sells or takes a currency. SDK nodes load, open and close the screen; a choice is confirmed in one talk over it, and craft.h and repair.c do the work as before. No Rupee counter is opened, and the box with a Rupee price is hidden or used for the durability.

The campfires own their goods as the game's shops do: gen/campfire_ui.py adds a ShopParam to the three fires' packs (an arrow bundle, paid with one wood bundle, no price, stock or currency display). A fire without exactly these goods opens no list, and the event says it cannot be done now.

Nothing is hooked. While the screen is ours, the object uses a copy of its function table with four entries replaced: its setup (all three gear tabs, every item), its frame, its cursor (the details) and its A. The game opens a link to an actor only in that actor's turn while actors are worked on, and its shop does not check the answer. So the fire is only linked from our frame, and everything that reads its goods runs in the screen's own calls, each after a check. When the goods cannot be read, the links are taken out and the screen closes. The original table is back before the screen closes, on a load and before the library goes. Its buttons are off before a talk comes up, so one press never answers both.

The event shows a page (pages.h) as a talk and writes what was chosen; BUSY keeps it waiting while the screen is up, DONE leads back to the menu. What changes in a talk is read by the game with its own tags from values its shops use as scratch and never save; they are put back afterwards. The game ends an event that makes more than ten checks in a row, so there are never more than eight, with 8 frames between.

## Repair Gear

A takes the place under the cursor, never another one. The game has no serial for an item: it is its place while the whole category reads the same. It is read again at A and after the confirmation; any difference is told and nothing is repaired. The confirmation has the item's name, fusion, number in the pouch, whether it is equipped, its durability and that it is free.

* An item that is not equipped: only its Life is written, to its maximum in durability.txt. What is equipped is not touched.
* The equipped item: put away with EventPlayerSwitchEquipment, its Life written, the same place equipped again.

The result is told only when the whole category reads as before except for that one life. Costs, supported and excluded items are as before. A bow keeps its Bow Fuse (pouch_raised).

## Craft Arrows

A on the row asks how many wood bundles, with the game's own number dial, up to what the wood and the room for arrows allow. The trade is made once for that number, only against the stock the talk showed. A number outside the dial's range does nothing. The receipt has the counts read after it, then the list again. A partial trade is reversed; one that stays unclear blocks further trades for the session.

## Interruptions

When the event ends, the mod is switched off or a save loads, a repair of an item still in the pouch is taken back while its place still is what was written, and the HUD's yellow **Stopped** row says how it went. Nothing is written while a save loads. An equipped item may be left put away. An interrupted repair is never resumed and needs a new prompt.

## Tests

`campfire-test`: menu.c, shop.h, craft.h and repair.c against a pouch, an event and a shop screen of its own, every success checked as it is told, each step, screen and talk interrupted, and rounds at random; then shop.h's calls against objects laid out as 1.4.3's. The generator walks every page, reads the fires' packs back and compares every language's own texts.

`re/shop_table.py <main.patched.bin>` judges shop.h's places against the game's own code: it finds the screen's function table and entries by the layout parts the class names, the address its constructor stores and what the game's nodes call, not by shop.h's numbers.

`re/shop_turns.py <main.patched.bin>` follows every game function shop.h uses and fails when one that opens an actor link is called from our frame.

`re/shop_layout.py <main> <romfs>` checks that each screen shows what it chooses from: OneShotSetShopType's words are the shopkeeper's, so a list to buy from is "Sell". `re/event_signal.py <main> <romfs>` checks that nothing of the game's can write the event's signal; SimpleIntForMessage, which it used before, is written by every cell of the shop screen.

The list is the player's only once its first row is laid out with exactly the arrow bundle for one wood bundle, and the cursor is put on it. The cursor on a button that sells nothing never reaches the game's code, which would read what is not there. A talk's numbers are read back before it is shown.

Open, only the game can show them: whether a fire takes a shop, how the screen and its two boxes look, the number dial, tabs with the bows, and putting away and equipping behind the open screen.

The generator is for a fresh private overlay or a private copy. Do not replace an existing shared manifest, language pack or resource table wholesale. Only one campfire provider may be loaded.
