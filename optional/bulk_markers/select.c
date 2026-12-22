/* What a map view shows of the batch, within its budget. While the dots in the view are no more than the budget, each
   is a mark of its own. Above it the view's dots are put in the squares of a grid fixed to the world (so a group stays
   as the map is panned; a square is a power of two metres, GRID_UI to twice that on the screen), and the fullest
   squares become a group each, only as many as must so that all fit: the others keep their dots. Every dot
   in the view is so either drawn or in exactly one group's count. Runs only when the view or the batch changed; one
   pass over the layer's dots or two, nothing allocated. */
#include "bulk.h"

#include <math.h>
#include <string.h>

enum {
    GRID_SIDE = 64, /* squares a side at most: the picture is 48 x 27 of the smallest */
    COARSER_MOST = 32,
};

#define UI_W        1920.0F
#define UI_H        1080.0F
#define UI_PER_UNIT 3.0F   /* UI units a world unit at scale 1 (shapes.c) */
#define MINI_X      765.0F /* the minimap's centre, side and scale in the UI (shapes.c) */
#define MINI_Y      (-360.0F)
#define MINI_SIZE   249.0F
#define MINI_SCALE  0.9F
#define DEGREES     57.2957795F
#define GRID_UI     40.0F /* a square's least side on the screen: two groups in neighbouring ones stay apart */
#define DOT_FULL    6.5F  /* a dot's radius, its ring with it */
#define DOT_MINI    7.5F
#define RING        20.0F /* a ring's, round what is at its place: a colour whose alpha is 0 */
#define MIXED_RGBA  0xf2f2f2ffU /* a group of more than one colour */

typedef struct {
    uint32_t n, rgba, place, label;
    int mixed, group, tall;
    float low, high; /* its dots' heights, while tall: all known */
    float x, z; /* the sum of its dots' places from the grid's corner */
} Square;

typedef struct {
    float side; /* metres */
    int x, z, w, h;
} Grid;

static Square square[GRID_SIDE * GRID_SIDE];
static int holding[BULK_FULL + 2]; /* squares holding so many dots (the last: more than the budget) */

/* ---- the projection (shapes.c's, checked against it in bulk_test.c) ---- */
BulkXf bulk_xf(const BulkView *v) {
    const int mini = v->view == BULK_VIEW_MINI;
    const float turn = (0.0F - v->heading) / DEGREES;
    BulkXf f = {
        .centre = {v->centre[0], v->centre[1]},
        .per_unit = v->scale * UI_PER_UNIT * (mini ? MINI_SCALE : 1.0F),
        .cos_r = cosf(turn),
        .sin_r = sinf(turn),
        .origin = {mini ? MINI_X : 0.0F, mini ? MINI_Y : 0.0F},
        .mid = {mini ? MINI_X : 0.0F, mini ? MINI_Y : 0.0F},
        .half = {(mini ? MINI_SIZE : UI_W) / 2, (mini ? MINI_SIZE : UI_H) / 2},
        .disc = mini ? MINI_SIZE / 2 : 0.0F
    };
    if (v->exact) { /* the game's own: a turn, a scale and a place (view.c checked that it is one) */
        const float *m = v->m;
        const float k = hypotf(m[0], m[3]);
        const double x = (double)v->centre[0] * (double)UI_PER_UNIT;
        const double y = (double)v->centre[1] * (double)UI_PER_UNIT;
        f.per_unit = k * UI_PER_UNIT;
        f.cos_r = m[0] / k;
        f.sin_r = m[3] / k;
        f.origin[0] = (float)(((double)m[0] * x) + ((double)m[1] * y) + (double)m[2]);
        f.origin[1] = (float)(((double)m[3] * x) + ((double)m[4] * y) + (double)m[5]);
    }
    return f;
}

/* from the middle of the part drawn on */
static void place_ui(const BulkXf *f, float x, float z, float ui[2]) {
    const float dx = (x - f->centre[0]) * f->per_unit;
    const float dy = ((0.0F - z) - f->centre[1]) * f->per_unit; /* north up: the map's -z */
    ui[0] = (dx * f->cos_r) - (dy * f->sin_r) + (f->origin[0] - f->mid[0]);
    ui[1] = (dx * f->sin_r) + (dy * f->cos_r) + (f->origin[1] - f->mid[1]);
}

void bulk_project(const BulkXf *f, float x, float z, float ui[2]) {
    place_ui(f, x, z, ui);
    ui[0] += f->mid[0];
    ui[1] += f->mid[1];
}

