# Places in the game's main

<!-- Made by tools/gen/reference.py from data/names.txt: edit that, then make docs. -->

The names mods use for places in the game's code (`h->sym(name)`, `ZN_PLACES`, `ZN_HOOK("name", fn)`, a
script's `game.patch.prefix("name", fn)`), each checked against the game's word there when the loader
reads it. A new one: `tools/zn name main+0x... <name> [what]`; how they are found:
[the RE workflow](../re/workflow.md).

## commands (func, xref, callers) label addresses with them, and make ghidra gives them to Ghidra (zn decomp shows

| Offset | Name | What |
| --- | --- | --- |

## them). zn name <main+0x...> <name> [what] adds one. A site inside a function is a label; a function's start names it.

| Offset | Name | What |
| --- | --- | --- |

## camera (freecam)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x628818` | `lookat_camera_up_z` | fmul s17, s6, s17: the camera's up z (x20 the camera), stored at +0x58 two words on |
| `main+0x628828` | `lookat_camera_update_site` | x19 the controller, x20 the camera: freecam's hook |
| `main+0x91a954` | `minimap_follow_site` | the minimap's position: freecam_map |
| `main+0x722324` | `world_stream_call` | the world streaming around the player: freecam_world |

## map and minimap icons (korok)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x20fc7fc` | `korok_seed_found_test` | cbnz w8: a found seed is hidden |
| `main+0x20fc858` | `korok_pair_found_test` | b.ne: a found pair is hidden |
| `main+0x734670` | `map_icon_frame_load` | the map loop's icon frame |
| `main+0x91cfd0` | `minimap_icon_frame_load` | the minimap loop's icon frame |
| `main+0x734678` | `map_icon_frame_convert` | ucvtf s0, s0: the map loop's frame as unsigned (korok: a nop, its frame signed) |
| `main+0x91cfdc` | `minimap_icon_frame_convert` | the same in the minimap's loop |
| `main+0x734574` | `map_icon_shown_test` | cbz x21: no icon shown yet |
| `main+0x91cad0` | `minimap_icon_shown_test` |  |
| `main+0x734638` | `map_icon_new` | the map loop's "make a new icon" |
| `main+0x91cec4` | `minimap_icon_new` |  |
| `main+0xb9ff8c` | `minimap_icon_mask` |  |
| `main+0x20fc720` | `minimap_zoom_test` |  |

## shields (cart_surf); the weapon object: +0x50c the fused material (byte), +0x240 bit 8 slippery, +0x6f4 surf wear

