/* The player's armor for a batch that names what is to be had at its markers (owned.c): read on a thread of its own,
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
static dispatch_source_t timer;                    /* under lock, as all of these */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static BulkSnap *whole;                            /* the batch as given, NULL: none that names anything */
static BulkOwned owned;
static int hidden, closed;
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

/* what is left of the batch, in its place (under lock): as it was where there is no memory for it */
static void show_left(void) {
    int gone = 0;
    BulkSnap *left = owned_left(whole, &owned, &gone);
    if (left) {
        hidden = gone;
        snap_publish(left);
    }
}

/* one look: 1 when what is shown is another (under lock) */
static int look(void) {
    static char name[PLACES_MOST][BULK_ID];
    return loading() ? owned_forget(&owned, whole) : owned_read(&owned, whole, name, read_armor(name));
}

static void tick(void *none) {
    (void)none;
    pthread_mutex_lock(&lock);
    if (whole && look()) {
        show_left();
    }
    pthread_mutex_unlock(&lock);
}

static void let_go(void) { /* under lock */
    if (timer) {
        dispatch_source_cancel(timer);
        dispatch_release(timer);
        timer = NULL;
    }
    snap_release(whole);
    whole = NULL;
    owned_free(&owned);
    hidden = 0;
}

/* a batch in (one reference, taken over), or none (NULL): published here, at once without what the player has */
void armor_publish(BulkSnap *s) {
    pthread_mutex_lock(&lock);
    let_go();
    if (closed) {
        snap_release(s);
        s = NULL;
    }
    if (!s || !s->wants || !sdk->gd_size || !sdk->gd_get_string || !owned_init(&owned, s)) {
        owned_free(&owned);
        snap_publish(s);
    } else {
        whole = s;
        (void)look();
        show_left();
        if (snap_family() != s->family) { /* (no memory: the batch itself) */
            atomic_fetch_add(&s->refs, 1);
            snap_publish(s);
        }
        timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, reading);
        dispatch_source_set_event_handler_f(timer, tick);
        dispatch_source_set_timer(
            timer,
            dispatch_time(DISPATCH_TIME_NOW, EACH_MS * (int64_t)NSEC_PER_MSEC),
            EACH_MS * NSEC_PER_MSEC,
            20 * NSEC_PER_MSEC
        );
        dispatch_resume(timer);
    }
    pthread_mutex_unlock(&lock);
}

static void nothing(void *none) {
    (void)none;
}

/* unloaded: no batch, now or later, and no reading under way */
void armor_stop(void) {
    pthread_mutex_lock(&lock);
    closed = 1;
    let_go();
    snap_publish(NULL);
    pthread_mutex_unlock(&lock);
    dispatch_sync_f(reading, NULL, nothing);
}

/* how many markers the batch has, the hidden ones with them */
int armor_count(void) {
    pthread_mutex_lock(&lock);
    BulkSnap *s = whole ? NULL : snap_take();
    const int n = whole ? whole->n : s ? s->n : 0;
    snap_release(s);
    pthread_mutex_unlock(&lock);
    return n;
}

/* a line of the status, "" for a batch that names nothing */
int armor_status(char *out, size_t n) {
    int used = 0;
    pthread_mutex_lock(&lock);
    if (whole && loading()) {
        used = snprintf(out, n, "armor: a save is loading, all %d markers shown\n", whole->n);
    } else if (whole && !owned.known) {
        used = snprintf(out, n, "armor: no inventory to be read, all %d markers shown\n", whole->n);
    } else if (whole) {
        int has = 0;
        for (int i = 0; i < whole->items; i++) {
            has += owned.has[i];
        }
        used = snprintf(
            out,
            n,
            "armor: %d pieces in the inventory, %d of the batch's %d among them: %d of %d markers hidden\n",
            owned.pieces,
            has,
            whole->items,
            hidden,
            whole->n
        );
    }
    pthread_mutex_unlock(&lock);
    return used;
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

int armor_init(const ZNHost *h) {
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