/* a dot in the view: on the minimap its centre in the circle, on the full map any of it in the picture */
static int in_view(const BulkXf *f, const BulkDot *d) {
    float ui[2];
    place_ui(f, d->x, d->z, ui);
    if (f->disc > 0.0F) {
        return (ui[0] * ui[0]) + (ui[1] * ui[1]) <= f->disc * f->disc;
    }
    return fabsf(ui[0]) <= f->half[0] + DOT_FULL && fabsf(ui[1]) <= f->half[1] + DOT_FULL;
}

int bulk_same_marks(const BulkView *a, const BulkView *b) {
    return a->view == b->view
        && (a->view == BULK_VIEW_NONE
            || (a->layer == b->layer && a->centre[0] == b->centre[0] && a->centre[1] == b->centre[1]
                && a->scale == b->scale && a->heading == b->heading && a->alpha == b->alpha && a->exact == b->exact
                && memcmp(a->m, b->m, sizeof a->m) == 0));
}

int bulk_same_view(const BulkView *a, const BulkView *b) {
    return bulk_same_marks(a, b) && a->player_known == b->player_known && a->player_y == b->player_y && a->pointing == b->pointing && a->cursor[0] == b->cursor[0]
        && a->cursor[1] == b->cursor[1];
}

/* ---- the groups ---- */
/* the squares of side metres over the places lo to hi: 1 when they fit */
static int grid_of(const float lo[2], const float hi[2], float side, Grid *g) {
    g->side = side;
    g->x = (int)floorf(lo[0] / side);
    g->z = (int)floorf(lo[1] / side);
    const float w = floorf(hi[0] / side) - (float)g->x + 1;
    const float h = floorf(hi[1] / side) - (float)g->z + 1;
    const float most = (float)GRID_SIDE;
    g->w = w <= most ? (int)w : 0;
    g->h = h <= most ? (int)h : 0;
    return g->w > 0 && g->h > 0;
}

static Square *square_of(const Grid *g, const BulkDot *d) {
    const int x = (int)floorf(d->x / g->side) - g->x;
    const int z = (int)floorf(d->z / g->side) - g->z;
    return &square[(z * g->w) + x];
}

/* the view's dots into their squares: how many squares hold any */
static int fill(const BulkDot *dot, int n, const BulkXf *f, const Grid *g) {
    int used = 0;
    memset(square, 0, sizeof square[0] * (size_t)g->w * (size_t)g->h);
    for (int i = 0; i < n; i++) {
        if (!in_view(f, &dot[i])) {
            continue;
        }
        Square *q = square_of(g, &dot[i]);
        if (!q->n++) {
            q->rgba = dot[i].rgba;
            q->place = dot[i].place;
            q->tall = 1;
            q->low = q->high = dot[i].y;
            used++;
        }
        q->tall &= dot[i].tall;
        q->low = fminf(q->low, dot[i].y);
        q->high = fmaxf(q->high, dot[i].y);
        q->mixed |= q->rgba != dot[i].rgba;
        q->label |= dot[i].label;
        q->x += dot[i].x - ((float)g->x * g->side);
        q->z += dot[i].z - ((float)g->z * g->side);
    }
    return used;
}

/* which squares become a group (used: how many hold any): the fullest, only as many as bring the marks into the
   budget; of the last size needed the ones to the north-west keep their dots */
static void choose_groups(const Grid *g, int used, int budget) {
    memset(holding, 0, sizeof holding);
    for (int i = 0; i < g->w * g->h; i++) {
        holding[square[i].n <= (uint32_t)budget ? square[i].n : (uint32_t)budget + 1]++;
    }
    int marks = used;
    int least = 2;
    while (least <= budget && marks + ((least - 1) * holding[least]) <= budget) {
        marks += (least - 1) * holding[least];
        least++;
    }
    int spared = least <= budget ? (budget - marks) / (least - 1) : 0;
    for (int i = 0; i < g->w * g->h; i++) {
        const int spare = spared > 0 && square[i].n == (uint32_t)least;
        spared -= spare;
        square[i].group = square[i].n >= (uint32_t)least && !spare;
    }
}

/* room for its count's digits */
static float group_radius(uint32_t n) {
    float r = 11.0F;
    for (uint32_t over = 100; n >= over && r < 24.0F; over *= 10) {
        r += 2.5F;
    }
    return r;
}

