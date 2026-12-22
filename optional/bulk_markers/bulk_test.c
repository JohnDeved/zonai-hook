/* store.c and select.c, linked as they are, under the address and undefined-behaviour sanitizers: batch files taken
   whole or refused with a reason, the snapshot's order, swaps while others draw (bulk_race: the thread sanitizer);
   and what a view shows: the projection the SDK's own (shapes.c, its source included), every dot in the view (counted
   another way) drawn or in one group's count, never more marks than the budget, no group while the dots fit, the
   map's edges on every layer, the minimap's circle at every heading.
     bulk_test [batch file ...]: the same checks on real batches */
#include "../../src/sdk/map.c"    /* NOLINT(bugprone-suspicious-include): shapes.c's */
#include "../../src/sdk/shapes.c" /* NOLINT(bugprone-suspicious-include): its static projection */
#include "bulk.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

const ZNHost *zn_host;
static int failures, checks;

int sdk_gd_get_bool(const char *path, int *value) {
    (void)path;
    *value = 0;
    return 0;
}

int sdk_player_pos(float *xyz) {
    (void)xyz;
    return 0;
}

static void check(const char *what, int ok) {
    checks++;
    if (!ok && failures++ < 20) {
        printf("FAIL %s\n", what);
    }
}

static uint32_t seed = 7;

static float random_in(float lo, float hi) {
    seed = (seed * 1664525U) + 1013904223U;
    return lo + ((hi - lo) * (float)(seed >> 8) / 16777215.0F);
}

/* ---- batch files ---- */
static BulkSnap *parse(const char *text, char *why, size_t n) {
    return snap_parse(text, strlen(text), why, n);
}

#define HEAD "zonai-markers\t1\ncategory\tff8800ff\tErz\ncategory\t00ff00ff\tPilz\n"

/* labels: one text for many markers, as given; what is none refused with its line */
static void labels(void) {
    char why[200] = "";
    BulkSnap *s = parse(
        HEAD
        "1\t2\t1\t0\tKochtopf\n1\t2\t1\t0\n1\t2\t1\t0\t\n1\t2\t1\t0\tHeißer Pilz 🍄\n1\t2\t1\t0\tKochtopf\nend\t5\n",
        why,
        sizeof why
    );
    check("labels, some without", s && s->n == 5);
    if (s) {
        check(
            "the text as given",
            strcmp(snap_label(s, s->dot[0].label), "Kochtopf") == 0
                && strcmp(snap_label(s, s->dot[3].label), "Heißer Pilz 🍄") == 0
        );
        check("none: none", !s->dot[1].label && !s->dot[2].label && !*snap_label(s, 0));
        check("one text kept once", s->dot[0].label == s->dot[4].label && s->dot[0].label != s->dot[3].label);
    }
    snap_release(s);
    static const char *const BAD[] = {
        "\xff",
        "\xc0\xaf",
        "\xed\xa0\x80",
        "a\x01",
        "a\x7f",
        "\xc2\x85",
        "\xe2\x82",
        "a\tb",
        "\xf4\x90\x80\x80",
        "\x80"
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        char text[200];
        snprintf(text, sizeof text, HEAD "1\t2\t1\t0\t%s\nend\t1\n", BAD[i]);
        why[0] = 0;
        s = parse(text, why, sizeof why);
        check("not UTF-8, or a control character: refused, its line said", !s && strstr(why, "line 4"));
        snap_release(s);
    }
    BulkLabels l = {0};
    char text[300];
    memset(text, 'x', sizeof text);
    check("255 bytes: a label; 256: none", labels_add(&l, text, 255) && !labels_add(&l, text, 256));
    uint32_t at[5000];
    for (int round = 0; round < 2; round++) {
        int same = 1;
        for (int i = 0; i < 5000; i++) {
            snprintf(text, sizeof text, "Pilz %d", i);
            const uint32_t a = labels_add(&l, text, strlen(text));
            same &= a && (!round || a == at[i]) && strcmp(l.text + a, text) == 0;
            at[i] = a;
        }
        check("5000 labels: each once", same);
    }
    labels_free(&l);
}

#define TALL "zonai-markers\t2\ncategory\tff8800ff\tore\ncategory\t00ff00ff\tpot\n"

