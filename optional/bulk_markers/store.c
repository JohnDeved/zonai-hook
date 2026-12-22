/* The batch: read once from a file, off the game's threads, into one block sorted by layer; refused whole with a
   reason when a line is not as it should be (the batch before stays); swapped in one go. */
#include "../../src/sdk/chevron.h"
#include "bulk.h"

#include <errno.h>
#include <math.h>
#include <os/lock.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define FILE_MOST  (256LL << 20) /* bytes */
#define PLACE_MOST 100000.0F     /* a number past it is no place of this world */

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static BulkSnap *now; /* under lock */
static _Atomic uint32_t now_serial, now_family;
static _Atomic int now_labelled, now_tall;
static _Atomic uint32_t serials;

/* ---- a snapshot ---- */
/* the routes copied, places twice running left out, the way to each place summed: 1, or 0 and why */
static int routes_in(BulkSnap *s, const BulkRoute *route, int routes, const BulkPoint *point, char *why, size_t size) {
    int points = 0;
    for (int r = 0; r < routes; r++) {
        points += route[r].count;
    }
    if (routes > BULK_ROUTES || points > BULK_POINTS) {
        snprintf(why, size, "%d routes, %d places: %d and %d at most", routes, points, BULK_ROUTES, BULK_POINTS);
        return 0;
    }
    s->route = calloc((size_t)routes, sizeof *s->route);
    s->point = calloc((size_t)points + 1, sizeof *s->point);
    if (!s->route || !s->point) {
        snprintf(why, size, "no memory for %d routes", routes);
        return 0;
    }
    for (int r = 0; r < routes; r++) {
        BulkRoute *to = &s->route[r];
        BulkPoint *p = &s->point[s->points];
        *to = route[r];
        to->rgba |= 0xffU;
        to->first = s->points;
        to->count = 0;
        for (int i = 0; i < route[r].count; i++) {
            const BulkPoint *q = &point[route[r].first + i];
            if (!(fabsf(q->x) <= PLACE_MOST) || !(fabsf(q->z) <= PLACE_MOST)) {
                snprintf(why, size, "route %d: place %d is none", r + 1, i + 1);
                return 0;
            }
            const BulkPoint *last = to->count ? &p[to->count - 1] : NULL;
            const float step = last ? hypotf(q->x - last->x, q->z - last->z) : 0;
            if (!last || step > 0) {
                p[to->count++] = (BulkPoint){q->x, q->z, last ? last->along + step : 0};
            }
        }
        if (to->count < 2 || to->layer < 0 || to->layer >= BULK_LAYERS || !(to->width >= 1 && to->width <= 24)) {
            snprintf(why, size, "route %d: two places or more on a layer, 1 to 24 wide", r + 1);
            return 0;
        }
        s->points += to->count;
        s->routes++;
    }
    return 1;
}

BulkSnap *snap_make_any(
    const BulkDot *dots,
    const uint8_t *layer,
    int n,
    const char *text,
    uint32_t bytes,
    const BulkRoute *route,
    int routes,
    const BulkPoint *point,
    char *why,
    size_t size
) {
    if (n < 0 || n > BULK_DOTS_MOST) {
        snprintf(why, size, "%d markers: %d at most", n, BULK_DOTS_MOST);
        return NULL;
    }
    const size_t most = text ? bytes : 1;
    BulkSnap *s = calloc(1, sizeof *s + (sizeof s->dot[0] * (size_t)n) + most);
    if (!s) {
        snprintf(why, size, "no memory for %d markers", n);
        return NULL;
    }
    atomic_store(&s->refs, 1);
    int next[BULK_LAYERS] = {0};
    for (int i = 0; i < n; i++) {
        if (layer[i] >= BULK_LAYERS || !(fabsf(dots[i].x) <= PLACE_MOST) || !(fabsf(dots[i].z) <= PLACE_MOST)) {
            snprintf(why, size, "marker %d: no place on a map layer", i + 1);
            snap_release(s);
            return NULL;
        }
        s->first[layer[i] + 1]++;
    }
    for (int l = 0; l < BULK_LAYERS; l++) {
        s->first[l + 1] += s->first[l];
        next[l] = s->first[l];
    }
    for (int i = 0; i < n; i++) { /* (a layer's stay in the batch's order) */
        BulkDot *d = &s->dot[next[layer[i]]++];
        *d = dots[i];
        d->place = (uint32_t)i;
        d->label = d->label < most ? d->label : 0;
        d->tall = d->tall && fabsf(d->y) <= ZN_HEIGHT_MOST; /* (a NaN is not) */
        d->y = d->tall ? d->y : 0;
        s->tall += d->tall;
    }
    s->n = n;
    s->text = (uint32_t)most;
    if (text) {
        memcpy(&s->dot[n], text, most);
    }
    s->shown = s->tall ? calloc((size_t)n, 1) : NULL;
    if ((s->tall && !s->shown) || (routes > 0 && !routes_in(s, route, routes, point, why, size))) {
        if (s->tall && !s->shown) {
            snprintf(why, size, "no memory for %d heights", n);
        }
        snap_release(s);
        return NULL;
    }
    uint32_t serial = atomic_fetch_add(&serials, 1) + 1;
    s->serial = serial ? serial : atomic_fetch_add(&serials, 1) + 1;
    s->family = s->serial;
    return s;
}

