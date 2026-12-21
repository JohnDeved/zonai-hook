/* The game's objects as the mods use them (1.4.3): named offsets, each with where it was found. An offset with
   "@<site>[+-delta]" is the immediate of the game's own instruction at that data/names.txt site; tools/gen/enums.py
   check (zn.py check) decodes it there. The game's enums and game-data names are game_enums.h's (made from the game).
   Header only: no library needed. Read the game's objects with game_u64 and the readers below where they may be gone;
   hot hooks read the game's own pointers directly with GAME (as the game just did there). */
#pragma once
#include "game_enums.h"
#include <zonai/zonai.h>

/* ---- actors ---- */
enum {
    ACTOR_NAME = 0x18,        /* const char *: "Player", "Weapon_Bow_001" (seen live) */
    ACTOR_COMPONENTS = 0x228, /* the component table @equipment_user_of */
    /* the component table's */
    COMPONENTS_EQUIP_USER = 0x230, /* EquipmentUser * @equipment_user_of+8 */
    COMPONENTS_ARROW = 0x440,      /* an arrow's arrow component @equipment_arrow_attachment+0xbc */
    COMPONENTS_CHILDREN = 0x448,   /* the player's child actors @equipment_nocked_arrow+0x1c */
    COMPONENTS_ATTACHMENT = 0x120, /* an attachment's (a fused material's) state component (seen live) */
    ARROW_MATERIAL_LINK =
        0x130,                /* the arrow component's ActorLink * to its material @equipment_arrow_attachment+0xd0 */
    ATTACHMENT_STATE = 0x420, /* in its state component: ATTACHMENT_ON_ARROW while on an arrow (seen live) */
    ATTACHMENT_ON_ARROW = 4,
};

/* the actor manager (**g_actor_mgr): its name index, a tree */
enum {
    ACTOR_MGR_INDEX = 0x38, /* the tree's root @actor_mgr_find_by_name+0x2c */
    INDEX_NODE_LEFT = 0x0,  /* a node's children */
    INDEX_NODE_RIGHT = 0x8,
    INDEX_NODE_HASH = 0x18,  /* u32: the name's hash (name_hash) @actor_mgr_find_by_name+0x34 */
    INDEX_NODE_ACTOR = 0x20, /* @actor_mgr_find_by_name+0x78 */
};

/* an ActorLink (a handle): its object's actor while the ids agree */
enum {
    LINK_OBJECT = 0x8,           /* @equipment_arrow_attachment+0x70 */
    LINK_ID = 0x10,              /* u32 @equipment_arrow_attachment+0x64 */
    LINK_OBJECT_ACTOR = 0x40,    /* in the object @equipment_arrow_attachment+0x80 */
    LINK_OBJECT_ID = 0x48,       /* u32, in the object @equipment_arrow_attachment+0x74 */
    LINK_NONE = (int)0xffffffff, /* an empty link's id */
};

/* an EquipmentUser: who carries what */
enum {
    EQUIP_USER_OWNER = 0x18, /* the actor @equipment_nocked_arrow+0x10 */
    EQUIP_USER_SLOTS = 0x20, /* ActorLinks by DynamicEquipmentSlot (game_enums.h) */
    EQUIP_USER_SLOT_SIZE = 0x18,
    /* its static equipment's ActorLinks after them (scabbards, the quiver, armour: the game's StaticEquipmentSlot,
       not in game_enums.h; seen live: a weapon's scabbard 3, the quiver 6; stowed_gear matches names, any slot) */
    EQUIP_USER_STATIC_SLOTS = 0xe0, /* @equipment_static_equipped+0x38 */
    EQUIP_USER_STATIC_COUNT = 12,   /* (cmp #0xc at equipment_static_equipped+0x44) */
};

