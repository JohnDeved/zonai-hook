/* The pouch watched: each watched category (weapons, bows, shields, and any with a tag) read again the frame after the
   game's setters touch it (events.c), and once a second besides (a change made around the setters). What changed
   between two reads is the event "pouch_item" (a weapon's, bow's or shield's Name, Life, or which is equipped), and
   moves the mods' tags with their items:
     "pouch_tag"   a tagged item moved (to: its new place) or gone (to: -1, the tag dropped)
   A tag is a mod's short text on one item (pouch.tag_set): bow_fuse's fuse on a bow. It follows its item as the pouch
   is sorted, used and equipped (a weapon's, bow's or shield's: lined up with the last read in the pouch's order, every
   item claiming its own, so of two alike the shot one keeps its tag; what that leaves out, and a count's item: the same
   item, the same kind and life; else the equipped one if it was, its life used; else the only one of its kind with no
   more life), and is kept in the per-save store ("sdk", "tag.<category>.<place>.<mod>"). While a save loads (loads.c)
   nothing is read or moved; at game_loaded the slot's tags are taken from the store (those whose place still holds
   their kind of item). Reads and moves run on the game's main thread (on_frame); tag_set, tag_get and tag_index on any
   thread (the tags under a lock). */
#include "sdk_int.h"

#include <os/lock.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CATS = 12,                               /* PouchCategory's members */
    PLACES = GD_SIZE_POUCH_MATERIAL_CONTENT, /* a category's places at most */
    LIVES = 32, /* a category with lives' places lined up at most (the weapons' and shields' 20, the bows' 14) */
    TAGS = 64,  /* tags at most, all mods */
    MOD = 32,
    TAG_VALUE = SDK_NAME,
    JSON = 384,
    KEY = 48,
};

static const uint64_t POLL_NS = ZN_S(1); /* a watched category read again at least this often */

typedef struct {
    char name[SDK_NAME];
    int life; /* Life (weapons, bows, shields), else StockNum */
    int value;
    uint32_t effect; /* the effect's hash (0: none) */
} Item;

typedef struct {
    int category, index; /* index -1: a free slot */
    int equipped;        /* it was the equipped one */
    char mod[MOD], value[TAG_VALUE];
    Item item; /* as last seen */
} Tag;

typedef struct {
    os_unfair_lock lock; /* zeroed: unlocked */
    Tag t[TAGS];
} Tags; /* kept across the SDK's reloads */

typedef struct {
    Item at[PLACES];
    int n, equip, known; /* known: a read to compare with */
    int empty_seen;      /* reads in a row that found it empty after it was not */
    uint64_t read_ns;
} Seen; /* a category as last read */

typedef struct {
    int category, from, to;
    char mod[MOD], value[TAG_VALUE];
} Move;

static Tags *tags;
static Seen seen[CATS];
static _Atomic uint32_t dirty; /* categories to read at the next frame (a bit each) */

static int has_life(int c) {
    return c == POUCH_CATEGORY_WEAPON || c == POUCH_CATEGORY_BOW || c == POUCH_CATEGORY_SHIELD;
}

void pouch_dirty(int category) {
    if (category >= 0 && category < CATS) {
        atomic_fetch_or(&dirty, 1U << category);
    }
}

/* ---- reading the pouch ---- */
static int read_item(int c, int i, Item *out) {
    char effect[SDK_NAME];
    memset(out, 0, sizeof *out);
    if (!sdk_pouch_item(c, i, out->name, &out->life, effect, &out->value)) {
        return 0;
    }
    out->effect = strcmp(effect, "None") == 0 ? 0 : sdk_murmur3(effect);
    return 1;
}

/* a category's items (their count; -1 while the game data cannot be read) and the equipped one's place */
static int read_category(int c, Item *out, int *equip) {
    char cat[SDK_NAME];
    char content[SDK_PATH];
    *equip = -1;
    if (!sdk_category_name(c, cat)) {
        return -1;
    }
    snprintf(content, sizeof content, "Pouch.%s.Content", cat);
    int size = sdk_gd_size(content);
    if (size <= 0) {
        return -1;
    }
    size = size < PLACES ? size : PLACES;
    int n = 0;
    while (n < size && read_item(c, n, &out[n])) {
        n++;
    }
    *equip = has_life(c) ? sdk_pouch_equipped(c) : -1;
    if (*equip >= n) {
        *equip = -1;
    }
    return n;
}

