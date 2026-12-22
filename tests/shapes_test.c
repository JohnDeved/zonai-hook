/* src/sdk/shapes.c (with map.c, their sources included) against a map screen of its own and a loader that keeps what
   it is told: the shapes' table (icons and polygons, their corners as text, colours, ids, owners, 64 at most); each
   drawn where the game draws its place on the full map (at every zoom, panned) and on the minimap (turned by its
   heading every 15 degrees, zoomed, panned, 0.9 times about 765, -360), cut to the screen or to the minimap's 249 x
   249 (a polygon larger than it exactly the square, a concave one's area as it should be); only on the map's layer,
   while a map is drawn at rest (not the MiniMap animation's way between them, not the minimap off, not the full map
   under a dialog), at its panes' fade; the loader told each frame something changed and only then (panned, zoomed,
   turned, faded, full map to minimap); the table through a reload of the library (the host's kept memory) and told
   again by the new one; nothing written in the game. Under the address and undefined-behaviour sanitizers. */
#include "../src/sdk/map.c"    /* NOLINT(bugprone-suspicious-include): the static parts, tested */
#include "../src/sdk/shapes.c" /* NOLINT(bugprone-suspicious-include): the static parts, tested */

#include <stdarg.h>

static int failures; /* the checks that failed */
const ZNHost *zn_host;

/* a check: its words printed when it fails */
static void check(const char *what, int ok) {
    failures += !ok;
    if (!ok) {
        (void)fprintf(stdout, "FAIL %s\n", what);
    }
}

/* ---- the game: main's ui_screens, the UI's index holding the map screen, the screen and its layout ---- */
enum {
    AT_UI = 0x100, /* main+: ui_screens */
};

/* the minimap as the game's AppMap_00_MiniMap.bflan ends it (tools/re/map_height.py minimap reads them): the map cut
   to N_Cut_00 at 765, -360, 249 x 249, Pa_Map_00 scaled 0.9; written here, not taken from shapes.c */
#define GAME_MINI_X     765.0F
#define GAME_MINI_Y     (-360.0F)
#define GAME_MINI_SIZE  249.0F
#define GAME_MINI_SCALE 0.9F

typedef struct {
    _Alignas(16) uint8_t main[0x200];
    uint64_t ui_variable;
    _Alignas(16) uint8_t ui[0x40], index[0x40];
    uint32_t entry[2];
    uint64_t list[1];
    _Alignas(16) uint8_t screen[0x1000], anim[0x40], layout[0x40], root[0x100], icons[0x100];
    _Alignas(16) uint8_t parts[3][0x40], layouts[3][0x100];
} World;

static World *w;
static int reads;

static void set(void *base, size_t off, const void *v, size_t n) {
    memcpy((uint8_t *)base + off, v, n);
}

static void w8(void *base, size_t off, uint8_t v) {
    set(base, off, &v, sizeof v);
}

static void w32(void *base, size_t off, uint32_t v) {
    set(base, off, &v, sizeof v);
}

static void w64(void *base, size_t off, uint64_t v) {
    set(base, off, &v, sizeof v);
}

static void wf(void *base, size_t off, float v) {
    set(base, off, &v, sizeof v);
}

static uint64_t at(const void *p) {
    return (uint64_t)(uintptr_t)p;
}

static int read_world(uint64_t a, void *out, size_t n) {
    if (a < at(w) || a + n > at(w) + sizeof *w) {
        return 0;
    }
    reads++;
    memcpy(out, (const void *)(uintptr_t)a, n);
    return 1;
}

static uint64_t sym(const char *name) {
    return strcmp(name, "ui_screens") == 0 ? AT_UI : 0;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    (void)fmt;
}

/* the host's kept memory: the same block for the same key and size, as long as the host lives */
static struct {
    char key[32];
    size_t size;
    void *mem;
} kept[8];

static void *keep(const char *key, size_t size) {
    for (int i = 0; i < 8; i++) {
        if (kept[i].mem && kept[i].size == size && strcmp(kept[i].key, key) == 0) {
            return kept[i].mem;
        }
        if (!kept[i].mem) {
            snprintf(kept[i].key, sizeof kept[i].key, "%s", key);
            kept[i].size = size;
            kept[i].mem = calloc(1, size);
            return kept[i].mem;
        }
    }
    return NULL;
}

/* game data: the flags map.c asks */
static int dialog, minimap_on = 1, to_book, to_log;

int sdk_gd_get_bool(const char *path, int *value) {
    const char *names[] = {
        "MapData.IsOpenMessageDialog",
        "MapData.IsMiniMapEnable",
        "Map_IsNeedTransitionToPictureBook",
        "Map_IsNeedTransitionToChallengeLog"
    };
    const int values[] = {dialog, minimap_on, to_book, to_log};
    *value = 0;
    for (int i = 0; i < 4; i++) {
        if (strcmp(path, names[i]) == 0) {
            *value = values[i];
        }
    }
    return 1;
}

/* the player's place, as the SDK's player.pos gives it: asked how often, there or not */
static float player_at[3];
static int player_there = 1, player_asked;

int sdk_player_pos(float *xyz) {
    player_asked++;
    if (player_there) {
        memcpy(xyz, player_at, sizeof player_at);
    }
    return player_there;
}

/* the loader's marks: what it was told last, and how often */
static int told_times, told_n, told_points;
static ZNShapeMark told_mark[MARKS_AT_MOST];
static float told_xy[POINTS_AT_MOST * 2], told_clip[4], told_alpha;