/* ---- weapons and shields (the object surf wear is read from) ---- */
enum {
    WEAPON_FUSED = 0x50c,     /* u8: the fused material (0: none) (seen live) */
    WEAPON_FLAGS = 0x240,     /* u32 (seen live) */
    WEAPON_SLIPPERY = 1 << 8, /* in WEAPON_FLAGS: the fused material is slippery */
    WEAPON_SURF_WEAR = 0x6f4, /* float: the surf wear ratio @shield_surf_wear_load */
};

/* ---- the player's life and stamina: in its components (the actor's component table, ACTOR_COMPONENTS) ---- */
enum {
    COMPONENTS_LIFE = 0x2f8,    /* the player's life component @player_life_component_load */
    LIFE_ENTRY = 0x1830,        /* in it: the life's entry * @player_life_update+0x340 */
    LIFE_MAX_ENTRY = 0x1838,    /* the max life's entry * @player_life_update+0x354 */
    LIFE_ENTRY_VALUE = 0x8,     /* in an entry: u32, quarter hearts @player_life_update+0x350 (a write sticks: live) */
    COMPONENTS_STAMINA = 0x3a8, /* the player's stamina component @stamina_component_load */
    STAMINA_OF_COMPONENT = 0x1390, /* the stamina in it @stamina_of_component */
    STAMINA_NOW = 0x74,            /* f32, in the stamina @stamina_update+0xfc (a write sticks: live) */
    STAMINA_EXTRA = 0x78,          /* f32, the extra (yellow) stamina @stamina_update+0xf4 */
};

/* ---- the UI's panes (nn::ui2d), as the pause menu's cells and details hold them ---- */
enum {
    LAYOUT_ROOT = 0x18,    /* a layout's root pane (a part's: its part pane) (seen live) */
    PANE_LINK = 0x08,      /* a pane's link among its siblings: {prev, next} links (seen live) */
    PANE_CHILDREN = 0x20,  /* its child list's head: {last, first} links, the first's at +0x28 (seen live) */
    PANE_TRANSLATE = 0x30, /* float x, y, z (seen live) */
    PANE_SCALE = 0x48,     /* float x, y (seen live) */
    PANE_FLAGS = 0x58,     /* u8: PANE_VISIBLE (seen live) */
    PANE_VISIBLE = 1,
    PANE_NAME = 0xb0, /* char[24] (seen live) */
    PANE_NAME_LEN = 24,
    PARTS_LAYOUT = 0xe8,      /* a part pane's own layout @pouch_info_bind+0x38 */
    PICTURE_MATERIAL = 0xd8,  /* a picture pane's material (seen live) */
    MATERIAL_TEX_SRT = 0x18,  /* a material's texture block: its first texture SRT (seen live) */
    TEX_SRT_TRANSLATE = 0x10, /* in the block: the SRT's translate, float x, y (rotate, scale x, y after) (seen live) */
    TEX_MAP_SIZE = 0x10,      /* the block: a texture map each first (seen live) */
    TEX_SRT_SIZE = 0x14,      /* then a texture SRT each: translate x, y, rotate (degrees), scale x, y (seen live) */
    TEX_SRT_ROTATE = 0x08,
    MATERIAL_BLACK = 0x08,     /* u32 RGBA: a material's black colour (seen live) */
    MATERIAL_WHITE = 0x0c,     /* u32 RGBA: its white (seen live) */
    PANE_EXT_USER_DATA = 0xa8, /* a pane's extended user data (a usd1 block, its own copy after the pane) (seen live) */
    USER_DATA_COUNT = 0x08,    /* in the block: u16, its entries */
    USER_DATA_ENTRIES = 0x0c,  /* the first entry: u32 name, u32 data (each from the entry), u16 count, u8 kind */
    USER_DATA_ENTRY = 0x0c,
    USER_DATA_KIND = 0x0a,
    USER_DATA_FLOAT = 2,       /* a kind: floats (the stamina wheel's shader values __CUS_Vec2_0.. are) */
    PAUSE_CELL_LAYOUT = 0x20,  /* an inventory cell's layout @pause_cell_number+0x64 */
    PAUSE_MENU_LAYOUT = 0x28,  /* the inventory screen's layout, in pause_item_details' menu (seen live) */
    CELL_INFO_INDEX = 0x2c,    /* int: in pause_item_cell_setup's info, the item's place (-1: none) (seen live) */
    CELL_INFO_CATEGORY = 0x30, /* int: its PouchCategory (seen live) */
    HUD_STAMINA_PANE = 0x1b8,  /* in hud_status_update's controller: N_StaminaGauge_00, moved with Link @+0x240 */
    UI_SCREEN_COUNT = 0x08,    /* in *ui_screens: u32, the screens @guide_release+0x78 */
    UI_SCREEN_LIST = 0x10,     /* the screens (pointers) */
    UI_SCREEN_INDEX = 0x28,    /* their index by name hash: {u32 hash, u32 place} at +0x18, how many at +0x24 */
    SCREEN_INDEX_ENTRIES = 0x18,
    SCREEN_INDEX_COUNT = 0x24,
    GUIDE_SCREEN_HASH =
        0x5528d3d9,      /* the control guide's (CtrlGuide_00, UICtrlGuideScreen): mov + movk at guide_release+0x40 */
    GUIDE_LAYOUT = 0x28, /* in the guide screen: its layout wrapper (guide_build: ui_layout_pane) */
    GUIDE_SLOT_COUNT = 0x1a0, /* u32: its regular slots (5: CtrlGuide_00's Pa_Guide_00..04) @guide_build+0x148 */
    GUIDE_SLOTS = 0x1a8,      /* the slots (pointers) @guide_build+0x194 */
    GUIDE_TYPES = 0x1b8,      /* u64: the requested GuideType bits; the lowest is built @guide_release+0xc0 */
    GUIDE_SLOT_LAYOUT = 0x20, /* in a slot: its part's layout wrapper (its pane at +0x18, alpha 0: unused) */
    GUIDE_TYPE_AIM = 46,      /* SelectArrowAttachment: aiming with a bow (seen live: bit 46 while aiming) */
    GUIDE_KEY_ZL = 6,         /* GuideKey: None A B X Y L ZL ... (guide_slot_key: 34 is RS_Shake's) */
    PANE_ALPHA = 0x59,        /* u8: a pane's alpha (the stamina wheel's In animation fades N_InOut_00's) (seen live) */
};