static float between(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

/* a square's group: at its dots' middle, held off the square's sides so that two groups' counts can be read */
static BulkMark group_of(const Square *q, const Grid *g, int i) {
    const float keep_off = 0.28F * g->side;
    const float x = (float)(g->x + (i % g->w)) * g->side;
    const float z = (float)(g->z + (i / g->w)) * g->side;
    return (BulkMark){
        .x = between(((float)g->x * g->side) + (q->x / (float)q->n), x + keep_off, x + g->side - keep_off),
        .z = between(((float)g->z * g->side) + (q->z / (float)q->n), z + keep_off, z + g->side - keep_off),
        .radius = group_radius(q->n),
        .rgba = q->mixed ? MIXED_RGBA : q->rgba,
        .count = q->n,
        .place = q->place,
        .label = q->label,
        .low = q->low,
        .high = q->high,
        .tall = q->tall
    };
}

static BulkMark dot_of(const BulkDot *d, const BulkXf *f) {
    return (BulkMark){
        .x = d->x,
        .z = d->z,
        .radius = !(d->rgba & 0xff) ? RING : f->disc > 0.0F ? DOT_MINI : DOT_FULL,
        .rgba = d->rgba,
        .count = 1,
        .place = d->place,
        .label = d->label,
        .low = d->y,
        .high = d->y,
        .tall = d->tall
    };
}

/* a group moved wholly into the view, its count to be read there (its dots are in it; their square need not be) */
static void hold_in(const BulkXf *f, BulkMark *m) {
    float ui[2];
    place_ui(f, m->x, m->z, ui);
    const float room = m->radius + (m->tall ? BULK_RIM : 0.0F);
    const float half[2] = {f->half[0] - room, f->half[1] - room};
    float to[2] = {between(ui[0], 0.0F - half[0], half[0]), between(ui[1], 0.0F - half[1], half[1])};
    const float from_centre = hypotf(ui[0], ui[1]);
    if (f->disc > 0.0F) {
        const float part = from_centre > f->disc - room ? (f->disc - room) / from_centre : 1.0F;
        to[0] = ui[0] * part;
        to[1] = ui[1] * part;
    }
    const float dx = (to[0] - ui[0]) / f->per_unit;
    const float dy = (to[1] - ui[1]) / f->per_unit;
    m->x += (dx * f->cos_r) + (dy * f->sin_r);
    m->z -= (dy * f->cos_r) - (dx * f->sin_r);
}

static void grouped(const BulkDot *dot, int n, const BulkXf *f, const float span[4], int budget, BulkPick *out) {
    Grid g = {0};
    float side = exp2f(ceilf(log2f(GRID_UI / f->per_unit)));
    int used = budget + 1;
    for (int i = 0; i < COARSER_MOST && used > budget; i++, side *= 2) {
        used = grid_of(&span[0], &span[2], side, &g) ? fill(dot, n, f, &g) : budget + 1;
    }
    choose_groups(&g, used, budget);
    for (int i = 0; i < n; i++) {
        if (in_view(f, &dot[i]) && !square_of(&g, &dot[i])->group) {
            out->mark[out->n++] = dot_of(&dot[i], f);
        }
    }
    for (int i = 0; i < g.w * g.h; i++) {
        if (square[i].group) {
            out->mark[out->n] = group_of(&square[i], &g, i);
            hold_in(f, &out->mark[out->n++]);
            out->groups++;
        }
    }
}

void bulk_pick(const BulkSnap *s, const BulkView *v, BulkPick *out) {
    out->n = 0;
    out->groups = 0;
    out->visible = 0;
    out->up = out->down = 0;
    out->segments = 0;
    if (!s || v->view == BULK_VIEW_NONE || v->layer < 0 || v->layer >= BULK_LAYERS || !(v->scale > 0.0F)) {
        return;
    }
    const int budget = v->view == BULK_VIEW_MINI ? BULK_MINI : BULK_FULL;
    const BulkXf f = bulk_xf(v);
    out->dot_radius = f.disc > 0.0F ? DOT_MINI : DOT_FULL;
    out->segments = s->routes ? bulk_segments(s, v, out->segment) : 0;
    const BulkDot *dot = &s->dot[s->first[v->layer]];
    const int n = s->first[v->layer + 1] - s->first[v->layer];
    float span[4] = {INFINITY, INFINITY, -INFINITY, -INFINITY}; /* the view's dots: least x, z, most x, z */
    for (int i = 0; i < n; i++) {
        if (in_view(&f, &dot[i])) {
            if (out->visible++ < budget) {
                out->mark[out->n++] = dot_of(&dot[i], &f);
            }
            span[0] = fminf(span[0], dot[i].x);
            span[1] = fminf(span[1], dot[i].z);
            span[2] = fmaxf(span[2], dot[i].x);
            span[3] = fmaxf(span[3], dot[i].z);
        }
    }
    if (out->visible > budget) {
        out->n = 0;
        grouped(dot, n, &f, span, budget, out);
    }
    if (s->tall) {
        (void)bulk_heights(s, v, out);
    }
}