static void marks_here(const char *owner, const ZNMarkSet *s) {
    told_times++;
    told_n = s ? s->n : 0;
    told_points = s ? s->points : 0;
    if (s) {
        memcpy(told_mark, s->marks, sizeof told_mark[0] * (size_t)s->n);
        memcpy(told_xy, s->xy, sizeof told_xy[0] * 2 * (size_t)s->points);
        memcpy(told_clip, s->clip, sizeof told_clip);
        told_alpha = s->alpha;
    }
    check("the library's own marks", strcmp(owner, ZN_LIB) == 0);
}

static void pane(uint8_t *p, const char *name) {
    set(p, PANE_NAME, name, strlen(name) + 1);
    w8(p, PANE_FLAGS, PANE_VISIBLE);
    w8(p, PANE_ALPHA, 0xff);
}

/* the map at view (full or mini), centred at (cx, -cz), at a zoom's scale and heading, on the surface */
static void world_new(int view, float cx, float cz, float scale, float heading) {
    memset(w, 0, sizeof *w);
    w64(w->main, AT_UI, at(&w->ui_variable));
    w->ui_variable = at(w->ui);
    w32(w->ui, UI_SCREEN_COUNT, 1);
    w64(w->ui, UI_SCREEN_LIST, at(w->list));
    w64(w->ui, UI_SCREEN_INDEX, at(w->index));
    w64(w->index, SCREEN_INDEX_ENTRIES, at(w->entry));
    w32(w->index, SCREEN_INDEX_COUNT, 1);
    w->entry[0] = MAP_SCREEN_HASH;
    w->list[0] = at(w->screen);
    w8(w->screen, MAP_SCREEN_UPDATE_ON, 1);
    w64(w->screen, MAP_SCREEN_MINIMAP, at(w->anim));
    wf(w->anim, MAP_ANIM_FRAME, view == MAP_VIEW_MINI ? MINIMAP_AT_REST : 0.0F);
    w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SURFACE);
    const float centre[2] = {cx, 0.0F - cz};
    set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre);
    wf(w->screen, MAP_SCREEN_SCALE, scale);
    wf(w->screen, MAP_SCREEN_HEADING, heading);
    w64(w->screen, MAP_SCREEN_LAYOUT, at(w->layout));
    w64(w->layout, LAYOUT_ROOT, at(w->root));
    pane(w->root, "RootPane");
    pane(w->icons, "N_InOut_01");
    w64(w->root, PANE_CHILDREN + 8, at(w->icons + PANE_LINK)); /* its first child */
    w64(w->icons, PANE_LINK + 8, at(w->root + PANE_CHILDREN)); /* the last: back to the head */
    const size_t parts[3] = {MAP_SCREEN_STAMP_BOX, MAP_SCREEN_ACTION_WINDOW, MAP_SCREEN_SENSOR_BOX};
    for (int i = 0; i < 3; i++) {
        w64(w->screen, parts[i], at(w->parts[i]));
        w64(w->parts[i], MAP_PART_LAYOUT, at(w->layouts[i]));
    }
    dialog = to_book = to_log = 0;
    minimap_on = 1;
}

/* a shape's place now: on (its map shown, it on it), its UI place near (x, y), on that map (1 full, 2 mini) */
static int placed(int id, float x, float y, int view) {
    float xyz[3];
    return sdk_map_shape_place(id, xyz) && fabsf(xyz[0] - x) < 0.02F && fabsf(xyz[1] - y) < 0.02F
        && xyz[2] == (float)view;
}

static float area(const float *xy, int n) {
    float a = 0;
    for (int i = 0; i < n; i++) {
        const float *p = xy + ((size_t)2 * (size_t)i);
        const float *q = xy + ((size_t)2 * (size_t)((i + 1) % n));
        a += (p[0] * q[1]) - (q[0] * p[1]);
    }
    return fabsf(a) / 2;
}

/* ---- the table ---- */
static void clear_all(void) {
    if (t) {
        memset(t->shape, 0, sizeof t->shape);
    }
}

/* a shape's slot's fill, 0 for none */
static uint32_t fill_of(int id) {
    const int s = slot_of(id);
    return s >= 0 ? t->shape[s].fill : 0;
}

/* a shape's corners and layer, -1 for none */
static int count_of(int id) {
    const int s = slot_of(id);
    return s >= 0 ? t->shape[s].count : -1;
}

static int layer_of(int id) {
    const int s = slot_of(id);
    return s >= 0 ? t->shape[s].layer : -1;
}

/* what the table refuses: owners, layers, places, corners */
static void refusals(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    clear_all();
    const char *owners[] = {NULL, "", "an_owner_name_far_too_long_for_it"};
    for (size_t i = 0; i < sizeof owners / sizeof owners[0]; i++) {
        check("refused: an owner none, empty or too long", !sdk_map_icon_add(owners[i], 0, 0, 1, 0));
    }
    const float places[][3] = {{0, 0, 3}, {7000, 0, 1}, {NAN, 0, 1}, {0, -5500, 1}};
    for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
        check(
            "refused: no layer, off the world",
            !sdk_map_icon_add("m", places[i][0], places[i][1], (int)places[i][2], 0)
        );
    }
    const char *bad[] = {"0,0 1,1", "0,0 1,1 x", "0,0;1,1;2,2", "0,0 1,1 9000,2", "", "0,0 1,1 2,"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        check("refused corners", !sdk_map_poly_add("m", bad[i], 1, 0, 0));
    }
    char many[600] = "";
    for (int i = 0; i < POLY_POINTS + 1; i++) {
        snprintf(many + strlen(many), sizeof many - strlen(many), "%d,%d ", i, i % 2);
    }
    check("33 corners: refused", !sdk_map_poly_add("m", many, 1, 0, 0));
    int all = 1;
    for (int i = 0; i < SHAPES_MOST; i++) {
        all = all && sdk_map_icon_add("many", (float)i, 0, 1, 0);
    }
    check("64 at most", all && !sdk_map_icon_add("many", 0, 0, 1, 0) && sdk_map_shape_clear("many") == SHAPES_MOST);
}

