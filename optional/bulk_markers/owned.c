/* A batch whose markers know what is to be had there: a marker goes while the player has all of it, and comes back when
   he has not (sold, another save). Plain logic, no thread and no game: armor.c reads the inventory. The batch as given
   is kept; what is shown is another snapshot made of it (owned_left), published in its place, so the drawing knows
   nothing of inventories and its marks, groups, counts and labels are right by themselves. What is not certain hides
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

/* the batch without the markers whose things he has all of: a snapshot of its own (one reference), of the same family;
   hidden: how many went. NULL: no memory */
BulkSnap *owned_left(const BulkSnap *s, const BulkOwned *o, int *hidden) {
    const size_t room = (size_t)s->n + 1;
    BulkDot *dot = malloc(room * sizeof *dot);
    uint8_t *layer = malloc(room);
    const BulkWant **want = calloc(room, sizeof *want);
    BulkLabels labels = {0};
    BulkSnap *left = NULL;
    char why[128] = "";
    int n = 0;
    *hidden = 0;
    if (dot && layer && want) {
        for (int i = 0; i < s->wants; i++) {
            want[s->want[i].place] = &s->want[i];
        }
        int ok = 1;
        for (int l = 0; l < BULK_LAYERS && ok; l++) { /* (each layer's in the batch's order, as they are) */
            for (int i = s->first[l]; i < s->first[l + 1] && ok; i++) {
                const BulkWant *w = want[s->dot[i].place];
                const int to_get = w ? left_of(o, w) : 1;
                if (!to_get) {
                    (*hidden)++;
                    continue;
                }
                dot[n] = s->dot[i];
                const char *text = snap_label(s, s->dot[i].label);
                const uint32_t part = w && to_get < w->count ? label_left(o, s, w, &labels) : 0;
                dot[n].label = part ? part : *text ? labels_add(&labels, text, strlen(text)) : 0;
                ok = !*text || dot[n].label;
                layer[n++] = (uint8_t)l;
            }
        }
        left = ok ? snap_make_any(
                        dot,
                        layer,
                        n,
                        labels.text,
                        labels.bytes,
                        s->route,
                        s->routes,
                        s->point,
                        why,
                        sizeof why
                    )
                  : NULL;
        if (left) {
            left->family = s->family;
        }
    }
    labels_free(&labels);
    free(want);
    free(layer);
    free(dot);
    return left;
}
