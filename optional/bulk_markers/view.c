/* The map drawn now, as the SDK reads it: src/sdk/map.c itself, its source included, so that both read one way; and the
   matrix the game draws its own map icons with. The game is only read. How the game keeps it (main's code, read
   statically; view_matrices checks the words):
   - each frame the map screen's calc (main+0x1fb4c0) runs the screen's update (the centre, the zoom, the heading get
     their values), then its parts' updates (the ground: main+0xaa03c0, the icons: main+0x731220 on the full map,
     main+0x91ae10 on the minimap), then the layout's calculation (every pane's global matrix), in this order;
   - the ground's part (screen +0x208) and the icons' (+0x210) hold pointers to the screen's own zoom, centre and
     heading (set at main+0x96c448 on), and each puts them into two panes of its own: one the zoom and the turn, one
     under it the centre times -3. A pin, a stamp or a quest's icon is a pane under the icons' second one at 3 x, -3 z;
   - the frame's draw reads the panes' global matrices (nn::ui2d::Pane +0x70, three rows of four) and works out none.
   So a mark put by the icons' second pane's global matrix, as it is when the draw ends, is where a pin of the game's
   would be in that picture; and the ground's says whether the map under it is there too. */
#include "../../src/sdk/map.c" /* NOLINT(bugprone-suspicious-include): the map screen's state, as the SDK reads it */
#include "../../src/sdk/chevron.h"
#include "bulk.h"

enum {
    SCREEN_KEPT = 30,           /* frames the map screen found is kept before it is looked up again (shapes.c) */
    FLAGS_KEPT = 8,             /* game data flags map.c asks for: 4 */
    MAP_SCREEN_GROUND = 0x208,  /* the ground's part @0x96c1ac's Pa_Map_00 */
    MAP_SCREEN_ICONS = 0x210,   /* the icons' part */
    GROUND_PLACE = 0x27668,     /* its three layers' second panes, by MAP_SCREEN_LAYER */
    ICONS_PLACE = 0x38,         /* its second pane */
    PANE_GLOBAL_ALPHA = 0x5a,   /* u8, as calculated */
    PANE_CALCULATED = 0x80,     /* in PANE_FLAGS */
    PANE_GLOBAL = 0x70,         /* float[3][4] */
    PANE_READ = PANE_GLOBAL + (12 * 4),
    PINS_DEEP = 5,              /* groups of panes under the icons' second one */
    PINS_LOOKED_AT = 6000,
};

#define UI_PER_UNIT 3.0F    /* a pane's place a world unit */
#define TURNS_WITHIN 0.002F /* a matrix that is a turn and a scale, by its parts */
#define MATRIX_MOST 100000.0F

static const SDK *sdk;
static float player_y; /* view_height's */
static int player_known;

/* map.c's game data flags: asked of the game between its draw and its calc, else as they were then: a frame's draw must
   not be held up, nor the game be called from inside it */
static struct {
    const char *path;
    int value;
} flag_kept[FLAGS_KEPT];
static int flags_kept, as_kept;

int sdk_gd_get_bool(const char *path, int *value) { /* map.c's */
    if (!as_kept) {
        return sdk->gd_get_bool(path, value);
    }
    int i = 0;
    while (i < flags_kept && strcmp(flag_kept[i].path, path) != 0) {
        i++;
    }
    if (i == flags_kept && i < FLAGS_KEPT) {
        flag_kept[flags_kept++].path = path;
    }
    *value = i < FLAGS_KEPT ? flag_kept[i].value : 0;
    return 1;
}

void view_flags(void) {
    for (int i = 0; i < flags_kept; i++) {
        int v = 0;
        flag_kept[i].value = sdk->gd_get_bool(flag_kept[i].path, &v) && v;
    }
}

/* (every ZN_HEIGHT_AGAIN frames, and only while a batch has heights: as the SDK's icons ask) */
void view_height(int wanted) {
    static int again;
    if (!wanted) {
        again = 0;
        player_known = 0;
        player_y = 0;
    } else if (again-- <= 0) {
        float at[3] = {NAN, NAN, NAN};
        player_known = sdk->player_pos(at) && fabsf(at[1]) <= ZN_HEIGHT_MOST;
        player_y = player_known ? at[1] : 0;
        again = ZN_HEIGHT_AGAIN - 1;
    }
}

