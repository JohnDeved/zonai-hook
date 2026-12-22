/* Map shapes (map.icon_add, icon_move, poly_add, poly_set, shape_color, shape_remove, shape_clear, shape_place): the
   mods' temporary icons (coloured dots) and polygons at world x, z on a layer, drawn on the full map and on the minimap
   where the game draws those places, every frame. They are the mods', never the game's: kept by the SDK only, in the
   host's kept memory (h->keep: they live through a reload of sdk.dylib, never saved), each owned by the name its mod
   gave, and drawn by the loader over the game picture (h->marks). Each frame (the game's main thread) the map drawn is
   read (map.c's view: the full map or the minimap at rest, its layer, centre, zoom, heading, its panes' fade) and every
   shape on its layer is placed as the game places the map:
   - the full map: at (place - centre) * scale * 3 in the game's UI, its centre the screen's (map_cursor_offset: the
     cursor's place; Pa_Map_00 is 36002 x 30002 UI units for the world's 12000 x 10000), cut to the screen;
   - the minimap: the same turned by the heading (counter-clockwise by -heading: the camera's way up), times 0.9 and
     about (765, -360), cut to the minimap's 249 x 249 (AppMap_00_MiniMap.bflan's end: Pa_Map_00 scaled 0.9, N_Cut_00
     at 765, -360, 249 x 249);
   polygons cut to that rectangle here (Sutherland-Hodgman), minimap dot centres tested against its inscribed circle.
   An icon with a height (icon_add3, icon_move3: world x, y, z) that opted in (SDK_ICON_ALTITUDE) carries a static
   chevron inside its dot while its target is above or below the player (chevron_now); a plain dot at about the same
   height or when either height is not known.
   The loader is told only when that changes. Nothing in the game is written, and nothing read but the map screen (and
   the player's place, while an icon asks for its height). */
#include "chevron.h"
#include "sdk_int.h"
#include <zonai/map_icons.h>

#include <math.h>
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>

enum {
    SHAPES_MOST = 64,         /* shapes of all mods at most */
    POLY_POINTS = 32,         /* a polygon's corners at most */
    CUT_POINTS = 80,          /* a polygon cut to a rectangle: its corners at most (each edge adds one at most) */
    OWNER = 32,               /* an owner's name and its end */
    SHAPES_VERSION = 1,       /* the kept table's layout (another one: the table cleared) */
    SCREEN_AGAIN = 30,        /* frames the map screen found is kept before it is looked up again */
    ID_GENERATIONS = 1 << 22, /* ids: a generation of the table times SHAPES_MOST, plus the slot's place and 1 */
    MARKS_AT_MOST = 2 * SHAPES_MOST, /* each shape, and an icon's chevron */
    POINTS_AT_MOST = (SHAPES_MOST * CUT_POINTS) + (SHAPES_MOST * ZN_CHEVRON_POINTS),
};

static const uint32_t ICON_RGBA = 0xff4fd8ffU; /* an icon's colour: none of the map's own */
static const uint32_t ICON_RING = 0x000000b0U; /* its ring */
static const uint32_t POLY_FILL = 0xff4fd840U; /* a polygon's inside */
static const uint32_t POLY_LINE = 0xff4fd8ffU; /* its outline */

#define ICON_SIZE   16.0F /* an icon's diameter in UI units */
#define LINE_SIZE   3.0F  /* an outline's width */
#define UI_W        1920.0F
#define UI_H        1080.0F
#define UI_PER_UNIT 3.0F   /* UI units a world unit at scale 1 (Pa_Map_00) */
#define MINI_X      765.0F /* the minimap's centre in the UI (N_Cut_00 at the MiniMap animation's end) */
#define MINI_Y      (-360.0F)
#define MINI_SIZE   249.0F /* its side (N_Cut_00) */
#define MINI_SCALE  0.9F   /* Pa_Map_00's scale in it */
#define WORLD_X     6000.0F
#define WORLD_Z     5000.0F
#define DEGREES     57.2957795F
typedef struct {
    int id; /* 0: a free slot */
    char owner[OWNER];
    int layer, count; /* count: 1 an icon, 3 or more a polygon */
    uint32_t fill, line;
    float pt[POLY_POINTS][2]; /* world x, z */
} Shape;

typedef struct {
    uint32_t version;
    os_unfair_lock lock;
    int generation;
    Shape shape[SHAPES_MOST];
} Table;

