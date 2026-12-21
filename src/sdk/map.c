/* The full map's cursor, read only (map.cursor, map.state): the world position under the cursor of the map screen
   (AppMap_00, UIMapScreen, found in the UI's index of screens by its name's hash, as bow_fuse finds the control guide),
   the map's layer, and whether the map is open; never the player's position (the map's own coordinate readout,
   MapData.CoordForMessage, is the player's: map_readout_write) nor the pause menu's cursor. Nothing is hooked, called
   or written in the game: its memory is read through the host's fault-safe read, three game data flags through the
   SDK's getters. How the game keeps all this (main's code, read statically: data/names.txt "the full map's cursor"):
   - the screen's update (map_screen_update) does nothing of the map while the screen's state says so (SCREEN_STATE),
     the map's update is off (MAP_SCREEN_UPDATE_ON: SeqOneShotSetEnableUpdateMap; off once a warp is asked) or the map
     hands over to the Adventure Log or the Compendium (game data Map_IsNeedTransitionTo*); a large dungeon's floor map
     has an update of its own (MAP_SCREEN_DUNGEON); else the screen's MiniMap animation picks: at frame 0 the full
     map's frame (map_full_update), at any other the minimap's, which follows the player. map.state asks the same in
     the same order;
   - in the full map the stick moves a target, and the cursor (MAP_SCREEN_CURSOR: x, -z) eases to it; the view's centre
     (MAP_SCREEN_CENTRE) follows, held back where the map would leave the screen, where the cursor is off the centre:
     on the screen it is at (cursor - centre) * scale * 3 (map_cursor_offset). The zoom moves neither;
   - the stamp box, the action window and the sensor box hold the cursor while one is up (map_panel_test);
   - each frame the full map keeps the height tile under the cursor loaded (UI/Map/HeightMap/<S_|G_|U_><col>-<row>,
     1000 world units a side: map_height_tile_name, map_height_load) and takes the height of the cursor's cell from it
     when it needs one (map_height_sample, as the stamp box opens). map.cursor reads the same cell of the tile the game
     holds, the game's own way (res_handle_data's fast path, without binding it: no write), and only while the tile's
     name is the cursor's tile and the cell's weight says the layer has ground there: else the height is NaN. */
#include "sdk_int.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define PLACES(X, F) X(ui_screens) X(res_handle_data_type)
ZN_PLACES(map, PLACES)

enum {
    SCREENS_MOST = 512,    /* the UI's index entries looked at */
    SCREEN_CLOSING = 3,    /* SCREEN_STATE: the screen's update skips the map (cmp w8, #3 at map_screen_state_test+4) */
    TILE_NAME = 16,        /* a tile's name ("G_05-04") and its end */
    TILE_SIDE_MOST = 1024, /* cells a side at most (the game's: 100) */
    TILE_UNITS = 1000,     /* world units a tile (the in-tile place: modulo 1000 at map_height_sample+0x50) */
    TILE_COLUMN_FIRST = 5, /* the column of x in (-1000, 0] (add w2, w8, #5 at map_height_tile_name+0x68) */
    TILE_ROW_FIRST = 4,    /* the row of z in (-1000, 0] (add w3, w8, #4 at map_height_tile_name+0x98) */
    UNIT_STATUS_USABLE = 2, /* RES_UNIT_STATUS: under it, or UNIT_STATUS_AGAIN (res_handle_data+0x2c) */
    UNIT_STATUS_AGAIN = 6,
    STABLE_TRIES = 3, /* reads of the cursor's two floats till two agree (the game writes them one by one) */
};

#define TILE_SIZE       1000.0F  /* (mov w8, #0x447a0000 at map_height_tile_name+0x28) */
#define TILE_X_SHIFT    12000.0F /* x + this: positive in a tile (main+0x2d024f4, map_height_sample+0x4) */
#define TILE_Z_SHIFT    10000.0F /* this - (-z) (main+0x2d0256c, map_height_sample+0x5c) */
#define WORLD_X_MOST    6000.0F  /* the world: 12 tiles by 10 */
#define WORLD_Z_MOST    5000.0F
#define MINIMAP_AT_REST 1.0F   /* the MiniMap animation's end (AppMap_00_MiniMap.bflan: frames 0 to 1) */
#define HEADING_MOST    360.0F /* degrees: a heading past it is no heading (the game's: -180 to 180) */

static const char *const LAYER_PREFIX[] = {"S_", "G_", "U_"}; /* by MAP_SCREEN_LAYER (map_height_tile_name+0xc) */

