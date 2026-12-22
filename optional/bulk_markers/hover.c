/* Which mark the full map's cursor is on, for the one tooltip: of the marks drawn now, the nearest to the cursor that
   has a label (or stands for some that do), within its radius and a little more; and where its box goes. One mark
   keeps it while the cursor is hardly nearer to another, or hardly out of reach, so that nothing flickers. Runs over
   the marks of one view (2048 at most), allocates nothing. */
#include "bulk.h"

#include <math.h>
#include <string.h>

#define SWITCH_UI 2.0F  /* another mark takes it once it is this much nearer */
#define GAP_UI    6.0F  /* from the mark to the box */
#define EDGE_UI   10.0F /* from the box to the map's edge */
#define WORLD_X   6000.0F
#define WORLD_Z   5000.0F

static float away(const BulkXf *f, const BulkMark *m, const float at[2], float ui[2]) {
    bulk_project(f, m->x, m->z, ui);
    return hypotf(ui[0] - at[0], ui[1] - at[1]);
}

/* a mark that may have it: a label, its middle in the picture (cut by the picture's edge it says nothing) */
static int speaks(const BulkXf *f, const BulkMark *m, const float ui[2]) {
    return m->label && fabsf(ui[0]) <= f->half[0] && fabsf(ui[1]) <= f->half[1];
}

static int same_mark(const BulkMark *a, const BulkMark *b) {
    return a->place == b->place && (a->count > 1) == (b->count > 1);
}

int bulk_hover(const BulkPick *p, uint32_t serial, const BulkView *v, float reach, float hold, BulkHover *h) {
    const BulkHover was = *h;
    memset(h, 0, sizeof *h);
    if (v->view != BULK_VIEW_FULL || !v->pointing || !p->n) {
        return was.on;
    }
    const BulkXf f = bulk_xf(v);
    float at[2];
    bulk_project(&f, v->cursor[0], 0.0F - v->cursor[1], at);
    const BulkMark *best = NULL;
    const BulkMark *held = NULL;
    float best_away = INFINITY;
    float held_away = INFINITY;
    for (int i = 0; i < p->n; i++) {
        const BulkMark *m = &p->mark[i];
        float ui[2];
        const float d = away(&f, m, at, ui);
        if (d > m->radius + reach + hold || !speaks(&f, m, ui)) {
            continue;
        }
        if (was.on && was.serial == serial && same_mark(m, &was.mark)) {
            held = m;
            held_away = d;
        }
        /* (as near as another: the one earlier in the batch) */
        if (d <= m->radius + reach && (d < best_away || (d == best_away && m->place < best->place))) {
            best = m;
            best_away = d;
        }
    }
    if (held && (!best || held_away <= best_away + SWITCH_UI)) {
        best = held;
    }
    if (best) {
        h->on = 1;
        h->serial = serial;
        h->mark = *best;
        bulk_project(&f, best->x, best->z, h->ui);
    }
    return h->on != was.on || (h->on && (memcmp(&h->mark, &was.mark, sizeof h->mark) != 0 || h->serial != was.serial));
}

static float between(float v, float lo, float hi) {
    return v < lo || hi < lo ? lo : v > hi ? hi : v;
}

/* the box's middle: over the mark, under it where the map has no room, always whole on the part of the map that is in
   the picture */
void bulk_tip_place(const BulkView *v, const BulkHover *h, const float size[2], float mid[2]) {
    const BulkXf f = bulk_xf(v);
    float low[2];
    float high[2];
    bulk_project(&f, 0.0F - WORLD_X, WORLD_Z, low);
    bulk_project(&f, WORLD_X, 0.0F - WORLD_Z, high);
    for (int i = 0; i < 2; i++) { /* the map's part in the picture, less the box and a margin */
        low[i] = fmaxf(low[i], 0.0F - f.half[i]) + EDGE_UI + (size[i] / 2);
        high[i] = fminf(high[i], f.half[i]) - EDGE_UI - (size[i] / 2);
    }
    const float rim = h->mark.count > 1 && h->mark.chevron ? BULK_RIM : 0.0F; /* (a group's chevron stays to be seen) */
    const float off = h->mark.radius + rim + GAP_UI + (size[1] / 2);
    mid[0] = between(h->ui[0], low[0], high[0]);
    mid[1] = between(h->ui[1] + off <= high[1] ? h->ui[1] + off : h->ui[1] - off, low[1], high[1]);
}
