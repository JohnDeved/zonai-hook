/* src/sdk/map.c (its source included) against a game of its own: the UI's index of screens with the map screen in it,
   the screen's state as map_screen_update reads it, its cursor, view, zoom and layer, its panels, and the height tile
   it holds (a resource binder, its unit, the resource and its bytes). map.state for every case the game's update tells
   apart (no screen, the screen closing, the map's update off, handing over to the Adventure Log or the Compendium, a
   large dungeon's floor map, the minimap, the full map, its panels, a message dialog); map.cursor's world position and
   layer, the same at every zoom of the game's and with the view held off the cursor (the screen place the game draws
   it at mapping back to it); the height from the tile the game loads for the cursor on each layer, at the game's own
   landmarks (tools/re/map_height.py fixture: the cells and heights of the RomFS's tiles there), and none while the tile
   loads, is another's, of another kind, or has no ground there; the cursor read till two reads agree; nothing written,
   ever. Under the address and undefined-behaviour sanitizers. */
#include "../src/sdk/map.c" /* NOLINT(bugprone-suspicious-include): the static parts, tested */

#include <stdarg.h>
#include <stdlib.h>

const ZNHost *zn_host;
static int fails;

static void check(const char *what, int ok) {
    if (!ok) {
        fails++;
        (void)printf("FAIL %s\n", what);
    }
}

/* ---- the game: main (its places), the UI and the map screen, all in one block the host reads from ---- */
enum {
    AT_UI_SCREENS = 0x100, /* main+: ui_screens (**: a variable holding the UI) */
    AT_RES_TYPE = 0x108,   /* main+: res_handle_data_type (*: the type tag) */
    SIDE = 100,            /* the game's tiles' cells a side */
    SCREENS = 4,           /* the UI's screens; the map is the third */
    MAP_PLACE = 2,
};

static const uint64_t TYPE_TAG = 0x5eadbeef1234ULL; /* the function a height resource's vtable starts with */

typedef struct {
    _Alignas(16) uint8_t main[0x200];
    uint64_t ui_variable;
    _Alignas(16) uint8_t ui[0x40], index[0x40];
    uint32_t entries[SCREENS][2]; /* {hash, place} */
    uint64_t list[SCREENS];
    _Alignas(16) uint8_t screen[0x1000], other_screen[0x40], anim[0x40], parts[3][0x40], layouts[3][0x100];
    _Alignas(16) uint8_t unit[0x100], resource[0x40];
    uint64_t vtable[2];
    char name[64];
    _Alignas(16) uint8_t tile[HEIGHT_TILE_HEIGHT + (SIDE * SIDE * HEIGHT_TILE_CELL)];
} Game;

static Game *g;
static int reads, flip_at, flips; /* a read of the cursor's that sees it changed: the reads' count at which, how many */

static void put(void *base, size_t off, const void *v, size_t n) {
    memcpy((uint8_t *)base + off, v, n);
}

static void put_u64(void *base, size_t off, uint64_t v) {
    put(base, off, &v, sizeof v);
}

static void put_u32(void *base, size_t off, uint32_t v) {
    put(base, off, &v, sizeof v);
}

static void put_u8(void *base, size_t off, uint8_t v) {
    put(base, off, &v, sizeof v);
}

static void put_f32(void *base, size_t off, float v) {
    put(base, off, &v, sizeof v);
}

static uint64_t addr(const void *p) {
    return (uint64_t)(uintptr_t)p;
}

/* the host's fault-safe read: the game's block only; the cursor seen moving at the chosen reads */
static int read_here(uint64_t a, void *out, size_t n) {
    const uint64_t lo = addr(g);
    if (a < lo || a + n > lo + sizeof *g) {
        return 0;
    }
    reads++;
    if (a == addr(g->screen + MAP_SCREEN_CURSOR) && flips && reads >= flip_at) {
        flips--;
        float c[2];
        memcpy(c, g->screen + MAP_SCREEN_CURSOR, sizeof c);
        c[0] += 1.0F; /* the game wrote the next frame's between two reads */
        memcpy(g->screen + MAP_SCREEN_CURSOR, c, sizeof c);
    }
    memcpy(out, (const void *)(uintptr_t)a, n);
    return 1;
}

