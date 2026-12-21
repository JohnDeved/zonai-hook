# Campfire repair trial for 1.4.3

This optional SDK build contains the campfire module. Build from the repository root into a separate output directory. The ordinary build remains unchanged.

```sh
make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-test campfire-sdk
python3.14 -B optional/campfire/gen/campfire_ui.py "$DISPOSABLE_ROMFS" "$NEW_OVERLAY"
```

Use a new empty scratch parent for the new overlay directory. Its event and messages are generated locally from the owner's game. Keep the generated files private. Use the matched 1.4.3 names table with the checked KillTime site in names.txt. Never load the old standalone campfire library alongside this SDK. Use a fresh disposable profile, the exclusive game slot and separate overlay, loader, SDK, proof, cache, settings, input and socket. No installer or hot swap is included.

The actor's menu choice and the last pouch cursor must refer to the same equipped melee weapon. Open the weapon page, highlight that exact weapon, close the inventory and choose **Use Campfire → Repair Gear** at a lit fire. The module never moves the cursor. It requires the actual prompt, an acknowledged event and the subsequent repair request. It checks the player, location, equipped actor, current/max life, index, item, fusion, icon key, effect and value. A mismatched category or slot, an expired offer, loading, a full weapon or an unsupported item cannot start disarm. The supported trial is limited to damaged fused weapons with zero ExtraLife and no bonus, excluding the Master Sword. Only the fused Topaz Rod was validated through this menu.

The active item is released using EventPlayerSwitchEquipment. The SDK waits for the slot to clear and the actor to disappear, submits one Life change and checks the committed result. EquipActiveEquipmentFromPouch selects the current cursor. Success requires a new active actor in the original slot with matching identity and maximum life. Rest leads to the original time-of-day dialog. Craft has no provider. The UI can return directly to the fire prompt after repair, so check actual durability independently.

## Acceptance

With a same-name weapon in another slot, try the other slot and the same numeric index in Materials. Both must leave the entire equipment snapshot and original active actor unchanged. Then match the cursor to the equipped item. Record all weapons, bows and shields before and after, including the detached intermediate state, and confirm both stored and active durability. Verify Rest and cancel, confirm Craft leaves wood and arrows unchanged, and restore the disposable profile and overlay.

Do not release without interruption testing. If the event, player or selection disappears after disarm, the module stops rather than equipping an unrelated item. It cannot guarantee recovery from an interrupted in-flight action. The shared dialog integer is an event handshake, not an item identifier. Tested on the English UI. No test command, controller emulation, fixed map position or fixture slot is used by the module.