BulkSnap *
snap_make(const BulkDot *dots, const uint8_t *layer, int n, const char *text, uint32_t bytes, char *why, size_t size) {
    if (n < 1) {
        snprintf(why, size, "no markers");
        return NULL;
    }
    return snap_make_any(dots, layer, n, text, bytes, NULL, 0, NULL, why, size);
}

const char *snap_label(const BulkSnap *s, uint32_t label) {
    return (const char *)&s->dot[s->n] + (label < s->text ? label : 0);
}

void snap_release(BulkSnap *s) {
    if (s && atomic_fetch_sub(&s->refs, 1) == 1) {
        free(s->shown);
        free(s->route);
        free(s->point);
        free(s->item);
        free(s->id);
        free(s->want);
        free(s);
    }
}

void snap_publish(BulkSnap *s) {
    BulkSnap *was = NULL;
    ZN_LOCKED(&lock) {
        was = now;
        now = s;
        atomic_store(&now_serial, s ? s->serial : 0);
        atomic_store(&now_family, s ? s->family : 0);
        atomic_store(&now_labelled, s && s->text > 1);
        atomic_store(&now_tall, s && s->tall > 0);
    }
    snap_release(was);
}

BulkSnap *snap_take(void) {
    BulkSnap *s = NULL;
    ZN_LOCKED(&lock) {
        s = now;
        if (s) {
            atomic_fetch_add(&s->refs, 1);
        }
    }
    return s;
}

uint32_t snap_serial(void) {
    return atomic_load(&now_serial);
}

uint32_t snap_family(void) {
    return atomic_load(&now_family);
}

static void *copied(const void *from, size_t bytes) {
    void *to = malloc(bytes);
    if (to) {
        memcpy(to, from, bytes);
    }
    return to;
}

int snap_wants(
    BulkSnap *s,
    const BulkItem *item,
    int items,
    const uint32_t *id,
    int ids,
    const BulkWant *want,
    int wants
) {
    s->item = copied(item, sizeof *item * (size_t)items);
    s->id = copied(id, sizeof *id * (size_t)ids);
    s->want = copied(want, sizeof *want * (size_t)wants);
    const int ok = s->item && s->id && s->want;
    s->items = ok ? items : 0;
    s->ids = ok ? ids : 0;
    s->wants = ok ? wants : 0;
    return ok;
}

int snap_labelled(void) {
    return atomic_load(&now_labelled);
}

int snap_tall(void) {
    return atomic_load(&now_tall);
}

/* ---- a batch file ---- */
typedef struct {
    const char *at, *end; /* what is left of the text */
    int line;
    int form; /* 1: markers x, z; 2: x, y, z, and routes */
    uint32_t rgba[BULK_CATEGORIES];
    int categories;
    BulkDot *dot;
    uint8_t *layer;
    int n, room;
    BulkLabels labels;
    BulkRoute route[BULK_ROUTES];
    BulkPoint point[BULK_POINTS];
    int routes, points;
    BulkItem item[BULK_ITEMS];
    uint32_t id[BULK_IDS];
    BulkWant want[BULK_ITEMS];
    int items, ids, wants;
    char *why;
    size_t why_n;
} Reader;