/* an icon's third dimension: its options and world height, its own while id is its shape's */
typedef struct {
    int id, options;
    float y;   /* metres, NaN: not known */
    int shown; /* the chevron drawn last: 1 up, -1 down, 0 none */
} Height;

/* Separate kept arrays preserve the existing table layout. Access only under t->lock. */
static int *edge_ids;
static Height *heights;
static Table *t; /* the host's kept memory */

/* the frame's side (the game's main thread): the screen found, what the loader was last told */
static uint64_t found;
static int found_age;
static int height_age; /* frames till the player's height is asked again */

typedef struct {
    ZNShapeMark mark[MARKS_AT_MOST];
    float xy[POINTS_AT_MOST * 2];
    ZNMarkSet set;
} Marks;

static Marks *told;   /* NULL: nothing told yet (since this library came in) */
static int told_none; /* the loader told there are none */

void shapes_init(const ZNHost *h) {
    edge_ids = h->keep(ZN_LIB ".map_icon_edge", SHAPES_MOST * sizeof *edge_ids);
    heights = h->keep(ZN_LIB ".map_icon_height", SHAPES_MOST * sizeof *heights);
    t = h->keep(ZN_LIB ".map_shapes", sizeof *t); /* (its own library's: another built on this file has its own) */
    if (t && t->version != SHAPES_VERSION) {
        memset(t, 0, sizeof *t); /* new, or another build's layout */
        t->version = SHAPES_VERSION;
    }
    free(told);
    told = NULL;
    told_none = 0;
    found = 0;
    found_age = 0;
    height_age = 0;
}

/* ---- the table ---- */
static int place_ok(float x, float z) {
    return fabsf(x) <= WORLD_X && fabsf(z) <= WORLD_Z;
}

static int layer_ok(int layer) {
    return layer >= SDK_MAP_SKY && layer <= SDK_MAP_DEPTHS;
}

/* the slot of an id (under the lock): its place, or -1 */
static int slot_of(int id) {
    const int s = id > 0 ? (id - 1) % SHAPES_MOST : -1;
    return t && s >= 0 && t->shape[s].id == id ? s : -1;
}

/* "x,z x,z ..." as corners (3 to POLY_POINTS, each on the world): how many, or 0 */
static int points_of(const char *text, float pt[POLY_POINTS][2]) {
    int n = 0;
    const char *p = text;
    while (p && *p) {
        char *end = NULL;
        const float x = strtof(p, &end);
        if (end == p || *end != ',' || n == POLY_POINTS) {
            return 0;
        }
        p = end + 1;
        const float z = strtof(p, &end);
        if (end == p || !place_ok(x, z)) {
            return 0;
        }
        pt[n][0] = x;
        pt[n][1] = z;
        n++;
        p = end;
        while (*p == ' ') {
            p++;
        }
    }
    return n >= 3 ? n : 0;
}

static int shape_add(const char *owner, const Shape *like) {
    int id = 0;
    if (!t || !owner || !*owner || strlen(owner) >= OWNER) {
        return 0;
    }
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST && !id; s++) {
            if (!t->shape[s].id) {
                t->generation = (t->generation + 1) % ID_GENERATIONS;
                id = (t->generation * SHAPES_MOST) + s + 1;
                if (edge_ids) {
                    edge_ids[s] = 0;
                }
                t->shape[s] = *like;
                t->shape[s].id = id;
                memcpy(t->shape[s].owner, owner, strlen(owner) + 1);
            }
        }
    }
    return id;
}

int sdk_map_icon_edge(int id, int clamp) {
    if (!t || !edge_ids || (clamp != 0 && clamp != 1)) {
        return 0;
    }
    int ok = 0;
    ZN_LOCKED(&t->lock) {
        const int index = slot_of(id);
        if (index >= 0 && t->shape[index].count == 1) {
            edge_ids[index] = clamp ? id : 0;
            ok = 1;
        }
    }
    return ok;
}

int sdk_map_icon_add(const char *owner, float x, float z, int layer, int rgba) {
    Shape s = {.layer = layer, .count = 1, .fill = rgba ? (uint32_t)rgba : ICON_RGBA, .line = ICON_RING};
    s.pt[0][0] = x;
    s.pt[0][1] = z;
    return place_ok(x, z) && layer_ok(layer) ? shape_add(owner, &s) : 0;
}