static void files(void) {
    char why[200] = "";
    BulkSnap *s = parse(HEAD "10\t-20.5\t2\t0\n1\t2\t0\t1\n3\t4\t2\t1\n5\t6\t1\t0\nend\t4\n", why, sizeof why);
    check("a batch of four", s && s->n == 4);
    if (s) {
        check(
            "sorted by layer, each layer in the batch's order",
            s->first[0] == 0 && s->first[1] == 1 && s->first[2] == 2 && s->first[3] == 4 && s->dot[0].place == 1
                && s->dot[1].place == 3 && s->dot[2].place == 0 && s->dot[3].place == 2
        );
        check(
            "its place and its category's colour",
            s->dot[2].x == 10 && s->dot[2].z == -20.5F && s->dot[2].rgba == 0xff8800ffU && s->dot[0].rgba == 0x00ff00ffU
        );
    }
    check("form 1: no height known", s && !s->tall && !s->dot[0].tall && !s->shown && !s->routes);
    snap_release(s);
    s = parse(
        TALL "10\t-3.5\t20\t1\t0\tTruhe\n1\t-\t2\t0\t1\n1\t0\t2\t1\t1\n"
             "route\t1\t1\t4\tdashed\t0\t0\t30\t40\t30\t40\t30\t140\nroute\t2\t0\t24\tsolid\t1\t1\t2\t2\nend\t3\t2\n",
        why,
        sizeof why
    );
    check("form 2: heights, routes", s && s->n == 3 && s->tall == 2 && s->routes == 2 && s->points == 5);
    if (s) {
        check("a height not known", s->dot[0].place == 1 && !s->dot[0].tall);
        check("one below the sea, its place and label", s->dot[1].tall && s->dot[1].y == -3.5F && s->dot[1].z == 20);
        check("a label as before", strcmp(snap_label(s, s->dot[1].label), "Truhe") == 0);
        check("a height of 0 is known", s->dot[2].tall && s->dot[2].y == 0);
        const BulkRoute *way = s->route;
        check("a dashed route", way->layer == 1 && way->dashed && way->width == 4 && way->rgba == 0x00ff00ffU);
        check("the place given twice once, the way summed", way->count == 3 && s->point[2].along == 150);
        check("the other solid", !way[1].dashed && way[1].first == 3 && way[1].count == 2);
    }
    snap_release(s);
    s = parse(TALL "route\t1\t0\t4\tsolid\t1\t2\t3\t4\nend\t0\t1\n", why, sizeof why);
    check("a route alone", s && s->n == 0 && s->routes == 1);
    snap_release(s);
    s = parse(TALL "1\t2\t3\t1\t0\nend\t1\n", why, sizeof why);
    check("no routes: they need not be counted", s && s->n == 1 && s->tall == 1);
    snap_release(s);
    static const char *const BAD[] = {
        "",
        "zonai-markers\t3\nend\t0\n",
        "zonai-markers\t2\nend\t0\t0\n",
        "zonai-markers\t2\t\nend\t0\t0\n",
        TALL "1\t2\t3\t1\t0\nroute\t1\t0\t4\tsolid\t1\t2\t3\t4\nend\t1\n", /* a route not counted */
        TALL "1\t2\t3\t1\t0\nend\t1\t\n",
        HEAD "1\t2\t1\t0\nend\t1\t0\n",        /* form 1 has none to count */
        TALL "1\t\t3\t1\t0\nend\t1\t0\n",       /* a height left empty */
        TALL "1\tnan\t3\t1\t0\nend\t1\t0\n",
        TALL "1\t10001\t3\t1\t0\nend\t1\t0\n",
        TALL "1\t--\t3\t1\t0\nend\t1\t0\n",
        TALL "1\t3\t1\t0\nend\t1\t0\n",          /* form 1's marker */
        TALL "route\t1\t0\t4\tsolid\t1\t2\nend\t0\t1\n",             /* one place */
        TALL "route\t1\t0\t4\tsolid\t1\t2\t3\nend\t0\t1\n",         /* half a place */
        TALL "route\t1\t0\t4\tsolid\t1\t2\t1\t2\nend\t0\t1\n",      /* one place twice */
        TALL "route\t1\t0\t4\tdotted\t1\t2\t3\t4\nend\t0\t1\n",
        TALL "route\t1\t0\t0.5\tsolid\t1\t2\t3\t4\nend\t0\t1\n",
        TALL "route\t3\t0\t4\tsolid\t1\t2\t3\t4\nend\t0\t1\n",
        TALL "route\t1\t2\t4\tsolid\t1\t2\t3\t4\nend\t0\t1\n",
        TALL "route\t1\t0\t4\tsolid\t1\t2\t3\t4\nend\t0\t2\n",
        TALL "route\t1\t0\t4\tsolid\t1\t2\t3\t4\ncategory\t00ff00ff\tx\nend\t0\t1\n",
        HEAD "route\t1\t0\t4\tsolid\t1\t2\t3\t4\nend\t0\n",           /* form 1 has none */
        "zonai-markers\t1",
        HEAD "end\t0\n",
        HEAD "1\t2\t1\t0\n",                     /* no end: a file half written */
        HEAD "1\t2\t1\t0\nend\t2\n",             /* one lost */
        HEAD "1\t2\t1\t0\nend\t1\n1\t2\t1\t0\n", /* more after the end */
        HEAD "1\t2\t3\t0\nend\t1\n",             /* no such layer */
        HEAD "1\t2\t1\t2\nend\t1\n",             /* no such category */
        HEAD "1\t2\t1\nend\t1\n",
        HEAD "1\t2\t1\t0\t9\t9\nend\t1\n",
        HEAD "nan\t2\t1\t0\nend\t1\n",
        HEAD "1e9\t2\t1\t0\nend\t1\n",
        HEAD "1 \t2\t1\t0\nend\t1\n",
        HEAD "1\t2\t1.5\t0\nend\t1\n",
        HEAD "1\t2\t1\t0\ncategory\t00ff00ff\tx\nend\t1\n",
        "zonai-markers\t1\ncategory\tff88\tx\n1\t2\t1\t0\nend\t1\n",
        "zonai-markers\t1\ncategory\tff880000\tx\n1\t2\t1\t0\nend\t1\n",
        "zonai-markers\t1\n1\t2\t1\t0\nend\t1\n",
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        why[0] = 0;
        s = parse(BAD[i], why, sizeof why);
        check("refused whole, with a reason", !s && why[0]);
        if (s) {
            printf("  taken: %zu\n", i);
        }
        snap_release(s);
    }
    labels();
    check("no such file: a reason", !snap_load("/nowhere/at/all", why, sizeof why) && strstr(why, "/nowhere"));
}

/* ---- a view, checked another way ---- */
static BulkView view_of(int view, int layer, float x, float z, float scale, float heading) {
    return (
        BulkView
    ){.view = view, .layer = layer, .centre = {x, 0 - z}, .scale = scale, .heading = heading, .alpha = 1};
}

static Xf sdk_xf(const BulkView *v) {
    const MapView m =
        {.view = v->view, .centre = {v->centre[0], v->centre[1]}, .scale = v->scale, .heading = v->heading};
    return xf_of(&m);
}

/* the dot's place by the SDK's projection, and whether the view shows it */
static int sdk_shows(const BulkView *v, const BulkDot *d, float ui[2], float slack) {
    const Xf f = sdk_xf(v);
    project(&f, d->x, d->z, ui);
    if (v->view == BULK_VIEW_MINI) {
        return hypotf(ui[0] - MINI_X, ui[1] - MINI_Y) <= (MINI_SIZE / 2) + slack;
    }
    return fabsf(ui[0]) <= (UI_W / 2) + 6.5F + slack && fabsf(ui[1]) <= (UI_H / 2) + 6.5F + slack;
}

static BulkPick p;

/* every rule on one view; the marks drawn */
static int look(const BulkSnap *s, const BulkView *v) {
    const int budget = v->view == BULK_VIEW_MINI ? BULK_MINI : BULK_FULL;
    int least = 0;
    int most = 0;
    for (int i = s->first[v->layer]; i < s->first[v->layer + 1]; i++) {
        float ui[2];
        least += sdk_shows(v, &s->dot[i], ui, -0.02F);
        most += sdk_shows(v, &s->dot[i], ui, 0.02F);
    }
    bulk_pick(s, v, &p);
    long sum = 0;
    int groups = 0;
    const BulkXf f = bulk_xf(v);
    for (int i = 0; i < p.n; i++) {
        const BulkMark *m = &p.mark[i];
        sum += m->count;
        groups += m->count > 1;
        check("the dots first, then the groups", (i >= p.n - p.groups) == (m->count > 1));
        const BulkDot d = {.x = m->x, .z = m->z};
        float ui[2];
        float mine[2];
        const int in = sdk_shows(v, &d, ui, 0.05F);
        bulk_project(&f, m->x, m->z, mine);
        check(
            "a mark in the view, where the SDK's shapes put that place",
            in && hypotf(ui[0] - mine[0], ui[1] - mine[1]) < 0.05F
        );
    }
    check("never more marks than the budget", p.n <= budget);
    check("every dot in the view, counted the SDK's way", p.visible >= least && p.visible <= most);
    check("each drawn, or in one group's count", sum == p.visible);
    check("no group while the dots fit", (p.visible <= budget) == (groups == 0) && groups == p.groups);
    return p.n;
}

static BulkSnap *scatter(int n, float x, float z) {
    char why[200];
    BulkDot *d = calloc((size_t)n, sizeof *d);
    uint8_t *layer = calloc((size_t)n, 1);
    for (int i = 0; i < n; i++) {
        /* half of them in heaps, as ore and mushrooms lie */
        const float hx = i % 2 ? random_in(-x, x) : 0.7F * x * sinf((float)(i % 37));
        const float hz = i % 2 ? random_in(-z, z) : 0.7F * z * cosf((float)(i % 41));
        d[i] = (BulkDot){
            .x = hx + random_in(-60, 60),
            .z = hz + random_in(-60, 60),
            .rgba = i % 3 ? 0xff0000ffU : 0x00ff00ffU
        };
        layer[i] = 1;
    }
    BulkSnap *s = snap_make(d, layer, n, NULL, 0, why, sizeof why);
    free(d);
    free(layer);
    return s;
}

static void looks(const BulkSnap *s) {
    static const float SCALES[] = {0.045F, 0.06F, 0.1F, 0.17F, 0.28F, 0.6F, 1.0F};
    for (int layer = 0; layer < BULK_LAYERS; layer++) {
        for (size_t k = 0; k < sizeof SCALES / sizeof SCALES[0]; k++) {
            for (int i = 0; i < 24; i++) {
                const float x = i ? random_in(-6000, 6000) : 0;
                const float z = i ? random_in(-5000, 5000) : 0;
                const BulkView full = view_of(BULK_VIEW_FULL, layer, x, z, SCALES[k], 0);
                const BulkView mini = view_of(BULK_VIEW_MINI, layer, x, z, SCALES[k], (float)(i * 15) - 180);
                look(s, &full);
                look(s, &mini);
            }
        }
    }
}