/* ---- the look-at camera (lookat_camera_update_site: x19 the controller, x20 the camera) ---- */
enum {
    CAMERA_EYE_AT = 0x38,   /* float eye[3], at[3] (seen live) */
    CAMERA_UP = 0x50,       /* float[3] @lookat_camera_update_site-0x14 */
    CAMERA_EYE_AT_D = 0x60, /* double eye[3], at[3] (seen live) */
    CONTROLLER_FOV = 0x13c, /* float @lookat_camera_update_site-0x294 */
    /* the world streaming's centre (float[3]): sp + this, its argument x1 at world_stream_call */
    WORLD_STREAM_CENTRE = 0x58, /* @world_stream_call-0x10 */
};

/* ---- map and minimap icons ---- */
enum {
    MAP_ENTRY_FRAME = 0x1d,    /* u8: the icon's frame @map_icon_frame_load */
    MAP_ENTRY_SPARE = 0x1e,    /* a byte the game leaves alone (korok's frame) */
    MINIMAP_ENTRY_KIND = 0x51, /* u8: bit 0 a Korok @minimap_zoom_test-0x58 */
    MAP_HOLDER_ICON = 0x40,    /* the shown icon @map_icon_frame_load-4 */
    MAP_ICON_FRAME = 0x20,     /* float: its frame now (seen live) */
    MAP_ICON_SET_FRAME = 0xd0, /* its vtable's frame setter (icon, float) @minimap_icon_frame_load+8 */
};

