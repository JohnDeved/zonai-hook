/* A batch whose markers know what is to be had there: a marker goes while the player has all of it, and comes back when
   he has not (sold, another save). Plain logic, no thread and no game: layers.c reads the inventory. The batches as given
   are kept; what is shown is another snapshot made of them (layers_left), published in its place, so the drawing knows
   nothing of inventories or owners and its marks, groups, counts and labels are right by themselves. What is not certain hides
   nothing: no inventory to be read, a save loading: every marker is there. */
#include "bulk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GONE_AFTER = 2,    /* whole readings in a row without a thing the player had, till it is not his any more: a piece
                          being upgraded or sorted is away for a moment */
    UNKNOWN_AFTER = 5, /* readings in a row of nothing, till what he had is not known any more */
};

int owned_init(BulkOwned *o, const BulkSnap *s) {
    memset(o, 0, sizeof *o);
    o->has = calloc((size_t)s->items + 1, 1);
    o->missed = calloc((size_t)s->items + 1, 1);
    return o->has && o->missed;
}

void owned_free(BulkOwned *o) {
    free(o->has);
    free(o->missed);
    memset(o, 0, sizeof *o);
}

static int holds(const BulkSnap *s, const BulkItem *it, const char (*name)[BULK_ID], int n) {
    for (int i = 0; i < it->count; i++) {
        const char *id = snap_label(s, s->id[it->first + i]);
        for (int k = 0; k < n; k++) {
            if (strcmp(id, name[k]) == 0) { /* exact: Armor_1061_Head is not Armor_106_Head */
                return 1;
            }
        }
    }
    return 0;
}

/* nothing known: every marker shown */
int owned_forget(BulkOwned *o, const BulkSnap *s) {
    int changed = 0;
    for (int i = 0; i < s->items; i++) {
        changed |= o->has[i];
        o->has[i] = o->missed[i] = 0;
    }
    o->known = 0;
    o->pieces = 0;
    return changed;
}

/* one whole reading of the inventory, its n item IDs (0: none, or not to be read): 1 when it changes what is shown */
int owned_read(BulkOwned *o, const BulkSnap *s, const char (*name)[BULK_ID], int n) {
    if (n <= 0) {
        return ++o->nothing >= UNKNOWN_AFTER && owned_forget(o, s);
    }
    int changed = 0;
    o->nothing = 0;
    o->known = 1;
    o->pieces = n;
    for (int i = 0; i < s->items; i++) {
        if (holds(s, &s->item[i], name, n)) {
            changed |= !o->has[i];
            o->has[i] = 1;
            o->missed[i] = 0;
        } else if (o->has[i] && ++o->missed[i] >= GONE_AFTER) {
            changed = 1;
            o->has[i] = o->missed[i] = 0;
        }
    }
    return changed;
}

static int left_of(const BulkOwned *o, const BulkWant *w) {
    int left = 0;
    for (int i = 0; i < w->count; i++) {
        left += !o->has[w->first + i];
    }
    return left;
}

/* the label of a marker some of whose things he has: those he has not, "a / b"; 0 when they give none */
static uint32_t label_left(const BulkOwned *o, const BulkSnap *s, const BulkWant *w, BulkLabels *labels) {
    char text[BULK_LABEL + 2] = "";
    size_t used = 0;
    for (int i = 0; i < w->count; i++) {
        const char *one = snap_label(s, s->item[w->first + i].label);
        if (o->has[w->first + i] || !*one) {
            continue;
        }
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", used ? " / " : "", one);
        if (used >= sizeof text) {
            return 0;
        }
    }
    return used ? labels_add(labels, text, used) : 0;
}

/* what a layer leaves to be drawn, appended to the arrays: 1, or 0 for no memory */
static int dots_left(BulkLayer *l, const BulkWant **want, BulkDot *dot, uint8_t *layer, int *n, BulkLabels *labels) {
    const BulkSnap *s = l->whole;
    memset(want, 0, sizeof *want * (size_t)s->n);
    for (int i = 0; i < s->wants; i++) {
        want[s->want[i].place] = &s->want[i];
    }
    l->hidden = 0;
    for (int k = 0; k < BULK_LAYERS; k++) { /* (each layer's in the batch's order, as they are) */
        for (int i = s->first[k]; i < s->first[k + 1]; i++) {
            const BulkWant *w = want[s->dot[i].place];
            const int to_get = w ? left_of(&l->owned, w) : 1;
            if (!to_get) {
                l->hidden++;
                continue;
            }
            const char *text = snap_label(s, s->dot[i].label);
            const uint32_t part = w && to_get < w->count ? label_left(&l->owned, s, w, labels) : 0;
            dot[*n] = s->dot[i];
            dot[*n].label = part ? part : *text ? labels_add(labels, text, strlen(text)) : 0;
            if (*text && !dot[*n].label) {
                return 0;
            }
            layer[(*n)++] = (uint8_t)k;
        }
    }
    return 1;
}

/* the layers as one batch, the markers whose things he has all of left out (counted in each layer's hidden): a snapshot
   of its own (one reference). NULL: too much together, or no memory (why) */
BulkSnap *layers_left(BulkLayer *l, int n, char *why, size_t size) {
    size_t dots = 0;
    int routes = 0;
    int points = 0;
    for (int i = 0; i < n; i++) {
        dots += l[i].whole ? (size_t)l[i].whole->n : 0;
        routes += l[i].whole ? l[i].whole->routes : 0;
        points += l[i].whole ? l[i].whole->points : 0;
    }
    if (dots > BULK_DOTS_MOST || routes > BULK_ROUTES || points > BULK_POINTS) {
        snprintf(why, size, "too many markers, routes or places together with the other owners'");
        return NULL;
    }
    BulkDot *dot = malloc((dots + 1) * sizeof *dot);
    uint8_t *layer = malloc(dots + 1);
    const BulkWant **want = malloc((dots + 1) * sizeof *want);
    BulkRoute *route = malloc(((size_t)routes + 1) * sizeof *route);
    BulkPoint *point = malloc(((size_t)points + 1) * sizeof *point);
    BulkLabels labels = {0};
    BulkSnap *s = NULL;
    int ok = dot && layer && want && route && point;
    int d = 0;
    routes = points = 0;
    for (int i = 0; i < n && ok; i++) {
        const BulkSnap *w = l[i].whole;
        if (!w) {
            continue;
        }
        ok = dots_left(&l[i], want, dot, layer, &d, &labels);
        for (int r = 0; r < w->routes; r++) {
            route[routes] = w->route[r];
            route[routes++].first += points;
        }
        for (int p = 0; p < w->points; p++) {
            point[points++] = w->point[p];
        }
    }
    snprintf(why, size, "no memory");
    if (ok) {
        s = snap_make_any(dot, layer, d, labels.text, labels.bytes, route, routes, point, why, size);
    }
    labels_free(&labels);
    free(point);
    free(route);
    free(want);
    free(layer);
    free(dot);
    return s;
}