static int same_kind(const Item *a, const Item *b) {
    return strcmp(a->name, b->name) == 0 && a->effect == b->effect && a->value == b->value;
}

/* the same item: the same kind and life (a count's: the same kind), not taken; -1 for none */
static int same_item(const Item *was, const Seen *now, const int *taken, int life) {
    for (int j = 0; j < now->n; j++) {
        if (!taken[j] && same_kind(was, &now->at[j]) && (!life || was->life == now->at[j].life)) {
            return j;
        }
    }
    return -1;
}

/* the only one of its kind with no more life, not taken; -1 for none or several */
static int only_used_one(const Item *was, const Seen *now, const int *taken) {
    int only = -1;
    int count = 0;
    for (int j = 0; j < now->n; j++) {
        if (!taken[j] && same_kind(was, &now->at[j]) && now->at[j].life <= was->life) {
            only = j;
            count++;
        }
    }
    return count == 1 ? only : -1;
}

/* where an item went that the order did not show (aligned, below): the same one, else the equipped one if it was (its
   life used), else the only one of its kind with no more life; -1 when it is gone */
static int follow(const Item *was, int was_equipped, const Seen *now, const int *taken, int life) {
    const int same = same_item(was, now, taken, life);
    const int e = now->equip;
    if (same >= 0 || !life) {
        return same;
    }
    if (was_equipped && e >= 0 && !taken[e] && same_kind(was, &now->at[e]) && now->at[e].life <= was->life) {
        return e;
    }
    return only_used_one(was, now, taken);
}

/* ---- the store: "tag.<category>.<place>.<mod>" = "<effect> <value> <name> <tag value>" ---- */
static void tag_key(const Tag *t, char *out) {
    snprintf(out, KEY, "tag.%d.%d.%s", t->category, t->index, t->mod);
}

static void store_tag(const Tag *t, int on) {
    char key[KEY];
    char line[SDK_LINE] = "";
    tag_key(t, key);
    if (on) {
        snprintf(line, sizeof line, "%u %d %s %s", t->item.effect, t->item.value, t->item.name, t->value);
    }
    (void)sdk_store_set("sdk", key, line);
}

/* ---- the events ---- */
static void emit_item(int c, int index, const char *field, const char *old, const char *now) {
    char cat[SDK_NAME];
    char json[JSON];
    if (!sdk_category_name(c, cat)) {
        return;
    }
    const int n = snprintf(
        json,
        sizeof json,
        "{\"category\": \"%s\", \"index\": %d, \"field\": \"%s\", \"old\": %s, \"new\": %s}",
        cat,
        index,
        field,
        old,
        now
    );
    zn_host->emit("pouch_item", json, (size_t)n + 1);
}

static void emit_number(int c, int index, const char *field, int old, int now) {
    char a[16];
    char b[16];
    snprintf(a, sizeof a, "%d", old);
    snprintf(b, sizeof b, "%d", now);
    emit_item(c, index, field, a, b);
}

static void emit_name(int c, int index, const char *old, const char *now) {
    char a[SDK_NAME + 2];
    char b[SDK_NAME + 2];
    snprintf(a, sizeof a, "\"%s\"", old);
    snprintf(b, sizeof b, "\"%s\"", now);
    emit_item(c, index, "Name", a, b);
}

/* one place's change: its Name (another item there), or its Life */
static void place_changed(int c, int i, const Item *a, const Item *b) {
    const char *was = a ? a->name : "";
    const char *now = b ? b->name : "";
    if (strcmp(was, now) != 0) {
        emit_name(c, i, was, now);
    } else if (a && b && a->life != b->life) {
        emit_number(c, i, "Life", a->life, b->life);
    }
}