/* ---- the map screen (AppMap_00, UIMapScreen; the minimap is the same screen): src/sdk/map.c's map.cursor ---- */
/* its place in the UI's index (ui_screens): murmur3("AppMap_00") (mov + movk in SeqOneShotSetEnableUpdateMap,
 * main+0xeb8bb0) */
#define MAP_SCREEN_HASH 0x69aa084fU

enum {
    SCREEN_STATE = 0x16e,    /* u8: 3, or 1 / 2 with SCREEN_SUBSTATE negative: no map update @map_screen_state_test */
    SCREEN_SUBSTATE = 0x16d, /* s8 @map_screen_state_test+0xc */
    MAP_SCREEN_UPDATE_ON = 0xcae, /* u8: the map's update on (SeqOneShotSetEnableUpdateMap) @map_update_on_test */
    MAP_SCREEN_DUNGEON = 0x3c0,   /* u8: a large dungeon's floor map shown (its own update) @map_mode_test-8 */
    MAP_SCREEN_MINIMAP = 0x1a0,   /* the MiniMap animation: frame 0 the full map @map_mode_test */
    MAP_ANIM_FRAME = 0x20,        /* float: an animation's frame @map_mode_test+8 */
    MAP_SCREEN_CURSOR = 0x2d0,    /* float x, -z: the cursor in the world @map_cursor_offset */
    MAP_SCREEN_CENTRE = 0x2d8,    /* float x, -z: the view's centre @map_cursor_offset+8 */
    MAP_SCREEN_SCALE = 0x2bc,     /* float: the zoom's scale (screen px = world * scale * 3) @map_cursor_offset+0x1c */
    MAP_SCREEN_LAYOUT = 0x28,     /* its layout (LAYOUT_ROOT: the root pane) @map_coord_text */
    MAP_SCREEN_HEADING = 0x2ec,   /* float: the minimap's rotation, degrees (0: north up) @minimap_heading_store */
    MAP_SCREEN_LAYER = 0x2c0, /* int: 0 sky, 1 surface, 2 depths (the tile's "S_" "G_" "U_") @map_height_tile_name */
    MAP_SCREEN_STAMP_BOX = 0x248,        /* the stamp box's part @map_panel_test */
    MAP_SCREEN_ACTION_WINDOW = 0x258,    /* the action window's part @map_panel_test+0x10 */
    MAP_SCREEN_SENSOR_BOX = 0x268,       /* the sensor box's part @map_panel_test+0x20 */
    MAP_PART_LAYOUT = 0x20,              /* a part's layout @map_panel_test+4 */
    MAP_LAYOUT_STATE = 0x91,             /* u8: 0 while the part is down @map_panel_test+8 */
    MAP_SCREEN_HEIGHT = 0x3e0,           /* the height tile's resource binder @map_height_load */
    MAP_SCREEN_HEIGHT_NAME = 0x408,      /* char *: the tile's name ("G_05-04") @map_height_load+0x14 */
    MAP_SCREEN_HEIGHT_NAME_SIZE = 0x410, /* int: its buffer's size @map_height_load+0x20 */
    /* a height tile (UI/Map/HeightMap/<name>.bhtmp, 1000 x 1000 world units): u32 cells a side, then a side's square
       of {float height, float weight} (weight 0: no ground of the layer there); a cell is 8 bytes (lsl #3) */
    HEIGHT_TILE_SIDE = 0x0,    /* u32 @map_height_sample+0xc */
    HEIGHT_TILE_HEIGHT = 0x10, /* the first cell's height @map_height_sample+0xcc */
    HEIGHT_TILE_WEIGHT = 0x14, /* its weight @map_height_sample+0xc0 */
    HEIGHT_TILE_CELL = 8,
    RES_DATA = 0x8, /* in a resource: its file's bytes @map_height_sample */
    /* a resource binder's request (res_handle_data's fast path; RES_REQUESTED, RES_BOUND: its first byte) */
    RES_BINDER_UNIT = 0x8,     /* the resource unit @res_handle_data+0x20 */
    RES_BINDER_PENDING = 0x18, /* with RES_BINDER_MODE 1: nothing to hand out @res_handle_data+8 */
    RES_BINDER_MODE = 0x10,    /* u32 @res_handle_data+0x10 */
    RES_UNIT_STATUS = 0xd2,    /* u8: under 2, or 6, for a usable unit @res_handle_data+0x28 */
    RES_UNIT_STATE = 0xc,      /* u32: RES_UNIT_LOADED once its resource is there @res_handle_data+0x68 */
    RES_UNIT_LOADED = 0xe,     /* (cmp w10, #0xe at res_handle_data+0x6c) */
    RES_UNIT_RESOURCE = 0x28,  /* the resource @res_handle_data+0x70 */
};

