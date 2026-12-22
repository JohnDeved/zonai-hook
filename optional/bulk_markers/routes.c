/* The batch's routes: open lines through places in the world, solid or dashed, never filled. For a view they are made
   segments of the picture's size: places closer together than about a pixel are left out, by a measure that is a power
   of two metres, so a route keeps its shape while the map is zoomed and only changes it at a doubling; and segments far
   outside the picture. A dash is so many metres by the same rule: the dashes are fixed to the map as its places are,
   and neither crawl along the line nor grow with the zoom. The GPU places both ends by the view, as the marks. */
#include "bulk.h"

#include <math.h>

#define THIN_UI   1.5F   /* the most two places left on a route are apart for one of them to go: half of it to it */
#define DASH_UI   18.0F  /* a dash and its gap: this to twice this on the screen */
#define MARGIN_UI 240.0F /* outside the picture: a segment there is still made (the map may move on before the next) */

static int kept[BULK_POINTS]; /* the places of one route left for this zoom */

static float power_of_two_over(float metres) {
    return exp2f(ceilf(log2f(metres)));
}

static int thinned(const BulkPoint *p, int n, float least) {
    int k = 0;
    kept[k++] = 0;
    for (int i = 1; i < n; i++) {
        const BulkPoint *last = &p[kept[k - 1]];
        if (hypotf(p[i].x - last->x, p[i].z - last->z) >= least) {
            kept[k++] = i;
        }
    }
    if (kept[k - 1] != n - 1) { /* (a route ends where it ends) */
        kept[k > 1 ? k - 1 : k++] = n - 1;
    }
    return k;
}

/* any of it near the part of the picture drawn on */
static int near_view(const BulkXf *f, const BulkPoint *a, const BulkPoint *b) {
    float p[2];
    float q[2];
    bulk_project(f, a->x, a->z, p);
    bulk_project(f, b->x, b->z, q);
    for (int i = 0; i < 2; i++) {
        const float reach = f->half[i] + MARGIN_UI;
        if (fmaxf(p[i], q[i]) < f->mid[i] - reach || fminf(p[i], q[i]) > f->mid[i] + reach) {
            return 0;
        }
    }
    return 1;
}

int bulk_segments(const BulkSnap *s, const BulkView *v, BulkSegment *out) {
    int n = 0;
    if (!s || v->view == BULK_VIEW_NONE || !(v->scale > 0.0F)) {
        return 0;
    }
    const BulkXf f = bulk_xf(v);
    const float least = power_of_two_over(THIN_UI / f.per_unit) / 2;
    const float dash = power_of_two_over(DASH_UI / f.per_unit);
    for (int r = 0; r < s->routes; r++) {
        const BulkRoute *way = &s->route[r];
        const BulkPoint *p = &s->point[way->first];
        if (way->layer != v->layer) {
            continue;
        }
        const int k = thinned(p, way->count, least);
        for (int i = 0; i + 1 < k; i++) { /* (fewer than the batch's places: BULK_POINTS at most) */
            const BulkPoint *a = &p[kept[i]];
            const BulkPoint *b = &p[kept[i + 1]];
            if (!near_view(&f, a, b)) {
                continue;
            }
            const BulkPoint *before = &p[kept[i ? i - 1 : 0]];
            const BulkPoint *after = &p[kept[i + 2 < k ? i + 2 : i + 1]];
            out[n++] = (BulkSegment){
                .before = {before->x, before->z},
                .a = {a->x, a->z},
                .b = {b->x, b->z},
                .after = {after->x, after->z},
                .from = a->along,
                .to = b->along,
                .rgba = way->rgba,
                .half = way->width / 2,
                .dash = way->dashed ? dash : 0,
                .ends = (i > 0 ? BULK_HAS_BEFORE : 0U) | (i + 2 < k ? BULK_HAS_AFTER : 0U)
            };
        }
    }
    return n;
}