static int places_missing;

static uint64_t sym(const char *name) {
    if (places_missing) {
        return 0;
    }
    if (strcmp(name, "ui_screens") == 0) {
        return AT_UI_SCREENS;
    }
    return strcmp(name, "res_handle_data_type") == 0 ? AT_RES_TYPE : 0;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    (void)fmt;
}

/* game data: the three flags map.state asks (the SDK's getter, here) */
static int dialog_up, to_picture_book, to_challenge_log;

int sdk_gd_get_bool(const char *path, int *value) {
    *value = 0;
    if (strcmp(path, "MapData.IsOpenMessageDialog") == 0) {
        *value = dialog_up;
    } else if (strcmp(path, "Map_IsNeedTransitionToPictureBook") == 0) {
        *value = to_picture_book;
    } else if (strcmp(path, "Map_IsNeedTransitionToChallengeLog") == 0) {
        *value = to_challenge_log;
    }
    return 1;
}

/* every cell a decoy (10000 + its index, ground there) but the one set: a wrong cell shows */
static void tile_fill(void) {
    put_u32(g->tile, HEIGHT_TILE_SIDE, SIDE);
    put_u32(g->tile, HEIGHT_TILE_SIDE + 4, SIDE);
    for (int i = 0; i < SIDE * SIDE; i++) {
        put_f32(g->tile, HEIGHT_TILE_HEIGHT + ((size_t)i * HEIGHT_TILE_CELL), 10000.0F + (float)i);
        put_f32(g->tile, HEIGHT_TILE_WEIGHT + ((size_t)i * HEIGHT_TILE_CELL), 1.0F);
    }
}

static void cell_set(int cell, float height, float weight) {
    put_f32(g->tile, HEIGHT_TILE_HEIGHT + ((size_t)cell * HEIGHT_TILE_CELL), height);
    put_f32(g->tile, HEIGHT_TILE_WEIGHT + ((size_t)cell * HEIGHT_TILE_CELL), weight);
}

static void cursor_set(float x, float y_map, int layer, const char *tile) {
    const float c[2] = {x, y_map};
    put(g->screen, MAP_SCREEN_CURSOR, c, sizeof c);
    put_u32(g->screen, MAP_SCREEN_LAYER, (uint32_t)layer);
    snprintf(g->name, sizeof g->name, "%s", tile);
}

/* the full map open: the UI holding the screen, its update on, the MiniMap animation at 0, the panels down, the
   height tile loaded and bound (as the game holds it once it sampled it) */
static void game_new(void) {
    memset(g, 0, sizeof *g);
    put_u64(g->main, AT_UI_SCREENS, addr(&g->ui_variable));
    put_u64(g->main, AT_RES_TYPE, TYPE_TAG);
    g->ui_variable = addr(g->ui);
    put_u32(g->ui, UI_SCREEN_COUNT, SCREENS);
    put_u64(g->ui, UI_SCREEN_LIST, addr(g->list));
    put_u64(g->ui, UI_SCREEN_INDEX, addr(g->index));
    put_u64(g->index, SCREEN_INDEX_ENTRIES, addr(g->entries));
    put_u32(g->index, SCREEN_INDEX_COUNT, SCREENS);
    const uint32_t hashes[SCREENS] = {0x5528d3d9U, 0x12345678U, MAP_SCREEN_HASH, 0x9abcdef0U};
    for (uint32_t i = 0; i < SCREENS; i++) {
        g->entries[i][0] = hashes[i];
        g->entries[i][1] = (i + 1) % SCREENS; /* the index's order is not the list's */
        g->list[(i + 1) % SCREENS] = i == MAP_PLACE ? addr(g->screen) : addr(g->other_screen);
    }
    put_u8(g->screen, MAP_SCREEN_UPDATE_ON, 1);
    put_u64(g->screen, MAP_SCREEN_MINIMAP, addr(g->anim));
    put_f32(g->anim, MAP_ANIM_FRAME, 0.0F);
    const size_t parts[3] = {MAP_SCREEN_STAMP_BOX, MAP_SCREEN_ACTION_WINDOW, MAP_SCREEN_SENSOR_BOX};
    for (int i = 0; i < 3; i++) {
        put_u64(g->screen, parts[i], addr(g->parts[i]));
        put_u64(g->parts[i], MAP_PART_LAYOUT, addr(g->layouts[i]));
    }
    put_f32(g->screen, MAP_SCREEN_SCALE, 0.28F);
    put_u64(g->screen, MAP_SCREEN_HEIGHT_NAME, addr(g->name));
    put_u32(g->screen, MAP_SCREEN_HEIGHT_NAME_SIZE, sizeof g->name);
    put_u8(g->screen, MAP_SCREEN_HEIGHT, RES_REQUESTED | RES_BOUND);
    put_u64(g->screen, MAP_SCREEN_HEIGHT + RES_BINDER_UNIT, addr(g->unit));
    put_u32(g->unit, RES_UNIT_STATE, RES_UNIT_LOADED);
    put_u64(g->unit, RES_UNIT_RESOURCE, addr(g->resource));
    g->vtable[0] = TYPE_TAG;
    put_u64(g->resource, 0, addr(g->vtable));
    put_u64(g->resource, RES_DATA, addr(g->tile));
    tile_fill();
    cursor_set(-204.28347778320312F, 450.975830078125F, SDK_MAP_SURFACE, "G_05-04");
    dialog_up = to_picture_book = to_challenge_log = 0;
    flips = 0;
}