/* ---- the budget to the dot, the edges ---- */
static BulkSnap *lattice(int n, int across, float step, const uint8_t *layers) {
    char why[200];
    BulkDot *d = calloc((size_t)n, sizeof *d);
    for (int i = 0; i < n; i++) {
        d[i] = (BulkDot){
            .x = ((float)(i % across) - ((float)(across - 1) / 2)) * step,
            .z = ((float)(i / across) - ((float)((n - 1) / across) / 2)) * step,
            .rgba = 0x4fc3ffffU
        };
    }
    BulkSnap *s = snap_make(d, layers, n, NULL, 0, why, sizeof why);
    free(d);
    return s;
}

static void budgets(void) {
    static uint8_t surface[BULK_FULL + 1];
    memset(surface, 1, sizeof surface);
    const BulkView full = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.045F, 0);
    const BulkView mini = view_of(BULK_VIEW_MINI, 1, 0, 0, 0.045F, 33);
    BulkSnap *s = lattice(BULK_FULL, 64, 150, surface);
    check("2048 in the view: 2048 dots of their own", look(s, &full) == BULK_FULL && !p.groups);
    int same = 1;
    for (int i = 0; i < p.n; i++) {
        same &= p.mark[i].x == s->dot[i].x && p.mark[i].z == s->dot[i].z && p.mark[i].count == 1;
    }
    check("each at its own place", same);
    snap_release(s);
    s = lattice(BULK_FULL + 1, 64, 150, surface);
    look(s, &full);
    check("2049: only as many grouped as must be", p.groups == 1 && p.n >= BULK_FULL - 16 && p.visible == 2049);
    snap_release(s);
    s = lattice(BULK_MINI, 8, 60, surface);
    check("32 on the minimap: 32 dots", look(s, &mini) == BULK_MINI && !p.groups);
    snap_release(s);
    s = lattice(BULK_MINI + 1, 8, 60, surface);
    look(s, &mini);
    check("33: some grouped", p.groups >= 1 && p.visible == 33);
    snap_release(s);
    s = lattice(900, 30, 0, surface); /* all on one place */
    check("900 on one place on the minimap: one group of 900", look(s, &mini) == 1 && p.mark[0].count == 900);
    check("on the full map: 900 dots", look(s, &full) == 900);
    snap_release(s);
}

static void edges(void) {
    BulkDot d[24];
    uint8_t layer[24];
    char why[200];
    int n = 0;
    for (int l = 0; l < BULK_LAYERS; l++) {
        for (int i = 0; i < 8; i++) {
            static const float AT[8][2] = {
                {-6000, -5000},
                {0, -5000},
                {6000, -5000},
                {6000, 0},
                {6000, 5000},
                {0, 5000},
                {-6000, 5000},
                {-6000, 0}
            };
            d[n] = (BulkDot){.x = AT[i][0], .z = AT[i][1], .rgba = 0xffffffffU};
            layer[n++] = (uint8_t)l;
        }
    }
    BulkSnap *s = snap_make(d, layer, n, NULL, 0, why, sizeof why);
    for (int l = 0; l < BULK_LAYERS; l++) {
        for (int i = 0; i < 8; i++) {
            const BulkDot *e = &d[i];
            /* the view held at the map's edge, as the game holds it: the corner in the picture's corner */
            const float hold_x = e->x == 0 ? 0 : e->x - copysignf(960 / 0.28F / 3, e->x);
            const float hold_z = e->z == 0 ? 0 : e->z - copysignf(540 / 0.28F / 3, e->z);
            const BulkView at_edge = view_of(BULK_VIEW_FULL, l, hold_x, hold_z, 0.28F, 0);
            check("the map's edge in the picture's edge: drawn, on each layer", look(s, &at_edge) >= 1);
            const BulkView on = view_of(BULK_VIEW_MINI, l, e->x, e->z, 0.28F, 45);
            check("the player on the map's edge: drawn on the minimap", look(s, &on) == 1);
        }
        const BulkView out = view_of(BULK_VIEW_FULL, l, 0, 0, 0.045F, 0);
        look(s, &out);
        check("zoomed out: the west and east edges in the picture", p.visible == 2);
    }
    const BulkView none = view_of(BULK_VIEW_NONE, 1, 0, 0, 1, 0);
    bulk_pick(s, &none, &p);
    check("no map: nothing", p.n == 0 && p.visible == 0);
    bulk_pick(NULL, &none, &p);
    check("no batch: nothing", p.n == 0);
    snap_release(s);
}

/* panned a little, a group away from the picture's sides stays where it is in the world, with its count */
static void steady(void) {
    BulkSnap *s = scatter(6000, 5000, 3500);
    const BulkView a = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.045F, 0);
    const BulkView b = view_of(BULK_VIEW_FULL, 1, 9, -6, 0.045F, 0);
    static BulkPick was;
    look(s, &a);
    was = p;
    look(s, &b);
    int inner = 0;
    int kept_still = 0;
    for (int i = was.n - was.groups; i < was.n; i++) {
        const BulkMark *m = &was.mark[i];
        if (fabsf(m->x) < 5000 && fabsf(m->z) < 3300) {
            inner++;
            for (int k = 0; k < p.n; k++) {
                kept_still += p.mark[k].x == m->x && p.mark[k].z == m->z && p.mark[k].count == m->count;
            }
        }
    }
    check("panned: the groups inside stay", inner > 20 && kept_still >= inner * 95 / 100);
    snap_release(s);
}

/* ---- the mark under the cursor ---- */
static BulkHover on;

/* the full map at a view with the cursor at ui; 1 when the answer is another */
static int point(const BulkSnap *s, BulkView v, float x, float y) {
    v.pointing = 1;
    v.cursor[0] = v.centre[0] + (x / (v.scale * 3));
    v.cursor[1] = v.centre[1] + (y / (v.scale * 3));
    bulk_pick(s, &v, &p);
    return bulk_hover(&p, s->serial, &v, 6, 4, &on);
}

static void hovering(void) {
    char why[200];
    /* at scale 1/3 a metre is a UI unit: dots at x 0, 20 and 40, the one at 20 without a label, two on one place */
    BulkSnap *s = parse(
        HEAD "0\t0\t1\t0\tKochtopf\n20\t0\t1\t0\n40\t0\t1\t1\tPilz\n40\t0\t1\t1\tPilz 2\n"
             "200\t0\t2\t0\tTiefe\nend\t5\n",
        why,
        sizeof why
    );
    const BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, 1.0F / 3, 0);