void map_init(const ZNHost *h) {
    (void)h;
    if (!map_resolve()) {
        ZN_LOG("map.cursor: places missing (zn.py install writes data/names.txt): no map screen or no height");
    }
}

/* ---- the map screen and its state ---- */
static uint64_t map_screen(void) {
    const uint64_t ui = game_u64(game_global(map.at.ui_screens));
    const uint64_t index = ui ? game_u64(ui + UI_SCREEN_INDEX) : 0;
    const uint64_t entries = index ? game_u64(index + SCREEN_INDEX_ENTRIES) : 0;
    uint32_t n = 0;
    uint32_t screens = 0;
    if (!entries || !game_read32(index + SCREEN_INDEX_COUNT, &n) || !game_read32(ui + UI_SCREEN_COUNT, &screens)) {
        return 0;
    }
    for (uint32_t i = 0; i < n && i < SCREENS_MOST; i++) {
        uint32_t hash = 0;
        uint32_t place = 0;
        if (game_read32(entries + (8ULL * i), &hash) && hash == MAP_SCREEN_HASH) {
            return game_read32(entries + (8ULL * i) + 4, &place) && place < screens
                     ? game_u64(game_u64(ui + UI_SCREEN_LIST) + (8ULL * place))
                     : 0;
        }
    }
    return 0;
}

static int flag(const char *path) {
    int v = 0;
    return sdk_gd_get_bool(path, &v) && v;
}

/* a part of the screen up (its layout's state not 0) */
static int part_up(uint64_t screen, uint64_t part_at) {
    const uint64_t layout = game_u64(game_u64(screen + part_at) + MAP_PART_LAYOUT);
    return layout && game_u8(layout + MAP_LAYOUT_STATE) != 0;
}

/* the MiniMap animation's frame: 0 the full map, MINIMAP_AT_REST the minimap, between them the change: 1, or 0 */
static int minimap_frame(uint64_t screen, float *frame) {
    const uint64_t anim = game_u64(screen + MAP_SCREEN_MINIMAP);
    return anim && zn_host->read(anim + MAP_ANIM_FRAME, frame, sizeof *frame);
}

/* map_screen_update runs nothing of the map this frame: the screen closing, the map's update off, or the map handing
   over to the Compendium or the Adventure Log */
static int update_off(uint64_t screen) {
    const uint8_t state = game_u8(screen + SCREEN_STATE);
    const int sub_negative = (int8_t)game_u8(screen + SCREEN_SUBSTATE) < 0;
    return state == SCREEN_CLOSING || (sub_negative && (state == 1 || state == 2))
        || !game_u8(screen + MAP_SCREEN_UPDATE_ON) || flag("Map_IsNeedTransitionToPictureBook")
        || flag("Map_IsNeedTransitionToChallengeLog");
}

/* as map_screen_update decides what it runs this frame, then what holds the full map's cursor */
static int state_of(uint64_t screen) {
    if (!screen) {
        return SDK_MAP_NONE;
    }
    if (update_off(screen)) {
        return SDK_MAP_OFF;
    }
    if (game_u8(screen + MAP_SCREEN_DUNGEON)) {
        return SDK_MAP_DUNGEON;
    }
    float frame = 1.0F;
    if (!minimap_frame(screen, &frame) || frame != 0.0F) {
        return SDK_MAP_CLOSED;
    }
    if (flag("MapData.IsOpenMessageDialog")) {
        return SDK_MAP_DIALOG;
    }
    const int held = part_up(screen, MAP_SCREEN_STAMP_BOX) || part_up(screen, MAP_SCREEN_ACTION_WINDOW)
                  || part_up(screen, MAP_SCREEN_SENSOR_BOX);
    return held ? SDK_MAP_MENU : SDK_MAP_OPEN;
}

int sdk_map_state(void) {
    return state_of(map_screen());
}

uint64_t map_screen_now(void) {
    return map_screen();
}

/* the map's fade as its own panes have it: N_InOut_01's alpha (the icons'; AppMap_00_In takes it and N_InOut_00 from
   0 to 255 in 4 frames, Out back), times the root's, 0 while either is hidden; 1 when they cannot be found. The
   panes found are kept for their screen (the layout lives as long as it) */