static void table(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    clear_all();
    const int a = sdk_map_icon_add("mod_a", 100, -200, SDK_MAP_SURFACE, 0);
    const int p = sdk_map_poly_add("mod_a", "0,0 100,0 100,100", SDK_MAP_SURFACE, 0x00ff0040, 0x00ff00ff);
    check("an icon and a polygon: ids", a > 0 && p > 0 && a != p);
    check("the icon's colour the SDK's, the polygon's its own", fill_of(a) == ICON_RGBA && fill_of(p) == 0x00ff0040U);
    check("moved, its colours", sdk_map_icon_move(a, 150, -250, 1) && sdk_map_shape_color(a, 0x112233ff, 0));
    check("set again", sdk_map_poly_set(p, "1,1 2,2 3,1 2,0", 2) && count_of(p) == 4 && layer_of(p) == 2);
    check("an icon not set as a polygon", !sdk_map_poly_set(a, "1,1 2,2 3,1", 1));
    check("a polygon not moved as an icon", !sdk_map_icon_move(p, 0, 0, 1));
    check("removed, then gone", sdk_map_shape_remove(a) && !sdk_map_shape_remove(a));
    check("its id never again", sdk_map_icon_add("mod_b", 1, 1, 0, 0) != a);
    check("cleared: the owner's only", sdk_map_shape_clear("mod_a") == 1 && sdk_map_shape_clear("mod_b") == 1);
}

/* ---- the full map: at every zoom, panned; polygons cut to the screen ---- */
static void full_map(void) {
    static const float scales[] = {1.0F, 0.28F, 0.1F, 0.045F};
    for (size_t i = 0; i < sizeof scales / sizeof scales[0]; i++) {
        world_new(MAP_VIEW_FULL, -204, 451, scales[i], 0);
        const int id = sdk_map_icon_add("m", -204 + 100, 451 - 50, SDK_MAP_SURFACE, 0); /* 100 east, 50 north */
        const float d = scales[i] * 3;
        check(
            "full map: 100 east, 50 north: right and up, at each zoom",
            placed(id, 100 * d, 50 * d, MAP_VIEW_FULL) || (100 * d > 960 && !placed(id, 0, 0, 1))
        );
        const float centre[2] = {-204 + 40, 0.0F - 451};
        set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre); /* panned 40 east */
        check("panned: 40 less to the right", placed(id, 60 * d, 50 * d, MAP_VIEW_FULL) || 60 * d > 960);
        (void)sdk_map_shape_clear("m");
    }
    world_new(MAP_VIEW_FULL, 0, 0, 1.0F, 0);
    const int big = sdk_map_poly_add("m", "-1000,-1000 1000,-1000 1000,1000 -1000,1000", 1, 0, 0);
    shapes_frame();
    check(
        "a polygon larger than the screen: cut to it, 1920 x 1080",
        told_n == 1 && told_mark[0].count == 4 && fabsf(area(told_xy, 4) - (1920.0F * 1080.0F)) < 1.0F
    );
    check("the full map: no clip rectangle (the picture)", told_clip[2] == 0.0F);
    (void)sdk_map_shape_remove(big);
}

/* ---- the minimap: turned by the heading, zoomed, panned, 0.9 times about 765, -360, cut to its 249 square ---- */
static void minimap(void) {
    const float s = 0.28F;
    const float d = 100 * s * 3 * GAME_MINI_SCALE; /* 100 world units in the minimap */
    world_new(MAP_VIEW_MINI, 500, 500, s, 0);
    const int east = sdk_map_icon_add("m", 600, 500, SDK_MAP_SURFACE, 0);
    const int here = sdk_map_icon_add("m", 500, 500, SDK_MAP_SURFACE, 0);
    check("the player's place: the minimap's centre", placed(here, GAME_MINI_X, GAME_MINI_Y, MAP_VIEW_MINI));
    check("north up: 100 east to the right", placed(east, GAME_MINI_X + d, GAME_MINI_Y, MAP_VIEW_MINI));
    wf(w->screen, MAP_SCREEN_HEADING, -90.0F); /* the camera looking east */
    check("looking east: east up", placed(east, GAME_MINI_X, GAME_MINI_Y + d, MAP_VIEW_MINI));
    wf(w->screen, MAP_SCREEN_HEADING, 90.0F);
    check("looking west: east down", placed(east, GAME_MINI_X, GAME_MINI_Y - d, MAP_VIEW_MINI));
    wf(w->screen, MAP_SCREEN_HEADING, 180.0F);
    check("looking south: east to the left", placed(east, GAME_MINI_X - d, GAME_MINI_Y, MAP_VIEW_MINI));
    int round = 1;
    for (int h = -180; h <= 180; h += 15) {
        wf(w->screen, MAP_SCREEN_HEADING, (float)h);
        float xyz[3];
        round = round && sdk_map_shape_place(east, xyz)
             && fabsf(hypotf(xyz[0] - GAME_MINI_X, xyz[1] - GAME_MINI_Y) - d) < 0.02F;
    }
    check("every heading: as far from the centre", round);
    wf(w->screen, MAP_SCREEN_HEADING, 0.0F);
    wf(w->screen, MAP_SCREEN_SCALE, 0.1F);
    check("zoomed out", placed(east, GAME_MINI_X + (100 * 0.1F * 3 * GAME_MINI_SCALE), GAME_MINI_Y, MAP_VIEW_MINI));
    const float centre[2] = {550, -500};
    set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre);
    check(
        "the player 50 east: the icon 50 to the right of him",
        placed(east, GAME_MINI_X + (50 * 0.1F * 3 * GAME_MINI_SCALE), GAME_MINI_Y, 2)
    );
    wf(w->screen, MAP_SCREEN_SCALE, s);
    (void)sdk_map_icon_move(east, 550 + 200, 500, SDK_MAP_SURFACE); /* 151 units: out of the 124.5 half side */
    check("past the minimap's edge: not drawn", !sdk_map_shape_place(east, NULL));
    (void)sdk_map_shape_clear("m");
}