#define SAYS(place_) (on.on && on.mark.place == (uint32_t)(place_))
    memset(&on, 0, sizeof on);
    check("on it: its label, another answer", point(s, v, 0, 0) == 1 && SAYS(0));
    check("still: the same answer", point(s, v, 1, 1) == 0 && SAYS(0));
    memset(&on, 0, sizeof on);
    check("just in reach (6.5 and 6)", point(s, v, -12.4F, 0) && SAYS(0));
    check("it holds 4 further", !point(s, v, -16.4F, 0) && SAYS(0));
    check("then lets go", point(s, v, -16.6F, 0) && !on.on);
    check("not taken again before its reach", !point(s, v, -14, 0) && !on.on);
    point(s, v, 0, 0);
    int turns = 0;
    for (int i = 0; i < 100; i++) { /* trembling about the reach's end */
        turns += point(s, v, i % 2 ? -11.5F : -13.5F, 0);
    }
    check("trembling at the edge: no flicker", turns == 0 && SAYS(0));
    memset(&on, 0, sizeof on);
    check("on the one without a label, others out of reach: none", !point(s, v, 20, 0) && !on.on);
    check("the nearest that has one", point(s, v, 28, 0) && SAYS(2));
    memset(&on, 0, sizeof on);
    check(
        "two on one place: the batch's earlier one",
        point(s, v, 40, 0) && SAYS(2) && !strcmp(snap_label(s, on.mark.label), "Pilz")
    );
    BulkView w = v;
    w.scale = 1.0F / 9; /* a third the size: 0 and 40 are 13.3 apart */
    memset(&on, 0, sizeof on);
    point(s, w, 6, 0);
    check("between two: the nearer", SAYS(0));
    turns = 0;
    for (int i = 0; i < 100; i++) {
        turns += point(s, w, i % 2 ? 6.2F : 7.1F, 0); /* the middle: 6.67 */
    }
    check("trembling about the middle: no flicker", turns == 0 && SAYS(0));
    check("clearly nearer to the other: that", point(s, w, 9, 0) && SAYS(2));
    check("another layer's say nothing", point(s, v, 200, 0) && !on.on);
    point(s, v, 0, 0);
    BulkView still = v;
    still.pointing = 0;
    bulk_pick(s, &still, &p);
    check("no pointing (a panel, a dialog, no map): gone", bulk_hover(&p, s->serial, &still, 6, 4, &on) && !on.on);
    still.view = BULK_VIEW_MINI;
    still.pointing = 1;
    bulk_pick(s, &still, &p);
    check("never on the minimap", !bulk_hover(&p, s->serial, &still, 6, 4, &on) && !on.on);
    BulkView side = v;
    side.centre[0] = 962; /* the dot at 0 half out of the picture on the left */
    check("cut by the picture's edge: none", !point(s, side, -958, 0) && !on.on && p.n == 4);
    snap_release(s);
#undef SAYS
}

/* a group says its count: hover.c gives the group, never one of its dots' labels */
static void hovering_groups(void) {
    char why[200];
    static BulkDot d[3000];
    static uint8_t layer[3000];
    BulkLabels l = {0};
    for (int i = 0; i < 3000; i++) {
        d[i] = (BulkDot){.x = (float)(i % 3), .z = 0, .rgba = 0xffU, .label = i == 1700 ? labels_add(&l, "Erz", 3) : 0};
        layer[i] = 1;
    }
    BulkSnap *s = snap_make(d, layer, 3000, l.text, l.bytes, why, sizeof why);
    const BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.045F, 0);
    memset(&on, 0, sizeof on);
    look(s, &v);
    float ui[2];
    const BulkXf f = bulk_xf(&v);
    bulk_project(&f, p.mark[p.n - 1].x, p.mark[p.n - 1].z, ui);
    check(
        "a group with a label among its dots: the group",
        p.n == 1 && point(s, v, ui[0], ui[1]) && on.mark.count == 3000
    );
    snap_release(s);
    labels_free(&l);
    s = snap_make(d, layer, 3000, NULL, 0, why, sizeof why);
    memset(&on, 0, sizeof on);
    check("a batch without labels: a group says nothing", s->text == 1 && !point(s, v, ui[0], ui[1]) && !on.on);
    snap_release(s);
}

/* the box: whole on the map's part in the picture, never over its mark, wherever the mark is */
static void boxes(void) {
    static const float SCALES[] = {0.045F, 0.1F, 0.28F, 1.0F};
    static const float SIZES[][2] = {{40, 32}, {484, 32}};
    int below = 0;
    for (int i = 0; i < 40000; i++) {
        const float scale = SCALES[i % 4];
        const float *size = SIZES[(i / 4) % 2];
        const float m[2] = {random_in(-6000, 6000), random_in(-5000, 5000)};
        /* the view held on the map, as the game holds it */
        const float room[2] = {fmaxf(6000 - (320 / scale), 0), fmaxf(5000 - (180 / scale), 0)};
        const BulkView v =
            view_of(BULK_VIEW_FULL, 1, random_in(-room[0], room[0]), random_in(-room[1], room[1]), scale, 0);
        BulkHover h = {.on = 1, .mark = {.x = m[0], .z = m[1], .radius = i % 3 ? 6.5F : 16, .count = 1}};
        const BulkXf f = bulk_xf(&v);
        bulk_project(&f, m[0], m[1], h.ui);
        if (fabsf(h.ui[0]) > 960 || fabsf(h.ui[1]) > 540) {
            continue;
        }
        float mid[2];
        float west[2];
        float east[2];
        bulk_tip_place(&v, &h, size, mid);
        bulk_project(&f, -6000, 5000, west);
        bulk_project(&f, 6000, -5000, east);
        const float left = mid[0] - (size[0] / 2);
        const float low = mid[1] - (size[1] / 2);
        check("in the picture", left >= -960 && left + size[0] <= 960 && low >= -540 && low + size[1] <= 540);
        check("on the map", left >= west[0] && left + size[0] <= east[0] && low >= west[1] && low + size[1] <= east[1]);
        check("not over its mark", fabsf(mid[1] - h.ui[1]) >= h.mark.radius + (size[1] / 2));
        below += mid[1] < h.ui[1];
    }
    check("under the mark where the top has no room", below > 20);
}

/* ---- swapped while others draw ---- */
/* the marks by the matrix the game's own icons are drawn with: the same place as by the screen's zoom, centre and
   heading where the two say the same, and the matrix's where they do not */
static void by_matrix(void) {
    for (int i = 0; i < 4000; i++) {
        const int mini = i % 2;
        BulkView v = view_of(
            mini ? BULK_VIEW_MINI : BULK_VIEW_FULL,
            1,
            random_in(-5000, 5000),
            random_in(-4000, 4000),
            random_in(0.04F, 0.8F),
            mini ? random_in(-180, 180) : 0
        );
        const float k = v.scale * (mini ? 0.9F : 1);
        const float a = v.heading / -57.2957795F;
        const float push[2] = {i % 3 ? 0 : random_in(-300, 300), i % 3 ? 0 : random_in(-200, 200)};
        const float at_[2] = {(mini ? 765 : 0) + push[0], (mini ? -360 : 0) + push[1]};
        const float c[2] = {v.centre[0] * -3, v.centre[1] * -3};
        const float m[6] = {
            k * cosf(a),
            -k * sinf(a),
            at_[0] + (k * ((cosf(a) * c[0]) - (sinf(a) * c[1]))),
            k * sinf(a),
            k * cosf(a),
            at_[1] + (k * ((sinf(a) * c[0]) + (cosf(a) * c[1])))
        };
        const BulkXf old = bulk_xf(&v);
        v.exact = 1;
        memcpy(v.m, m, sizeof m);
        const BulkXf f = bulk_xf(&v);
        const float x = v.centre[0] + random_in(-600, 600);
        const float z = random_in(-600, 600) - v.centre[1];
        float was[2];
        float now[2];
        bulk_project(&old, x, z, was);
        bulk_project(&f, x, z, now);
        check(
            "a mark by the icons' matrix",
            fabsf(now[0] - was[0] - push[0]) < 0.02F && fabsf(now[1] - was[1] - push[1]) < 0.02F
        );
        const float pin[2] = {3 * x, -3 * z};
        check(
            "where a pin's own pane is",
            fabsf(now[0] - ((m[0] * pin[0]) + (m[1] * pin[1]) + m[2])) < 0.02F
                && fabsf(now[1] - ((m[3] * pin[0]) + (m[4] * pin[1]) + m[5])) < 0.02F
        );
        check("cut where the minimap is", f.mid[0] == old.mid[0] && f.half[0] == old.half[0] && f.disc == old.disc);
    }
}