/* ---- the pause menu ---- */
enum {
    PAUSE_DETAIL_CACHED =
        0x6a8, /* u8: the shown item's record kept, unchanged ones skipped @pause_item_details+0x120 */
    PAUSE_DETAIL_RECORD = 0x5e0,    /* the shown item's record @pause_item_details+0x128 */
    CELL_FUSED = 0x29,              /* an item cell's info: u8, fused (pause_item_cell_setup) */
    CELL_INDEX = 0x2c,              /* int: the material's place */
    CELL_CATEGORY = 0x30,           /* int: its PouchCategory */
    ITEM_ACTION_DESTROY_FUSED = 25, /* the item menu's "Destroy fused material" (pause_item_action_do: case 0x19) */
};

/* ---- resources: a texture loaded as a cell's icon is (pause_item_overlay_icon: res_load, res_get) ---- */
enum {
    RES_BINDER_SIZE = 0x28, /* a binder, res_load's first argument: zeroed when new (the cell icon's two, 0x28 apart) */
    RES_LOAD_ARG_SIZE = 0x28, /* res_load's argument: {vtable, u8 2, 2, 1, tag, path, 0} */
    RES_TEXTURE = 0x38,       /* a loaded texture's TextureInfo in its resource (main+0x71154c returns res + 0x38) */
    TEXTURE_READY = 0x30,     /* the TextureInfo's vtable: bit 0 of its answer, ready to draw */
    RES_LOAD_FULL_ARG_SIZE = 0x68, /* res_load_full's argument (pause_item_overlay_frame builds it on its stack) */
    RES_LOAD_FULL_VTABLE = 0x10,   /* the argument's vtable in its class (res_load_full_arg_class) */
    UI_ICON_HEAP = 0xb50,          /* in the UI object (ui_icon_heap_owner): the heap the item cells' icons load into */
    RES_REQUESTED = 0x02,          /* a binder's first byte: a request held (res_load, res_load_full set it) */
    RES_BOUND = 0x08,              /* a binder's first byte: its resource bound (res_bind; res_get answers only then) */
    TEX_MAP_TEXTURE = 0x08,        /* in a material's texture block: its first map's TextureInfo * */
};

/* ---- game data: the game's own getters and setters (data/names.txt game_data_*; src/sdk/gamedata.c by path) ---- */
/* an entry: a struct's record, and an item's index when it is an array's item */
typedef struct GDEntry {
    uint64_t record;
    uint32_t index;
    uint8_t in_array, pad[3];
} GDEntry;