static int options_ok(int options) {
    return (options & ~(SDK_ICON_ALTITUDE | SDK_ICON_WORLD)) == 0;
}

/* a height as given: NaN (not known) for one that is no place in the world */
static float height_of(float y) {
    return fabsf(y) <= ZN_HEIGHT_MOST ? y : NAN;
}

/* an icon's options, and its height with set_y (under the lock): 1 when it is an icon */
static int height_set(int id, int options, float y, int set_y) {
    const int s = slot_of(id);
    if (s < 0 || t->shape[s].count != 1 || !heights) {
        return 0;
    }
    if (heights[s].id != id) {
        heights[s] = (Height){.id = id, .y = NAN};
    }
    heights[s].options = options;
    if (set_y) {
        heights[s].y = y;
    }
    return 1;
}

int sdk_map_icon_add3(const char *owner, const float *xyz, int layer, int rgba, int options) {
    const int id = xyz && heights && options_ok(options) ? sdk_map_icon_add(owner, xyz[0], xyz[2], layer, rgba) : 0;
    if (id) {
        ZN_LOCKED(&t->lock) {
            (void)height_set(id, options, height_of(xyz[1]), 1);
        }
    }
    return id;
}

int sdk_map_icon_options(int id, int options) {
    int ok = 0;
    if (t && options_ok(options)) {
        ZN_LOCKED(&t->lock) {
            ok = height_set(id, options, NAN, 0);
        }
    }
    return ok;
}

int sdk_map_poly_add(const char *owner, const char *points, int layer, int fill, int line) {
    Shape s = {.layer = layer, .fill = fill ? (uint32_t)fill : POLY_FILL, .line = line ? (uint32_t)line : POLY_LINE};
    s.count = points_of(points, s.pt);
    return s.count && layer_ok(layer) ? shape_add(owner, &s) : 0;
}

/* a shape changed under the lock by fn (kind: 1 icons, 3 polygons, 0 either): 1 when it was there and fn took it */
static int shape_change(int id, int kind, int (*fn)(Shape *s, const void *arg), const void *arg) {
    int done = 0;
    if (!t) {
        return 0;
    }
    ZN_LOCKED(&t->lock) {
        const int s = slot_of(id);
        if (s >= 0 && (!kind || (kind == 1) == (t->shape[s].count == 1))) {
            done = fn(&t->shape[s], arg);
        }
    }
    return done;
}

typedef struct {
    float pt[POLY_POINTS][2];
    int count, layer;
    uint32_t fill, line;
    float y; /* an icon's height (NaN: not known) */
} Change;

static int set_points(Shape *s, const void *arg) {
    const Change *c = arg;
    memcpy(s->pt, c->pt, sizeof s->pt);
    s->count = c->count;
    s->layer = c->layer;
    if (heights && heights[s - t->shape].id == s->id) {
        heights[s - t->shape].y = c->y;
    }
    return 1;
}

static int set_colours(Shape *s, const void *arg) {
    const Change *c = arg;
    s->fill = c->fill;
    s->line = c->line;
    return 1;
}

static int take_away(Shape *s, const void *arg) {
    (void)arg;
    *s = (Shape){0};
    return 1;
}

int sdk_map_icon_move(int id, float x, float z, int layer) {
    Change c = {.count = 1, .layer = layer, .y = NAN}; /* moved in two dimensions: its old height is no longer known */
    c.pt[0][0] = x;
    c.pt[0][1] = z;
    return place_ok(x, z) && layer_ok(layer) && shape_change(id, 1, set_points, &c);
}

int sdk_map_icon_move3(int id, const float *xyz, int layer) {
    if (!xyz || !heights || !place_ok(xyz[0], xyz[2]) || !layer_ok(layer)) {
        return 0;
    }
    int ok = 0;
    if (t) {
        ZN_LOCKED(&t->lock) {
            const int s = slot_of(id);
            const int options = s >= 0 && heights[s].id == id ? heights[s].options : 0;
            ok = height_set(id, options, height_of(xyz[1]), 1);
            if (ok) {
                t->shape[s].pt[0][0] = xyz[0];
                t->shape[s].pt[0][1] = xyz[2];
                t->shape[s].layer = layer;
            }
        }
    }
    return ok;
}

int sdk_map_poly_set(int id, const char *points, int layer) {
    Change c = {.layer = layer};
    c.count = points_of(points, c.pt);
    return c.count && layer_ok(layer) && shape_change(id, 3, set_points, &c);
}