/* ---- heights ---- */
static BulkSnap *tall_at(int n, const float *y, float apart) { /* a row on the surface; a NaN: not known */
    BulkDot d[64];
    uint8_t layer[64];
    char why[200];
    for (int i = 0; i < n; i++) {
        d[i] = (BulkDot){
            .x = ((float)i - ((float)(n - 1) / 2)) * apart,
            .rgba = i % 2 ? 0x1f3fbfffU : 0xffd23cffU, /* dark, light */
            .y = y[i],
            .tall = !isnan(y[i])
        };
        layer[i] = 1;
    }
    BulkSnap *s = snap_make(d, layer, n, NULL, 0, why, sizeof why);
    check("a batch with heights", s != NULL);
    return s;
}

static int way_of(const BulkMark *m) {
    return (m->chevron > 0) - (m->chevron < 0);
}

static BulkView seen_from(int view, float player, float scale) {
    BulkView v = view_of(view, 1, 0, 0, scale, 0);
    v.player_known = !isnan(player);
    v.player_y = isnan(player) ? 0 : player;
    return v;
}

static void by_height(void) {
    static const float Y[7] = {80, 105, 103, 96.5F, 120, 0, 200};
    float y[7];
    memcpy(y, Y, sizeof y);
    y[5] = NAN;
    for (int view = BULK_VIEW_FULL; view <= BULK_VIEW_MINI; view++) {
        BulkSnap *s = tall_at(7, y, 50);
        const float plain = view == BULK_VIEW_MINI ? 7.5F : 6.5F;
        BulkView v = seen_from(view, 100, 0.2F);
        bulk_pick(s, &v, &p);
        check("all as dots", p.n == 7 && !p.groups);
        static const int WAY[7] = {-1, 1, 0, 0, 1, 0, 1};
        for (int i = 0; i < 7; i++) {
            check("a chest below Link down, one above up, level and not known plain", way_of(&p.mark[i]) == WAY[i]);
            check("the icon's size with a chevron, else its own", p.mark[i].radius == (WAY[i] ? 8 : plain));
        }
        check("counted", p.up == 3 && p.down == 1);
        check("black on a light dot, white on a dark one", p.mark[0].chevron == -1 && p.mark[1].chevron == 2);
        v.player_y = 1000; /* not by its height in the world: all of them are below now */
        check("Link higher: said", bulk_heights(s, &v, &p) == 1);
        check("all known ones down", p.down == 6 && p.up == 0 && p.mark[5].chevron == 0);
        v.player_y = -1000;
        (void)bulk_heights(s, &v, &p);
        check("lower: all up", p.up == 6 && p.down == 0);
        v.player_known = 0;
        (void)bulk_heights(s, &v, &p);
        check("Link's own height not known: plain", !p.up && !p.down && p.mark[0].radius == plain);
        check("nothing new: nothing told", bulk_heights(s, &v, &p) == 0);
        snap_release(s);

        /* one storey, walked up and down: 4 to show, 2.5 to go */
        const float one = 100;
        s = tall_at(1, &one, 0);
        static const struct {
            float player;
            int way;
        } WALK[] = {{100, 0}, {96.5F, 0}, {96, 1}, {97, 1}, {97.4F, 1}, {97.6F, 0}, {96.5F, 0}, {104, -1}, {102.6F, -1},
                    {102.4F, 0}, {103.9F, 0}, {95, 1}, {105, -1}};
        for (size_t i = 0; i < sizeof WALK / sizeof WALK[0]; i++) {
            v = seen_from(view, WALK[i].player, 0.2F);
            if (i % 2) {
                (void)bulk_heights(s, &v, &p);
            } else {
                bulk_pick(s, &v, &p); /* (the map panned in between: the same) */
            }
            check("no flicker about a storey", way_of(&p.mark[0]) == WALK[i].way);
        }
        snap_release(s);
    }
    /* a ring keeps its middle free */
    BulkDot d = {.rgba = 0xff2bd600U, .y = 500, .tall = 1};
    const uint8_t layer = 1;
    char why[100];
    BulkSnap *s = snap_make(&d, &layer, 1, NULL, 0, why, sizeof why);
    const BulkView v = seen_from(BULK_VIEW_FULL, 0, 0.2F);
    bulk_pick(s, &v, &p);
    check("a ring: no chevron", p.n == 1 && !p.mark[0].chevron && p.mark[0].radius == 20);
    snap_release(s);
}

/* five heaps of 40 on the minimap: a group each */
static void group_heights(void) {
    BulkDot d[200];
    uint8_t layer[200];
    char why[200];
    static const float HEAP[5][2] = {{50, 80}, {150, 220}, {50, 220}, {97, 103}, {150, 160}}; /* least, most */
    static const float AT[5][2] = {{-64, -64}, {64, -64}, {-64, 64}, {64, 64}, {190, 64}}; /* a square of the grid each */
    for (int i = 0; i < 200; i++) {
        const int h = i / 40;
        d[i] = (BulkDot){
            .x = AT[h][0] + ((float)(i % 40) * 0.05F),
            .z = AT[h][1],
            .rgba = 0xffd23cffU,
            .y = HEAP[h][0] + ((HEAP[h][1] - HEAP[h][0]) * (float)(i % 40) / 39),
            .tall = !(h == 4 && i % 40 == 7) /* one of the last heap not known */
        };
        layer[i] = 1;
    }
    BulkSnap *s = snap_make(d, layer, 200, NULL, 0, why, sizeof why);
    BulkView v = seen_from(BULK_VIEW_MINI, 100, 0.2F);
    bulk_pick(s, &v, &p);
    check("two hundred places on the minimap: 32 marks at most, all counted", p.n <= 32 && p.groups > 0 && p.visible == 200);
    int seen[5] = {0};
    int total = 0;
    for (int i = 0; i < p.n; i++) {
        const BulkMark *m = &p.mark[i];
        total += (int)m->count;
        if (m->count < 2) {
            continue;
        }
        const int h = (int)(m->place / 40);
        static const int WAY[5] = {-1, 1, 0, 0, 0};
        seen[h]++;
        check("all below: down, all above: up, both, level or one not known: none", way_of(m) == WAY[h]);
        check("a group's is white and off its count", !m->chevron || abs(m->chevron) == 2);
        check("its size its count's", m->radius >= 11);
    }
    check("every place in one count", total == 200);
    check("each heap seen as a group", seen[0] && seen[1] && seen[2] && seen[3] && seen[4]);
    v.player_y = 0;
    (void)bulk_heights(s, &v, &p);
    for (int i = 0; i < p.n; i++) {
        check("Link under all: up, but where one is not known", way_of(&p.mark[i]) == (p.mark[i].tall ? 1 : 0));
    }
    snap_release(s);

    /* at the circle's edge a group and its chevron are held inside */
    for (int turn = 0; turn < 360; turn += 15) {
        for (int i = 0; i < 40; i++) {
            const float a = (float)turn / 57.2957795F;
            d[i] = (BulkDot){
                .x = (228 * cosf(a)) + ((float)i * 0.01F),
                .z = 228 * sinf(a),
                .rgba = 0xffd23cffU,
                .y = 500,
                .tall = 1
            };
            layer[i] = 1;
        }
        s = snap_make(d, layer, 40, NULL, 0, why, sizeof why);
        bulk_pick(s, &v, &p); /* (124.5 UI are 230 m at this zoom) */
        const BulkXf f = bulk_xf(&v);
        for (int i = 0; i < p.n; i++) {
            float ui[2];
            bulk_project(&f, p.mark[i].x, p.mark[i].z, ui);
            const float out = hypotf(ui[0] - 765, ui[1] + 360) + p.mark[i].radius + BULK_RIM;
            check("whole in the minimap", p.mark[i].count < 2 || out <= 124.6F);
        }
        snap_release(s);
    }
}