/* what changed between two reads of a category with lives: pouch_item for each */
static void changes(int c, const Seen *was, const Seen *now) {
    const int n = was->n > now->n ? was->n : now->n;
    for (int i = 0; i < n; i++) {
        place_changed(c, i, i < was->n ? &was->at[i] : NULL, i < now->n ? &now->at[i] : NULL);
    }
    if (was->equip != now->equip) {
        emit_number(c, now->equip, "EquipIndex", was->equip, now->equip);
    }
}

static void emit_move(const Move *m) {
    char cat[SDK_NAME];
    char json[JSON];
    if (!sdk_category_name(m->category, cat)) {
        return;
    }
    const int n = snprintf(
        json,
        sizeof json,
        "{\"category\": \"%s\", \"index\": %d, \"mod\": \"%s\", \"value\": \"%s\", \"to\": %d}",
        cat,
        m->from,
        m->mod,
        m->value,
        m->to
    );
    zn_host->emit("pouch_tag", json, (size_t)n + 1);
}

/* ---- the tags moved with their items (a category just read) ---- */
static int tagged(int c) {
    int any = 0;
    os_unfair_lock_lock(&tags->lock);
    for (int k = 0; k < TAGS && !any; k++) {
        any = tags->t[k].index >= 0 && tags->t[k].category == c;
    }
    os_unfair_lock_unlock(&tags->lock);
    return any;
}

/* ---- a category with lives: the items before a read aligned with it in their order ----
   Using, wearing out, breaking, adding and equipping keep the items' order, so every item before is lined up with
   one now in that order: the most items kept (the same kind, no more life), then the most with their life, the
   equipped one still equipped, the most at their own place. Each untagged item keeps its own: two bows of one kind,
   one tagged and shot, the tag stays on the shot one (by kind and life alone it went to the other, at the life the
   shot one had). A sort does not keep the order: what the alignment leaves out is followed as before (follow). */
typedef struct {
    Item at[LIVES];
    int known[LIVES]; /* 0: nothing known of the place (no read before it, no tag on it) */
    int n, equip;
} Before;

enum {
    SAME = 1,        /* at its own place (at most LIVES of them) */
    EQUIP = 1 << 7,  /* the equipped one still equipped */
    EXACT = 1 << 8,  /* its life the same */
    MATCH = 1 << 15, /* an item kept: outweighs every other part */
};

static Before before;                  /* the main thread's (move_tags) */
static int best[LIVES + 1][LIVES + 1]; /* best[i][j]: the best alignment of before's i.. with now's j.. */

/* the items before this read (the lock held): the last read's, each tagged place's as its tag saw it last (a tag set
   since that read); 0 when a place is past LIVES */
static int before_locked(int c, const Seen *was) {
    memset(&before, 0, sizeof before);
    before.n = was->known ? was->n : 0;
    before.equip = was->known ? was->equip : -1;
    if (before.n > LIVES) {
        return 0;
    }
    for (int i = 0; i < before.n; i++) {
        before.at[i] = was->at[i];
        before.known[i] = 1;
    }
    for (int k = 0; k < TAGS; k++) {
        const Tag *t = &tags->t[k];
        if (t->index < 0 || t->category != c) {
            continue;
        }
        if (t->index >= LIVES) {
            return 0;
        }
        before.at[t->index] = t->item;
        before.known[t->index] = 1;
        before.n = t->index >= before.n ? t->index + 1 : before.n;
        before.equip = t->equipped ? t->index : before.equip;
    }
    return 1;
}

/* before's item i as now's j: its worth, -1 when it cannot be (another kind, more life) */
static int pair_worth(const Seen *now, int i, int j) {
    const Item *a = &before.at[i];
    const Item *b = &now->at[j];
    if (!before.known[i] || !same_kind(a, b) || b->life > a->life) {
        return -1;
    }
    return MATCH + (b->life == a->life ? EXACT : 0) + (i == before.equip && j == now->equip ? EQUIP : 0)
         + (i == j ? SAME : 0);
}