/* getters (bit 0 of what they return: found); out is the value's type (int, float, u8 bool, const char *) */
typedef uint64_t (*GDGetFn)(void *data, void *out, const GDEntry *e, uint32_t hash);
typedef uint64_t (*GDGetTopFn)(void *data, void *out, uint32_t hash);
typedef uint64_t (*GDGetTopAtFn)(void *data, void *out, uint32_t hash, int index);
/* a top-level struct, a struct's field, an array's item: the entry into out */
typedef uint64_t (*GDStructFn)(void *data, GDEntry *out, uint32_t hash);
typedef uint64_t (*GDFieldFn)(void *data, GDEntry *out, const GDEntry *in, uint32_t hash);
typedef uint64_t (*GDItemFn)(void *data, GDEntry *out, const GDEntry *in, uint32_t hash, int index);
/* setters (int, bool and enum alike; a float last; a string's pointer) */
typedef void (*GDSetIntFn)(void *data, int32_t v, const GDEntry *e, uint32_t hash);
typedef void (*GDSetFloatFn)(void *data, const GDEntry *e, uint32_t hash, float v);
typedef void (*GDSetPtrFn)(void *data, const void *v, const GDEntry *e, uint32_t hash);
typedef void (*GDSetIntTopFn)(void *data, int32_t v, uint32_t hash);
typedef void (*GDSetIntTopAtFn)(void *data, int32_t v, uint32_t hash, int index);
typedef void (*GDSetFloatTopFn)(void *data, uint32_t hash, float v);
typedef void (*GDSetPtrTopFn)(void *data, const void *v, uint32_t hash);

/* ---- nn::fs ---- */
enum {
    NN_FS_OPEN_READ = 1,
    NN_FS_OPEN_WRITE = 2,
    NN_FS_OPEN_APPEND = 4,
};

/* ---- reading them ---- */
/* the game's memory at a pointer the game itself just used there (a hot hook): read or written directly */
#define GAME(type, addr) (*(volatile type *)(uintptr_t)(addr)) /* NOLINT(bugprone-macro-parentheses): a type */

/* fault-safe reads through the host (zn_host->read: a Mach call, ~1 us; not for hot hooks) */
static inline uint64_t game_u64(uint64_t a) {
    uint64_t v = 0;
    return a && zn_host->read(a, &v, 8) ? v : 0;
}

/* 0xffffffff when it cannot be read (LINK_NONE's value too): game_read32 tells the two apart */
static inline uint32_t game_u32(uint64_t a) {
    uint32_t v = 0;
    return a && zn_host->read(a, &v, 4) ? v : (uint32_t)LINK_NONE;
}

/* the game's memory, fault-safe and typed (zn_host->read / write: a Mach call each, ~1 us; not for hot hooks, which
   use GAME): a reader gives 0 where it cannot read, a writer 1 when it wrote */
static inline uint8_t game_u8(uint64_t a) {
    uint8_t v = 0;
    return a && zn_host->read(a, &v, sizeof v) ? v : 0;
}

static inline float game_f32(uint64_t a) {
    float v = 0;
    return a && zn_host->read(a, &v, sizeof v) ? v : 0;
}

static inline double game_f64(uint64_t a) {
    double v = 0;
    return a && zn_host->read(a, &v, sizeof v) ? v : 0;
}

static inline int game_write(uint64_t a, const void *bytes, size_t n) {
    return ZN_HAS(zn_host, write) && zn_host->write(a, bytes, n);
}

static inline int game_set_u8(uint64_t a, uint8_t v) {
    return game_write(a, &v, sizeof v);
}

static inline int game_set_u32(uint64_t a, uint32_t v) {
    return game_write(a, &v, sizeof v);
}

static inline int game_set_u64(uint64_t a, uint64_t v) {
    return game_write(a, &v, sizeof v);
}

static inline int game_set_f32(uint64_t a, float v) {
    return game_write(a, &v, sizeof v);
}

static inline int game_set_f64(uint64_t a, double v) {
    return game_write(a, &v, sizeof v);
}

/* the pointer a global of the game's at main+off holds (off: a place's, 0 for none): 0 when unknown or unread */
static inline uint64_t game_global(uint64_t off) {
    return off ? game_u64(AT(zn_host, off)) : 0;
}