| Offset | Name | What |
| --- | --- | --- |
| `main+0x2b5050` | `shield_surf_wear_load` | ldr s0, [x0, #0x6f4]: the wear accumulator |
| `main+0x301958` | `shield_surf_hit_wear_load` | the same for a surf hit |

## controller (the loader's pad dispatcher)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x398b590` | `got_GetNpadStates_fullkey` | GOT slots main+0x398b590..0x398b5b0 |
| `main+0x39601e8` | `g_pouch_mgr` | the pouch manager (a pointer) |
| `main+0x24f6b18` | `OneShotAddOrRemovePouchContent_execute` | +0x20 actor name, +0x48 count (<0 removes), +0x40 index (-1 by name), +0x50 the reason's name |
| `main+0x24f731c` | `OneShotAddOrRemovePouchContent_name` |  |
| `main+0x37cec48` | `OneShotAddOrRemovePouchContent_vtable_name` | the vtable slot of getName |
| `main+0xd62b58` | `pouch_can_remove_by_name` | (mgr, const char **name, n, 0, 1): enough of it |
| `main+0x209b754` | `pouch_remove_by_name` | (mgr, const char **name, n, 1, reason, 0) |
| `main+0x20986b0` | `pouch_add` | (mgr, name, ..., reason, count, ...) |
| `main+0x396d628` | `pouch_reason_names` | a pointer to "PickUp Make Use Put Break Sell Buy Scrap Upgrade Event Script ..." |
| `main+0x6e8368` | `pouch_count_by_name` | (*(main+0x3a81678), const char **name, 0): how many of it |
| `main+0x3a81678` | `g_pouch_content_mgr` | the manager pouch_count_by_name takes |
| `main+0x599670` | `actor_request_create` | (actor mgr *main+0x395e008, const char **name, transform *, ActorLink *out, 1, 0...) |
| `main+0xdcf2c4` | `equipment_user_create` | makes a 0x4750-byte EquipmentUser; its request message id (+0x240) = 0x62a00000 |
| `main+0xe25b90` | `equipment_user_on_message` | (equipUser, msg: +4 id, +0x10 payload): request (id == +0x240) copied from payload+0x20 to +0x248 (name buffer +0x298, kind +0x338: 5 = the arrow), the state machine creates it via the bow |
| `main+0x1b64bb0` | `attachment_spawn` | (bow component [bow+0x228]+0x208, const char **name): the material actor requested at the bow |
| `main+0xe26af0` | `equipment_user_attached_event` | msg 0x75e90008: event byte +0x461d \|= 1 << slot (3 = arrow) |
| `main+0x7216f0` | `player_equipment_update` | records the arrow attachment (+0xa40) and bow (+0xa28) on event bit 3 |
| `main+0xcbffa0` | `equipment_user_of` | (actor): [actor+0x228]+0x230 |
| `main+0x4daa94` | `equipment_arrow_attachment` | (equipUser): the nocked arrow (+0xde == 1 in the child list) -> [arrow+0x228]+0x440 -> +0x130 link |
| `main+0x20afab4` | `pouch_use` | (mgr, index, category): the menu pick of the item at index (category 7 or 5); while aiming: the arrow attach request |
| `main+0x4dae80` | `equipment_nocked_arrow` | (equipUser): the nocked arrow's handle (+8 object, +0x10 id) |
| `main+0x6c2fb0` | `equipment_static_equipped` | (equipUser, slot): 1 while its static slot's ActorLink (+0xe0 + slot * 0x18, slot < 12) leads to a live actor; QueryEquipmentUserCheckIsEquippedStatic's |
| `main+0x1d1fdf8` | `arrow_material_check` | bl pouch_can_remove_by_name(mgr, &name, 1, 0, 1) in the arrow's attach: enough for one |
| `main+0x1d1fa58` | `arrow_material_take` | bl pouch_remove_by_name(mgr, &name, 1, 1, 11, 0): the arrow's material taken (reason 11) |
| `main+0x1d1fe48` | `arrow_material_give_back` | an unshot arrow's material back to the pouch (another material picked) |
| `main+0x1c958d0` | `attachment_return` | an attachment let go unused (the draw ended): its material back to the pouch (bl at +0x15c) |
| `main+0xd61a80` | `pouch_category_key` | (mgr, category): the category's game-data key (pouch_use's lookup) |
| `main+0x282ed8` | `game_data_item_at` | (game data, entry out, key, 0x4290322e, index): bit 0 when there is one |
| `main+0x6e8e88` | `game_data_item_name` | (game data, const char **name out, entry, 0x25efa387): bit 0 when named |
| `main+0x395dff0` | `g_game_data` | the game data: **(main+this) |
| `main+0x16fac0` | `game_data_struct_field` | (data, entry out {desc, u32 index, u8}, entry, field hash): a struct field's entry |
| `main+0x6e76d0` | `game_data_string2` | (data, const char **out, entry, hash): the pause menu's string getter |
| `main+0x19f9d4` | `game_data_int` | (data, int *out, entry, hash) |
| `main+0x2a9e5ac` | `game_data_int2` | (data, int *out, entry, hash): the item cell's |
| `main+0x9eee70` | `game_data_bool` | (data, bool *out, entry, hash): the item cell's |
| `main+0x1b02f8` | `game_data_bool2` | (data, bool *out, entry, hash) |
| `main+0x735698` | `game_data_enum` | (data, u32 *out, entry, hash) |
| `main+0x20c0750` | `pouch_cursor_item` | (mgr, int *category, int *index): the pause menu's selected item |
| `main+0x20c31b4` | `pause_item_pass` | per tab (0 armor, 1 bows and arrows, 2 shields, 3 weapons, ...): an item's cell info |
| `main+0x2093e7c` | `pause_bow_item_pass` | (.., .., index): a bow's cell info; its bl to the cell setup at +0x148 |
| `main+0x2094520` | `pause_shield_item_pass` | reads the attachment: info +0x29 fused, +0x2c index, +0x30 category |
| `main+0x2092684` | `pause_weapon_item_pass` |  |
| `main+0x20932dc` | `pause_item_cell_setup` | (.., .., info): fused (+0x29) -> pause_item_overlay_setup, else the plain icon |
| `main+0x210880c` | `pause_item_overlay_setup` | (overlay, index, category): the fused item's names and captured icon |
| `main+0x21079f0` | `pause_item_overlay_frame` | an item cell, every frame (only while the pause menu's item pages show): a fused one's names checked against the game data |
| `main+0x2108360` | `pause_item_overlay_icon` | loads icon/<Category>_%03d.png (attachment 0xe1754905 captured, 0x559d3210 number) |
| `main+0x2108258` | `pause_item_icon_load` | (icon, &name, 0, flag): a cell's plain icon, UI/Tex/Icon/<name>.bntx, through pause_item_overlay_icon |
| `main+0x214ea8` | `res_load` | (binder, &{char *path, int size}, load arg, int *status or 0): a resource requested through a binder (0x28 bytes, zeroed); it loads on the resource threads |
| `main+0xa30e24` | `res_get` | (binder): its resource once loaded, else 0 (a texture's TextureInfo at +0x38, ready when its vtable +0x30 says 1) |
| `main+0x52b904` | `res_unload` | (binder): its resource let go (a reference dropped) |
| `main+0x371ff98` | `res_load_arg_vtable` | a load argument's vtable: {vtable, u8 2, 2, 1, tag, path, 0} as pause_item_overlay_icon builds it |
| `main+0x215360` | `res_load_full` | (binder, &{char *path, int size}, full load arg, int *status or 0): a resource loaded through a binder, as pause_item_overlay_frame asks a cell's icon res_load found no loaded one of (its kind-2 status 8) |
| `main+0x288efec` | `res_loaded` | (binder): 1 when its requested resource has loaded and is not bound yet |
| `main+0x217134` | `res_bind` | (binder, 0): a loaded resource bound to its binder (status 1, flags bit 3): 1 when bound; pause_item_overlay_frame each frame before res_get |
| `main+0x395ec98` | `res_load_full_arg_class` | *: a full load argument's class, its vtable at +0x10: {vtable, u8 1, 2, 1, tag, flags +0x18, heap +0x30, "" +0x60} |
| `main+0x395db78` | `res_empty_text` | *: "" (a full load argument's path: the path object's then) |
| `main+0x395ea40` | `ui_icon_heap_owner` | **: the UI object whose +0xb50 is the heap the item cells' icons load into (main+0x96d83c returns it) |
| `main+0x2176be0` | `pause_item_details` | (menu): title (fused name), pane; skips an unchanged item while menu+0x6a8 is set |
| `main+0x2113fc0` | `pause_item_details_pane` | "<item> + <material>" (T_GripName_00, T_AttachmentName_00) for weapons, shields |
| `main+0x21782b4` | `pause_item_actions` | the item menu's actions by category (br x10 at +0x58); weapons/shields: action 25 |
| `main+0x2173d18` | `pause_item_action_do` | the chosen action (case 0x19: destroy fused material) |
| `main+0x217b5fc` | `pause_menu_events` | the pause menu's event handler (hundreds a second, open or not) |
| `main+0x20ab6c8` | `pouch_destroy_attachment` | (mgr, category, index): the attachment struct cleared |
| `main+0x20af624` | `equipment_params_from_pouch` | an equipped item's actor params (Equipment_Attachment = its material) |
| `main+0x2194be0` | `fused_name` | (out, &item, &material): StaticMsg/AttachedEquipmentNamingRule/<rule> |
| `main+0x20cfef0` | `fused_name_rule` | by the item's category: the weapons' list, the shields', else the default rule |
| `main+0x20d4e40` | `fused_name_base_lookup` | bl msg(.., "ActorMsg/PouchContent", "<item>_BaseName") (tag 2.25) |
| `main+0xce22c0` | `fused_name_base_lookup2` | the same in the other tag expander |
| `main+0x575760` | `save_file_open` | "save:/slot_NN/<file>.sav" opened (bl nn::fs::OpenFile at +0x1cc: w2 the mode, 6 write) |
| `main+0x57592c` | `save_file_open_call` | bl nn::fs::OpenFile(handle, x1 the path, w2 the mode: bit 1 write): the SDK's save events, bow_fuse |

## the game framework's frame (main thread)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x2daa20` | `framework_proc_frame` | once a frame on the game's main thread: vtable +0xe8 (draw), +0xf0 (calc), +0x70 |
| `main+0x2dab78` | `framework_frame_between` | between the frame's +0xe8 and +0xf0 calls: the loader's runner (~100/s here) |
| `main+0x3e5dfc` | `job_calc_main` | the main thread's part of the job system, called from calc (~350/s) |
| `main+0x2bb83e0` | `nn_os_GetCurrentThread` | import stub: the guest thread's ThreadType (the main one outside the guest heap) |

## actors (the SDK's actor.find, player.actor)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x395da68` | `g_actor_mgr` | **(main+this): the actor manager; +0x38 its name index (a tree: [0] left, [1] right, +0x18 the name's hash, +0x20 the actor) |
| `main+0x7d4310` | `name_hash` | (const char *name, 0): the game's string hash (murmur3), as the actor index and game data use |
| `main+0x1a30670` | `actor_mgr_find_by_name` | (mgr, ActorLink *out, const char **name): the index looked up under its mutex |

## bow_fuse's other sites (the arrow's give-backs, the pause menu's category tests)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x1d1ffd4` | `arrow_material_give_back_call` | bl pouch_add in arrow_material_give_back: an unshot arrow's material back |
| `main+0x1c95a2c` | `attachment_return_call` | bl pouch_add in attachment_return: an attachment let go unused goes back |
| `main+0x2093fc4` | `pause_bow_cell_setup_call` | bl to the cell setup in the bows' item pass (x2 the info: +0x29, +0x2c index, +0x30 category) |
| `main+0x2114184` | `pause_details_category_test` | cbnz w21 (the category; w22 the index): the details pane's weapon-or-shield check |
| `main+0x2177088` | `pause_title_category_test` | cbnz w8 (the category; [x29-0x10] the index): the title's check |
| `main+0x217830c` | `pause_actions_switch` | br x10 (x8 the category, w21 the index): the item menu's actions by category |
| `main+0x2178310` | `pause_actions_weapon_case` | the actions switch's weapons' and shields' case ("Destroy fused material", 25) |

## game data, complete (the SDK's gd.* paths; static research 2026-12-09, verified by zn.py check). data = **g_game_data;

| Offset | Name | What |
| --- | --- | --- |

## an entry is {record *, u32 index, u8 in an array @+0xc}; writes are queued (readers see the pending value)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x3cffe8` | `game_data_struct_by_hash` | (data, entry *out, hash): a top-level struct's entry, w0 1 when found |
| `main+0x6e044c` | `game_data_float` | (data, float *out, entry, hash): bit 0 when found (the float table, data+0x1a0) |
| `main+0x16fdcc` | `game_data_set_int` | (data, s32, entry, hash): queued |
| `main+0x2a9f6f8` | `game_data_add_int` | (data, delta, entry, hash): queued add (an arrow shot: bl at main+0x1b78ce4) |
| `main+0x2a9fcd0` | `game_data_set_int_b` | (data, s32, entry, hash): a second int setter |
| `main+0x923d20` | `game_data_set_bool` | (data, bool, entry, hash) |
| `main+0x170490` | `game_data_set_float` | (data, entry, hash, float s0) |
| `main+0x170210` | `game_data_set_enum` | (data, u32, entry, hash) |
| `main+0x282280` | `game_data_set_string` | (data, const char **, entry, hash) |
| `main+0x61fdd0` | `game_data_int_top` | (data, int *, hash): a top-level value, bit 0 when found |
| `main+0x874828` | `game_data_int_top_at` | (data, int *, hash, index) |
| `main+0x5b92cc` | `game_data_float_top` | (data, float *, hash) |
| `main+0x8a1964` | `game_data_bool_top` | (data, bool *, hash) |
| `main+0x2aa410c` | `game_data_enum_top` | (data, u32 *, hash) |
| `main+0x5ff61c` | `game_data_string_top` | (data, const char **, hash) |
| `main+0x8abfd0` | `game_data_vec3_top` | (data, float[3] *, hash) |
| `main+0x16ee70` | `game_data_set_int_top` | (data, s32, hash) |
| `main+0x2a9ecd8` | `game_data_set_int_top_at` | (data, s32, hash, index) |
| `main+0x31d824` | `game_data_set_float_top` | (data, hash, float s0) |
| `main+0x66de24` | `game_data_set_bool_top` | (data, bool, hash) |
| `main+0x50f204` | `game_data_set_enum_top` | (data, u32, hash) |
| `main+0xb54830` | `game_data_set_string_top` | (data, const char **, hash) |
| `main+0x5ed2a0` | `game_data_set_vec3_top` | (data, const float[3] *, hash) |

## the pouch's counts are game data: Pouch.<Category>.Content[i].StockNum (weapons, bows, shields: Name, Life)

| Offset | Name | What |
| --- | --- | --- |
| `main+0xd61d6c` | `pouch_category_size` | (mgr, category): its Content's size (-1 for 9, 10) |
| `main+0x209f978` | `pouch_count_stat` | (category, signed delta, reason): from pouch_add / pouch_remove_by_name |
| `main+0x1b78ce4` | `arrow_shot_take_call` | bl game_data_add_int(data, -1, Pouch.Arrow.Content[selected], StockNum) |

## messages (localized text)

| Offset | Name | What |
| --- | --- | --- |
| `main+0xb3e3c0` | `msg_lookup` | (mgr, out, file, label): 0 ok, 1 empty, 2 no label, 3 no file |
| `main+0x20d47c0` | `msg_tag_expand` | the UTF-16 tag expander holding fused_name_base_lookup (0x0e tag, 0x0f close) |

## spawning actors

| Offset | Name | What |
| --- | --- | --- |
| `main+0x3ad7450` | `g_actor_creator` | *(main+this): actor_request_create's x0 |
| `main+0x59a9f0` | `actor_create_apply_arg` | CreateArg +0x90 mask: 1 position, 2 rotation (Matrix33f +0xc), 4 scale (+0x30) |
| `main+0x97df04` | `actor_handle_release` | (void **slot, 1): the requested actor deleted, the slot cleared |

## the AI nodes' interface (slots 5-8 wrap 24-27; 15 the result: status >> 30, 0 None 1 Busy 2 Success 3 Failure)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x1cc244` | `ai_param_int_in` | (node, const char **name, slot *, 1, 0): ints and every enum input (s32) |
| `main+0x13c4` | `ai_node_bind` | slot 5: slot 24 (parameters), then slot 29 (post-init) |
| `main+0x22e84` | `ai_node_result_default` | slot 15: status >> 30 |
| `main+0x1bb410` | `ai_node_enter` | the engine's: status &= 0x3ffffff4, then slot 6 (onEnter, slot 25) |
| `main+0x1920` | `ai_node_update` | the engine's: slot 7 (onUpdate, slot 26), status bit 1, the result from slot 15 |
| `main+0x19e7d4` | `ai_node_leave` | the engine's: slot 8 (onLeave, slot 27) |
| `main+0x2b09314` | `ai_query_on_enter` | the Query base's slot 25: slot 34, then Success |
| `main+0x2b09278` | `ai_oneshot_on_enter` | the OneShot base's slot 25: slot 34 with a copy of the argument |
| `main+0x1fd4aa8` | `ai_execute_on_enter` | the Execute base's slot 25: ret (an Execute node's own enter replaces it) |
| `main+0x1fe4ea8` | `ai_seq_oneshot_on_enter` | the sequence OneShot base's slot 25: slot 34 |
| `main+0x1fe4ee0` | `ai_seq_query_on_enter` | the sequence Query base's slot 25: slot 34 |
| `main+0x1f2dd24` | `ai_trigger_on_enter` | the Trigger base's slot 25: +0x20 (IsDrive's last value) cleared, slot 34 |
| `main+0x1f2dd58` | `ai_trigger_on_update` | the Trigger base's slot 26: IsDrive (+0x28) rising: slot 35, the work |
| `main+0x1f2d1c8` | `ai_hold_on_enter` | the Hold base's slot 25: slot 34 (float *step) |
| `main+0xc8cda0` | `ai_hold_on_update` | the Hold base's slot 26: slot 35 each frame |
| `main+0x1f2d230` | `ai_hold_on_leave` | the Hold base's slot 27: slot 36 |
| `main+0x1f2d338` | `ai_operate_on_enter` | the Operate base's slot 25: a logic graph's operator |
| `main+0x2b093a4` | `ai_selector_on_enter` | the Selector base's slot 25: picks a child node (not run by itself) |
| `main+0x244974` | `ai_seq_selector_on_enter` | the sequence Selector base's slot 25: picks a child node |
| `main+0x2e0728` | `ai_node_post_init` | slot 29: listeners (slots 32, 33) linked into the owner through its vtable |
| `main+0x2aed7d4` | `ai_root_calc` | makes the CalcArg {ctx *, float step rate, float delta time, u8 1} the slots take |
| `main+0x6a920` | `heap_new` | (size, heap, align): the node classes' create functions allocate with it |
| `main+0x41cd44` | `player_life_component_load` | ldr x23, [components, #0x2f8]: the player's life component (then player_life_update) |
| `main+0x4400b0` | `player_life_update` | (life component, ...): each frame, the life clamped to the max; [+0x1830] the life's entry (u32 quarter hearts at +8), [+0x1838] the max's |
| `main+0x318558` | `stamina_component_load` | ldr x8, [components, #0x3a8]: the player's stamina component |
| `main+0x318b10` | `stamina_of_component` | mov w8, #0x1390: the stamina's place in its component (add x20, x19, x8; bl stamina_update) |
| `main+0x31d1e8` | `stamina_update` | (stamina, ...): its frame: +0x74 the stamina (f32), +0x78 the extra; PlayerStatus.Stamina written by its hash (+0x64) |
| `main+0x20b356c` | `pouch_menu_use` | (menu pouch player, w1 category, w2 index, x3 message): a pause-menu item used (EatFood: eaten) |
| `main+0x20b3acc` | `pouch_eat_take_call` | bl game_data_add_int(data, -1, the item's entry, StockNum): an item eaten from the pause menu |
| `main+0x401920` | `ui_pane_find` | (pane, const char *name): the pane of that name under it (the game's find by name), 0 for none |
| `main+0xba1730` | `ui_text_set` | (layout wrapper, const char *pane or part/pane, message, 1, 0): a text pane's text by its name (443 callers) |
| `main+0xba42c0` | `msg_get` | (out message, {file, label}, args, n): a message from LayoutMsg/... into out |
| `main+0xba4270` | `msg_init` | (message): an empty message (before msg_get) |
| `main+0x20f3de4` | `pause_cell_number` | (cell, value): a cell's number (T_Num_00, LayoutMsg/Pouch_00 7000: the attack) through the UI number var (hash 0xc66e58f2) |
| `main+0xc8ecf4` | `pouch_info_bind` | (info panel, heap): the details panel's parts found (Pa_WeaponParam_00, _01, Pa_FoodParam_00 ...) |
| `main+0x6de7e0` | `hud_status_update` | (PlayerStatus3D's controller): each frame on the HUD's thread, the stamina wheel's place (N_StaminaGauge_00 at +0x1b8, set at +0x244) by the player's, the extra stamina and energy gauges' (+0x1c8, +0x1f0) |
| `main+0x3960158` | `ui_screens` | **this: the UI's screens: +0x08 their count, +0x10 them, +0x28 their index by name hash ({u32 hash, u32 place} at +0x18, +0x24 how many), as guide_release finds the control guide (0x5528d3d9) |
| `main+0x2147df0` | `guide_build` | (control guide screen, GuideType index): its slots filled from UI/CtrlGuideSetTable's set of that type (key, message, alpha 0xff, shown), the rest hidden, its row aligned again |
| `main+0x4cb540` | `guide_release` | (GuideType index): the control guide's type released (screen+0x1b8's bit), the next one built or the slots hidden |
| `main+0x20ebc78` | `guide_slot_key` | (guide slot, GuideKey index): its button, T_Icon_00 (the key's StaticMsg/GuideKeyIcon character, the button font's) |
| `main+0x20ebd00` | `guide_slot_text` | (guide slot, message): its text, T_Guide_00 |
| `main+0xd3b420` | `guide_slot_show` | (guide slot, 0): shown (as guide_build shows a filled slot) |
| `main+0x406760` | `ui_layout_pane` | (layout wrapper, const char *name): a pane of it by its name |
| `main+0x679a8c` | `ui_align_again` | (screen, pane): the alignment panes in it laid out again (+0xdd = 1) |

## Map and conditional journal tracking (1.4.3)

| Offset | Name | What |
| --- | --- | --- |
| `main+0x723b58` | `map_readout_write` |  |
| `main+0x917ebc` | `map_screen_update` |  |
| `main+0x917f30` | `map_screen_state_test` |  |
| `main+0x917f4c` | `map_update_on_test` |  |
| `main+0x917fac` | `map_mode_test` |  |
| `main+0x2154790` | `map_full_update` |  |
| `main+0x21551a0` | `map_cursor_offset` |  |
| `main+0x21551ec` | `map_panel_test` |  |
| `main+0x2154ec0` | `map_height_tile_name` |  |
| `main+0x2155104` | `map_height_load` |  |
| `main+0x2156c8c` | `map_height_sample` |  |
| `main+0xb9bbc4` | `res_handle_data` |  |
| `main+0x3970780` | `res_handle_data_type` |  |
| `main+0x918880` | `map_coord_text` |  |
| `main+0x919f7c` | `minimap_heading_store` |  |
| `main+0xb12818` | `game_data_uint_top` |  |
| `main+0x3a59c40` | `g_challenge_mgr` |  |
| `main+0xcbed80` | `quest_clear_selected` |  |