/* best[i][j]: before's item i as now's j (if it can be) and the best after both, or the better with one left out */
static void best_at(const Seen *now, int i, int j) {
    const int pair = i < before.n && j < now->n ? pair_worth(now, i, j) : -1;
    const int skip_one = i < before.n ? best[i + 1][j] : 0;
    const int skip_now = j < now->n ? best[i][j + 1] : 0;
    const int skip = skip_one > skip_now ? skip_one : skip_now;
    best[i][j] = pair >= 0 && pair + best[i + 1][j + 1] > skip ? pair + best[i + 1][j + 1] : skip;
}

/* before's items lined up with now's: to[i] its place now (to: -1 for each place, here or not) */
static void align(const Seen *now, int *to) {
    for (int i = before.n; i >= 0; i--) {
        for (int j = now->n; j >= 0; j--) {
            best_at(now, i, j);
        }
    }
    int i = 0;
    int j = 0;
    while (i < before.n && j < now->n) {
        const int pair = pair_worth(now, i, j);
        if (pair >= 0 && best[i][j] == pair + best[i + 1][j + 1]) {
            to[i++] = j++;
        } else if (best[i][j] == best[i + 1][j]) {
            i++;
        } else {
            j++;
        }
    }
}

/* the places before lined up with now's (the lock held; a category with lives): to[place], -1 for none (each, when
   it is not lined up: too many places), their places now taken */
static void aligned_locked(int c, const Seen *was, const Seen *now, int *to, int *taken) {
    for (int i = 0; i < PLACES; i++) {
        to[i] = -1;
    }
    if (!has_life(c) || now->n > LIVES || !before_locked(c, was)) {
        return;
    }
    align(now, to);
    for (int i = 0; i < before.n; i++) {
        taken[to[i] >= 0 ? to[i] : 0] |= to[i] >= 0;
    }
}

/* where each place's tags go (the lock held): dest[place], -2 for a place without tags */
static void dests_locked(int c, const Seen *was, const Seen *now, int *dest) {
    int taken[PLACES] = {0};
    int to[PLACES];
    aligned_locked(c, was, now, to, taken);
    for (int i = 0; i < PLACES; i++) {
        dest[i] = -2;
    }
    for (int k = 0; k < TAGS; k++) {
        const Tag *t = &tags->t[k];
        if (t->index >= 0 && t->index < PLACES && t->category == c && dest[t->index] == -2) {
            /* every tag on one item goes where the first went: where it lined up, else followed */
            const int at = to[t->index];
            const int go = at >= 0 ? at : follow(&t->item, t->equipped, now, taken, has_life(c));
            dest[t->index] = go;
            taken[go >= 0 ? go : 0] |= go >= 0;
        }
    }
}

/* each tag of category c to its item's new place (the lock held): the moves into m, how many */
static int moves_locked(int c, const Seen *was, const Seen *now, Move *m) {
    int dest[PLACES];
    int n = 0;
    dests_locked(c, was, now, dest);
    for (int k = 0; k < TAGS; k++) {
        const Tag *t = &tags->t[k];
        if (t->index < 0 || t->index >= PLACES || t->category != c || dest[t->index] == t->index) {
            continue;
        }
        m[n] = (Move){c, t->index, dest[t->index], "", ""};
        snprintf(m[n].mod, MOD, "%s", t->mod);
        snprintf(m[n].value, TAG_VALUE, "%s", t->value);
        n++;
    }
    return n;
}

static void apply_locked(int c, const Seen *now, const Move *m, int n) {
    for (int k = 0; k < TAGS; k++) {
        Tag *t = &tags->t[k];
        for (int j = 0; j < n && t->index >= 0; j++) {
            if (t->category == c && t->index == m[j].from && strcmp(t->mod, m[j].mod) == 0) {
                t->index = m[j].to; /* -1: dropped */
                break;
            }
        }
        if (t->index >= 0 && t->category == c && t->index < now->n) {
            t->item = now->at[t->index];
            t->equipped = t->index == now->equip;
        }
    }
}

