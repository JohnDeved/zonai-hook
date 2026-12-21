/* entity_source.c's scan: the actors in the world read from the game's own list, without a hook (included there once).

   Every SCAN_EVERY frames, at the loader's frame point, the actor manager's "in world" list is walked and each actor's
   header and position read in one fault-safe read: memory only, no game function called and no game lock taken, so an
   actor going meanwhile on another thread is at worst a scan thrown away. A scan counts only whole: from the sentinel
   back to it, each node's prev the one before, every actor in step state 4 or 5, as many as the list's own count before
   and after. Otherwise it is dropped and tried again next frame; without a whole scan for SCAN_OLD frames no position
   is given (the SDK: stale).

   Identity: address, first word and the manager's own number for the actor (never given twice): memory used again is
   another actor. One no longer in the list is read once more by that identity: still made, it is kept as inactive (it
   may come back, the same entity); else destroyed() is sent. So what is listed was in the game's list at most
   SCAN_EVERY frames ago.

   Not seen: actors made and gone between two scans, those never in the world yet. Hence ENTITY_SOURCE_ADOPTED, never
   FROM_START: entity.list says "partial [adopted-unverified]". The list holds the game's own objects without a body
   too (sound, physics, effects), as the game keeps them there. */

enum {
    SCAN_EVERY = 6, /* frames between two scans */
    SCAN_OLD = 60,  /* frames without a whole scan: its positions are not given any more */
    SCAN_MAX = 4096,
    SCAN_INDEX = 4 * SCAN_MAX, /* a power of two */
    ACTOR_NODE = 0x188,
    ACTOR_POS = 0x2b4, /* 3 floats (add x9, x8, #0x2b4 @actor_position_read; x8 the actor) */
    ACTOR_HEAD = 0x198,
    ACTOR_READ = ACTOR_POS + 12,
};

/* QueryActorGetPosition's run: the owner's actor, then the 12 bytes at +0x2b4 copied out */
static const SiteWord POSITION_WORDS[] = {
    {-0x4, 0xf940fd08}, /* ldr x8, [x8, #0x1f8]: the actor */
    {0x0, 0x910ad109},  /* add x9, x8, #0x2b4 */
    {0x10, 0xf940012a}, /* ldr x10, [x9] */
    {0x14, 0xb9400929}, /* ldr w9, [x9, #0x8] */
};
/* an ActorLink filled from an actor: its number kept with it, as here */
static const SiteWord ID_WORDS[] = {
    {-0x8, 0xf9000668}, /* str x8, [x19, #0x8]: the link's actor */
    {0x0, 0xb9401029},  /* ldr w9, [x1, #0x10]: x1 the actor */
    {0x4, 0xb9001269},  /* str w9, [x19, #0x10] */
};

typedef struct {
    uint64_t actor, vtable;
    uint32_t id;
    int in_world, fed, seen;
    float pos[3];
} Seen;

typedef struct {
    uint64_t whole, torn, busy, made, gone, reused, unnamed, back;
    int objects, inactive;
    uint32_t us, us_most; /* a whole scan's time, the longest */
} ScanCounts;

static Seen scan_sets[2][SCAN_MAX];
static int scan_n[2], scan_now; /* the set in force (the game's thread only) */
static int16_t scan_index[2][SCAN_INDEX];
static uint64_t scan_frame, scan_tried; /* the last whole one's, the last one's */
static ScanCounts scan_counts;

static size_t scan_home(uint64_t actor) {
    return (size_t)((actor >> 4) * 0x9e3779b97f4a7c15ULL >> 50) & (SCAN_INDEX - 1);
}

/* the actor's place in a set (index, or -1) */
static int scan_find(int set, uint64_t actor) {
    for (size_t i = scan_home(actor);; i = (i + 1) & (SCAN_INDEX - 1)) {
        const int k = scan_index[set][i] - 1;
        if (k < 0 || scan_sets[set][k].actor == actor) {
            return k;
        }
    }
}