/* ---- map.state ---- */
static void states(void) {
    game_new();
    check("open", sdk_map_state() == SDK_MAP_OPEN);
    put_f32(g->anim, MAP_ANIM_FRAME, 12.0F);
    check("the MiniMap animation off frame 0: closed (the minimap)", sdk_map_state() == SDK_MAP_CLOSED);
    put_f32(g->anim, MAP_ANIM_FRAME, 0.5F);
    check("the animation part way (opening, closing): closed", sdk_map_state() == SDK_MAP_CLOSED);
    put_u64(g->screen, MAP_SCREEN_MINIMAP, 8);
    check("an animation that cannot be read: closed, not frame 0", sdk_map_state() == SDK_MAP_CLOSED);
    put_u64(g->screen, MAP_SCREEN_MINIMAP, 0);
    check("no animation: closed", sdk_map_state() == SDK_MAP_CLOSED);
    game_new();
    put_u8(g->screen, MAP_SCREEN_DUNGEON, 1);
    check("a large dungeon's floor map", sdk_map_state() == SDK_MAP_DUNGEON);
    put_f32(g->anim, MAP_ANIM_FRAME, 12.0F);
    check("a large dungeon's minimap too (its update before the animation's)", sdk_map_state() == SDK_MAP_DUNGEON);
    game_new();
    put_u8(g->screen, MAP_SCREEN_UPDATE_ON, 0);
    check("the map's update off (loading, a warp)", sdk_map_state() == SDK_MAP_OFF);
    game_new();
    put_u8(g->screen, SCREEN_STATE, 3);
    check("the screen's state 3", sdk_map_state() == SDK_MAP_OFF);
    put_u8(g->screen, SCREEN_STATE, 1);
    check("state 1 with its substate not negative: on", sdk_map_state() == SDK_MAP_OPEN);
    put_u8(g->screen, SCREEN_SUBSTATE, 0xff);
    check("state 1 with its substate negative", sdk_map_state() == SDK_MAP_OFF);
    put_u8(g->screen, SCREEN_STATE, 4);
    check("state 4 with its substate negative: on", sdk_map_state() == SDK_MAP_OPEN);
    game_new();
    to_picture_book = 1;
    check("handing over to the Compendium", sdk_map_state() == SDK_MAP_OFF);
    to_picture_book = 0;
    to_challenge_log = 1;
    check("handing over to the Adventure Log", sdk_map_state() == SDK_MAP_OFF);
    game_new();
    for (int i = 0; i < 3; i++) {
        put_u8(g->layouts[i], MAP_LAYOUT_STATE, 2);
        check("a panel up: menu (the stamp box, the action window, the sensor box)", sdk_map_state() == SDK_MAP_MENU);
        put_u8(g->layouts[i], MAP_LAYOUT_STATE, 0);
    }
    put_u8(g->layouts[1], MAP_LAYOUT_STATE, 1);
    dialog_up = 1;
    check("a message dialog (over a panel too)", sdk_map_state() == SDK_MAP_DIALOG);
    game_new();
    g->entries[MAP_PLACE][0] = 0x11111111U;
    check("no map screen in the UI's index", sdk_map_state() == SDK_MAP_NONE);
    game_new();
    g->entries[MAP_PLACE][1] = SCREENS;
    check("its place past the screens", sdk_map_state() == SDK_MAP_NONE);
    game_new();
    g->ui_variable = 0;
    check("no UI yet", sdk_map_state() == SDK_MAP_NONE);
}