static void move_tags(int c, const Seen *was, const Seen *now) {
    Move m[TAGS];
    Tag moved[TAGS];
    os_unfair_lock_lock(&tags->lock);
    const int n = moves_locked(c, was, now, m);
    for (int j = 0; j < n; j++) { /* the stored keys of the old places, before the new ones are written */
        moved[j] = (Tag){c, m[j].from, 0, "", "", {{0}, 0, 0, 0}};
        snprintf(moved[j].mod, MOD, "%s", m[j].mod);
    }
    apply_locked(c, now, m, n);
    os_unfair_lock_unlock(&tags->lock);
    for (int j = 0; j < n; j++) {
        store_tag(&moved[j], 0);
    }
    for (int j = 0; j < n; j++) {
        if (m[j].to >= 0) {
            Tag t = {c, m[j].to, 0, "", "", now->at[m[j].to]};
            snprintf(t.mod, MOD, "%s", m[j].mod);
            snprintf(t.value, TAG_VALUE, "%s", m[j].value);
            store_tag(&t, 1);
        }
        ZN_LOG("pouch: %s's tag %s moved from place %d to %d", m[j].mod, m[j].value, m[j].from, m[j].to);
        emit_move(&m[j]);
    }
}

/* A repair raises a life, which otherwise tells another item of the same kind (pair_worth, follow). The one place and
   life the campfire announces is taken as the same item once it reads so; the main thread's, forgotten after RAISE_NS.
 */
static const uint64_t RAISE_NS = ZN_S(5);

static struct {
    int on, category, index, life;
    uint64_t at;
} raised;

void pouch_raised(int category, int index, int life) {
    raised.on = has_life(category) && index >= 0 && index < LIVES;
    raised.category = category;
    raised.index = index;
    raised.life = life;
    raised.at = zn_now_ns();
}

/* the last read (and the place's tags) at the repaired life, when this read has it there */
static void raise_known(int c, Seen *was, const Seen *now) {
    const int i = raised.index;
    if (!raised.on || raised.category != c) {
        return;
    }
    if (now->read_ns - raised.at > RAISE_NS) {
        raised.on = 0;
        return;
    }
    if (!was->known || i >= was->n || i >= now->n || now->at[i].life != raised.life
        || !same_kind(&was->at[i], &now->at[i])) {
        return;
    }
    raised.on = 0;
    was->at[i].life = raised.life;
    os_unfair_lock_lock(&tags->lock);
    for (int k = 0; k < TAGS; k++) {
        Tag *t = &tags->t[k];
        if (t->index == i && t->category == c && same_kind(&t->item, &now->at[i])) {
            t->item.life = raised.life;
        }
    }
    os_unfair_lock_unlock(&tags->lock);
}

/* ---- once a frame: the dirty and due categories read, compared, their tags moved ---- */
static Seen fresh; /* the frame's read (the main thread's) */

static void look_at(int c, uint64_t now_ns) {
    Seen *was = &seen[c];
    fresh.n = read_category(c, fresh.at, &fresh.equip);
    fresh.read_ns = now_ns;
    if (fresh.n < 0) {
        return;
    }
    if (fresh.n == 0 && was->known && was->n > 0 && ++was->empty_seen < 2) {
        was->read_ns = now_ns; /* emptied: believed on the next read */
        return;
    }
    fresh.known = 1;
    fresh.empty_seen = 0;
    if (was->known && has_life(c)) {
        changes(c, was, &fresh);
    }
    raise_known(c, was, &fresh);
    if (tagged(c)) {
        move_tags(c, was, &fresh);
    }
    *was = fresh;
}

void pouch_frame(void) {
    if (sdk_loading() || !tags) {
        return;
    }
    const uint64_t now_ns = zn_now_ns();
    const uint32_t touched = atomic_exchange(&dirty, 0);
    for (int c = 0; c < CATS; c++) {
        const int watched = has_life(c) || tagged(c);
        const int due = now_ns - seen[c].read_ns >= POLL_NS;
        if (watched && ((touched >> c & 1U) || due || !seen[c].known)) {
            look_at(c, now_ns);
        }
    }
}

/* ---- the natives ---- */
static int find_locked(int c, int index, const char *mod) {
    for (int k = 0; k < TAGS; k++) {
        const Tag *t = &tags->t[k];
        if (t->index == index && t->category == c && strcmp(t->mod, mod) == 0) {
            return k;
        }
    }
    return -1;
}