/* another in a set: its place, NULL when it is there already or the set is full */
static Seen *scan_put(int set, uint64_t actor) {
    size_t i = scan_home(actor);
    for (; scan_index[set][i]; i = (i + 1) & (SCAN_INDEX - 1)) {
        if (scan_sets[set][scan_index[set][i] - 1].actor == actor) {
            return NULL;
        }
    }
    if (scan_n[set] == SCAN_MAX) {
        return NULL;
    }
    scan_index[set][i] = (int16_t)(scan_n[set] + 1);
    Seen *s = &scan_sets[set][scan_n[set]++];
    *s = (Seen){.actor = actor};
    return s;
}

static void scan_clear(int set) {
    scan_n[set] = 0;
    memset(scan_index[set], 0, sizeof scan_index[set]);
}

/* an actor's own words in one read: its first word, number, step state, list node and position. The position is NAN
   where only the head can be read (the SDK takes no such one) */
static int scan_read(uint64_t actor, Seen *s, uint32_t *step, uint64_t *prev, uint64_t *next) {
    uint8_t b[ACTOR_READ];
    const int whole = zn_host->read(actor, b, sizeof b);
    if (!whole && !zn_host->read(actor, b, ACTOR_HEAD)) {
        return 0;
    }
    memcpy(&s->vtable, b, 8);
    memcpy(&s->id, b + ACTOR_ID, 4);
    memcpy(step, b + ACTOR_STEP, 4);
    memcpy(prev, b + ACTOR_NODE + NODE_PREV, 8);
    memcpy(next, b + ACTOR_NODE + NODE_NEXT, 8);
    for (int i = 0; i < 3; i++) {
        s->pos[i] = NAN;
    }
    if (whole) {
        memcpy(s->pos, b + ACTOR_POS, sizeof s->pos);
    }
    return s->vtable != 0;
}

/* the list into a set: how many, or WALK_* (nothing of it is used then) */
static int scan_walk(uint64_t mgr, int set) {
    uint32_t offset = 0, count = 0, after = 0;
    if (mgr_busy(mgr)) {
        return WALK_BUSY;
    }
    if (!game_read32(mgr + MGR_NODE_OFFSET, &offset) || offset != ACTOR_NODE) {
        return WALK_OFFSET;
    }
    if (!game_read32(mgr + MGR_LIST_COUNT, &count) || count > SCAN_MAX) {
        return WALK_TORN;
    }
    const uint64_t sentinel = mgr + MGR_LIST;
    uint64_t before = sentinel, node = game_u64(mgr + MGR_LIST_FIRST);
    scan_clear(set);
    while (node != sentinel) {
        uint32_t step = 0;
        uint64_t prev = 0, next = 0;
        Seen *s = node > ACTOR_NODE && scan_n[set] < (int)count ? scan_put(set, node - ACTOR_NODE) : NULL;
        if (!s || !scan_read(s->actor, s, &step, &prev, &next) || prev != before
            || (step != STEP_IN_WORLD && step != STEP_CALC_STOPPED)) {
            return WALK_TORN;
        }
        s->in_world = 1;
        before = node;
        node = next;
    }
    if (!game_read32(mgr + MGR_LIST_COUNT, &after) || after != count || scan_n[set] != (int)count) {
        return WALK_BUSY;
    }
    return scan_n[set];
}

/* one new to the SDK: its created() (attested, named) */
static void scan_made(Seen *s) {
    char name[SDK_NAME] = "";
    const int named = sdk->actor_name(s->actor, name) && name[0] && strlen(name) < SDK_NAME;
    scan_counts.made++;
    scan_counts.unnamed += !named;
    if (named && scan_ok) {
        s->fed = 1;
        feed->created(s->actor, name);
    }
}

/* those of the old set not in the new list: still made, kept (inactive); else destroyed() */
static void scan_left(int old, int set) {
    for (int i = 0; i < scan_n[old]; i++) {
        Seen *was = &scan_sets[old][i];
        if (was->seen) {
            continue;
        }
        Seen now = {.actor = was->actor};
        uint32_t step = 0;
        uint64_t prev = 0, next = 0;
        const int made = scan_read(was->actor, &now, &step, &prev, &next) && now.vtable == was->vtable
                      && now.id == was->id && step >= STEP_MADE && step < STEP_DELETING;
        Seen *keep = made ? scan_put(set, was->actor) : NULL;
        if (keep) {
            now.fed = was->fed;
            *keep = now;
            scan_counts.inactive++;
            continue;
        }
        scan_counts.gone++;
        if (was->fed) {
            feed->destroyed(was->actor);
        }
    }
}