/* ---- routes ---- */
static float along_at(const BulkSegment *g, int n, float x, float z) { /* metres along the nearest piece */
    float best = INFINITY;
    float at_ = 0;
    for (int i = 0; i < n; i++) {
        const float dx = g[i].b[0] - g[i].a[0];
        const float dz = g[i].b[1] - g[i].a[1];
        const float t_ = fminf(fmaxf((((x - g[i].a[0]) * dx) + ((z - g[i].a[1]) * dz)) / ((dx * dx) + (dz * dz)), 0), 1);
        const float off = hypotf(x - g[i].a[0] - (dx * t_), z - g[i].a[1] - (dz * t_));
        if (off < best) {
            best = off;
            at_ = g[i].from + ((g[i].to - g[i].from) * t_);
        }
    }
    return best < 1e6F ? at_ + (best * 1e4F) : INFINITY;
}

static void routes(void) {
    static BulkPoint pt[4000];
    static BulkSegment g[BULK_POINTS];
    char why[200];
    for (int i = 0; i < 4000; i++) { /* a spiral, 5 km out, some metres a step */
        const float a = (float)i / 120;
        const float r = (float)i * 1.2F;
        pt[i] = (BulkPoint){.x = r * cosf(a), .z = r * sinf(a) * 0.8F};
    }
    const BulkRoute way[2] = {
        {.first = 0, .count = 4000, .layer = 1, .rgba = 0x4fc3ff00U, .width = 5, .dashed = 1},
        {.first = 10, .count = 2, .layer = 2, .rgba = 0xff0000ffU, .width = 3}
    };
    BulkSnap *s = snap_make_any(NULL, NULL, 0, NULL, 0, way, 2, pt, why, sizeof why);
    check("routes alone", s && s->routes == 2 && s->route[0].rgba == 0x4fc3ffffU);
    int fewest = BULK_POINTS;
    int most = 0;
    for (int z = 0; z < 60; z++) {
        const float scale = 0.045F * powf(1.05F, (float)z);
        BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, scale, 0);
        const int n = bulk_segments(s, &v, g);
        const float px = scale * 3;
        fewest = n < fewest ? n : fewest;
        most = n > most ? n : most;
        for (int i = 0; i < n; i++) {
            const float long_ = hypotf(g[i].b[0] - g[i].a[0], g[i].b[1] - g[i].a[1]) * px;
            check("pieces of a pixel or so at least, and the whole way on", long_ > 0.7F || i == n - 1);
            check("one after the other", !i || g[i].from >= g[i - 1].to);
            check("a dash of 18 to 36", g[i].dash * px >= 17.99F && g[i].dash * px <= 36.01F);
            check("a power of two metres", fabsf(log2f(g[i].dash) - roundf(log2f(g[i].dash))) < 1e-5F);
        }
        /* every place of the route in the picture is within a pixel and a half of what is drawn */
        const BulkXf f = bulk_xf(&v);
        for (int i = 0; i < 4000; i += 37) {
            float ui[2];
            bulk_project(&f, pt[i].x, pt[i].z, ui);
            if (fabsf(ui[0]) < 960 && fabsf(ui[1]) < 540) {
                float best = INFINITY;
                for (int k = 0; k < n; k++) {
                    const float dx = g[k].b[0] - g[k].a[0];
                    const float dz = g[k].b[1] - g[k].a[1];
                    const float l = (dx * dx) + (dz * dz);
                    const float u = fminf(fmaxf((((pt[i].x - g[k].a[0]) * dx) + ((pt[i].z - g[k].a[1]) * dz)) / l, 0), 1);
                    best = fminf(best, hypotf(pt[i].x - g[k].a[0] - (dx * u), pt[i].z - g[k].a[1] - (dz * u)));
                }
                check("the way it was given", best * px <= 1.5F);
            }
        }
        v.layer = 0;
        check("not on another layer", bulk_segments(s, &v, g) == 0);
        v.layer = 2;
        check("the other route on its own", bulk_segments(s, &v, g) == 1 && g[0].dash == 0 && !g[0].ends);
    }
    check("fewer pieces zoomed out", fewest < most && most <= 3999);
    /* panned: the same dashes at the same places */
    BulkView v = view_of(BULK_VIEW_FULL, 1, 300, 0, 0.2F, 0);
    const int n = bulk_segments(s, &v, g);
    const float a = along_at(g, n, pt[500].x, pt[500].z);
    v.centre[0] = 420;
    const int m = bulk_segments(s, &v, g);
    check("fixed to the map, not to the view", fabsf(along_at(g, m, pt[500].x, pt[500].z) - a) < 0.5F);
    snap_release(s);
    BulkRoute bad = {.first = 0, .count = 3, .layer = 1, .width = 30};
    check("too wide: refused", !snap_make_any(NULL, NULL, 0, NULL, 0, &bad, 1, pt, why, sizeof why));
    check("no markers: refused", !snap_make(NULL, NULL, 0, NULL, 0, why, sizeof why));
}

/* ---- a batch that knows what is to be had at its markers ---- */
#define THINGS                                                                                                  \
    "zonai-markers\t2\ncategory\t28e5deff\tArmor chest\ncategory\tffa44aff\tArmor reward\n"                     \
    "2500\t240\t-1400\t1\t0\tEmber Trousers\nitem\tEmber Trousers\tArmor_1061_Lower\tArmor_1062_Lower\n"     \
    "10\t20\t30\t1\t1\tFroggy Leggings / Froggy Hood\n"                                                         \
    "item\tFroggy Leggings\tArmor_1046_Lower\tArmor_1047_Lower\nitem\tFroggy Hood\tArmor_1046_Head\n"           \
    "40\t-\t50\t0\t0\tGlide Shirt (2,200 Rupees)\nitem\tGlide Shirt (2,200 Rupees)\tArmor_106_Upper\n"         \
    "60\t70\t80\t1\t0\tOld map\n"                                                                              \
    "route\t1\t0\t4\tdashed\t0\t0\t100\t100\nend\t4\t1\n"

static BulkLayer one[3]; /* [0]: the batch looked at, [1] and [2]: other owners' */
#define mine one[0].owned

static BulkSnap *left_of_one(BulkSnap *s, int *gone) { /* that batch alone, what he has left out */
    char why[200];
    one[0].whole = s;
    BulkSnap *left = layers_left(one, 1, why, sizeof why);
    *gone = one[0].hidden;
    return left;
}

static int pouch_has(const BulkSnap *s, int n, const char *const *id) {
    static char name[8][BULK_ID];
    for (int i = 0; i < n; i++) {
        snprintf(name[i], sizeof name[i], "%s", id[i]);
    }
    return owned_read(&mine, s, name, n);
}