static int free_locked(void) {
    for (int k = 0; k < TAGS; k++) {
        if (tags->t[k].index < 0) {
            return k;
        }
    }
    return -1;
}

/* the tag at k (-1: a new one) set to t's value ("": taken off), the lock held: 1, or 0 when there is no room */
static int put_locked(int k, const Tag *t) {
    if (k < 0 && !t->value[0]) {
        return 1; /* nothing to take off */
    }
    k = k >= 0 ? k : free_locked();
    if (k < 0) {
        return 0;
    }
    tags->t[k] = *t;
    if (!t->value[0]) {
        tags->t[k].index = -1;
    }
    return 1;
}

int sdk_pouch_tag_set(int category, int index, const char *mod, const char *value) {
    Tag t;
    if (!tags || category < 0 || category >= CATS || index < 0 || !mod || !*mod || strlen(mod) >= MOD || !value
        || sdk_loading() || !read_item(category, index, &t.item)) {
        return 0;
    }
    t.category = category;
    t.index = index;
    t.equipped = sdk_pouch_equipped(category) == index;
    snprintf(t.mod, MOD, "%s", mod);
    snprintf(t.value, TAG_VALUE, "%s", value);
    os_unfair_lock_lock(&tags->lock);
    const int ok = put_locked(find_locked(category, index, mod), &t);
    os_unfair_lock_unlock(&tags->lock);
    if (ok) {
        store_tag(&t, *value != 0);
    }
    pouch_dirty(category); /* watched from the next frame on */
    return ok;
}

int sdk_pouch_tag_get(int category, int index, const char *mod, char *out) {
    out[0] = 0;
    if (!tags || !mod) {
        return 0;
    }
    os_unfair_lock_lock(&tags->lock);
    const int k = find_locked(category, index, mod);
    if (k >= 0) {
        snprintf(out, SDK_NAME, "%s", tags->t[k].value);
    }
    os_unfair_lock_unlock(&tags->lock);
    return k >= 0;
}

int sdk_pouch_tag_index(int category, const char *mod, const char *value) {
    int index = -1;
    if (!tags || !mod) {
        return -1;
    }
    os_unfair_lock_lock(&tags->lock);
    for (int k = 0; k < TAGS && index < 0; k++) {
        const Tag *t = &tags->t[k];
        if (t->index >= 0 && t->category == category && strcmp(t->mod, mod) == 0
            && (!value || !*value || strcmp(t->value, value) == 0)) {
            index = t->index;
        }
    }
    os_unfair_lock_unlock(&tags->lock);
    return index;
}

/* ---- a load: the tags off while it loads, then the slot's from the store where their places still hold their kind
 * ---- */
void pouch_load_started(void) {
    if (!tags) {
        return;
    }
    os_unfair_lock_lock(&tags->lock);
    for (int k = 0; k < TAGS; k++) {
        tags->t[k].index = -1;
    }
    os_unfair_lock_unlock(&tags->lock);
}

/* a number at *p and the character after it: 1 (*p past them), or 0 */
static int number_then(const char **p, char after, long *v) {
    char *end = NULL;
    *v = strtol(*p, &end, 10);
    if (end == *p || *end != after) {
        return 0;
    }
    *p = end + 1;
    return 1;
}

/* "tag.<category>.<place>.<mod>" and its line ("<effect> <value> <name> <tag value>") into t: 1, or 0 */
static int parse_tag(const char *key, const char *line, Tag *t) {
    long category = -1;
    long index = -1;
    long value = 0;
    char *end = NULL;
    const char *p = key + 4;
    memset(t, 0, sizeof *t);
    if (strncmp(key, "tag.", 4) != 0 || !number_then(&p, '.', &category) || !number_then(&p, '.', &index) || !*p) {
        return 0;
    }
    snprintf(t->mod, MOD, "%s", p);
    t->item.effect = (uint32_t)strtoul(line, &end, 10);
    p = end;
    const char *space = number_then(&p, ' ', &value) ? strchr(p, ' ') : NULL;
    if (!space || space == p || space - p >= SDK_NAME || category < 0 || category >= CATS || index < 0) {
        return 0;
    }
    memcpy(t->item.name, p, (size_t)(space - p));
    t->item.value = (int)value;
    t->category = (int)category;
    t->index = (int)index;
    snprintf(t->value, TAG_VALUE, "%s", space + 1);
    return t->value[0] != 0;
}