/* a scan (the game's thread, no lock held): the SDK told what went and what came */
static void scan(void) {
    const int old = scan_now, set = !scan_now;
    const uint64_t start = zn_now_ns(), mgr = actor_mgr();
    const int n = mgr ? scan_walk(mgr, set) : WALK_TORN;
    scan_tried = frame;
    if (n < 0) {
        scan_counts.busy += n == WALK_BUSY;
        scan_counts.torn += n != WALK_BUSY;
        return;
    }
    for (int i = 0; i < n; i++) {
        Seen *s = &scan_sets[set][i];
        const int k = scan_find(old, s->actor);
        Seen *was = k < 0 ? NULL : &scan_sets[old][k];
        const int same = was && was->id == s->id && was->vtable == s->vtable;
        if (same) {
            was->seen = 1;
            s->seen = 1;
            s->fed = was->fed;
            scan_counts.back += !was->in_world;
        }
        scan_counts.reused += was && !same;
    }
    scan_counts.inactive = 0;
    scan_left(old, set); /* before the new: an address used again ends its old entity first */
    for (int i = 0; i < n; i++) {
        Seen *s = &scan_sets[set][i];
        if (!s->seen) {
            scan_made(s);
        }
        s->seen = 0;
    }
    scan_now = set;
    scan_frame = frame;
    scan_counts.whole++;
    scan_counts.objects = n;
    scan_counts.us = (uint32_t)((zn_now_ns() - start) / 1000);
    scan_counts.us_most = scan_counts.us > scan_counts.us_most ? scan_counts.us : scan_counts.us_most;
}

static int scan_due(void) {
    return scan_in && (!scan_counts.whole || scan_tried != scan_frame || frame - scan_frame >= SCAN_EVERY);
}

/* a tracked spawn's actor, seen in the world just now, told before its spawn_done() (not at the next scan) */
static void scan_spawned(uint64_t actor) {
    uint32_t step = 0;
    uint64_t prev = 0, next = 0;
    Seen now = {.actor = actor};
    const int k = scan_find(scan_now, actor);
    if (!scan_ok || !scan_read(actor, &now, &step, &prev, &next)) {
        return;
    }
    now.in_world = step == STEP_IN_WORLD || step == STEP_CALC_STOPPED;
    Seen *s = k < 0 ? scan_put(scan_now, actor) : &scan_sets[scan_now][k];
    if (!s || (k >= 0 && s->id == now.id && s->vtable == now.vtable)) {
        return; /* known already, or no room: the next scan */
    }
    if (k >= 0 && s->fed) {
        scan_counts.reused++;
        scan_counts.gone++;
        feed->destroyed(actor);
    }
    *s = now;
    scan_made(s);
}

/* EntitySource's pos(): as the last whole scan read it */
static int scan_pos(uint64_t actor, float *xyz) {
    const int k =
        on_game_thread() && scan_counts.whole && frame - scan_frame <= SCAN_OLD ? scan_find(scan_now, actor) : -1;
    if (k < 0) {
        return 0;
    }
    memcpy(xyz, scan_sets[scan_now][k].pos, sizeof scan_sets[scan_now][k].pos);
    return scan_sets[scan_now][k].in_world ? ENTITY_POS_WORLD : ENTITY_POS_INACTIVE;
}

static size_t scan_told(char *out, size_t n) {
    const ScanCounts *c = &scan_counts;
    return (size_t)snprintf(
        out,
        n,
        "scan in%s, no hooks: whole %llu torn %llu busy %llu, objects %d inactive %d, made %llu gone %llu reused %llu "
        "back %llu unnamed %llu, us %u most %u\nattest: verified scan %016llx\n",
        scan_ok ? " (verified)" : " (trial)",
        (unsigned long long)c->whole,
        (unsigned long long)c->torn,
        (unsigned long long)c->busy,
        c->objects,
        c->inactive,
        (unsigned long long)c->made,
        (unsigned long long)c->gone,
        (unsigned long long)c->reused,
        (unsigned long long)c->back,
        (unsigned long long)c->unnamed,
        c->us,
        c->us_most,
        (unsigned long long)scan_print
    );
}