/* the next tab-separated field of the line [*p, end), without its tab: its length, -1 for none */
static long field(const char **p, const char *end, const char **out) {
    if (!*p) {
        return -1;
    }
    *out = *p;
    const char *tab = memchr(*p, '\t', (size_t)(end - *p));
    *p = tab ? tab + 1 : NULL;
    return (tab ? tab : end) - *out;
}

/* a field that is one number and nothing else */
static int number(const char **p, const char *end, double *v) {
    const char *f = NULL;
    char text[40];
    char *stop = NULL;
    const long n = field(p, end, &f);
    if (n < 1 || n >= (long)sizeof text) {
        return 0;
    }
    memcpy(text, f, (size_t)n);
    text[n] = 0;
    *v = strtod(text, &stop);
    return stop == text + n && isfinite(*v);
}

static int whole(const char **p, const char *end, int most, int *v) {
    double d = 0;
    if (!number(p, end, &d) || d < 0 || d > (double)most || d != floor(d)) {
        return 0;
    }
    *v = (int)d;
    return 1;
}

static int bad(const Reader *r, const char *what) {
    snprintf(r->why, r->why_n, "line %d: %s", r->line, what);
    return 0;
}

/* "category<TAB>rrggbbaa<TAB>name": the next number of the markers' category */
static int category_line(Reader *r, const char *p, const char *end) {
    const char *f = NULL;
    char hex[9] = "";
    char *stop = NULL;
    if (field(&p, end, &f) != 8) {
        return bad(r, "a category's colour is rrggbbaa");
    }
    memcpy(hex, f, 8);
    const uint32_t rgba = (uint32_t)strtoul(hex, &stop, 16);
    if (stop != hex + 8 || hex[0] == '-' || hex[0] == '+' || hex[0] == ' ' || !(rgba & 0xff)) {
        return bad(r, "a category's colour is rrggbbaa, not see-through");
    }
    const int begun = r->n || r->routes;
    if (r->categories == BULK_CATEGORIES || begun) {
        return bad(r, begun ? "a category after the markers" : "too many categories");
    }
    r->rgba[r->categories++] = rgba;
    return 1;
}

static int more_room(Reader *r) {
    const int room = r->room ? r->room * 2 : 4096;
    BulkDot *dot = realloc(r->dot, sizeof *dot * (size_t)room);
    r->dot = dot ? dot : r->dot;
    uint8_t *layer = realloc(r->layer, (size_t)room);
    r->layer = layer ? layer : r->layer;
    r->room = dot && layer ? room : r->room;
    return dot && layer;
}

/* a height, or "-" for one that is not known: 1 when it is either */
static int height(const char **p, const char *end, double *y, int *tall) {
    const char *f = NULL;
    const char *q = *p;
    if (field(&q, end, &f) == 1 && *f == '-') {
        *p = q;
        *tall = 0;
        *y = 0;
        return 1;
    }
    *tall = 1;
    return number(p, end, y) && fabs(*y) <= (double)ZN_HEIGHT_MOST;
}

