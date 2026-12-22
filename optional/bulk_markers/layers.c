/* What is on the map, by owner: the search's batch (owner "") and any library's or script's own (map.overlay_set),
   each kept as it was given and put in or out alone. What is drawn is one snapshot made of them all (owned.c), so they
   share the one pass, the budgets and the groups, and nobody's leaves with another's.
   Batches that name what is to be had at their markers: the player's armor is read for them on a thread of its own,
   through the SDK's game data getter that any thread may call (Pouch.Armor.Content[n].Name: the item's own ID), some
   times a second and only while such a batch is in. Only read, never by the game's main thread, its draw or the present
   thread. While a save loads (the SDK's store_loaded to game_loaded) nothing is taken for the player's. */
#include "bulk.h"
#include <zonai/sdk.h>

#include <dispatch/dispatch.h>
#include <stdlib.h>
#include <unistd.h>

enum {
    EACH_MS = 200,
    PLACES_MOST = 400, /* (the game's: 300) */
};

static const uint64_t LOAD_MOST = ZN_S(90); /* a load whose end was never told */

static const SDK *sdk;
static dispatch_queue_t reading;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* the next four */
static BulkLayer layer[BULK_OWNERS];                     /* [0] the search's, "" */
static int nlayers = 1;
static dispatch_source_t timer;
static int closed;
static _Atomic uint64_t load_began; /* 0: none loads */

static int loading(void) {
    const uint64_t began = atomic_load(&load_began);
    return began && zn_now_ns() - began < LOAD_MOST;
}

/* every ID in the armor pouch: how many, 0 for none or not to be read */
static int read_armor(char (*name)[BULK_ID]) {
    const int places = sdk->gd_size("Pouch.Armor.Content");
    int n = 0;
    for (int i = 0; i < places && i < PLACES_MOST; i++) {
        char path[64];
        char text[SDK_NAME] = "";
        snprintf(path, sizeof path, "Pouch.Armor.Content[%d].Name", i);
        if (sdk->gd_get_string(path, text) && text[0]) {
            snprintf(name[n++], BULK_ID, "%s", text);
        }
    }
    return n;
}

/* ---- all under the lock ---- */
static int wanting(void) { /* a batch names something */
    int n = 0;
    for (int i = 0; i < nlayers; i++) {
        n += layer[i].whole && layer[i].whole->wants;
    }
    return n;
}

/* one look at the inventory: 1 when what is shown is another */
static int look(void) {
    static char name[PLACES_MOST][BULK_ID];
    if (!wanting()) {
        return 0;
    }
    const int load = loading();
    const int n = load ? 0 : read_armor(name);
    int other = 0;
    for (int i = 0; i < nlayers; i++) {
        BulkLayer *l = &layer[i];
        if (l->whole && l->whole->wants) {
            other |= load ? owned_forget(&l->owned, l->whole) : owned_read(&l->owned, l->whole, name, n);
        }
    }
    return other;
}

/* what they come to, in place of what was: 1, or 0 and what was stays (too much together, or no memory). on: something
   of what is drawn stays, so the marks made of it are shown till the new ones are ready */
static int show(int on, char *why, size_t size) {
    int in = 0;
    for (int i = 0; i < nlayers; i++) {
        in += layer[i].whole != NULL;
    }
    if (!in) {
        snap_publish(NULL);
        return 1;
    }
    BulkSnap *s = layers_left(layer, nlayers, why, size);
    if (s) {
        s->family = on && snap_family() ? snap_family() : s->family;
        snap_publish(s);
    }
    return s != NULL;
}

static void tick(void *none) {
    (void)none;
    char why[128];
    pthread_mutex_lock(&lock);
    if (look()) {
        (void)show(1, why, sizeof why);
    }
    pthread_mutex_unlock(&lock);
}

static void timer_right(void) { /* running while a batch names something, only then */
    const int want = wanting() && !closed;
    if (!want && timer) {
        dispatch_source_cancel(timer);
        dispatch_release(timer);
        timer = NULL;
    } else if (want && !timer && (timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, reading))) {
        dispatch_source_set_event_handler_f(timer, tick);
        dispatch_source_set_timer(
            timer,
            dispatch_time(DISPATCH_TIME_NOW, EACH_MS * (int64_t)NSEC_PER_MSEC),
            EACH_MS * NSEC_PER_MSEC,
            20 * NSEC_PER_MSEC
        );
        dispatch_resume(timer);
    }
}

static void let_go(BulkLayer *l) {
    snap_release(l->whole);
    owned_free(&l->owned);
    l->whole = NULL;
    l->hidden = 0;
}

static BulkLayer *layer_of(const char *owner) {
    for (int i = 0; i < nlayers; i++) {
        if (strcmp(layer[i].owner, owner) == 0) {
            return &layer[i];
        }
    }
    return NULL;
}

/* an owner's place, a new one's too; NULL: all taken */
static BulkLayer *place_for(const char *owner) {
    BulkLayer *l = layer_of(owner);
    if (!l && nlayers < BULK_OWNERS) {
        l = &layer[nlayers++];
        *l = (BulkLayer){0};
        snprintf(l->owner, sizeof l->owner, "%s", owner);
    }
    return l;
}