int sdk_map_shape_color(int id, int fill, int line) {
    const Change c = {.fill = (uint32_t)fill, .line = (uint32_t)line};
    return shape_change(id, 0, set_colours, &c);
}

int sdk_map_shape_remove(int id) {
    return shape_change(id, 0, take_away, NULL);
}

int sdk_map_shape_clear(const char *owner) {
    int n = 0;
    if (!t || !owner) {
        return 0;
    }
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST; s++) {
            if (t->shape[s].id && strcmp(t->shape[s].owner, owner) == 0) {
                t->shape[s] = (Shape){0};
                n++;
            }
        }
    }
    return n;
}

/* ---- the icons that ask for a marker in the world: the surface "map_icons" ---- */
static int world_icons(ZNWorldIcon *out, int most) {
    int n = 0;
    if (!t || !heights || !out) {
        return 0;
    }
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST && n < most; s++) {
            const Shape *p = &t->shape[s];
            const Height *h = &heights[s];
            if (p->id && h->id == p->id && (h->options & SDK_ICON_WORLD) && !isnan(h->y)) {
                out[n++] = (ZNWorldIcon){.id = p->id, .xyz = {p->pt[0][0], h->y, p->pt[0][1]}, .rgba = p->fill};
            }
        }
    }
    return n;
}

int shapes_provide(const ZNHost *h) {
    static const ZNMapIcons ICONS = {world_icons};
    return h->provide("map_icons", MAP_ICONS_VERSION, &ICONS, sizeof ICONS);
}

/* ---- the map's projection: a world place to the game's UI, as the map drawn now places it ---- */
typedef struct {
    int mini;
    float origin[2], k, cos_r, sin_r, scale, centre[2];
    float clip[4]; /* x, y (centre), width, height */
} Xf;

/* the full map, or the minimap (turned by -heading, 0.9 times, about its centre, cut to its square) */
static Xf xf_of(const MapView *v) {
    const int mini = v->view == MAP_VIEW_MINI;
    const float turn = (0.0F - v->heading) / DEGREES;
    return (Xf){
        .mini = mini,
        .origin = {mini ? MINI_X : 0.0F, mini ? MINI_Y : 0.0F},
        .k = mini ? MINI_SCALE : 1.0F,
        .cos_r = cosf(turn),
        .sin_r = sinf(turn),
        .scale = v->scale,
        .centre = {v->centre[0], v->centre[1]},
        .clip = {mini ? MINI_X : 0.0F, mini ? MINI_Y : 0.0F, mini ? MINI_SIZE : UI_W, mini ? MINI_SIZE : UI_H}
    };
}

static void project(const Xf *f, float x, float z, float out[2]) {
    const float m = f->scale * UI_PER_UNIT * f->k;
    const float dx = (x - f->centre[0]) * m;
    const float dy = ((0.0F - z) - f->centre[1]) * m; /* north up: the map's -z */
    out[0] = f->origin[0] + (dx * f->cos_r) - (dy * f->sin_r);
    out[1] = f->origin[1] + (dx * f->sin_r) + (dy * f->cos_r);
}

static int inside(const float clip[4], const float p[2]) {
    return fabsf(p[0] - clip[0]) <= clip[2] / 2 && fabsf(p[1] - clip[1]) <= clip[3] / 2;
}

/* a polygon cut to one side of the clip (edge 0..3: left, right, bottom, top): its corners into out, how many */
static int cut_side(const float (*in)[2], int n, const float clip[4], int edge, float (*out)[2]) {
    const int axis = edge / 2;
    const float bound = clip[axis] + ((edge % 2 ? 0.5F : -0.5F) * clip[2 + axis]);
    int m = 0;
    for (int i = 0; i < n; i++) {
        const float *a = in[i];
        const float *b = in[(i + 1) % n];
        const int a_in = edge % 2 ? a[axis] <= bound : a[axis] >= bound;
        const int b_in = edge % 2 ? b[axis] <= bound : b[axis] >= bound;
        if (a_in && m < CUT_POINTS) {
            memcpy(out[m++], a, sizeof out[0]);
        }
        if (a_in != b_in && m < CUT_POINTS) {
            const float u = (bound - a[axis]) / (b[axis] - a[axis]);
            out[m][axis] = bound;
            out[m][1 - axis] = a[1 - axis] + (u * (b[1 - axis] - a[1 - axis]));
            m++;
        }
    }
    return m;
}