static void icon_edge(void) {
    world_new(MAP_VIEW_MINI, 10, 20, 1.0F, 0);
    shapes_init(zn_host);
    const int id = sdk_map_icon_add("edge", 1010, 20, SDK_MAP_SURFACE, 0);
    const int other = sdk_map_icon_add("edge", 1010, 20, SDK_MAP_SURFACE, 0);
    const float x = GAME_MINI_X, y = GAME_MINI_Y, limit = 114.5F;
    check("offscreen default", !sdk_map_shape_place(id, NULL));
    check("invalid mode rejected", !sdk_map_icon_edge(id, 2) && !sdk_map_icon_edge(id, -1));
    check("east edge", sdk_map_icon_edge(id, 1) && placed(id, x + limit, y, 2));
    check("other icon unaffected", !sdk_map_shape_place(other, NULL));
    check("ordinary icon hidden in square corner", sdk_map_icon_move(other, 50, -20, SDK_MAP_SURFACE)
          && !sdk_map_shape_place(other, NULL));
    shapes_frame();
    check("renderer receives one safely padded dot", told_n == 1 && told_points == 1
          && fabsf(told_xy[0] - x) + told_mark[0].size / 2 + 1.0F < told_clip[2] / 2);
    shapes_init(zn_host);
    check("option survives reload", placed(id, x + limit, y, 2));
    const float diagonal = limit / sqrtf(2.0F);
    const float rim[8][2] = {
        {limit, 0}, {diagonal, -diagonal}, {0, -limit}, {-diagonal, -diagonal},
        {-limit, 0}, {-diagonal, diagonal}, {0, limit}, {diagonal, diagonal}
    };
    for (int i = 0; i < 8; i++) {
        wf(w->screen, MAP_SCREEN_HEADING, (float)i * 45.0F);
        check("bearing on circular rim", placed(id, x + rim[i][0], y + rim[i][1], MAP_VIEW_MINI));
        shapes_frame();
        check("only opted-in icon at constant radius", told_n == 1 && told_points == 1
              && fabsf(hypotf(told_xy[0] - x, told_xy[1] - y) - limit) < 0.001F);
    }
    wf(w->screen, MAP_SCREEN_HEADING, 90);
    check("east rotates south", placed(id, x, y - limit, 2));
    wf(w->screen, MAP_SCREEN_HEADING, 0);
    check("ray to upper left", sdk_map_icon_move(id, -990, -480, SDK_MAP_SURFACE)
          && placed(id, x - 2 * limit / sqrtf(5.0F), y + limit / sqrtf(5.0F), 2));
    check("corner", sdk_map_icon_move(id, 1010, -980, SDK_MAP_SURFACE)
          && placed(id, x + diagonal, y + diagonal, 2));
    check("just inside diagonal", sdk_map_icon_move(id, 10 + 80 / 2.7F, 20 - 80 / 2.7F, SDK_MAP_SURFACE)
          && placed(id, x + 80, y + 80, 2));
    check("just outside diagonal", sdk_map_icon_move(id, 10 + 81 / 2.7F, 20 - 81 / 2.7F, SDK_MAP_SURFACE)
          && placed(id, x + diagonal, y + diagonal, 2));
    check("other layer hidden", sdk_map_icon_move(id, 1010, 20, SDK_MAP_SKY) && !sdk_map_shape_place(id, NULL));
    check("exact mask edge", sdk_map_icon_move(id, 10 + 124.5F / 2.7F, 20, SDK_MAP_SURFACE)
          && placed(id, x + limit, y, 2));
    check("exact padded edge", sdk_map_icon_move(id, 10 + limit / 2.7F, 20, SDK_MAP_SURFACE)
          && placed(id, x + limit, y, 2));
    check("returns to projected position", sdk_map_icon_move(id, 20, 20, SDK_MAP_SURFACE)
          && placed(id, x + 27, y, 2));
    check("at player", sdk_map_icon_move(id, 10, 20, SDK_MAP_SURFACE) && placed(id, x, y, 2));
    const int polygon = sdk_map_poly_add("edge", "0,0 1,0 1,1", SDK_MAP_SURFACE, 0, 0);
    check("polygon rejected", polygon && !sdk_map_icon_edge(polygon, 1));
    world_new(MAP_VIEW_FULL, 10, 20, 1.0F, 0);
    check("large map ignores rim", sdk_map_icon_move(id, 110, -80, SDK_MAP_SURFACE)
          && placed(id, 300, 300, MAP_VIEW_FULL));
    check("full map untouched", sdk_map_icon_move(id, 1010, 20, SDK_MAP_SURFACE) && !sdk_map_shape_place(id, NULL));
    world_new(MAP_VIEW_MINI, 10, 20, 1.0F, 0);
    check("back to hide", sdk_map_icon_edge(id, 0) && !sdk_map_shape_place(id, NULL));
    check("stale ID rejected", sdk_map_icon_edge(id, 1) && sdk_map_shape_remove(id) && !sdk_map_icon_edge(id, 0));
    const int reused = sdk_map_icon_add("edge", 1010, 20, SDK_MAP_SURFACE, 0);
    check("reused slot defaults to hide", reused && !sdk_map_shape_place(reused, NULL));
    (void)sdk_map_shape_clear("edge");
}