void pouch_loaded(void) {
    StoreValue kv[TAGS];
    const int n = store_matching("sdk", "tag.", kv, TAGS);
    int restored = 0;
    pouch_load_started();
    for (int c = 0; c < CATS; c++) {
        seen[c].known = 0; /* the next read is the new pouch's first: nothing to compare */
    }
    for (int i = 0; i < n; i++) {
        Tag t;
        Item now;
        if (!parse_tag(kv[i].key, kv[i].value, &t) || !read_item(t.category, t.index, &now)
            || !same_kind(&t.item, &now)) {
            ZN_LOG("pouch: the stored tag %s no longer fits its place: dropped", kv[i].key);
            (void)sdk_store_set("sdk", kv[i].key, "");
            continue;
        }
        t.item = now;
        t.equipped = sdk_pouch_equipped(t.category) == t.index;
        os_unfair_lock_lock(&tags->lock);
        const int k = free_locked();
        if (k >= 0) {
            tags->t[k] = t;
            restored++;
        }
        os_unfair_lock_unlock(&tags->lock);
    }
    if (n) {
        ZN_LOG("pouch: %d of the slot's %d tags back on their items", restored, n);
    }
}

/* tools/zn tags: every tag */
static int answer_tags(const char *line, char *out, size_t size) {
    (void)line;
    size_t used = (size_t)snprintf(out, size, "pouch tags%s\n", sdk_loading() ? " (a save is loading)" : "");
    os_unfair_lock_lock(&tags->lock);
    for (int k = 0; k < TAGS && used < size; k++) {
        const Tag *t = &tags->t[k];
        if (t->index >= 0) {
            used += (size_t)snprintf(
                out + used,
                size - used,
                "%d %d %s: %s (%s life %d%s)\n",
                t->category,
                t->index,
                t->mod,
                t->value,
                t->item.name,
                t->item.life,
                t->equipped ? ", equipped" : ""
            );
        }
    }
    os_unfair_lock_unlock(&tags->lock);
    return 1;
}

int pouch_init(const ZNHost *h) {
    int fresh_tags = 0;
    tags = h->keep_fresh("sdk.tags", sizeof *tags, &fresh_tags);
    if (!tags) {
        return 0;
    }
    if (fresh_tags) {
        for (int k = 0; k < TAGS; k++) {
            tags->t[k].index = -1;
        }
    }
    memset(seen, 0, sizeof seen);
    atomic_store(&dirty, 0);
    h->on_request("tags", answer_tags);
    return 1;
}

/* Unlike pouch.list, leave room for every line, even at the last slot of a full material pouch. */
int sdk_pouch_material_page(int first, int *next, char *rows) {
    enum {
        PAGE = SDK_TEXT / (SDK_NAME + 16)
    };

    *next = -1;
    rows[0] = 0;
    if (sdk_loading() || first < 0 || first >= PLACES) {
        return 0;
    }
    const int size = sdk_gd_size("Pouch.Material.Content");
    if (size <= first || size > PLACES) {
        return 0;
    }
    const int end = size < first + PAGE ? size : first + PAGE;
    size_t used = 0;
    for (int i = first; i < end; i++) {
        Item item;
        if (!read_item(POUCH_CATEGORY_MATERIAL, i, &item) || item.life <= 0) {
            continue;
        }
        const int n = snprintf(rows + used, SDK_TEXT - used, "%d %s %d\n", i, item.name, item.life);
        if (n < 0 || (size_t)n >= SDK_TEXT - used) {
            rows[0] = 0;
            return 0;
        }
        used += (size_t)n;
    }
    *next = end < size ? end : -1;
    return !sdk_loading();
}

/* Older SDK v1 clients have a three-int entry here. Keep all following offsets stable. */
int sdk_reserved_legacy(int category, int index, int value) {
    (void)category;
    (void)index;
    (void)value;
    return 0;
}