/* ---- map.cursor ---- */
typedef struct {
    const char *name, *tile;
    float x, y_map; /* the placement's x and -z */
    int layer, cell;
    float height; /* the tile's height at the cell */
    float stands; /* the placement's y */
} Landmark;

/* tools/re/map_height.py fixture: the game's placements (their x, -z, y) and the RomFS's tiles at them */
static const Landmark LANDMARKS[] = {
    {"Ishodag Shrine", "G_05-04", -878.5F, 423.0F, 1, 5712, 154.398438F, 154.5F},
    {"Kyononis Shrine", "G_05-04", -204.283478F, 450.97583F, 1, 5479, 125.984375F, 126.0F},
    {"Sifumim Shrine", "G_08-08", 2825.32983F, -3269.48169F, 1, 2682, 182.902344F, 183.072006F},
    {"Kahatanaum Shrine", "S_02-01", -3296.82544F, 3432.07886F, 0, 5670, 1452.84766F, 1452.84863F},
    {"the lightroot under Kyononis Shrine", "U_05-04", -204.28299F, 450.976013F, 2, 5479, -316.324219F, -367.151855F},
};

static int cursor_is(float x, float y, float z, int layer) {
    float xyz[3];
    int l = -9;
    return sdk_map_cursor(xyz, &l) && xyz[0] == x && xyz[2] == z && l == layer
        && (isnan(y) ? isnan(xyz[1]) : xyz[1] == y);
}

static void landmarks(void) {
    for (size_t i = 0; i < sizeof LANDMARKS / sizeof LANDMARKS[0]; i++) {
        const Landmark *m = &LANDMARKS[i];
        char name[TILE_NAME];
        const float c[2] = {m->x, m->y_map};
        tile_name(c, m->layer, name, sizeof name);
        check(m->name, strcmp(name, m->tile) == 0 && cell_of(c, SIDE) == m->cell);
        game_new();
        cursor_set(m->x, m->y_map, m->layer, m->tile);
        cell_set(m->cell, m->height, 1.0F);
        check(m->name, cursor_is(m->x, m->height, 0.0F - m->y_map, m->layer));
        /* a shrine stands on its cell's height; the lightroot's cell holds its own top, 51 m above its foot */
        check("standing on the tile's height", fabsf(m->height - m->stands) < 0.2F || m->layer == SDK_MAP_DEPTHS);
    }
}

/* the tiles of cursors on and about the tiles' edges, as the game names them (ceil, then +5 / +4) */
static void tile_edges(void) {
    static const struct {
        float x, y_map;
        const char *tile;
    } edges[] = {
        {0.0F, 0.0F, "G_05-04"},
        {0.5F, 0.0F, "G_06-04"},
        {-0.5F, 0.0F, "G_05-04"},
        {-999.5F, 0.0F, "G_05-04"},
        {-1000.0F, 0.0F, "G_04-04"},
        {-1000.5F, 0.0F, "G_04-04"},
        {0.0F, 0.5F, "G_05-04"},
        {0.0F, -0.5F, "G_05-05"},
        {0.0F, 1000.5F, "G_05-03"},
        {-5000.0F, 4000.0F, "G_00-00"},
        {5000.0F, -4000.0F, "G_10-08"},
    };

    for (size_t i = 0; i < sizeof edges / sizeof edges[0]; i++) {
        char name[TILE_NAME];
        const float c[2] = {edges[i].x, edges[i].y_map};
        tile_name(c, SDK_MAP_SURFACE, name, sizeof name);
        check(edges[i].tile, strcmp(name, edges[i].tile) == 0);
    }
    const float c[2] = {-999.99F, 3999.99F};
    char name[TILE_NAME];
    tile_name(c, SDK_MAP_SURFACE, name, sizeof name);
    check("G_05-01's north-west cell first", strcmp(name, "G_05-01") == 0 && cell_of(c, SIDE) == 0);
    const float d[2] = {-0.01F, 3000.01F};
    tile_name(d, SDK_MAP_SURFACE, name, sizeof name);
    check("its south-east cell last", strcmp(name, "G_05-01") == 0 && cell_of(d, SIDE) == (SIDE * SIDE) - 1);
}