/* a polygon (its UI corners) cut to the clip rectangle, in place: its corners left (0: none on it) */
static int cut_polygon(float (*pt)[2], int n, const float clip[4]) {
    float tmp[CUT_POINTS][2];
    for (int edge = 0; edge < 4 && n >= 3; edge++) {
        n = cut_side((const float (*)[2])pt, n, clip, edge, tmp);
        memcpy(pt, tmp, sizeof tmp[0] * (size_t)n);
    }
    return n >= 3 ? n : 0;
}

/* a shape on the map drawn (under the lock): its corners in the UI into out (cut), how many (0: not on it) */
static int shape_ui(const Shape *s, const Xf *f, int layer, float (*out)[2]) {
    if (!s->id || s->layer != layer) {
        return 0;
    }
    for (int i = 0; i < s->count; i++) {
        project(f, s->pt[i][0], s->pt[i][1], out[i]);
    }
    if (f->mini && s->count == 1) {
        /* The renderer scales both UI axes equally. Reserve the dot radius,
           one unit of outer stroke and one unit of clearance on the circle. */
        const float dx = out[0][0] - f->origin[0];
        const float dy = out[0][1] - f->origin[1];
        const float extent = hypotf(dx, dy);
        if (!edge_ids || edge_ids[s - t->shape] != s->id) {
            return extent <= MINI_SIZE / 2;
        }
        const float limit = MINI_SIZE / 2 - ICON_SIZE / 2 - 2.0F;
        if (extent > limit) {
            const float ratio = limit / extent;
            out[0][0] = f->origin[0] + dx * ratio;
            out[0][1] = f->origin[1] + dy * ratio;
        }
    }
    if (s->count == 1) {
        return inside(f->clip, out[0]);
    }
    if (f->mini) {
        /* Keep any artificial closing segments outside even the outer half
           stroke. Renderer v3 clips the painted result to the true circle. */
        const float span = MINI_SIZE + LINE_SIZE + 4.0F;
        const float guard[4] = {f->origin[0], f->origin[1], span, span};
        return cut_polygon(out, s->count, guard);
    }
    return cut_polygon(out, s->count, f->clip);
}

/* the map drawn now and its projection: 1 when a map is drawn (not the full map under a message dialog) */
static int drawn_now(uint64_t screen, MapView *v, Xf *f) {
    const int shown = map_view(screen, v) && v->alpha > 0.0F && v->state != SDK_MAP_DIALOG;
    *f = xf_of(v);
    return shown;
}

int sdk_map_shape_place(int id, float *xyz) {
    MapView v;
    Xf f;
    const int shown = drawn_now(map_screen_now(), &v, &f);
    float ui[CUT_POINTS][2] = {{NAN, NAN}};
    int on = 0;
    if (t && shown) {
        ZN_LOCKED(&t->lock) {
            const int s = slot_of(id);
            on = s >= 0 && shape_ui(&t->shape[s], &f, v.layer, ui) > 0;
        }
    }
    if (xyz) {
        xyz[0] = on ? ui[0][0] : NAN;
        xyz[1] = on ? ui[0][1] : NAN;
        xyz[2] = on ? (float)v.view : NAN;
    }
    return on;
}

/* ---- an icon's height ---- */
/* an icon's chevron (under the lock) after its dot at xy: its mark into m, its corners into out; how many (0: none).
   player: the player's height, NaN when not known */
static int chevron_now(int s, float player, const float *xy, float (*out)[2], ZNShapeMark *m) {
    if (!heights || heights[s].id != t->shape[s].id || !(t->shape[s].fill & 0xffU)) {
        return 0;
    }
    Height *h = &heights[s];
    h->shown = h->options & SDK_ICON_ALTITUDE ? zn_chevron_of(h->y - player, h->shown) : 0;
    if (!h->shown) {
        return 0;
    }
    for (int i = 0; i < ZN_CHEVRON_POINTS; i++) {
        out[i][0] = xy[0] + ZN_CHEVRON[i][0];
        out[i][1] = xy[1] + ((float)h->shown * ZN_CHEVRON[i][1]);
    }
    *m = (ZNShapeMark){.fill = zn_chevron_colour(t->shape[s].fill), .count = ZN_CHEVRON_POINTS};
    return ZN_CHEVRON_POINTS;
}

