# Optional campfire repair and arrow crafting for 1.4.3

This optional SDK build contains the campfire module. Build from the repository root into a separate output directory. The ordinary build remains unchanged.

```sh
make -f Makefile -f optional/campfire/build.mk OUT=build/campfire campfire-test campfire-sdk
python3.14 -B optional/campfire/gen/campfire_ui.py "$DISPOSABLE_ROMFS" "$NEW_OVERLAY"
```

Use a new empty scratch parent for the new overlay directory. Its event and messages are generated locally from the owner's game. Keep the generated files private. Use the matched 1.4.3 names table with the entries from names.txt and g_pouch_mgr. Never load the old standalone campfire library alongside this SDK. Use a fresh disposable profile, the exclusive game slot and separate overlay, loader, SDK, proof, cache, settings, input and socket. No installer or hot swap is included.

At a lit fire choose **Use Campfire → Repair Gear**. The target is the equipped melee weapon at the time of the offer. Leave the inventory cursor anywhere. The module requires a fresh prompt, an acknowledged event, a repair request and a matching player, pouch manager, location, equipped slot, actor, life, fusion and effect. It refuses empty, changed, full and unsupported targets before disarming.

The module accepts damaged fused weapons without a bonus and unfused weapons with a positive AttackUpPlus. Both require zero ExtraLife. The Master Sword, bows, shields, durability bonuses and other combinations are excluded. The two live examples were a Topaz Rod and an Eightfold Blade with attack +7.

EventPlayerSwitchEquipment releases the weapon. After the active actor and equipped index clear, the module verifies the original slot, submits one Life change and checks the result. It calls the native pouch selection function once with the original weapon category and index. It never moves the cursor or searches by name. Only after the replacement actor and stored weapon agree at maximum durability does the HUD show Repaired and the final value for six seconds. Rest opens the original time dialog.

## Craft 5 Arrows

At a lit fire choose **Use Campfire → Craft 5 Arrows**. Each confirmation exchanges one bundle of wood for five normal arrows. At 995 or more arrows, or without wood, the dialog refuses the whole exchange. At 994 the exchange fills the stack to 999.

The module checks both inventory count views before submitting the pair of pouch operations. It waits for two matching observations of both deltas before reporting success. A stable partial change triggers one compensating operation per affected stack and a check against the starting counts. A player change or an unresolved result after 90 ticks blocks further exchanges for the session. Avoid other inventory writers during the exchange. The game exposes separate operations, so a process exit, a late independent write or a failed reversal can interrupt recovery.

## Acceptance

Try a different weapon with the same base name and another fusion under the cursor, then the same numeric slot in Materials. Confirm the cursor stays put and only the equipped weapon gains durability. Compare all equipment before, during detachment, after the update and after re-equipping. Verify refusal with no equipped weapon, Rest and cancel, and unchanged equipment after crafting. Confirm two consecutive trades, refusal at 995, success at 994, spending the last bundle and refusal at zero. In a disposable diagnostic build separately suppress each operation, check both counts return to baseline, then confirm a fresh trade succeeds exactly once. Restore the disposable profile and overlay.

## Interruptions

Cancel before accepting to keep the original equipment. An interruption after disarm can leave the weapon in the pouch. Check your equipment and re-equip it manually if desired. A new selection takes priority. The module never automatically resumes an interrupted request.

Before native re-equip, a confirmed Life change can be undone only on the original inactive row while the player, inventory, item, fusion, effect and expected Life still match. A switch to a different slot leaves that selection alone. The yellow **Stopped** notice remains until the next campfire menu. **Undone** requires a successful readback. If the HUD asks you to check life and equipment, the result is uncertain. Check the pouch before another attempt. There is no recovery guarantee across process termination, save loads, changed inventory identity, an unavailable HUD or after native re-equip has been dispatched.

Acceptance used the English menu in an isolated 1.4.3 session. Cancel at the choice, switch the module off after disarm and again after the Life update, leave the fire during the update, and select a differently fused weapon with the same base name during the update. For each case compare all equipment rows and the active selection, require no success notice and verify that re-enabling does not resume the old request. The location test covers leaving interaction range. It does not detect an extinguished fire independently of the native event. The dialog integer only coordinates the event. The feature uses no test commands, simulated input, fixed location or fixture slot.

The generator is for a fresh private overlay. Do not replace an existing shared manifest, language pack or resource table wholesale. Preserve unrelated overrides and back up the existing preview library, SDK, names, event, manifest and size table before upgrading. Only one campfire provider may be loaded.