int view_init(const ZNHost *h) {
    sdk = sdk_use(h);
    return sdk && map_resolve();
}

static uint64_t screen_kept(void) {
    static uint64_t screen;
    static int age;
    if (++age >= SCREEN_KEPT || !screen) {
        screen = map_screen_now();
        age = 0;
    }
    return screen;
}

void view_read(BulkView *v, int cursor) {
    const uint64_t screen = screen_kept();
    MapView m;
    memset(v, 0, sizeof *v);
    if (map_view(screen, &m) && m.alpha > 0.0F && m.state != SDK_MAP_DIALOG) {
        v->view = m.view == MAP_VIEW_MINI ? BULK_VIEW_MINI : BULK_VIEW_FULL;
        v->layer = m.layer;
        memcpy(v->centre, m.centre, sizeof v->centre);
        v->scale = m.scale;
        v->heading = m.heading;
        v->alpha = m.alpha;
        v->player_known = player_known;
        v->player_y = player_y;
        /* (a panel over the map holds the cursor: SDK_MAP_MENU, no pointing) */
        v->pointing = cursor && m.state == SDK_MAP_OPEN && cursor_read(screen, v->cursor)
                   && fabsf(v->cursor[0]) <= WORLD_X_MOST && fabsf(v->cursor[1]) <= WORLD_Z_MOST;
        if (!v->pointing) {
            memset(v->cursor, 0, sizeof v->cursor);
        }
    }
}

/* ---- the game's own matrices ---- */
int view_matrices(void) {
    static const struct {
        uint32_t off, word;
    } known[] = {
        {0x96c448, 0x910af269}, /* add x9, x19, #0x2bc: the zoom */
        {0x96c44c, 0xf9410a68}, /* ldr x8, [x19, #0x210]: for the icons' part */
        {0x96c478, 0x910b6269}, /* add x9, x19, #0x2d8: the centre */
        {0x96c480, 0xf9080509}, /* str x9, [x8, #0x1008] */
        {0x731260, 0xf9480409}, /* ldr x9, [x0, #0x1008]: the icons' update takes it */
        {0x7312a4, 0xf9401c08}, /* ldr x8, [x0, #0x38]: into the second pane */
        {0x7312ac, 0x2d060502}, /* stp s2, s1, [x8, #0x30]: its place */
        {0xaa0400, 0x9118c116}, /* add x22, x8, #0x630: the ground's panes */
        {0xaa0450, 0xf9401ec8}, /* ldr x8, [x22, #0x38] */
        {0xaa0458, 0x2d060502},
        {0x1fb784, 0xf9405d08}, /* ldr x8, [x8, #0xb8]: the layout's calculation, last in the screen's */
        {0x5931a8, 0xad038e62}, /* stp q2, q3, [x19, #0x70]: a pane's global matrix */
        {0x5931ac, 0x3d802660}, /* str q0, [x19, #0x90] */
    };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (zn_host->word(known[i].off) != known[i].word) {
            ZN_LOG("main+%#x is not 1.4.3's own: the map's matrices are not known", known[i].off);
            return 0;
        }
    }
    return 1;
}

/* a pane's global matrix without its z: 1 when it is a turn, a scale and a place */
static int matrix_of(uint64_t pane, float m[6]) {
    float g[3][4];
    if (!pane || !zn_host->read(pane + PANE_GLOBAL, g, sizeof g)) {
        return 0;
    }
    const float r[6] = {g[0][0], g[0][1], g[0][3], g[1][0], g[1][1], g[1][3]};
    for (int i = 0; i < 6; i++) {
        if (!(fabsf(r[i]) < MATRIX_MOST)) {
            return 0;
        }
    }
    memcpy(m, r, sizeof r);
    const float k = hypotf(r[0], r[3]);
    return k > 0.0F && fabsf(r[0] - r[4]) <= TURNS_WITHIN * k && fabsf(r[1] + r[3]) <= TURNS_WITHIN * k;
}

static uint64_t icons_pane(uint64_t screen) {
    return game_u64(game_u64(screen + MAP_SCREEN_ICONS) + ICONS_PLACE);
}