/* the zoom and the view's centre move neither the cursor nor its tile: at each of the game's zooms (the scales of
   map_screen_update's table) and with the view held off the cursor (the map's edge), the place the game draws the
   cursor at, (cursor - centre) * scale * 3, maps back to it */
static void zooms(void) {
    static const float scales[] = {1.0F, 0.28F, 0.1F, 0.045F};
    static const float centres[][2] = {{-204.28F, 450.98F}, {-150.0F, 400.0F}, {-4000.0F, 3200.0F}};
    for (size_t s = 0; s < sizeof scales / sizeof scales[0]; s++) {
        for (size_t k = 0; k < sizeof centres / sizeof centres[0]; k++) {
            game_new();
            cell_set(LANDMARKS[1].cell, LANDMARKS[1].height, 1.0F);
            put_f32(g->screen, MAP_SCREEN_SCALE, scales[s]);
            put(g->screen, MAP_SCREEN_CENTRE, centres[k], sizeof centres[k]);
            float xyz[3];
            int layer = -1;
            const int ok = sdk_map_cursor(xyz, &layer);
            const float px = (LANDMARKS[1].x - centres[k][0]) * scales[s] * 3.0F;
            const float back = centres[k][0] + (px / (scales[s] * 3.0F));
            check(
                "the same cursor, height and layer at each zoom and centre",
                ok && xyz[0] == LANDMARKS[1].x && xyz[1] == LANDMARKS[1].height && layer == SDK_MAP_SURFACE
            );
            check("the drawn place maps back to the cursor", fabsf(back - xyz[0]) < 0.01F);
        }
    }
}

/* ---- the height: none but the game's own tile, loaded, for this cursor, with ground there ---- */
static void no_heights(void) {
    const Landmark *m = &LANDMARKS[1];
    const float x = m->x;
    const float z = 0.0F - m->y_map;
    game_new();
    cell_set(m->cell, m->height, 0.0F);
    check("weight 0: no ground of the layer there", cursor_is(x, NAN, z, 1));
    game_new();
    snprintf(g->name, sizeof g->name, "G_05-05");
    check("the tile another cursor's (loading the next)", cursor_is(x, NAN, z, 1));
    game_new();
    put_u32(g->screen, MAP_SCREEN_LAYER, SDK_MAP_DEPTHS);
    check("the tile another layer's", cursor_is(x, NAN, z, SDK_MAP_DEPTHS));
    game_new();
    put_u32(g->unit, RES_UNIT_STATE, 3);
    check("the tile loading", cursor_is(x, NAN, z, 1));
    game_new();
    put_u8(g->screen, MAP_SCREEN_HEIGHT, 0);
    check("no tile asked for", cursor_is(x, NAN, z, 1));
    game_new();
    put_u64(g->screen, MAP_SCREEN_HEIGHT + RES_BINDER_PENDING, 1);
    put_u32(g->screen, MAP_SCREEN_HEIGHT + RES_BINDER_MODE, 1);
    check("a request pending", cursor_is(x, NAN, z, 1));
    game_new();
    put_u8(g->unit, RES_UNIT_STATUS, 3);
    check("a unit not usable", cursor_is(x, NAN, z, 1));
    game_new();
    g->vtable[0] = TYPE_TAG + 8;
    check("a resource of another kind", cursor_is(x, NAN, z, 1));
    game_new();
    put_u32(g->tile, HEIGHT_TILE_SIDE + 4, SIDE + 1);
    check("a tile's sides not the same", cursor_is(x, NAN, z, 1));
    game_new();
    put_u32(g->screen, MAP_SCREEN_HEIGHT_NAME_SIZE, 4);
    check("a name buffer too small to be the game's", cursor_is(x, NAN, z, 1));
    game_new();
    cell_set(m->cell, NAN, 1.0F);
    check("a height that is not a number", cursor_is(x, NAN, z, 1));
    game_new();
    cell_set(m->cell, m->height, 1.0F);
    put_u8(g->screen, MAP_SCREEN_HEIGHT, RES_REQUESTED);
    check("loaded, not bound yet: read as it is, not bound", cursor_is(x, m->height, z, 1));
    game_new();
    cell_set(m->cell, m->height, 1.0F);
    places_missing = 1;
    map_init(zn_host);
    check("no places: no map screen", sdk_map_state() == SDK_MAP_NONE && !cursor_is(x, m->height, z, 1));
    places_missing = 0;
    map_init(zn_host);
}

