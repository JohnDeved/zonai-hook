# The SDK's natives

From `include/zonai/natives.def` (C: `sdk->area_name(...)`; socket: `tools/zn call
area.name ...`; JavaScript: `game.area.name(...)`).

## node.run

`int node_run(const char *name, const char *args, uint64_t owner, char *out)`: a game node run by name: args "Param=value ..." (vec3 x,y,z), owner the actor it runs as (0: none); its outputs as "Param = value" lines into out: 1 when it ran, else 0 and why.

Arguments: string, string, actor (a pointer; the socket and JavaScript take `player`), char[4096] out; returns int.

## pouch.count

`int pouch_count(const char *item)`: how many of an item the pouch holds (equipped ones too; a change made this frame shows from the next).

Arguments: string; returns int.

## pouch.add

`int pouch_add(const char *item, int n)`: n of an item into the pouch (negative: out): 1 when it ran.

Arguments: string, int; returns int.

## gd.get_int

`int gd_get_int(const char *path, int *value)`: a game data int by path ("Pouch.Bow.Content[2].Life", a top-level name, "Name[3]"): 1 when there is one (any thread).

Arguments: string, int out; returns int.

## gd.set_int

`int gd_set_int(const char *path, int value)`: a game data int set by path: 1 when it ran (the game applies it as its frame commits: read it a frame on).

Arguments: string, int; returns int.

## gd.get_bool

`int gd_get_bool(const char *path, int *value)`: a game data bool (0 or 1) by path: 1 when there is one (any thread).

Arguments: string, int out; returns int.

## gd.set_bool

`int gd_set_bool(const char *path, int value)`: a game data bool set by path: 1 when it ran.

Arguments: string, int; returns int.

## gd.get_float

`int gd_get_float(const char *path, float *value)`: a game data float by path: 1 when there is one (any thread).

Arguments: string, float out; returns int.

## gd.set_float

`int gd_set_float(const char *path, float value)`: a game data float set by path (not an array's item): 1 when it ran.

Arguments: string, float; returns int.

## player.actor

`uint64_t player_actor(void)`: the player's actor (0 while there is none).

Arguments: none; returns actor (a pointer; the socket and JavaScript take `player`).

## player.pos

`int player_pos(float *xyz)`: the player's position: 1 when it is known.

Arguments: float[3] out; returns int.

## actor.name

`int actor_name(uint64_t actor, char *out)`: an actor's name (64 bytes): 1 when it has one.

Arguments: actor (a pointer; the socket and JavaScript take `player`), char[64] out; returns int.

## actor.find

`uint64_t actor_find(const char *name)`: an actor by name, from the actor manager's index: 0 when none.

Arguments: string; returns actor (a pointer; the socket and JavaScript take `player`).

## store.get

`int store_get(const char *mod, const char *key, char *out)`: a value the mod keeps with the save slot (out: 256 bytes): 1 when there is one (any thread).

Arguments: string, string, char[256] out; returns int.

## store.set

`int store_set(const char *mod, const char *key, const char *value)`: a value kept with the save slot, written with the game's next save; "" takes it out (any thread).

Arguments: string, string, string; returns int.

## store.slot

`int store_slot(void)`: the save slot the store holds (the last one loaded), -1 before a load.

Arguments: none; returns int.

## enums.value

`int enums_value(const char *type, const char *member, int *value)`: an enum member's value (the game's enums: tools/zn enums): 1 when the enum has the member (any thread).

Arguments: string, string, int out; returns int.

## enums.name

`int enums_name(const char *type, int value, char *out)`: the member of an enum with this value (64 bytes): 1 when there is one (any thread).

Arguments: string, int, char[64] out; returns int.

## enums.members

`int enums_members(const char *type, char *out)`: an enum's members as "Member = value" lines: how many (any thread).

Arguments: string, char[4096] out; returns int.

## gd.get_string

`int gd_get_string(const char *path, char *out)`: a game data string (64 bytes) by path: 1 when there is one (any thread).

Arguments: string, char[64] out; returns int.

## gd.set_string

`int gd_set_string(const char *path, const char *value)`: a game data string set by path (63 bytes at most): 1 when it ran.

Arguments: string, string; returns int.

## gd.get_enum

`int gd_get_enum(const char *path, char *out)`: a game data enum by path: its member's name (64 bytes): 1 when there is one (any thread).

Arguments: string, char[64] out; returns int.

## gd.set_enum