static float map_alpha(uint64_t screen) {
    static _Atomic uint64_t kept_screen;
    static _Atomic uint64_t kept_root;
    static _Atomic uint64_t kept_icons;
    if (atomic_load(&kept_screen) != screen) {
        const uint64_t root = game_u64(game_u64(screen + MAP_SCREEN_LAYOUT) + LAYOUT_ROOT);
        atomic_store(&kept_root, root);
        atomic_store(&kept_icons, root ? game_pane_find(root, "N_InOut_01") : 0);
        atomic_store(&kept_screen, screen);
    }
    const uint64_t panes[2] = {atomic_load(&kept_root), atomic_load(&kept_icons)};
    float alpha = 1.0F;
    for (int i = 0; i < 2 && panes[i]; i++) {
        const int shown = (game_u8(panes[i] + PANE_FLAGS) & PANE_VISIBLE) != 0;
        alpha *= shown ? (float)game_u8(panes[i] + PANE_ALPHA) / 255.0F : 0.0F;
    }
    return alpha;
}

/* which of the screen's maps is drawn at rest: the full map (map.state 4 to 6), the minimap (closed: the MiniMap
   animation at its end, the minimap on: game data MapData.IsMiniMapEnable), else none */
static int view_kind(uint64_t screen, int state) {
    float frame = 0.0F;
    if (state >= SDK_MAP_OPEN) {
        return MAP_VIEW_FULL;
    }
    return state == SDK_MAP_CLOSED && minimap_frame(screen, &frame) && frame == MINIMAP_AT_REST
                && flag("MapData.IsMiniMapEnable")
             ? MAP_VIEW_MINI
             : MAP_VIEW_NONE;
}

int map_view(uint64_t screen, MapView *v) {
    uint32_t layer = 0;
    float centre[2] = {0};
    float scale = 0;
    float heading = 0;
    memset(v, 0, sizeof *v);
    v->state = state_of(screen);
    const int kind = view_kind(screen, v->state);
    const int shown = kind != MAP_VIEW_NONE && game_read32(screen + MAP_SCREEN_LAYER, &layer) && layer <= SDK_MAP_DEPTHS
                   && zn_host->read(screen + MAP_SCREEN_CENTRE, centre, sizeof centre)
                   && zn_host->read(screen + MAP_SCREEN_SCALE, &scale, sizeof scale) && scale > 0.0F
                   && zn_host->read(screen + MAP_SCREEN_HEADING, &heading, sizeof heading)
                   && fabsf(heading) <= HEADING_MOST && fabsf(centre[0]) <= WORLD_X_MOST
                   && fabsf(centre[1]) <= WORLD_Z_MOST;
    if (shown) {
        v->view = kind;
        v->layer = (int)layer;
        memcpy(v->centre, centre, sizeof centre);
        v->scale = scale;
        v->heading = heading;
        v->alpha = map_alpha(screen);
    }
    return shown;
}

/* ---- the height tile under the cursor ---- */
/* the game's float to int as map_height_tile_name and map_height_sample round (fcvtzs, then one up or down) */
static int ceil_as_game(float v) {
    const int t = (int)v;
    return t + (v >= 0.0F && v != (float)t);
}

static int floor_as_game(float v) {
    const int t = (int)v;
    return t - (v < 0.0F && v != (float)t);
}

/* the tile the game loads for the cursor (x, -z) on a layer: "G_05-04" into out */
static void tile_name(const float cursor[2], int layer, char *out, size_t n) {
    const int column = ceil_as_game(cursor[0] / TILE_SIZE) + TILE_COLUMN_FIRST;
    const int row = ceil_as_game(cursor[1] / -TILE_SIZE) + TILE_ROW_FIRST;
    snprintf(out, n, "%s%02d-%02d", LAYER_PREFIX[layer], column, row);
}

/* the cell of the cursor in a tile of side cells: its index, or -1 */
static int cell_of(const float cursor[2], uint32_t side) {
    const float cell = TILE_SIZE / (float)side;
    const int x = (int)((float)(floor_as_game(cursor[0] + TILE_X_SHIFT) % TILE_UNITS) / cell);
    const int z = (int)((float)(floor_as_game(TILE_Z_SHIFT - cursor[1]) % TILE_UNITS) / cell);
    return x >= 0 && z >= 0 && (uint32_t)x < side && (uint32_t)z < side ? ((int)side * z) + x : -1;
}

/* the tile's bytes once its resource is there, read as res_handle_data's fast path reads them (its binding left to
   the game): 0 while it loads, or for a resource of another kind */