/* 1 while an icon asks for its height */
static int any_height(void) {
    int any = 0;
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST && !any && heights; s++) {
            any = t->shape[s].id && heights[s].id == t->shape[s].id && (heights[s].options & SDK_ICON_ALTITUDE);
        }
    }
    return any;
}

/* the player's height, NaN while there is no player: asked of the game every ZN_HEIGHT_AGAIN frames, and only while an
   icon needs it */
static float player_height(void) {
    static float kept = NAN;
    if (!any_height()) {
        height_age = 0;
        return NAN;
    }
    if (height_age-- <= 0) {
        float at[3] = {NAN, NAN, NAN};
        kept = sdk_player_pos(at) ? height_of(at[1]) : NAN;
        height_age = ZN_HEIGHT_AGAIN - 1;
    }
    return kept;
}

/* ---- each frame: the shapes on the map drawn, handed to the loader when they changed ---- */
/* the marks of the map drawn now into m: 1 when a map is drawn and a shape is on it */
static int marks_now(Marks *m) {
    if (++found_age >= SCREEN_AGAIN || !found) {
        found = map_screen_now();
        found_age = 0;
    }
    MapView v;
    Xf f;
    memset(&m->set, 0, sizeof m->set);
    if (!drawn_now(found, &v, &f)) {
        return 0;
    }
    const float player = player_height();
    int points = 0;
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST; s++) {
            const int n = shape_ui(&t->shape[s], &f, v.layer, (float (*)[2]) & m->xy[(size_t)2 * (size_t)points]);
            if (n) {
                const int icon = t->shape[s].count == 1;
                m->mark[m->set.n++] = (ZNShapeMark){
                    .fill = t->shape[s].fill,
                    .line = t->shape[s].line,
                    .size = icon ? ICON_SIZE : LINE_SIZE,
                    .first = (uint16_t)points,
                    .count = (uint16_t)n
                };
                points += n;
                float (*const at)[2] = (float (*)[2]) & m->xy[(size_t)2 * (size_t)points];
                const int more = icon ? chevron_now(s, player, at[-1], at, &m->mark[m->set.n]) : 0;
                if (more) {
                    m->mark[m->set.n++].first = (uint16_t)points;
                    points += more;
                }
            }
        }
    }
    m->set.marks = m->mark;
    m->set.xy = m->xy;
    m->set.points = points;
    memcpy(m->set.clip, f.clip, sizeof f.clip);
    if (v.view == MAP_VIEW_FULL) {
        m->set.clip[2] = 0.0F; /* the whole picture */
    }
    m->set.alpha = v.alpha;
    return m->set.n > 0;
}

static int same_marks(const Marks *a, const Marks *b) {
    const ZNMarkSet *x = &a->set;
    const ZNMarkSet *y = &b->set;
    int same = x->n == y->n && x->points == y->points && x->alpha == y->alpha;
    for (int i = 0; i < 4 && same; i++) {
        same = x->clip[i] == y->clip[i];
    }
    for (int i = 0; i < x->n && same; i++) {
        same = a->mark[i].fill == b->mark[i].fill && a->mark[i].line == b->mark[i].line
            && a->mark[i].first == b->mark[i].first && a->mark[i].count == b->mark[i].count;
    }
    for (int i = 0; i < 2 * x->points && same; i++) {
        same = a->xy[i] == b->xy[i];
    }
    return same;
}

static int any_shape(void) {
    int any = 0;
    ZN_LOCKED(&t->lock) {
        for (int s = 0; s < SHAPES_MOST && !any; s++) {
            any = t->shape[s].id != 0;
        }
    }
    return any;
}

void shapes_frame(void) {
    static Marks now;
    if (!t || !ZN_HAS(zn_host, shape_marks)) {
        return;
    }
    const int some = any_shape() && marks_now(&now); /* (no shapes: the game not read) */
    if (!some) {
        if (!told_none) {
            zn_host->shape_marks(ZN_LIB, NULL);
            told_none = 1;
            free(told);
            told = NULL;
        }
        return;
    }
    if (!told) {
        told = malloc(sizeof *told);
    } else if (same_marks(&now, told)) {
        return;
    }
    zn_host->shape_marks(ZN_LIB, &now.set);
    told_none = 0;
    if (told) {
        memcpy(told, &now, sizeof now);
        told->set.marks = told->mark;
        told->set.xy = told->xy;
    }
}