`int gd_set_enum(const char *path, const char *member)`: a game data enum set by path to the member named: 1 when it ran (the member is one of the game data's).

Arguments: string, string; returns int.

## gd.get_vec3

`int gd_get_vec3(const char *path, float *xyz)`: a top-level game data vec3 by name: 1 when there is one (any thread).

Arguments: string, float[3] out; returns int.

## gd.size

`int gd_size(const char *path)`: a game data struct array's size ("Pouch.Bow.Content": the pouch's bows at most), 0 for none (any thread).

Arguments: string; returns int.

## pouch.list

`int pouch_list(int category, char *out)`: a pouch category's items as lines "index name count [effect value]" (count: the stock, or the life of a weapon, bow, shield): how many (any thread).

Arguments: PouchCategory (a member's name, or its int), char[4096] out; returns int.

## pouch.equipped

`int pouch_equipped(int category)`: the equipped item's index in a category (Pouch.<Category>.EquipIndex), -1 for none (any thread).

Arguments: PouchCategory (a member's name, or its int); returns int.

## pouch.use

`int pouch_use(int category, int index)`: the menus' pick of the item at index (pouch_use: a material picked while aiming goes onto the arrow): 1 when it ran (the game's threads).

Arguments: PouchCategory (a member's name, or its int), int; returns int.

## pouch.remove

`int pouch_remove(const char *item, int n, int reason)`: n of an item taken out of the pouch, for a reason (PouchReason): 1 when there were enough (the game's threads).

Arguments: string, int, PouchReason (a member's name, or its int); returns int.

## pouch.destroy_attachment

`int pouch_destroy_attachment(int category, int index)`: the fused material of the item at index destroyed (the menu's "Destroy fused material"): 1 when it ran (the game's threads).

Arguments: PouchCategory (a member's name, or its int), int; returns int.

## pouch.cursor

`int pouch_cursor(char *out)`: the pause menu's selected item as "<Category> <index>": 1 when there is one.

Arguments: char[64] out; returns int.

## player.equipped

`uint64_t player_equipped(int slot)`: the actor in one of the player's equipment slots (DynamicEquipmentSlot: Weapon, Bow, Shield...), 0 for none.

Arguments: DynamicEquipmentSlot (a member's name, or its int); returns actor (a pointer; the socket and JavaScript take `player`).

## actor.pos

`int actor_pos(uint64_t actor, float *xyz)`: an actor's position: 1 when it has one.

Arguments: actor (a pointer; the socket and JavaScript take `player`), float[3] out; returns int.

## actor.spawn

`int actor_spawn(const char *name, const float *xyz)`: an actor made at a position (Item_Fruit_A ...; the game makes it within frames): 1 when the game took the request (none while there is no player).

Arguments: string, float[3] (x,y,z; [x, y, z] in JavaScript); returns int.

## msg.text

`int msg_text(const char *file, const char *label, char *out)`: a message's text in the game's language ("ActorMsg/PouchContent", "Item_Enemy_18_Name"), its tags left out: 1 when it has one.

Arguments: string, string, char[4096] out; returns int.

## node.start

`int node_start(const char *name, const char *args, uint64_t owner)`: an Execute node started over frames (args and owner as node.run's): its id (node.state says how it runs, or why it was refused), 0 when 16 run already.

Arguments: string, string, actor (a pointer; the socket and JavaScript take `player`); returns int.

## node.state

`int node_state(int id, char *out)`: a started node's state, "<Name>: busy|success|failure|stopped|... after N frames (status ...)", then its outputs as "Param = value" lines: 1 while it is kept.

Arguments: int, char[4096] out; returns int.

## node.stop

`int node_stop(int id)`: a started node stopped (left, as the game leaves it) and forgotten: 1 when it was.

Arguments: int; returns int.

## gd.hash

`int gd_hash(const char *name)`: a game data name's hash (murmur3, as the game's getters take it; an enum member's: its value) (any thread).

Arguments: string; returns int.

## pouch.count_now

`int pouch_count_now(const char *item)`: how many of an item the pouch holds (pouch_count_by_name: a change made this frame shows from the next) (any thread).

Arguments: string; returns int.

## pouch.index

`int pouch_index(int category, const char *item)`: an item's index in its category (as pouch.list has it), -1 when the pouch has none (any thread).

Arguments: PouchCategory (a member's name, or its int), string; returns int.

## pouch.item

`int pouch_item(int category, int index, char *name, int *count, char *effect, int *value)`: the item at index: its name, count (the stock, or the life of a weapon, bow, shield), effect ("None" for none) and its value: 1 when there is one (any thread).

Arguments: PouchCategory (a member's name, or its int), int, char[64] out, int out, char[64] out, int out; returns int.

## gd.record

`uint64_t gd_record(const char *path)`: the record of the game data entry holding a struct path's last part ("Pouch.Bow.Content[0].Name": the bows' items'), 0 for none (any thread).

Arguments: string; returns actor (a pointer; the socket and JavaScript take `player`).

## player.equip_user

`uint64_t player_equip_user(void)`: the player's EquipmentUser (as the game had it at the last frame; 0 while there is no player) (any thread).

Arguments: none; returns actor (a pointer; the socket and JavaScript take `player`).

## mem.u8

`int mem_u8(uint64_t address, uint64_t *value)`: the byte at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, U; returns int.

## mem.u16

`int mem_u16(uint64_t address, uint64_t *value)`: the 16-bit number at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, U; returns int.

## mem.u32

`int mem_u32(uint64_t address, uint64_t *value)`: the 32-bit number at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, U; returns int.

## mem.u64

`int mem_u64(uint64_t address, uint64_t *value)`: the 64-bit number (a pointer) at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, U; returns int.

## mem.f32

`int mem_f32(uint64_t address, float *value)`: the float at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, float out; returns int.

## mem.f64

`int mem_f64(uint64_t address, double *value)`: the double at an address: 1 when it could be read (fault-safe: none where nothing is mapped) (any thread).

Arguments: u, D; returns int.

## mem.set_u8

`int mem_set_u8(uint64_t address, uint64_t value)`: a byte written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, u; returns int.

## mem.set_u16

`int mem_set_u16(uint64_t address, uint64_t value)`: a 16-bit number written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, u; returns int.

## mem.set_u32

`int mem_set_u32(uint64_t address, uint64_t value)`: a 32-bit number written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, u; returns int.

## mem.set_u64

`int mem_set_u64(uint64_t address, uint64_t value)`: a 64-bit number written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, u; returns int.

## mem.set_f32

`int mem_set_f32(uint64_t address, float value)`: a float written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, float; returns int.

## mem.set_f64

`int mem_set_f64(uint64_t address, double value)`: a double written at an address: 1 when written (only where the game's memory is writable, not main's code) (any thread).

Arguments: u, d; returns int.

## pouch.tag_set

`int pouch_tag_set(int category, int index, const char *mod, const char *value)`: a mod's tag on the pouch item at index (value: 63 bytes; "" takes it off): it follows the item as the pouch changes (sorted, used, equipped; gone: dropped, event pouch_tag) and is saved with the slot; 1 when set, 0 for an empty place or while a save loads (any thread).

Arguments: PouchCategory (a member's name, or its int), int, string, string; returns int.

## pouch.tag_get

`int pouch_tag_get(int category, int index, const char *mod, char *out)`: the mod's tag on the pouch item at index (64 bytes): 1 when it has one (any thread).

Arguments: PouchCategory (a member's name, or its int), int, string, char[64] out; returns int.

## pouch.tag_index

`int pouch_tag_index(int category, const char *mod, const char *value)`: the place of the item the mod tagged with value ("": any of its tags), -1 for none (any thread).

Arguments: PouchCategory (a member's name, or its int), string, string; returns int.

## gd.fake

`int gd_fake(const char *path, const char *value)`: a game data field (a struct's: "Pouch.Bow.Content[0].Life") answered with value whenever the game reads it, as the field's own kind (int, bool, float, enum member, string), till gd.unfake: 1 when set (any thread).

Arguments: string, string; returns int.

## gd.unfake

`int gd_unfake(const char *path)`: the game's own value for a field gd.fake answered: 1 when it was faked (any thread).

Arguments: string; returns int.

## icon.compose

`int icon_compose(const char *base, const char *overlay, int category, int number)`: a captured icon as the game makes a fused item's: base's icon with overlay's in its lower right corner (actor names; <data>/zonai/icons), written as <Category>_<number>.png where the pause menu loads it (number -1: a free one; the file comes a moment later): its number, -1 for none (any thread).

Arguments: string, string, PouchCategory (a member's name, or its int), int; returns int.

## icon.drop

`int icon_drop(int category, int number)`: a captured icon icon.compose made taken away: 1 when it was one (any thread).

Arguments: PouchCategory (a member's name, or its int), int; returns int.

## menu.refresh

`int menu_refresh(void)`: the pause menu's item details drawn again at its next event (a fused item's name, its icon): 1 when the menu is open (any thread).

Arguments: none; returns int.

## player.nocked_arrow

`uint64_t player_nocked_arrow(void)`: the arrow on the player's bow (nocked), 0 for none (the game's threads).

Arguments: none; returns actor (a pointer; the socket and JavaScript take `player`).

## actor.arrow_material

`int actor_arrow_material(uint64_t arrow, char *out)`: the material fused onto an arrow while it is on it (64 bytes): 1 when there is one (any thread).

Arguments: actor (a pointer; the socket and JavaScript take `player`), char[64] out; returns int.

## player.life

`int player_life(int *now, int *max)`: the player's life and its max, in quarter hearts: the actor's own (game data's PlayerStatus.Life is a copy of it): 1 while there is a player.

Arguments: int out, int out; returns int.

## player.set_life

`int player_set_life(int quarters)`: the player's life set, in quarter hearts (at most its max; 0: dead): the actor's own, game data's copy follows a frame on: 1 when set.

Arguments: int; returns int.

## player.stamina

`int player_stamina(float *now, float *extra)`: the player's stamina and extra (yellow) stamina: the actor's own (its max: game data's PlayerStatus.MaxStamina): 1 while there is a player.

Arguments: float out, float out; returns int.

## player.set_stamina

`int player_set_stamina(float stamina)`: the player's stamina set (0 to game data's PlayerStatus.MaxStamina): the actor's own: 1 when set.

Arguments: float; returns int.

## icon.texture

`uint64_t icon_texture(const char *actor)`: an item's icon as a texture to draw (a ui2d TextureInfo for a picture pane's material): the game's own, UI/Tex/Icon/<actor>.bntx, loaded as the pause menu's cells load theirs and kept loaded; 0 until it has loaded (ask again a frame on: one the game has not loaded is loaded in full, as a cell loads its own, a few frames on) (any thread: the loads run at the game's next frames).

Arguments: string; returns actor (a pointer; the socket and JavaScript take `player`).

## map.cursor

`int map_cursor(float *xyz, int *layer)`: where the full map's cursor points (not the player): xyz the world's x (east), y (the height of the map's own height tile under it, NaN when the game has none loaded there or the layer has no ground there), z (south), as actors' positions (the map's readout shows x, -z, y - 105.5); layer 0 sky, 1 surface, 2 depths (the map's tab): 1 while valid (map.state 4, 5 or 6), else 0 (read only: no hook, nothing written) (any thread).

Arguments: float[3] out, int out; returns int.

## map.state

`int map_state(void)`: the full map's state: 0 no map screen, 1 its update off (loading, a warp, handing over to another menu), 2 closed (the minimap), 3 a large dungeon's floor map, 4 open, 5 open with its stamp box, action window or sensor box up, 6 a message dialog over it (sdk.h's SDK_MAP_*; read only: no hook, nothing written) (any thread).

Arguments: none; returns int.

## map.blip_add

`int map_blip_add(const char *owner, float x, float z, int layer)`: a map blip: a mark of the mod's (owner: its name, 31 bytes) at the world's x, z on a layer (0 sky, 1 surface, 2 depths), drawn over the full map where the game draws that place while the map shows that layer; kept by the SDK only (never saved; not a pin or a stamp of the player's): its id, 0 when 64 are in use or the place is off the world (any thread).

Arguments: string, float, float, int; returns int.

## map.blip_move

`int map_blip_move(int id, float x, float z, int layer)`: a map blip moved to the world's x, z on a layer: 1 when there is that blip (any thread).

Arguments: int, float, float, int; returns int.

## map.blip_remove

`int map_blip_remove(int id)`: a map blip taken away: 1 when there was that blip (any thread).

Arguments: int; returns int.

## map.blip_clear

`int map_blip_clear(const char *owner)`: every map blip of owner's taken away: how many (any thread).

Arguments: string; returns int.

## map.blip_place

`int map_blip_place(int id, float *xyz)`: where a map blip is drawn now: xyz its place in the game's UI (x, y: 1920 x 1080, 0, 0 its centre, y up, as the map puts its cursor) and the map's zoom scale: 1 while it is drawn (the full map shown on its layer, not under a dialog, the place on the screen), else 0 and NaNs (any thread).

Arguments: int, float[3] out; returns int.

## reserved.legacy

`int reserved_legacy(int category, int index, int value)`: reserved SDK v1 compatibility slot before map.icon_add; always returns zero.

Arguments: int, int, int; returns int.

## map.icon_add

`int map_icon_add(const char *owner, float x, float z, int layer, int rgba)`: a map icon of the mod's (owner: its name, 31 bytes): a dot at the world's x, z on a layer (0 sky, 1 surface, 2 depths) in a colour 0xRRGGBBAA (0: the SDK's), drawn on the full map and the minimap where the game draws that place while it shows that layer; kept by the SDK only (never saved; not a pin or a stamp of the player's; through a reload of sdk.dylib): its id, 0 when 64 shapes are in use or the place is off the world (any thread).

Arguments: string, float, float, int, int; returns int.

## map.icon_move

`int map_icon_move(int id, float x, float z, int layer)`: a map icon moved to the world's x, z on a layer: 1 when there is that icon (any thread).

Arguments: int, float, float, int; returns int.

## map.poly_add

`int map_poly_add(const char *owner, const char *points, int layer, int fill, int line)`: a map polygon of the mod's: its corners "x,z x,z ..." (the world's, 3 to 32) on a layer, its inside and outline 0xRRGGBBAA (0: the SDK's), drawn like an icon (on the minimap cut to it): its id, 0 when 64 shapes are in use or the corners are not that (any thread).

Arguments: string, string, int, int, int; returns int.

## map.poly_set

`int map_poly_set(int id, const char *points, int layer)`: a map polygon's corners and layer set again: 1 when there is that polygon (any thread).

Arguments: int, string, int; returns int.

## map.shape_color

`int map_shape_color(int id, int fill, int line)`: a map icon's or polygon's colours (0xRRGGBBAA: its inside, its ring or outline): 1 when there is that shape (any thread).

Arguments: int, int, int; returns int.

## map.shape_remove

`int map_shape_remove(int id)`: a map icon or polygon taken away: 1 when there was it (any thread).

Arguments: int; returns int.

## map.shape_clear

`int map_shape_clear(const char *owner)`: every map icon and polygon of owner's taken away: how many (any thread).

Arguments: string; returns int.

## map.shape_place

`int map_shape_place(int id, float *xyz)`: where a map shape is drawn now: xyz its place (an icon's, a polygon's first corner on the map) in the game's UI (1920 x 1080, 0, 0 its centre, y up) and the map it is on (1 the full map, 2 the minimap): 1 while it is drawn (its map shown on its layer, not under a dialog, it on the screen or in the minimap), else 0 and NaNs (any thread).

Arguments: int, float[3] out; returns int.

## map.icon_edge

`int map_icon_edge(int id, int clamp)`: minimap icon behavior: 0 hide outside (default), 1 clamp along its bearing inside the padded edge. 1 for a current icon and valid mode, 0 otherwise. Does not change polygons or the full map..

Arguments: int, int; returns int.

## quest.count

`int quest_count(void)`: how many quests the game has (<data>/zonai/quests.txt's, data/game/quests.txt), each one's index for quest.item: 0 when the list is unavailable (any thread).

Arguments: none; returns int.

## quest.item

`int quest_item(int index, char *id, char *category, char *step, int *selected)`: the quest at index (0 to quest.count - 1) while the journal has it (listed, begun, its text shown, not complete): its id (the game's challenge name), category (Main, ImportantMini, Sub, Mini: the journal's tabs in order), its step now, and selected (1 the journal's selected quest, 0 not, -1 unknown); 1 when the journal has it, read only (any thread).

Arguments: int, char[64] out, char[64] out, char[64] out, int out; returns int.

## quest.text

`int quest_text(const char *id, char *shown, char *tab, char *title, char *objective)`: a quest the journal has, in the game's language as the journal shows it: the step whose text it shows (its step now, or the last one before with a text of its own), the journal's tab, the quest's title and that text (tags left out); 1 when the journal has it and its title was found, read only.

Arguments: string, char[64] out, char[256] out, char[256] out, char[4096] out; returns int.

## quest.tracked

`int quest_tracked(char *id, char *shown, char *title, char *objective)`: the yellow tracking marker, independent of journal focus: 1 for an open quest with localized text, 0 for no marker, -1 when unavailable or stale. Outputs empty unless 1. Main thread..

Arguments: char[64] out, char[64] out, char[256] out, char[4096] out; returns int.

## quest.clear

`int quest_clear(const char *expected)`: clear tracking only for the specified currently tracked open ID, on the game thread. 1 confirmed, 0 refused, 2 awaiting hash commit, -1 uncertain. Read quest.tracked again, never auto-retry..

Arguments: string; returns int.

## pouch.material_page

`int pouch_material_page(int first, int *next, char *rows)`: material stock from slot first as lines "index name count" including stacks after gaps. Continue at next until -1 in the same main-thread handler. Returns 0 during a load or for an invalid page.

Arguments: int, int out, char[4096] out; returns int.

## actor.spawn_awake

`int actor_spawn_awake(const char *name, const float *xyz)`: request an awake actor by game ID at a clear point 0.5 to 5 metres from the player. 1 accepted, 0 refused. No terrain check, completion guarantee or request ID. Requires the matching SDK.

Arguments: string, float[3] (x,y,z; [x, y, z] in JavaScript); returns int.

## entity.list

`int entity_list(const float *xyz, float radius, const char *type, char *out)`: loaded entities within radius metres of a point (Infinity: any), of one actor type ("": any), nearest first, from the last frame's snapshot. Head line "<complete|partial> frame <n> [reasons] listed <n> outside <n> stale <n> inactive <n>" (inactive: made but not in the world, not listed), then "<id> <type> x y z distance" each (id stable, never reused). 1 complete, 2 partial (reasons in the head), -1 and "unavailable [why]" without an attested lifecycle binding (include/zonai/entity_feed.h). Read only (any thread).

Arguments: float[3] (x,y,z; [x, y, z] in JavaScript), float, string, char[4096] out; returns int.

## entity.pos

`int entity_pos(uint64_t id, float *xyz)`: a loaded entity's position by id, as the last frame's snapshot read it: 1 when it is loaded and was read then. Read only (any thread).

Arguments: u, float[3] out; returns int.

## entity.name

`int entity_name(uint64_t id, char *out)`: a loaded entity's actor type by id (64 bytes): 1 while it is loaded. Read only (any thread).

Arguments: u, char[64] out; returns int.

## actor.spawn_track

`int actor_spawn_track(const char *name, const float *xyz)`: request an awake actor as actor.spawn_awake does (same checks) and follow that request's own game handle: its request id for actor.spawn_state, 0 refused locally or no attested spawn binding (entity_feed.h). Acceptance is not creation. Game thread.

Arguments: string, float[3] (x,y,z; [x, y, z] in JavaScript); returns int.

## actor.spawn_state

`int actor_spawn_state(int request, char *out)`: a tracked spawn: 1 accepted (the game took it this frame), 2 pending, 3 materialized ("materialized <entity id or -> <type> x y z": its own handle's actor in the world), 4 failed ("failed <type>: why"), 5 timeout; 0 unknown (any thread).

Arguments: int, char[4096] out; returns int.

## map.icon_add3

`int map_icon_add3(const char *owner, const float *xyz, int layer, int rgba, int options)`: a map icon as map.icon_add's, at a place in the world with its height: xyz as actors' positions (y NaN: not known). options (sdk.h's SDK_ICON_*, 0 none): 1 a static chevron inside its dot, up or down, while it is more than 4 metres above or below the player (it goes under 2.5; a plain dot between and when a height is not known), 2 a small marker over it in the world with its distance, only while it can be seen. Its id as map.icon_add's, for every map.icon_ and map.shape_ call, 0 when refused (any thread).

Arguments: string, float[3] (x,y,z; [x, y, z] in JavaScript), int, int, int; returns int.

## map.icon_move3

`int map_icon_move3(int id, const float *xyz, int layer)`: a map icon moved with its height (y NaN: not known) on a layer: 1 when there is that icon. map.icon_move leaves its height not known (any thread).

Arguments: int, float[3] (x,y,z; [x, y, z] in JavaScript), int; returns int.

## map.icon_options

`int map_icon_options(int id, int options)`: a map icon's options set (map.icon_add3's), its height kept: 1 when there is that icon (any thread).

Arguments: int, int; returns int.

## map.overlay_set

`int map_overlay_set(const char *owner, const char *text)`: markers and routes of the mod's own on the maps, in place of what owner (its name, 1 to 31 letters without spaces) had there; no other owner's change: text as optional/bulk_markers/README.md's file, form 2 (heights, labels under the cursor, routes, armor markers that go once it is had). Drawn in the game's own picture, never saved. 1 when taken, 0 refused whole (map.overlay_state says why) or the bulk_markers library is not in; it goes with that library, whose event map_overlays says when it is in again (any thread).

Arguments: string, string; returns int.

## map.overlay_clear

`int map_overlay_clear(const char *owner)`: owner's markers and routes of map.overlay_set taken away, nobody else's: 1 when it had some (any thread).

Arguments: string; returns int.

## map.overlay_state

`int map_overlay_state(const char *owner, int *markers, int *routes, int *hidden, char *why)`: what owner has on the maps by map.overlay_set: how many markers and routes, how many of the markers are left out now (their armor is had), why its last was refused ("": it was not): 1 while the bulk_markers library is in, else 0 (any thread).

Arguments: string, int out, int out, int out, char[256] out; returns int.

## rail.find

`int rail_find(const char *actor, int index, char *id, int *points, int *closed)`: the index'th (from 0) of the rails the map files give an actor (Enemy_Dragon_Fire: the way it flies): its id (text: past 53 bits), how many points it has, 1 when it is closed. As authored, not where the actor is now: 1 when there is one, 0 also without <data>/zonai/rails.txt (zn.py install makes it) (any thread).

Arguments: string, int, char[64] out, int out, int out; returns int.

## rail.points

`int rail_points(const char *id, int first, int *next, char *rows)`: a rail's points from first on as lines "x y z", or "x y z x0 y0 z0 x1 y1 z1" with the two handles of a cubic curve (before the point, after it); as many as fit: continue at next until it is -1. 1 when there are some (any thread).

Arguments: string, int, int out, char[4096] out; returns int.

## place.near

`int place_near(const char *kind, const float *xyz, float radius, char *id, float *at, char *name)`: the named place nearest to a point on the map (x and z), within radius metres, of one category ("": any; data/game/locations.txt: CaveEntranceSpecial the chasms, Shrine, Tower ...): its id, position and English name. 1 when there is one, 0 also without <data>/zonai/places.txt (zn.py install makes it) (any thread).

Arguments: string, float[3] (x,y,z; [x, y, z] in JavaScript), float, char[64] out, float[3] out, char[256] out; returns int.

## place.find

`int place_find(const char *id, char *kind, float *at, char *name)`: a named place by its id (data/game/locations.txt): its category, position and English name: 1 when the map files have it (any thread).

Arguments: string, char[64] out, float[3] out, char[256] out; returns int.

## item.places

`int item_places(const char *item, int first, int *next, char *rows)`: where the map files put an item ("Armor_*": every one that begins so), as lines "item how x y z layer price access quest": how chest (in one) or sale (on a stand, for price rupees), layer 0 sky, 1 surface, 2 depths; access what the files prove: open (for sale, always there), quest (there by a flag of that quest's), gated (by another flag), unknown (always there, but how it is reached nothing says; quest "-"); from first on (0) as many as fit: continue at next until it is -1. As authored: not whether it is taken. Not what people give, enemies drop or a shop's list has. 1 when there are some, 0 also without <data>/zonai/finds.txt (zn.py install makes it) (any thread).

Arguments: string, int, int out, char[4096] out; returns int.

## item.ranks

`int item_ranks(const char *item, char *rows)`: an armor piece's IDs one a line, as found first, then as each upgrade makes it, asked by any of them: 1 when it is one (finds.txt) (any thread).

Arguments: string, char[4096] out; returns int.

## quest.start

`int quest_start(const char *id, char *who, float *at, int *layer)`: where the one who gives a quest stands: the actor, its position and map layer, only where the map files have it at a single place by the quest's own location: 1 when it is known, 0 otherwise, also without <data>/zonai/finds.txt (zn.py install makes it). Not whether they are there now (any thread).

Arguments: string, char[64] out, float[3] out, int out; returns int.

## quest.track

`int quest_track(const char *id, const char *expected)`: the tracking marker onto a quest the journal has open, by its ID, only while the marker still is where the caller saw it: expected is quest.tracked's ID, or "none" for no marker. As picked in the journal, the quest's progress untouched. 1 confirmed (also when it is tracked already: nothing sent), 0 refused, nothing sent (not open, no such ID, expected out of date, a load, a selection an event will restore), 2 selected, its hash not committed yet, -1 uncertain. Read quest.tracked again, never auto-retry. Main thread..

Arguments: string, string; returns int.