static uint64_t tile_data(uint64_t binder) {
    if (!(game_u8(binder) & RES_REQUESTED)
        || (game_u64(binder + RES_BINDER_PENDING) && game_u32(binder + RES_BINDER_MODE) == 1)) {
        return 0;
    }
    const uint64_t unit = game_u64(binder + RES_BINDER_UNIT);
    const uint8_t status = unit ? game_u8(unit + RES_UNIT_STATUS) : UNIT_STATUS_USABLE;
    if (!unit || (status >= UNIT_STATUS_USABLE && status != UNIT_STATUS_AGAIN)
        || game_u32(unit + RES_UNIT_STATE) != RES_UNIT_LOADED) {
        return 0;
    }
    const uint64_t resource = game_u64(unit + RES_UNIT_RESOURCE);
    const uint64_t type = game_global(map.at.res_handle_data_type);
    return resource && type && game_u64(game_u64(resource)) == type ? game_u64(resource + RES_DATA) : 0;
}

/* the screen's tile name is want's: its bytes and its end (a buffer the game could hold it in) */
static int tile_named(uint64_t screen, const char *want) {
    char have[TILE_NAME] = {0};
    uint32_t size = 0;
    const size_t n = strlen(want) + 1;
    const uint64_t at = game_u64(screen + MAP_SCREEN_HEIGHT_NAME);
    return at && n <= sizeof have && game_read32(screen + MAP_SCREEN_HEIGHT_NAME_SIZE, &size) && size >= n
        && zn_host->read(at, have, n) && memcmp(have, want, n) == 0;
}

/* the height of the cursor's cell in the tile the game holds for it, NaN when there is none */
static float height_at(uint64_t screen, const float cursor[2], int layer) {
    char want[TILE_NAME];
    tile_name(cursor, layer, want, sizeof want);
    const uint64_t binder = screen + MAP_SCREEN_HEIGHT;
    const uint64_t data = tile_data(binder);
    uint32_t side = 0;
    uint32_t side_again = 0;
    if (!data || !tile_named(screen, want) || !game_read32(data + HEIGHT_TILE_SIDE, &side)
        || !game_read32(data + HEIGHT_TILE_SIDE + 4, &side_again) || side == 0 || side > TILE_SIDE_MOST
        || side_again != side) {
        return NAN;
    }
    const int cell = cell_of(cursor, side);
    float hw[2] = {0}; /* the cell's height and weight */
    const uint64_t at = data + HEIGHT_TILE_HEIGHT + ((uint64_t)cell * HEIGHT_TILE_CELL);
    _Static_assert(HEIGHT_TILE_WEIGHT - HEIGHT_TILE_HEIGHT == sizeof hw[0], "a cell: height, then weight");
    if (cell < 0 || !zn_host->read(at, hw, sizeof hw) || !(hw[1] > 0.0F) || !isfinite(hw[0])) {
        return NAN;
    }
    return tile_data(binder) == data && tile_named(screen, want) ? hw[0] : NAN; /* still that tile */
}

/* ---- the cursor ---- */
/* the cursor (x, -z) as the game has it, read till two reads agree: 1, or 0 */
static int cursor_read(uint64_t screen, float cursor[2]) {
    float again[2] = {0};
    if (!zn_host->read(screen + MAP_SCREEN_CURSOR, cursor, sizeof again)) {
        return 0;
    }
    for (int i = 1; i < STABLE_TRIES; i++) {
        if (!zn_host->read(screen + MAP_SCREEN_CURSOR, again, sizeof again)) {
            return 0;
        }
        if (again[0] == cursor[0] && again[1] == cursor[1]) { /* (a NaN never agrees: none) */
            return 1;
        }
        memcpy(cursor, again, sizeof again);
    }
    return 0;
}

/* the full map's cursor in the world and its layer, while the map shows it: 1, or 0 */
static int cursor_now(uint64_t screen, float cursor[2], uint32_t *layer) {
    /* (fabsf of a NaN or an infinity is no number's under the world's edge) */
    return state_of(screen) >= SDK_MAP_OPEN && cursor_read(screen, cursor)
        && game_read32(screen + MAP_SCREEN_LAYER, layer) && *layer <= SDK_MAP_DEPTHS && fabsf(cursor[0]) <= WORLD_X_MOST
        && fabsf(cursor[1]) <= WORLD_Z_MOST;
}

int sdk_map_cursor(float *xyz, int *layer) {
    const uint64_t screen = map_screen();
    float cursor[2] = {0};
    uint32_t l = 0;
    const int ok = cursor_now(screen, cursor, &l);
    if (xyz) {
        xyz[0] = ok ? cursor[0] : NAN;
        xyz[1] = ok ? height_at(screen, cursor, (int)l) : NAN;
        xyz[2] = ok ? 0.0F - cursor[1] : NAN; /* z: south (0 - y: never -0) */
    }
    if (layer) {
        *layer = ok ? (int)l : -1;
    }
    return ok;
}