/* the labels of what is left, in the snapshot's order, "|" between */
static const char *left_says(BulkSnap *s, int hidden) {
    static char out[600];
    int gone = -1;
    size_t used = 0;
    BulkSnap *left = left_of_one(s, &gone);
    check("made, another number", left && left->serial != s->serial);
    check("so many hidden", gone == hidden && left && left->n == s->n - hidden);
    out[0] = 0;
    for (int i = 0; left && i < left->n; i++) {
        used += (size_t)snprintf(out + used, sizeof out - used, "%s%s", i ? "|" : "", snap_label(left, left->dot[i].label));
    }
    check("its routes with it", left && left->routes == s->routes && left->points == s->points);
    snap_release(left);
    return out;
}

#define HAS(...)  pouch_has(s, (int)(sizeof(const char *[]){__VA_ARGS__} / sizeof(char *)), (const char *[]){__VA_ARGS__})
#define LEFT(h, what) (strcmp(left_says(s, h), what) == 0)

static void things(void) {
    static const char EVERY[] =
        "Glide Shirt (2,200 Rupees)|Ember Trousers|Froggy Leggings / Froggy Hood|Old map"; /* (the sky first) */
    char why[200] = "";
    BulkSnap *s = parse(THINGS, why, sizeof why);
    check(why, s && s->n == 4 && s->wants == 3 && s->items == 4 && s->ids == 6 && s->routes == 1);
    if (!s || !owned_init(&mine, s)) {
        return;
    }
    check("nothing read: every marker, as given", LEFT(0, EVERY));
    check("an inventory without any of it: nothing new", !HAS("Armor_001_Upper") && mine.known && LEFT(0, EVERY));

    /* had: gone with the first reading, its price with it, no other */
    check("got: told at once", HAS("Armor_001_Upper", "Armor_106_Upper"));
    check("its marker alone gone", LEFT(1, "Ember Trousers|Froggy Leggings / Froggy Hood|Old map"));
    check("read again: nothing new", !HAS("Armor_106_Upper", "Armor_001_Upper"));
    check("upgraded: another ID of it, told at once", HAS("Armor_106_Upper", "Armor_1062_Lower"));
    check("gone the same", LEFT(2, "Froggy Leggings / Froggy Hood|Old map"));
    check("IDs whole only", !HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1046", "Armor_1046_Head2", "Armor_10"));

    /* two things at one giver: the marker stays, with what is not had yet, till both are */
    check("one of two", HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1047_Lower"));
    check("the marker stays, the other named", LEFT(2, "Froggy Hood|Old map"));
    check("both", HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1047_Lower", "Armor_1046_Head"));
    check("then it goes", LEFT(3, "Old map"));
    check("sold: not by one reading", !HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1046_Head"));
    check("(as it is while a piece is upgraded)", LEFT(3, "Old map"));
    check("by two", HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1046_Head"));
    check("back, with that one", LEFT(2, "Froggy Leggings|Old map"));
    check("seen again between two: stays had",
          !HAS("Armor_106_Upper", "Armor_1046_Head") && !HAS("Armor_106_Upper", "Armor_1062_Lower", "Armor_1046_Head")
              && !HAS("Armor_106_Upper", "Armor_1046_Head"));

    /* not to be read: as it was for a moment, then nothing is hidden */
    int news = 0;
    for (int i = 0; i < 4; i++) {
        news += owned_read(&mine, s, NULL, 0);
    }
    check("a reading or some of none: as it was", !news && LEFT(2, "Froggy Leggings|Old map"));
    check("for a second: everything shown", owned_read(&mine, s, NULL, 0) && !mine.known && LEFT(0, EVERY));
    check("still none: nothing new", !owned_read(&mine, s, NULL, 0));
    check("there again: at once", HAS("Armor_1062_Lower") && LEFT(1, "Glide Shirt (2,200 Rupees)|Froggy Leggings / Froggy Hood|Old map"));
    check("another save: all, at once", owned_forget(&mine, s) && LEFT(0, EVERY) && !owned_forget(&mine, s));

    /* the marks of what is left are the same places with the same heights */
    (void)HAS("Armor_1062_Lower");
    int gone = 0;
    BulkSnap *left = left_of_one(s, &gone);
    check("height and place kept", left && left->n == 3 && left->dot[1].x == 10 && left->dot[1].y == 20 && left->dot[1].z == 30
          && left->dot[1].tall && !left->dot[0].tall);
    snap_release(left);
    owned_free(&mine);
    snap_release(s);

    /* all of a batch had: an empty one, not none */
    s = parse("zonai-markers\t2\ncategory\t28e5deff\tA\n1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_1_Head\nend\t1\n", why, sizeof why);
    check(why, s && owned_init(&mine, s) && HAS("Armor_1_Head"));
    left = left_of_one(s, &gone);
    check("empty", left && left->n == 0 && gone == 1);
    const BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.1F, 0);
    check("nothing to draw", left && look(left, &v) == 0);
    snap_publish(left);
    check("in, its family told", snap_family() && snap_serial() != s->serial);
    snap_publish(NULL);
    check("none", !snap_family());
    owned_free(&mine);
    snap_release(s);

    /* labels too long together: the marker keeps its own */
    static char text[2000];
    static char long_[241];
    memset(long_, 'x', 240);
    snprintf(text, sizeof text, "zonai-markers\t2\ncategory\t28e5deff\tA\n1\t2\t3\t1\t0\tThree\nitem\t%s\tArmor_1_Head\n"
             "item\t%s\tArmor_2_Head\nitem\t\tArmor_3_Head\nend\t1\n", long_, long_);
    s = parse(text, why, sizeof why);
    check(why, s && owned_init(&mine, s) && HAS("Armor_3_Head") && LEFT(0, "Three"));
    check("one left: its own", HAS("Armor_3_Head", "Armor_1_Head") && LEFT(0, long_));
    owned_free(&mine);
    snap_release(s);

    static const char *const BAD[] = {
        "item\tHood\tArmor_1_Head\n1\t2\t3\t1\t0\tHood\nend\t1\n", /* before any marker */
        "1\t2\t3\t1\t0\tHood\nitem\tHood\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\tHood\tWeapon_Sword_001\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_1 Head\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_1_Head\t\nend\t1\n",
        "1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_1_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nend\t1\n",
        "end\t0\n",
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        snprintf(text, sizeof text, "zonai-markers\t2\ncategory\t28e5deff\tA\n%s", BAD[i]);
        why[0] = 0;
        s = parse(text, why, sizeof why);
        check(BAD[i], !s && why[0]);
        snap_release(s);
    }
    s = parse(HEAD "1\t2\t1\t0\tHood\nitem\tHood\tArmor_1_Head\nend\t1\n", why, sizeof why);
    check("form 1 has no items", !s);
}

/* several owners' batches as one: each one's whole, in its order, its labels, heights and routes its own */
static void owners(void) {
    char why[200] = "";
    one[0] = (BulkLayer){.whole = parse(HEAD "5\t6\t1\t0\tPilz\n7\t8\t2\t1\nend\t2\n", why, sizeof why)};
    one[1] = (BulkLayer){.owner = "armor", .whole = parse(THINGS, why, sizeof why)};
    one[2] = (BulkLayer){.owner = "dragon_routes",
                         .whole = parse("zonai-markers\t2\ncategory\tff4030ff\tA\n9\t-20\t9\t1\t0\tEnter Depths\n"
                                        "route\t1\t0\t3\tsolid\t5\t5\t6\t6\t7\t9\nroute\t2\t0\t3\tsolid\t1\t1\t2\t2\n"
                                        "end\t1\t2\n",
                                        why, sizeof why)};
    check("three", one[0].whole && one[1].whole && one[2].whole && owned_init(&one[1].owned, one[1].whole));
    BulkSnap *s = layers_left(one, 3, why, sizeof why);
    check("all together", s && s->n == 7 && s->routes == 3 && s->points == 7 && !s->wants);
    if (!s) {
        return;
    }
    static const char *const LABELS[7] = {
        "Glide Shirt (2,200 Rupees)", "Pilz", "Ember Trousers", "Froggy Leggings / Froggy Hood", "Old map", "Enter Depths", ""
    };
    for (int i = 0; i < 7; i++) {
        check("each layer's by owner, in their order", strcmp(snap_label(s, s->dot[i].label), LABELS[i]) == 0);
    }
    check("their heights", !s->dot[1].tall && s->dot[2].y == 240 && s->dot[5].y == -20 && !s->dot[6].tall);
    check("their colours", s->dot[1].rgba == 0xff8800ffU && s->dot[5].rgba == 0xff4030ffU);
    check("a route's places its own", s->route[1].first == 2 && s->route[1].count == 3 && s->point[2].x == 5
                                          && s->point[4].z == 9 && s->route[2].layer == 2 && s->point[s->route[2].first].x == 1);
    snap_release(s);
    memset(one[1].owned.has, 1, 4);
    s = layers_left(one, 3, why, sizeof why);
    check("armor had: its own markers go, no other", s && s->n == 4 && one[1].hidden == 3 && !one[0].hidden && !one[2].hidden);
    snap_release(s);
    BulkLayer two[2] = {one[0], one[2]};
    s = layers_left(two, 2, why, sizeof why);
    check("one owner out: the others whole", s && s->n == 3 && s->routes == 2);
    snap_release(s);
    /* too many routes together: refused, never cut */
    static BulkRoute way[BULK_ROUTES];
    static const BulkPoint pt[2] = {{0, 0, 0}, {9, 9, 0}};
    for (int i = 0; i < BULK_ROUTES; i++) {
        way[i] = (BulkRoute){.first = 0, .count = 2, .layer = 1, .rgba = 0xffffffffU, .width = 2};
    }
    BulkSnap *full = snap_make_any(NULL, NULL, 0, NULL, 0, way, BULK_ROUTES, pt, why, sizeof why);
    if (full) {
        BulkLayer much[2] = {{.whole = full}, one[2]};
        s = layers_left(much, 2, why, sizeof why);
        check("over the most together: refused, why", !s && strstr(why, "together"));
    }
    check("a batch of the most", full != NULL);
    snap_release(full);
    for (int i = 0; i < 3; i++) {
        snap_release(one[i].whole);
        owned_free(&one[i].owned);
        one[i] = (BulkLayer){0};
    }
}

/* the port's queue played by its rules: a picture shown is always taken with its own draw's view */
static void pictures(void) {
    uint64_t in = 0;
    uint64_t taken = 0;
    BulkCounts c = {.shown = 7, .generated = 0, .merged = 0};
    uint64_t of_draw[4096] = {0}; /* the draw a number was given for */
    in = taken = c.shown;          /* (pictures before the library came in) */
    int between_shown = 0;
    int ours = 0;
    frames_clear();
    for (uint64_t draw = 1; draw < 3000; draw++) {
        BulkFrame f = {.seq = draw};
        f.v.centre[0] = (float)draw;
        const int draws = random_in(0, 1) > 0.03F;
        if (draws) {
            frames_drawn(&f);
        }
        if (random_in(0, 1) > 0.05F) {
            check("a draw's picture, once", frames_given(in + 1, draw) == draws);
            in++;
            of_draw[in] = draws ? draw : 0;
        } else if (draws) { /* left out before it got a number: the number is the next one's */
            (void)frames_given(in + 1, draw);
        }
        while (in > taken && random_in(0, 1) > 0.4F) {
            const BulkCounts before = c;
            const int between = draw > 1000 && draw < 2000 && !between_shown;
            c.merged += in - taken - 1;
            c.shown++;
            c.generated += (uint64_t)between;
            taken = between ? in - 1 : in;
            between_shown = between;
            int said = 0;
            const uint64_t ticket = frames_ticket(&c, &before, &said);
            BulkFrame got = {0};
            const int has = frames_of(ticket, &got);
            check("the picture's own number", ticket == in && said == between);
            check(
                "its own draw's view",
                has == (of_draw[in] != 0) && (!has || (got.seq == of_draw[in] && got.v.centre[0] == (float)got.seq))
            );
            ours += has;
        }
    }
    check("pictures looked at", ours > 1000);
    BulkFrame none;
    check("a number long gone: none", !frames_of(3, &none) && !frames_of(0, &none));
    frames_clear();
    check("cleared: none", !frames_of(in, &none) && !frames_last(&none));
}

static atomic_int stop;

static void *drawer(void *none) {
    (void)none;
    long seen = 0;
    while (!atomic_load(&stop)) {
        BulkSnap *s = snap_take();
        for (int i = 0; s && i < s->n; i++) {
            seen += s->dot[i].place < (uint32_t)s->n;
        }
        snap_release(s);
    }
    return (void *)(seen ? &stop : NULL);
}

static void race(void) {
    pthread_t thread[3];
    atomic_store(&stop, 0);
    for (int i = 0; i < 3; i++) {
        pthread_create(&thread[i], NULL, drawer, NULL);
    }
    uint32_t last = 0;
    for (int i = 0; i < 400; i++) {
        BulkSnap *s = scatter(200 + i, 3000, 3000);
        check("a batch's number is new", s->serial != last && s->serial);
        last = s->serial;
        snap_publish(i % 7 ? s : NULL);
        if (i % 7 == 0) {
            snap_release(s);
        }
        check("the number told is the batch's", snap_serial() == (i % 7 ? last : 0));
    }
    atomic_store(&stop, 1);
    for (int i = 0; i < 3; i++) {
        pthread_join(thread[i], NULL);
    }
    snap_publish(NULL);
    check("cleared: none", !snap_take() && !snap_serial());
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "race") == 0) {
        race();
    } else {
        files();
        budgets();
        edges();
        steady();
        hovering();
        hovering_groups();
        boxes();
        by_matrix();
        pictures();
        by_height();
        group_heights();
        routes();
        things();
        owners();
        for (int n = 1; n < 20000; n = (n * 5) + 1) {
            BulkSnap *s = scatter(n, 6000, 5000);
            looks(s);
            snap_release(s);
        }
        race();
    }
    for (int i = 1; i < argc && argv[i][0] == '/'; i++) {
        char why[300];
        BulkSnap *s = snap_load(argv[i], why, sizeof why);
        check(why, s != NULL);
        if (s) {
            looks(s);
            for (int l = 0; l < BULK_LAYERS; l++) {
                const BulkView v = view_of(BULK_VIEW_FULL, l, 0, 0, 0.045F, 0);
                look(s, &v);
                printf(
                    "%s layer %d, zoomed out: %d of %d in view, %d dots, %d groups\n",
                    strrchr(argv[i], '/') + 1,
                    l,
                    p.visible,
                    s->first[l + 1] - s->first[l],
                    p.n - p.groups,
                    p.groups
                );
            }
        }
        snap_release(s);
    }
    printf("bulk: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