/* an object's virtual function at slot (a byte offset in its vtable) as a function pointer type, read directly (a hot
   hook's object): GAME_VCALL(icon, MAP_ICON_SET_FRAME, void (*)(uint64_t, float))(icon, 2.0F) */
#define GAME_VCALL(obj, slot, type) /* NOLINT(bugprone-macro-parentheses): a type */ \
    ((type)(uintptr_t)GAME(uint64_t, GAME(uint64_t, obj) + (slot)))

/* the u32 at a into v: 1, or 0 when it cannot be read */
static inline int game_read32(uint64_t a, uint32_t *v) {
    return zn_host->read(a, v, sizeof *v);
}

/* the C string a pointer at ptr_at leads to, into out (n bytes): 1, or 0 ("" in out) for none */
static inline int game_cstr(uint64_t ptr_at, char *out, size_t n) {
    const uint64_t at = game_u64(ptr_at);
    out[0] = 0;
    if (!at || !zn_host->read(at, out, n - 1)) {
        out[0] = 0;
        return 0;
    }
    out[n - 1] = 0;
    return out[0] != 0;
}

/* the actor an ActorLink at `link` leads to, or 0 (none, or gone) */
static inline uint64_t game_link_actor(uint64_t link) {
    const uint64_t obj = game_u64(link + LINK_OBJECT);
    const uint32_t id = game_u32(link + LINK_ID);
    if (!obj || id == (uint32_t)LINK_NONE || game_u32(obj + LINK_OBJECT_ID) != id) {
        return 0;
    }
    return game_u64(obj + LINK_OBJECT_ACTOR);
}

/* an actor's name into out (n bytes); "" for none */
static inline void game_actor_name(uint64_t actor, char *out, size_t n) {
    (void)game_cstr(actor + ACTOR_NAME, out, n);
}

/* an actor's EquipmentUser, or 0 */
static inline uint64_t game_equip_user(uint64_t actor) {
    return game_u64(game_u64(actor + ACTOR_COMPONENTS) + COMPONENTS_EQUIP_USER);
}

/* the material fused onto an arrow (an actor's name into out, n bytes) while it is on the arrow: 1, or 0 ("") */
static inline int game_arrow_material(uint64_t arrow, char *out, size_t n) {
    const uint64_t components = game_u64(arrow + ACTOR_COMPONENTS);
    const uint64_t actor = game_link_actor(game_u64(game_u64(components + COMPONENTS_ARROW) + ARROW_MATERIAL_LINK));
    out[0] = 0;
    if (!arrow || !actor
        || game_u32(game_u64(game_u64(actor + ACTOR_COMPONENTS) + COMPONENTS_ATTACHMENT) + ATTACHMENT_STATE)
               != ATTACHMENT_ON_ARROW) {
        return 0;
    }
    game_actor_name(actor, out, n);
    return out[0] != 0;
}

/* the actor in an EquipmentUser's slot, or 0 */
static inline uint64_t game_equipped(uint64_t user, enum DynamicEquipmentSlot slot) {
    return user ? game_link_actor(user + EQUIP_USER_SLOTS + ((uint64_t)slot * EQUIP_USER_SLOT_SIZE)) : 0;
}

/* the ActorLink of an EquipmentUser's static slot (0 .. EQUIP_USER_STATIC_COUNT - 1), or 0: game_link_actor's */
static inline uint64_t game_static_link(uint64_t user, int slot) {
    return user && slot >= 0 && slot < EQUIP_USER_STATIC_COUNT
             ? user + EQUIP_USER_STATIC_SLOTS + ((uint64_t)slot * EQUIP_USER_SLOT_SIZE)
             : 0;
}

/* ---- layouts' panes ---- */
enum {
    PANE_WALK_MOST = 4096, /* panes looked at in one search */
    PANE_WALK_DEPTH = 16,
};