static void minimap_cut(void) {
    world_new(MAP_VIEW_MINI, 0, 0, 1.0F, 30);
    (void)sdk_map_poly_add("m", "-1000,-1000 1000,-1000 1000,1000 -1000,1000", 1, 0, 0);
    shapes_frame();
    /* renderer rev 3's SDK: cut to a guard square past the circle by the outline's width and 4 units (its closing edges
       never under the painted outline), the renderer masking the result to the minimap's disc */
    const float guard = GAME_MINI_SIZE + 3.0F + 4.0F;
    int in = told_n == 1;
    for (int i = 0; i < told_points && in; i++) {
        in = fabsf(told_xy[(size_t)2 * (size_t)i] - GAME_MINI_X) <= (guard / 2) + 0.01F
          && fabsf(told_xy[((size_t)2 * (size_t)i) + 1] - GAME_MINI_Y) <= (guard / 2) + 0.01F;
    }
    check("larger than the minimap, turned: cut to its guard square, every corner in it", in);
    check("its area the guard square's", fabsf(area(told_xy, told_points) - (guard * guard)) < 1.0F);
    check(
        "the minimap's clip told",
        told_clip[0] == GAME_MINI_X && told_clip[1] == GAME_MINI_Y && told_clip[2] == GAME_MINI_SIZE
    );
    (void)sdk_map_shape_clear("m");
    wf(w->screen, MAP_SCREEN_HEADING, 0.0F);
    /* an L: a 2 by 2 of cells (20 world units: 54 UI units at 1.0 * 3 * 0.9) less one, all in the minimap */
    (void)sdk_map_poly_add("m", "0,0 40,0 40,-20 20,-20 20,-40 0,-40", 1, 0, 0);
    shapes_frame();
    const float cell = 20 * 3 * GAME_MINI_SCALE;
    check(
        "a concave polygon in the minimap: its own area (3 cells)",
        told_n == 1 && fabsf(area(told_xy, told_points) - (3 * cell * cell)) < 1.0F
    );
    (void)sdk_map_shape_clear("m");
    (void)sdk_map_poly_add("m", "300,300 400,300 400,400", 1, 0, 0);
    shapes_frame();
    check("wholly out of the minimap: none told", told_n == 0);
    (void)sdk_map_shape_clear("m");
}

/* ---- when a map is drawn, and its fade ---- */
static void views(void) {
    world_new(MAP_VIEW_MINI, 0, 0, 0.28F, 0);
    const int id = sdk_map_icon_add("m", 10, 10, SDK_MAP_SURFACE, 0);
    check("the minimap at rest: drawn", sdk_map_shape_place(id, NULL));
    wf(w->anim, MAP_ANIM_FRAME, 0.5F);
    check("on the way to the full map: not drawn", !sdk_map_shape_place(id, NULL));
    wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
    minimap_on = 0;
    check("the minimap off: not drawn", !sdk_map_shape_place(id, NULL));
    minimap_on = 1;
    w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_DEPTHS);
    check("the map on another layer: not drawn", !sdk_map_shape_place(id, NULL));
    w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SURFACE);
    w8(w->screen, MAP_SCREEN_UPDATE_ON, 0);
    check("the map's update off: not drawn", !sdk_map_shape_place(id, NULL));
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    w8(w->layouts[0], MAP_LAYOUT_STATE, 2);
    check("the full map, the stamp box up: drawn", sdk_map_shape_place(id, NULL));
    dialog = 1;
    check("under a message dialog: not drawn", !sdk_map_shape_place(id, NULL));
    dialog = 0;
    w8(w->screen, MAP_SCREEN_DUNGEON, 1);
    check("a large dungeon's map: not drawn", !sdk_map_shape_place(id, NULL));
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    w8(w->icons, PANE_ALPHA, 0x80);
    shapes_frame();
    check("half faded in: the marks at its alpha", told_n == 1 && fabsf(told_alpha - (128.0F / 255)) < 0.001F);
    w8(w->root, PANE_FLAGS, 0);
    check("the root hidden: not drawn", !sdk_map_shape_place(id, NULL));
    (void)sdk_map_shape_clear("m");
}

/* ---- each frame: told when something changed, only then ---- */
static void frames(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    shapes_init(zn_host);
    clear_all();
    told_times = 0;
    reads = 0;
    shapes_frame();
    check("no shapes: told none, once, the game not read", told_times == 1 && told_n == 0 && reads == 0);
    shapes_frame();
    check("then nothing", told_times == 1);
    const int id = sdk_map_icon_add("m", 30, -40, SDK_MAP_SURFACE, 0);
    shapes_frame();
    check("an icon: told", told_times == 2 && told_n == 1 && told_mark[0].count == 1);
    shapes_frame();
    check("unchanged: not told", told_times == 2);
    const float centre[2] = {5, 0};
    set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre);
    shapes_frame();
    check("panned: told, moved with the map", told_times == 3 && fabsf(told_xy[0] - (25 * 0.28F * 3)) < 0.01F);
    wf(w->screen, MAP_SCREEN_SCALE, 0.1F);
    shapes_frame();
    check("zoomed: told", told_times == 4 && fabsf(told_xy[0] - (25 * 0.1F * 3)) < 0.01F);
    wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
    shapes_frame();
    check("to the minimap: told, its clip", told_times == 5 && told_clip[2] == GAME_MINI_SIZE);
    wf(w->screen, MAP_SCREEN_HEADING, 45.0F);
    shapes_frame();
    check("turned: told", told_times == 6);
    w8(w->icons, PANE_ALPHA, 0x40);
    shapes_frame();
    check("fading: told", told_times == 7 && told_alpha < 0.3F);
    (void)sdk_map_shape_remove(id);
    shapes_frame();
    check("gone: told none", told_times == 8 && told_n == 0);
    ZNHost *h = (ZNHost *)(uintptr_t)zn_host;
    const size_t full = h->size;
    h->size = offsetof(ZNHost, marks); /* a loader from before marks */
    (void)sdk_map_icon_add("m", 0, 0, 1, 0);
    shapes_frame();
    check("an older loader: not told, nothing done", told_times == 8);
    h->size = full;
    (void)sdk_map_shape_clear("m");
}