/* how far two matrices put the same place apart, at the view's centre and a picture's half away from it */
static float apart_of(const BulkView *v, const float a[6], const float b[6]) {
    const float reach = v->view == BULK_VIEW_MINI ? 125.0F : 1100.0F;
    float most = 0;
    for (int i = -1; i <= 1; i++) {
        const float x = (v->centre[0] * UI_PER_UNIT) + ((float)i * reach / hypotf(a[0], a[3]));
        const float y = v->centre[1] * UI_PER_UNIT;
        const float dx = ((a[0] - b[0]) * x) + ((a[1] - b[1]) * y) + (a[2] - b[2]);
        const float dy = ((a[3] - b[3]) * x) + ((a[4] - b[4]) * y) + (a[5] - b[5]);
        most = fmaxf(most, hypotf(dx, dy));
    }
    return most;
}

void view_drawn(BulkView *v, int cursor, float *apart) {
    as_kept = 1;
    view_read(v, cursor);
    as_kept = 0;
    *apart = 0;
    if (v->view == BULK_VIEW_NONE) {
        return;
    }
    const uint64_t screen = screen_kept();
    float ground[6];
    v->exact = matrix_of(icons_pane(screen), v->m);
    const uint64_t at = game_u64(screen + MAP_SCREEN_GROUND);
    if (matrix_of(at ? game_u64(at + GROUND_PLACE + (8ULL * (uint64_t)v->layer)) : 0, ground)) {
        if (v->exact) {
            *apart = apart_of(v, v->m, ground);
        } else {
            memcpy(v->m, ground, sizeof ground);
            v->exact = 1;
        }
    }
    if (!v->exact) {
        memset(v->m, 0, sizeof v->m);
    }
}

/* ---- the game's own icons, for comparing ---- */
typedef struct {
    BulkPin *out;
    int n, most, budget;
} Walk;

static float f32_at(const uint8_t *b, size_t off) {
    float f = 0;
    memcpy(&f, b + off, sizeof f);
    return f;
}

static int pin_of(uint64_t pane, const uint8_t *b, BulkPin *p) {
    p->pane = pane;
    p->x = f32_at(b, PANE_TRANSLATE) / UI_PER_UNIT;
    p->z = f32_at(b, PANE_TRANSLATE + 4) / (0.0F - UI_PER_UNIT);
    p->ui[0] = f32_at(b, PANE_GLOBAL + 12);
    p->ui[1] = f32_at(b, PANE_GLOBAL + 28);
    return (b[PANE_FLAGS] & (PANE_VISIBLE | PANE_CALCULATED)) == (PANE_VISIBLE | PANE_CALCULATED)
        && b[PANE_GLOBAL_ALPHA] != 0 && fabsf(p->x) <= WORLD_X_MOST && fabsf(p->z) <= WORLD_Z_MOST;
}

/* the shown panes under one that are at a place of their own (a group is at 0, 0: looked into) */
static void pins_under(uint64_t pane, int depth, Walk *w) {
    const uint64_t head = pane + PANE_CHILDREN;
    uint64_t link = depth < PINS_DEEP ? game_u64(head + 8) : 0;
    while (link && link != head && w->n < w->most && --w->budget > 0) {
        uint8_t b[PANE_READ];
        const uint64_t child = link - PANE_LINK;
        if (!zn_host->read(child, b, sizeof b)) {
            return;
        }
        memcpy(&link, b + PANE_LINK + 8, sizeof link);
        const int placed = f32_at(b, PANE_TRANSLATE) != 0 || f32_at(b, PANE_TRANSLATE + 4) != 0;
        if (placed) {
            w->n += pin_of(child, b, &w->out[w->n]);
        } else if (b[PANE_FLAGS] & PANE_VISIBLE) {
            pins_under(child, depth + 1, w);
        }
    }
}

int view_pins(BulkPin *out, int most) {
    BulkView v;
    view_read(&v, 0);
    Walk w = {.out = out, .most = most, .budget = PINS_LOOKED_AT};
    const uint64_t pane = v.view != BULK_VIEW_NONE ? icons_pane(screen_kept()) : 0;
    if (pane) {
        pins_under(pane, 0, &w);
    }
    return w.n;
}

int view_pin_again(BulkPin *p) {
    uint8_t b[PANE_READ];
    BulkPin now;
    if (!zn_host->read(p->pane, b, sizeof b) || !pin_of(p->pane, b, &now) || now.x != p->x || now.z != p->z) {
        return 0;
    }
    *p = now;
    return 1;
}