/* "x<TAB>z<TAB>layer<TAB>category", and "<TAB>label" for one that has any; form 2: "x<TAB>y<TAB>z", then the same */
static int marker_line(Reader *r, const char *p, const char *end) {
    double x = 0;
    double y = 0;
    double z = 0;
    int tall = 0;
    int layer = 0;
    int category = 0;
    const int first = number(&p, end, &x);
    if (first && r->form == 2 && !height(&p, end, &y, &tall)) {
        return bad(r, "a height is metres, or - for one not known");
    }
    if (!first || !number(&p, end, &z) || fabs(x) > (double)PLACE_MOST || fabs(z) > (double)PLACE_MOST) {
        return bad(r, r->form == 2 ? "a marker is x, y, z, layer, category" : "a marker is x, z, layer, category");
    }
    if (!whole(&p, end, BULK_LAYERS - 1, &layer)) {
        return bad(r, "a layer is 0 sky, 1 surface or 2 depths");
    }
    if (!whole(&p, end, r->categories - 1, &category)) {
        return bad(r, "no such category");
    }
    const char *text = NULL;
    const long bytes = field(&p, end, &text);
    const uint32_t label = bytes > 0 ? labels_add(&r->labels, text, (size_t)bytes) : 0;
    if (bytes > 0 && !label) {
        return bad(r, "a label is UTF-8, 255 bytes at most, without control characters");
    }
    if (p) {
        return bad(r, "more fields than a marker has");
    }
    if (r->n == BULK_DOTS_MOST) {
        return bad(r, "too many markers");
    }
    if (r->n == r->room && !more_room(r)) {
        return bad(r, "no memory");
    }
    r->dot[r->n] = (BulkDot){.x = (float)x, .z = (float)z, .rgba = r->rgba[category], .label = label, .y = (float)y, .tall = tall};
    r->layer[r->n++] = (uint8_t)layer;
    return 1;
}

static int is(const char *f, long n, const char *word);

/* "route<TAB>layer<TAB>category<TAB>width<TAB>solid|dashed", then "<TAB>x<TAB>z" for each of its places */
static int route_line(Reader *r, const char *p, const char *end) {
    BulkRoute way = {.first = r->points};
    int category = 0;
    double width = 0;
    const char *f = NULL;
    if (r->routes == BULK_ROUTES) {
        return bad(r, "too many routes");
    }
    if (!whole(&p, end, BULK_LAYERS - 1, &way.layer) || !whole(&p, end, r->categories - 1, &category)
        || !number(&p, end, &width) || width < 1 || width > 24) {
        return bad(r, "a route is layer, category, width (1 to 24), solid or dashed, then x, z of each place");
    }
    const long n = field(&p, end, &f);
    way.dashed = is(f, n, "dashed");
    if (n < 0 || (!way.dashed && !is(f, n, "solid"))) {
        return bad(r, "a route is solid or dashed");
    }
    way.rgba = r->rgba[category];
    way.width = (float)width;
    while (p) {
        double x = 0;
        double z = 0;
        if (!number(&p, end, &x) || !number(&p, end, &z) || fabs(x) > (double)PLACE_MOST
            || fabs(z) > (double)PLACE_MOST) {
            return bad(r, "a route's place is x, z");
        }
        if (r->points == BULK_POINTS) {
            return bad(r, "too many places in the routes");
        }
        r->point[r->points++] = (BulkPoint){.x = (float)x, .z = (float)z};
        way.count++;
    }
    if (way.count < 2) {
        return bad(r, "a route has two places or more");
    }
    r->route[r->routes++] = way;
    return 1;
}

static int is(const char *f, long n, const char *word) {
    return n == (long)strlen(word) && memcmp(f, word, (size_t)n) == 0;
}

/* "item<TAB>label<TAB>id<TAB>id...", after its marker: what is to be had there. Several: a line each */
static int item_line(Reader *r, const char *p, const char *end) {
    const char *f = NULL;
    BulkItem it = {.first = r->ids};
    if (!r->n || r->items == BULK_ITEMS) {
        return bad(r, r->n ? "too many items" : "an item before any marker");
    }
    const long label = field(&p, end, &f);
    if (label < 0 || (label > 0 && !(it.label = labels_add(&r->labels, f, (size_t)label)))) {
        return bad(r, "an item is a label, then its IDs");
    }
    while (p) {
        const long n = field(&p, end, &f);
        int ok = n > 6 && n < BULK_ID && memcmp(f, "Armor_", 6) == 0;
        for (long i = 0; ok && i < n; i++) {
            ok = (f[i] >= '0' && f[i] <= '9') || (f[i] >= 'A' && f[i] <= 'Z') || (f[i] >= 'a' && f[i] <= 'z')
              || f[i] == '_';
        }
        if (!ok) {
            return bad(r, "an item's ID is an armor's (Armor_...)");
        }
        if (r->ids == BULK_IDS || !(r->id[r->ids] = labels_add(&r->labels, f, (size_t)n))) {
            return bad(r, "too many IDs");
        }
        r->ids++;
        it.count++;
    }
    if (!it.count) {
        return bad(r, "an item without an ID");
    }
    const uint32_t place = (uint32_t)r->n - 1;
    if (!r->wants || r->want[r->wants - 1].place != place) {
        r->want[r->wants++] = (BulkWant){.place = place, .first = r->items};
    }
    r->want[r->wants - 1].count++;
    r->item[r->items++] = it;
    return 1;
}