static void close_gaps(void) { /* an owner's place goes with its batch, the search's stays */
    int n = 1;
    for (int i = 1; i < nlayers; i++) {
        if (layer[i].whole) {
            layer[n++] = layer[i];
        }
    }
    nlayers = n;
}

static int others(const BulkLayer *l) {
    for (int i = 0; i < nlayers; i++) {
        if (&layer[i] != l && layer[i].whole) {
            return 1;
        }
    }
    return 0;
}

/* ---- for the rest ---- */
int layers_put(const char *owner, BulkSnap *s, char *why, size_t size) {
    int ok = 0;
    pthread_mutex_lock(&lock);
    BulkLayer *l = closed ? NULL : place_for(owner);
    if (!l) {
        snprintf(why, size, closed ? "the library is going" : "%d owners at most", BULK_OWNERS - 1);
        snap_release(s);
    } else {
        const BulkLayer was = *l;
        const int stays = others(l) || (*owner && was.whole); /* (another search is another: its marks go at once) */
        l->whole = s;
        l->hidden = 0;
        if (s->wants && (!sdk->gd_size || !sdk->gd_get_string)) {
            s->wants = 0; /* (an SDK that cannot tell: every marker) */
        }
        if (owned_init(&l->owned, s)) {
            (void)look();
            ok = show(stays, why, size);
        } else {
            snprintf(why, size, "no memory");
        }
        BulkLayer gone = ok ? was : *l;
        *l = ok ? *l : was;
        let_go(&gone);
        close_gaps();
        timer_right();
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

int layers_drop(const char *owner) {
    char why[128];
    int had = 0;
    pthread_mutex_lock(&lock);
    BulkLayer *l = layer_of(owner);
    if (l && l->whole) {
        had = 1;
        let_go(l);
        close_gaps();
        if (!show(1, why, sizeof why)) { /* no memory for the rest without it: none */
            snap_publish(NULL);
        }
        timer_right();
    }
    pthread_mutex_unlock(&lock);
    return had;
}

void layers_drop_all(void) {
    pthread_mutex_lock(&lock);
    for (int i = 0; i < nlayers; i++) {
        let_go(&layer[i]);
    }
    nlayers = 1;
    timer_right();
    snap_publish(NULL);
    pthread_mutex_unlock(&lock);
}

static void nothing(void *none) {
    (void)none;
}

void layers_stop(void) {
    pthread_mutex_lock(&lock);
    closed = 1;
    pthread_mutex_unlock(&lock);
    layers_drop_all();
    dispatch_sync_f(reading, NULL, nothing);
}

int layers_state(const char *owner, int *markers, int *routes, int *gone) {
    pthread_mutex_lock(&lock);
    const BulkLayer *l = layer_of(owner);
    const int in = l && l->whole;
    *markers = in ? l->whole->n : 0;
    *routes = in ? l->whole->routes : 0;
    *gone = in ? l->hidden : 0;
    pthread_mutex_unlock(&lock);
    return in;
}

static int say_armor(const BulkLayer *l, char *out, size_t n) {
    const BulkSnap *s = l->whole;
    if (loading()) {
        return snprintf(out, n, "armor: a save is loading, all %d markers shown\n", s->n);
    }
    if (!l->owned.known) {
        return snprintf(out, n, "armor: no inventory to be read, all %d markers shown\n", s->n);
    }
    int has = 0;
    for (int i = 0; i < s->items; i++) {
        has += l->owned.has[i];
    }
    return snprintf(
        out,
        n,
        "armor: %d pieces in the inventory, %d of the batch's %d among them: %d of %d markers hidden\n",
        l->owned.pieces,
        has,
        s->items,
        l->hidden,
        s->n
    );
}

int layers_status(char *out, size_t n) {
    size_t used = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < nlayers; i++) {
        const BulkLayer *l = &layer[i];
        if (i && l->whole && used < n) {
            const int m = l->whole->n;
            const int r = l->whole->routes;
            used += (size_t)snprintf(out + used, n - used, "%s's own: %d markers, %d routes\n", l->owner, m, r);
        }
        if (l->whole && l->whole->wants && used < n) {
            used += (size_t)say_armor(l, out + used, n - used);
        }
    }
    pthread_mutex_unlock(&lock);
    return (int)(used < n ? used : n - 1);
}

static void load_starts(const char *name, const void *data, size_t n) {
    (void)name;
    (void)data;
    (void)n;
    atomic_store(&load_began, zn_now_ns());
}

static void load_done(const char *name, const void *data, size_t n) {
    (void)name;
    (void)data;
    (void)n;
    atomic_store(&load_began, 0);
}

int layers_init(const ZNHost *h) {
    sdk = sdk_use(h);
    reading = dispatch_queue_create(
        "zonai.bulk_markers.armor",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0)
    );
    if (ZN_HAS(h, on_event) && h->on_event) {
        h->on_event("store_loaded", load_starts);
        h->on_event("game_loaded", load_done);
    }
    return sdk && reading;
}