/* ---- a reload of the library: the table kept, the new one tells the loader again ---- */
static void reload(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    shapes_init(zn_host);
    const int id = sdk_map_icon_add("m", 10, 10, SDK_MAP_SURFACE, 0x123456ffU);
    shapes_frame();
    const int before = told_times;
    shapes_init(zn_host); /* the next generation of sdk.dylib, in the same host */
    check(
        "through a reload: the icon still there, its id and colour",
        fill_of(id) == 0x123456ffU && sdk_map_icon_move(id, 11, 10, SDK_MAP_SURFACE)
    );
    (void)sdk_map_icon_move(id, 10, 10, SDK_MAP_SURFACE);
    shapes_frame();
    check("the new generation tells the loader again (the old one's marks went with it)", told_times == before + 1);
    t->version = SHAPES_VERSION + 1; /* a build with another table */
    shapes_init(zn_host);
    check("another build's table: cleared, not misread", slot_of(id) < 0 && t->version == SHAPES_VERSION);
}

/* ---- nothing written in the game ---- */
static void read_only(void) {
    world_new(MAP_VIEW_MINI, 0, 0, 0.28F, 20);
    const float high[3] = {5, 90, 5};
    (void)sdk_map_icon_add3("m", high, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    World *before = malloc(sizeof *w);
    if (!before) {
        check("memory", 0);
        return;
    }
    memcpy(before, w, sizeof *w);
    for (int i = 0; i < 30; i++) {
        const int id = i % 2 ? sdk_map_icon_add("m", (float)i, (float)-i, i % 3, 0)
                             : sdk_map_poly_add("m", "0,0 50,0 50,50", i % 3, 0, 0);
        (void)sdk_map_shape_color(id, 0x01020304, 0x05060708);
        (void)sdk_map_shape_place(id, NULL);
        shapes_frame();
    }
    (void)sdk_map_shape_clear("m");
    shapes_frame();
    const uint8_t *now = (const uint8_t *)w;
    const uint8_t *was = (const uint8_t *)before;
    size_t changed = 0;
    for (size_t i = 0; i < sizeof *w; i++) {
        changed += now[i] != was[i];
    }
    check("nothing written in the game", changed == 0);
    free(before);
}

/* ---- an icon's height: the static chevron inside its dot ---- */
/* the chevron told after dot number nth (from 0): 1 up, -1 down, 0 none, 9 one that is not right (a corner outside the
   dot's fill, an outline, a colour not opaque) */
static int told_chevron(int nth) {
    int i = 0;
    while (i < told_n && (told_mark[i].count != 1 || nth-- > 0)) {
        i++;
    }
    if (i + 1 >= told_n || told_mark[i + 1].count != ZN_CHEVRON_POINTS) {
        return 0;
    }
    const float *dot = &told_xy[(size_t)2 * told_mark[i].first];
    const float *c = &told_xy[(size_t)2 * told_mark[i + 1].first];
    int right = told_mark[i + 1].size == 0.0F && (told_mark[i + 1].fill & 0xffU) == 0xffU && told_mark[i + 1].line == 0;
    for (int k = 0; k < ZN_CHEVRON_POINTS; k++) {
        right = right && hypotf(c[2 * k] - dot[0], c[(2 * k) + 1] - dot[1]) <= (ICON_SIZE / 2) - 1.0F;
    }
    const float tip = c[1] - dot[1]; /* its first corner: the tip */
    return !right ? 9 : tip > 0 ? 1 : -1;
}

/* frames till the player's height is asked again, then the icon's chevron */
static int chevron_at(float player_y) {
    player_at[1] = player_y;
    for (int i = 0; i < ZN_HEIGHT_AGAIN; i++) {
        shapes_frame();
    }
    return told_chevron(0);
}

static void height_steps(int view) {
    world_new(view, 0, 0, 0.28F, 0);
    shapes_init(zn_host);
    clear_all();
    const float at[3] = {20, 100, -20};
    const int id = sdk_map_icon_add3("h", at, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    check("an icon with a height", id > 0);
    check("the same height: a plain dot", chevron_at(100) == 0 && told_n == 1);
    check("a little under 4 above: plain", chevron_at(96.1F) == 0);
    check("4 above: up", chevron_at(96) == 1 && told_n == 2 && told_points == 1 + ZN_CHEVRON_POINTS);
    check("back to 2.6: still up", chevron_at(97.4F) == 1);
    check("under 2.5: plain", chevron_at(97.6F) == 0);
    check("again to 3.9: still plain", chevron_at(96.1F) == 0);
    check("4 below: down", chevron_at(104) == -1);
    check("back to 2.6 below: still down", chevron_at(102.6F) == -1);
    check("at once from below to 3 above: plain, not kept", chevron_at(97) == 0);
    check("far above", chevron_at(-900) == 1);
    int flips = 0;
    int was = chevron_at(100);
    for (int i = 0; i < 40; i++) { /* a target bobbing about the threshold */
        const int now = chevron_at(100 - 3.5F - (i % 2 ? 0.8F : 0.0F));
        flips += now != was;
        was = now;
    }
    check("bobbing 3.5 to 4.3 above: one change, no flicker", flips == 1);
    const int times = told_times;
    for (int i = 0; i < 30; i++) {
        shapes_frame();
    }
    check("static: nothing told while nothing changes", told_times == times);
    player_there = 0;
    check("no player: plain", chevron_at(0) == 0 && told_n == 1);
    player_there = 1;
    check("there again: up", chevron_at(0) == 1);
    (void)sdk_map_shape_clear("h");
}

static void height_moves(void) {
    world_new(MAP_VIEW_MINI, 0, 0, 0.28F, 0);
    shapes_init(zn_host);
    const float level[3] = {20, 0, -20};
    const float up[3] = {30, 50, -20};
    const float down[3] = {40, -50, -20};
    const float nowhere[3] = {20, NAN, -20};
    const float endless[3] = {20, INFINITY, -20};
    const float off[3] = {9000, 0, 0};
    const int id = sdk_map_icon_add3("h", level, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    check("level", chevron_at(0) == 0);
    check("the target climbs: up, the dot with it", sdk_map_icon_move3(id, up, SDK_MAP_SURFACE) && chevron_at(0) == 1
          && fabsf(told_xy[0] - (GAME_MINI_X + (30 * 0.28F * 3 * GAME_MINI_SCALE))) < 0.02F);
    check("it falls: down", sdk_map_icon_move3(id, down, SDK_MAP_SURFACE) && chevron_at(0) == -1);
    check("its height not known: plain", sdk_map_icon_move3(id, nowhere, SDK_MAP_SURFACE) && chevron_at(0) == 0);
    check("no number's height: plain", sdk_map_icon_move3(id, endless, SDK_MAP_SURFACE) && chevron_at(0) == 0);
    check("off the world: refused", !sdk_map_icon_move3(id, off, SDK_MAP_SURFACE) && !sdk_map_icon_move3(id, up, 3)
          && !sdk_map_icon_move3(id, NULL, 1));
    check("up again", sdk_map_icon_move3(id, up, SDK_MAP_SURFACE) && chevron_at(0) == 1);
    check("moved by the 2D call: its old height forgotten", sdk_map_icon_move(id, 30, -20, SDK_MAP_SURFACE)
          && chevron_at(0) == 0);
    check("switched off", sdk_map_icon_move3(id, up, 1) && sdk_map_icon_options(id, 0) && chevron_at(0) == 0);
    check("and on: its height kept", sdk_map_icon_options(id, SDK_ICON_ALTITUDE) && chevron_at(0) == 1);
    check("only the world marker asked: plain", sdk_map_icon_options(id, SDK_ICON_WORLD) && chevron_at(0) == 0);
    check("no such option", !sdk_map_icon_options(id, 4) && !sdk_map_icon_options(id, -1)
          && !sdk_map_icon_add3("h", up, 1, 0, 8));
    const int poly = sdk_map_poly_add("h", "0,0 10,0 10,10", 1, 0, 0);
    check("a polygon has no height", !sdk_map_icon_options(poly, 1) && !sdk_map_icon_move3(poly, up, 1));
    (void)sdk_map_shape_clear("h");
    check("gone: not set", !sdk_map_icon_options(id, 1) && !sdk_map_icon_move3(id, up, 1));
}

/* the calls from before: the same marks, the player never asked */
static void height_opt_in(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.28F, 0);
    shapes_init(zn_host);
    player_asked = 0;
    const int old = sdk_map_icon_add("h", 30, -40, SDK_MAP_SURFACE, 0);
    const float at[3] = {60, 500, -40};
    const int plain = sdk_map_icon_add3("h", at, SDK_MAP_SURFACE, 0, 0);
    check("not opted in: plain dots", old && plain && chevron_at(0) == 0 && told_n == 2 && told_points == 2);
    check("and the player not asked", player_asked == 0);
    check("a 2D icon opted in without a height: plain", sdk_map_icon_options(old, 1) && chevron_at(0) == 0);
    check("then given one", sdk_map_icon_move3(old, at, 1) && chevron_at(0) == 1 && told_chevron(1) == 0);
    const int asked = player_asked;
    for (int i = 0; i < 10 * ZN_HEIGHT_AGAIN; i++) {
        shapes_frame();
    }
    check("the player asked every fourth frame", player_asked - asked == 10);
    (void)sdk_map_shape_remove(old);
    const int next = sdk_map_icon_add("h", 30, -40, SDK_MAP_SURFACE, 0);
    check("its slot's next icon: no height from it", next && chevron_at(0) == 0 && told_points == 2);
    shapes_init(zn_host);
    const int kept_id = sdk_map_icon_add3("h", at, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    shapes_init(zn_host);
    check("through a reload: its height and option", chevron_at(0) == 0 && told_chevron(2) == 1 && kept_id);
    (void)sdk_map_shape_clear("h");
}

/* the minimap's rim: the chevron goes with the clamped dot, inside the circle, upright whatever the heading */
static void height_rim(void) {
    world_new(MAP_VIEW_MINI, 0, 0, 1.0F, 0);
    shapes_init(zn_host);
    const float far[3] = {1000, 80, 0};
    const int id = sdk_map_icon_add3("h", far, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    check("past the rim, not clamped: neither", chevron_at(0) == 0 && told_n == 0);
    (void)sdk_map_icon_edge(id, 1);
    int in = 1;
    for (int h = -180; h <= 180; h += 15) {
        wf(w->screen, MAP_SCREEN_HEADING, (float)h);
        in = in && chevron_at(0) == 1 && told_n == 2;
        for (int i = 0; i < told_points; i++) {
            in = in && hypotf(told_xy[(size_t)2 * (size_t)i] - GAME_MINI_X, told_xy[((size_t)2 * (size_t)i) + 1] - GAME_MINI_Y)
                 < (GAME_MINI_SIZE / 2) - 1.0F;
        }
        const float turn = (float)-h / DEGREES;
        in = in && fabsf(told_xy[0] - (GAME_MINI_X + (114.5F * cosf(turn)))) < 0.02F
          && fabsf(told_xy[1] - (GAME_MINI_Y + (114.5F * sinf(turn)))) < 0.02F;
    }
    check("clamped: on its bearing, up, wholly inside the circle, at every heading", in);
    const float dark[3] = {5, 80, 0};
    (void)sdk_map_shape_clear("h");
    const uint32_t fills[][2] = {{0xffffffffU, 0x000000ffU}, {0x000000ffU, 0xffffffffU}, {ICON_RGBA, 0x000000ffU},
                                 {0x1f3fbfffU, 0xffffffffU}, {0xffd23cffU, 0x000000ffU}, {0x00c04080U, 0x000000ffU}};
    int stands_out = 1;
    for (size_t i = 0; i < sizeof fills / sizeof fills[0]; i++) {
        (void)sdk_map_icon_add3("h", dark, SDK_MAP_SURFACE, (int)fills[i][0], SDK_ICON_ALTITUDE);
        stands_out = stands_out && chevron_at(0) == 1 && told_mark[1].fill == fills[i][1];
        (void)sdk_map_shape_clear("h");
    }
    check("black on light, white on dark", stands_out);
    (void)sdk_map_icon_add3("h", dark, SDK_MAP_SURFACE, 0x11223300, SDK_ICON_ALTITUDE);
    check("an unseen dot: no chevron alone", chevron_at(0) == 0);
    (void)sdk_map_shape_clear("h");
    int all = 1;
    for (int i = 0; i < SHAPES_MOST; i++) {
        all = all && sdk_map_icon_add3("h", dark, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    }
    check("64 with their chevrons", all && chevron_at(0) == 1 && told_n == MARKS_AT_MOST
          && told_points == SHAPES_MOST * (1 + ZN_CHEVRON_POINTS));
    (void)sdk_map_shape_clear("h");
}

/* the icons handed to the library that draws markers in the world: those that ask, with a height, and only those */
static int provided;

static int provide_here(const char *name, int version, const void *table, size_t bytes) {
    provided += strcmp(name, "map_icons") == 0 && version == MAP_ICONS_VERSION && bytes == sizeof(ZNMapIcons) && table;
    return 1;
}

static void world_marks(void) {
    ZNHost h = {.provide = provide_here};
    ZNWorldIcon out[SHAPES_MOST];
    const float a[3] = {10, 20, 30};
    const float b[3] = {11, 21, 31};
    clear_all();
    check("the surface provided", shapes_provide(&h) && provided == 1);
    const int both = sdk_map_icon_add3("h", a, SDK_MAP_SURFACE, 0x01020304, SDK_ICON_WORLD | SDK_ICON_ALTITUDE);
    const int map_only = sdk_map_icon_add3("h", b, SDK_MAP_SURFACE, 0, SDK_ICON_ALTITUDE);
    (void)sdk_map_icon_add("h", 1, 2, SDK_MAP_SURFACE, 0);
    check("one asks: its id, place and colour", world_icons(out, SHAPES_MOST) == 1 && out[0].id == both && out[0].xyz[0] == 10
          && out[0].xyz[1] == 20 && out[0].xyz[2] == 30 && out[0].rgba == 0x01020304U);
    check("moved", sdk_map_icon_move3(both, b, SDK_MAP_DEPTHS) && world_icons(out, SHAPES_MOST) == 1 && out[0].xyz[1] == 21);
    check("the other too", sdk_map_icon_options(map_only, SDK_ICON_WORLD) && world_icons(out, SHAPES_MOST) == 2);
    check("no more than asked for", world_icons(out, 1) == 1 && world_icons(NULL, 1) == 0);
    check("its height not known: none", sdk_map_icon_move(both, 1, 1, SDK_MAP_SURFACE) && world_icons(out, SHAPES_MOST) == 1);
    check("switched off", sdk_map_icon_options(map_only, 0) && world_icons(out, SHAPES_MOST) == 0);
    (void)sdk_map_shape_clear("h");
}

static void heights_test(void) {
    world_marks();
    height_steps(MAP_VIEW_FULL);
    height_steps(MAP_VIEW_MINI);
    height_moves();
    height_opt_in();
    height_rim();
}

int main(void) {
    static ZNHost h;
    w = calloc(1, sizeof *w);
    if (!w) {
        return 1;
    }
    h.size = sizeof h;
    h.read = read_world;
    h.sym = sym;
    h.log = say;
    h.keep = keep;
    h.shape_marks = marks_here;
    h.main = w->main;
    zn_host = &h;
    map_init(&h);
    shapes_init(&h);
    refusals();
    table();
    full_map();
    minimap();
    icon_edge();
    minimap_cut();
    views();
    frames();
    heights_test();
    reload();
    read_only();
    free(told);
    for (int i = 0; i < 8; i++) {
        free(kept[i].mem);
    }
    free(w);
    if (failures) {
        return 1;
    }
    (void)printf("shapes: ok\n");
    return 0;
}