/* the file's lines till "end<TAB>count": 1 when that count is there and right, nothing after it */
static int lines(Reader *r) {
    while (r->at < r->end) {
        const char *nl = memchr(r->at, '\n', (size_t)(r->end - r->at));
        const char *end = nl ? nl : r->end;
        const char *p = r->at;
        const char *f = NULL;
        r->at = nl ? nl + 1 : r->end;
        r->line++;
        const long n = field(&p, end, &f);
        if (r->line == 1) {
            const char *form = NULL;
            const long digits = is(f, n, "zonai-markers") ? field(&p, end, &form) : -1;
            r->form = digits == 1 && !p && (*form == '1' || *form == '2') ? *form - '0' : 0;
            if (!r->form) {
                return bad(r, "not a batch of markers (zonai-markers 1 or 2)");
            }
        } else if (is(f, n, "category")) {
            if (!category_line(r, p, end)) {
                return 0;
            }
        } else if (r->form == 2 && is(f, n, "item")) {
            if (!item_line(r, p, end)) {
                return 0;
            }
        } else if (r->form == 2 && is(f, n, "route")) {
            if (!route_line(r, p, end)) {
                return 0;
            }
        } else if (is(f, n, "end")) { /* (form 2 counts its routes too, when it has any) */
            int count = 0;
            int routes = 0;
            const int right = r->n + r->routes > 0 && whole(&p, end, BULK_DOTS_MOST, &count)
                           && (!p || (r->form == 2 && whole(&p, end, BULK_ROUTES, &routes))) && !p && count == r->n
                           && routes == r->routes && r->at == r->end;
            return right || bad(r, "the end does not count the markers before it, or is not the end");
        } else if (!marker_line(r, f, end)) {
            return 0;
        }
    }
    return bad(r, "no end line: the file is not whole");
}

BulkSnap *snap_parse(const char *text, size_t size, char *why, size_t n) {
    Reader *r = calloc(1, sizeof *r); /* (its routes and items: 400 KB) */
    BulkSnap *s = NULL;
    if (!r) {
        snprintf(why, n, "no memory to read a batch");
        return NULL;
    }
    r->at = text;
    r->end = text + size;
    r->why = why;
    r->why_n = n;
    if (lines(r)) {
        s = snap_make_any(
            r->dot,
            r->layer,
            r->n,
            r->labels.text,
            r->labels.bytes,
            r->route,
            r->routes,
            r->point,
            why,
            n
        );
        if (s && r->wants && !snap_wants(s, r->item, r->items, r->id, r->ids, r->want, r->wants)) {
            snprintf(why, n, "no memory for %d items", r->items);
            snap_release(s);
            s = NULL;
        }
    }
    labels_free(&r->labels);
    free(r->dot);
    free(r->layer);
    free(r);
    return s;
}

BulkSnap *snap_load(const char *path, char *why, size_t n) {
    struct stat st;
    BulkSnap *s = NULL;
    FILE *f = fopen(path, "rb");
    if (!f || fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > FILE_MOST) {
        snprintf(why, n, "no file of markers at %s", path);
    } else {
        char *text = malloc((size_t)st.st_size + 1);
        const size_t got = text ? fread(text, 1, (size_t)st.st_size, f) : 0;
        if (text && got == (size_t)st.st_size) {
            s = snap_parse(text, got, why, n);
        } else {
            snprintf(why, n, "%s could not be read", path);
        }
        free(text);
    }
    if (f) {
        (void)fclose(f);
    }
    return s;
}