/* ---- the cursor invalid, and read till two reads agree ---- */
static void invalid(void) {
    float xyz[3] = {1, 2, 3};
    int layer = 7;
    game_new();
    put_f32(g->anim, MAP_ANIM_FRAME, 12.0F);
    check(
        "closed: 0, NaNs, layer -1",
        !sdk_map_cursor(xyz, &layer) && isnan(xyz[0]) && isnan(xyz[1]) && isnan(xyz[2]) && layer == -1
    );
    game_new();
    put_u32(g->screen, MAP_SCREEN_LAYER, 3);
    check("a layer past the depths", !sdk_map_cursor(xyz, &layer) && layer == -1);
    game_new();
    cursor_set(NAN, 0.0F, SDK_MAP_SURFACE, "G_05-04");
    check("a cursor that is not a number", !sdk_map_cursor(xyz, &layer));
    game_new();
    cursor_set(7000.0F, 0.0F, SDK_MAP_SURFACE, "G_12-04");
    check("a cursor out of the world", !sdk_map_cursor(xyz, &layer));
    game_new();
    put_u8(g->layouts[0], MAP_LAYOUT_STATE, 1);
    check("valid with a panel up (the cursor held where it is)", sdk_map_cursor(xyz, &layer));
    game_new();
    dialog_up = 1;
    check("valid under a message dialog", sdk_map_cursor(NULL, NULL));
    game_new();
    reads = 0;
    flip_at = 1;
    flips = 1;
    check("moved between the first two reads: the next two agree", sdk_map_cursor(xyz, &layer));
    game_new();
    reads = 0;
    flip_at = 1;
    flips = STABLE_TRIES;
    check("moving at every read: none", !sdk_map_cursor(xyz, &layer));
}

/* ---- read only: the game's block the same after all of them ---- */
static void read_only(void) {
    game_new();
    cell_set(LANDMARKS[1].cell, LANDMARKS[1].height, 1.0F);
    put_u8(g->screen, MAP_SCREEN_HEIGHT, RES_REQUESTED); /* not bound: still not bound after */
    Game *before = malloc(sizeof *g);
    if (!before) {
        check("memory", 0);
        return;
    }
    memcpy(before, g, sizeof *g);
    float xyz[3];
    int layer = 0;
    for (int i = 0; i < 100; i++) {
        (void)sdk_map_state();
        (void)sdk_map_cursor(xyz, &layer);
    }
    const uint8_t *now = (const uint8_t *)g;
    const uint8_t *was = (const uint8_t *)before;
    size_t changed = 0;
    for (size_t i = 0; i < sizeof *g; i++) {
        changed += now[i] != was[i];
    }
    check("nothing written in the game", changed == 0);
    free(before);
}

int main(void) {
    static ZNHost h;
    g = calloc(1, sizeof *g);
    if (!g) {
        return 1;
    }
    h.size = sizeof h;
    h.read = read_here;
    h.sym = sym;
    h.log = say;
    h.main = g->main;
    zn_host = &h;
    map_init(&h);
    states();
    landmarks();
    tile_edges();
    zooms();
    no_heights();
    invalid();
    read_only();
    free(g);
    if (fails) {
        return 1;
    }
    (void)printf("map: ok\n");
    return 0;
}