/* whether a pane has a name (read fault-safe) */
static inline int game_pane_named(uint64_t pane, const char *name) {
    char got[PANE_NAME_LEN + 1] = "";
    return pane && zn_host->read(pane + PANE_NAME, got, PANE_NAME_LEN) && strncmp(got, name, PANE_NAME_LEN) == 0;
}

static inline uint64_t game_pane_walk(uint64_t pane, const char *name, int depth, int *budget) {
    if (!pane || --*budget < 0) {
        return 0;
    }
    if (game_pane_named(pane, name)) {
        return pane;
    }
    const uint64_t head = pane + PANE_CHILDREN;
    uint64_t link = depth < PANE_WALK_DEPTH ? game_u64(head + 8) : 0;
    while (link && link != head && *budget > 0) {
        const uint64_t hit = game_pane_walk(link - PANE_LINK, name, depth + 1, budget);
        if (hit) {
            return hit;
        }
        link = game_u64(link + 8);
    }
    return 0;
}

/* a pane by its name under another (itself included), its parts' panes too: 0 for none (read fault-safe) */
static inline uint64_t game_pane_find(uint64_t root, const char *name) {
    int budget = PANE_WALK_MOST;
    return game_pane_walk(root, name, 0, &budget);
}

/* a pane shown or hidden */
static inline void game_pane_show(uint64_t pane, int visible) {
    if (pane) {
        const uint8_t flags = game_u8(pane + PANE_FLAGS);
        (void)game_set_u8(pane + PANE_FLAGS, (uint8_t)(visible ? flags | PANE_VISIBLE : flags & ~PANE_VISIBLE));
    }
}

/* a picture pane's look, as a mod that borrows a game's pane keeps it to put it back: its first texture, its colours,
   place, size and flags (PANE_VISIBLE) */
typedef struct {
    uint64_t texture; /* a TextureInfo * */
    uint32_t black, white;
    float at[2], scale[2];
    uint8_t flags;
} GamePaneLook;

/* where a picture pane's first texture is (its material's texture block): 0 for none */
static inline uint64_t game_pane_texture_slot(uint64_t pane) {
    const uint64_t mat = pane ? game_u64(pane + PICTURE_MATERIAL) : 0;
    const uint64_t maps = mat ? game_u64(mat + MATERIAL_TEX_SRT) : 0;
    return maps ? maps + TEX_MAP_TEXTURE : 0;
}

/* a picture pane's look: 1, or 0 when it has no texture */
static inline int game_pane_look(uint64_t pane, GamePaneLook *out) {
    const uint64_t slot = game_pane_texture_slot(pane);
    const uint64_t mat = slot ? game_u64(pane + PICTURE_MATERIAL) : 0;
    if (!mat) {
        return 0;
    }
    out->texture = game_u64(slot);
    out->black = game_u32(mat + MATERIAL_BLACK);
    out->white = game_u32(mat + MATERIAL_WHITE);
    return zn_host->read(pane + PANE_TRANSLATE, out->at, sizeof out->at)
        && zn_host->read(pane + PANE_SCALE, out->scale, sizeof out->scale)
        && zn_host->read(pane + PANE_FLAGS, &out->flags, 1);
}

/* a picture pane given a look */
static inline void game_pane_set_look(uint64_t pane, const GamePaneLook *look) {
    const uint64_t slot = game_pane_texture_slot(pane);
    const uint64_t mat = slot ? game_u64(pane + PICTURE_MATERIAL) : 0;
    if (mat) {
        (void)game_set_u64(slot, look->texture);
        (void)game_set_u32(mat + MATERIAL_BLACK, look->black);
        (void)game_set_u32(mat + MATERIAL_WHITE, look->white);
        (void)game_write(pane + PANE_TRANSLATE, look->at, sizeof look->at);
        (void)game_write(pane + PANE_SCALE, look->scale, sizeof look->scale);
        (void)game_set_u8(pane + PANE_FLAGS, look->flags);
    }
}
