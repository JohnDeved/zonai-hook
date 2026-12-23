/* The pouch's tags and pouch_item (src/sdk/pouch.c) against a pouch of its own: a tag following its bow as an earlier
   bow goes, as the equipped one is used, as the bows are sorted, dropped when its bow breaks (and not on one empty
   read), a count's item followed by its kind, the store's keys moved with the tags, the tags off while a save loads and
   the slot's put back after it (one that no longer fits dropped). Under the address and undefined-behaviour
   sanitizers. */
#include "sdk/sdk_int.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const ZNHost *zn_host;
static int fails;
static char dir[64];
static char events[8192]; /* "name data" lines */
static int loading;

static void check(const char *what, int ok) {
    if (!ok) {
        fails++;
        (void)printf("FAIL %s\n", what);
    }
}

/* ---- the pouch here: each category's items in order, and the equipped one ---- */
typedef struct {
    const char *name;
    int life;
} Fake;

static Fake pouch[12][GD_SIZE_POUCH_MATERIAL_CONTENT];
static int capacity = 8;
static int counts[12], equipped[12] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

static void set_pouch(int c, const Fake *items, int n, int equip) {
    memcpy(pouch[c], items, sizeof *items * (size_t)n);
    counts[c] = n;
    equipped[c] = equip;
}

int sdk_pouch_item(int category, int index, char *name, int *count, char *effect, int *value) {
    name[0] = 0;
    snprintf(effect, SDK_NAME, "None");
    *value = 0;
    if (category < 0 || category >= 12 || index < 0 || index >= counts[category]) {
        return 0;
    }
    snprintf(name, SDK_NAME, "%s", pouch[category][index].name);
    *count = pouch[category][index].life;
    return 1;
}

int sdk_pouch_equipped(int category) {
    return category >= 0 && category < 12 ? equipped[category] : -1;
}

int sdk_gd_size(const char *path) {
    return strncmp(path, "Pouch.", 6) == 0 ? capacity : 0;
}

int sdk_loading(void) {
    return loading;
}

void loads_started(int slot) {
    (void)slot;
}

/* ---- the host ---- */
static void *keep_fresh(const char *key, size_t size, int *fresh) {
    (void)key;
    *fresh = 1;
    return calloc(1, size);
}

static void *keep(const char *key, size_t size) {
    int fresh = 0;
    return keep_fresh(key, size, &fresh);
}

static void data_path(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s/%s", dir, file);
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    (void)fmt;
}

static void emit(const char *name, const void *data, size_t n) {
    const size_t used = strlen(events);
    (void)n;
    snprintf(events + used, sizeof events - used, "%s %s\n", name, (const char *)data);
}

static void on_request(const char *verb, int (*fn)(const char *line, char *out, size_t n)) {
    (void)verb;
    (void)fn;
}

/* the frame after a change the setters saw */
static void frame(int category) {
    events[0] = 0;
    pouch_dirty(category);
    pouch_frame();
}

static int tag_at(int category, int index, const char *mod) {
    char v[SDK_NAME];
    return sdk_pouch_tag_get(category, index, mod, v);
}

static int stored(const char *key) {
    char v[SDK_LINE];
    return sdk_store_get("sdk", key, v);
}

/* ---- the cases ---- */
static void bows(void) {
    const int bow = POUCH_CATEGORY_BOW;
    const Fake three[] = {{"Bow_A", 10}, {"Bow_B", 20}, {"Bow_C", 30}};
    set_pouch(bow, three, 3, 2);
    frame(bow); /* the first read: nothing to compare */
    check("a first read: no events", events[0] == 0);
    check("a tag set on C", sdk_pouch_tag_set(bow, 2, "test", "on C") && tag_at(bow, 2, "test"));
    check("kept in the store", stored("tag.1.2.test"));
    const Fake two[] = {{"Bow_B", 20}, {"Bow_C", 30}};
    set_pouch(bow, two, 2, 1);
    frame(bow);
    check("A gone: the tag on C's new place", sdk_pouch_tag_index(bow, "test", "") == 1 && !tag_at(bow, 2, "test"));
    check("its store key moved", stored("tag.1.1.test") && !stored("tag.1.2.test"));
    check(
        "pouch_tag: 2 -> 1",
        strstr(events, "pouch_tag {\"category\": \"Bow\", \"index\": 2, \"mod\": \"test\"") != NULL
            && strstr(events, "\"to\": 1}") != NULL
    );
    check(
        "pouch_item: the names moved up",
        strstr(events, "\"index\": 0, \"field\": \"Name\", \"old\": \"Bow_A\", \"new\": \"Bow_B\"") != NULL
    );
    check(
        "pouch_item: the equipped one's place",
        strstr(events, "\"field\": \"EquipIndex\", \"old\": 2, \"new\": 1") != NULL
    );
    const Fake used[] = {{"Bow_B", 20}, {"Bow_C", 29}};
    set_pouch(bow, used, 2, 1);
    frame(bow);
    check(
        "the equipped C used: the tag stays",
        sdk_pouch_tag_index(bow, "test", "on C") == 1 && !strstr(events, "pouch_tag")
    );
    check(
        "pouch_item: its life",
        strstr(events, "\"index\": 1, \"field\": \"Life\", \"old\": 30, \"new\": 29") != NULL
    );
    const Fake sorted[] = {{"Bow_C", 40}, {"Bow_C", 29}, {"Bow_B", 20}};
    set_pouch(bow, sorted, 3, 1);
    frame(bow);
    check("sorted, another C before it: the tag on its own C", sdk_pouch_tag_index(bow, "test", "") == 1);
    const Fake moved[] = {{"Bow_C", 29}, {"Bow_C", 40}, {"Bow_B", 20}};
    set_pouch(bow, moved, 3, 0);
    frame(bow);
    check("sorted again: on its C (the same life)", sdk_pouch_tag_index(bow, "test", "") == 0);
    const Fake broke[] = {{"Bow_C", 40}, {"Bow_B", 20}};
    set_pouch(bow, broke, 2, -1);
    frame(bow);
    check("its C broke: the tag dropped", sdk_pouch_tag_index(bow, "test", "") == -1 && strstr(events, "\"to\": -1}"));
    check("and its store key", !stored("tag.1.0.test"));
}

static void empty_read(void) {
    const int bow = POUCH_CATEGORY_BOW;
    const Fake one[] = {{"Bow_D", 12}};
    set_pouch(bow, one, 1, 0);
    frame(bow);
    check("a tag on D", sdk_pouch_tag_set(bow, 0, "test", "on D"));
    set_pouch(bow, one, 0, -1);
    frame(bow);
    check("one empty read: the tag kept", sdk_pouch_tag_index(bow, "test", "") == 0);
    frame(bow);
    check("two: believed, the tag dropped", sdk_pouch_tag_index(bow, "test", "") == -1);
}

static void counted(void) {
    const int mat = POUCH_CATEGORY_MATERIAL;
    const Fake items[] = {{"Item_A", 5}, {"Item_B", 2}};
    set_pouch(mat, items, 2, -1);
    char rows[SDK_TEXT];
    int next = 0;
    check(
        "material stock",
        sdk_pouch_material_page(0, &next, rows) && next == -1 && strcmp(rows, "0 Item_A 5\n1 Item_B 2\n") == 0
    );
    loading = 1;
    check("no stock during load", !sdk_pouch_material_page(0, &next, rows) && !rows[0]);
    loading = 0;
    check("no invalid slot", !sdk_pouch_material_page(-1, &next, rows) && !sdk_pouch_material_page(8, &next, rows));
    capacity = GD_SIZE_POUCH_MATERIAL_CONTENT;
    counts[mat] = capacity;
    for (int i = 0; i < capacity; i++) {
        pouch[mat][i] = (Fake){"Item_Enemy_100", i == 2 ? 0 : 999};
    }
    int lines = 0;
    next = 0;
    do {
        const int first = next;
        if (!sdk_pouch_material_page(first, &next, rows) || (next != -1 && next <= first)) {
            check("material page advances", 0);
            break;
        }
        for (const char *r = rows; *r; r++) {
            lines += *r == '\n';
        }
    } while (next >= 0);
    check("full pouch, gap and final slot", lines == capacity - 1 && strstr(rows, "254 Item_Enemy_100 999\n"));
    capacity = 8;
    set_pouch(mat, items, 2, -1);
    check("a tag on a material", sdk_pouch_tag_set(mat, 1, "test", "on B"));
    frame(mat);
    const Fake fewer[] = {{"Item_C", 1}, {"Item_A", 5}, {"Item_B", 1}};
    set_pouch(mat, fewer, 3, -1);
    frame(mat);
    check("a count's item followed by its kind", sdk_pouch_tag_index(mat, "test", "on B") == 2);
    check("no pouch_item for counts", !strstr(events, "pouch_item"));
    check("tag_get, another mod's: none", !tag_at(mat, 2, "other") && tag_at(mat, 2, "test"));
    check("taken off", sdk_pouch_tag_set(mat, 2, "test", "") && sdk_pouch_tag_index(mat, "test", "") == -1);
}

static void load(void) {
    const int bow = POUCH_CATEGORY_BOW;
    const Fake before[] = {{"Bow_E", 15}, {"Bow_F", 25}};
    set_pouch(bow, before, 2, 0);
    frame(bow);
    check("a tag on F", sdk_pouch_tag_set(bow, 1, "test", "on F"));
    check("one on E", sdk_pouch_tag_set(bow, 0, "keep", "on E"));
    pouch_load_started();
    loading = 1;
    check("off while a save loads", sdk_pouch_tag_index(bow, "test", "") == -1 && !sdk_pouch_tag_set(bow, 0, "x", "y"));
    const Fake after[] = {{"Bow_E", 15}, {"Bow_G", 25}};
    set_pouch(bow, after, 2, 0);
    frame(bow);
    check("nothing read while it loads", events[0] == 0);
    loading = 0;
    pouch_loaded();
    check("the slot's tag back on its bow", sdk_pouch_tag_index(bow, "keep", "on E") == 0);
    check(
        "one whose place holds another bow dropped",
        sdk_pouch_tag_index(bow, "test", "") == -1 && !stored("tag.1.1.test")
    );
}

/* ---- twins: bows of one kind (one name, the same life when new), a tag on one kept on that bow ---- */
enum {
    TWINS = 4, /* a step's bows at most */
};

/* a story's step: the bows read the frame after it, the tags then. A step with a story's name starts one: its bows
   read twice, then the tags set where it expects them (Fire, then Ice) and read the frame after */
typedef struct {
    const char *story; /* NULL: the story goes on */
    const char *what;
    Fake bows[TWINS]; /* {NULL}: the pouch's end */
    int equip;
    int fire, ice; /* where the tags "Fire" and "Ice" are after it (-1: dropped or none) */
} Step;

#define TWIN(life)  {"Bow_Twin", (life)}
#define OTHER(life) {"Bow_Other", (life)}

static const Step STORIES[] = {
    {"the fused first, shot", "set", {TWIN(20), TWIN(20)}, 0, 0, -1},
    {NULL, "shot: the twin has the life it had", {TWIN(19), TWIN(20)}, 0, 0, -1},
    {NULL, "shot again", {TWIN(18), TWIN(20)}, 0, 0, -1},
    {"the fused second, shot", "set", {TWIN(20), TWIN(20)}, 1, 1, -1},
    {NULL, "shot", {TWIN(20), TWIN(19)}, 1, 1, -1},
    {"the fused among two unfused, shot", "set", {TWIN(20), TWIN(20), TWIN(20)}, 1, 1, -1},
    {NULL, "shot", {TWIN(20), TWIN(19), TWIN(20)}, 1, 1, -1},
    {"the fused wearing past the twin's life", "set", {TWIN(12), TWIN(10)}, 0, 0, -1},
    {NULL, "shot to 11", {TWIN(11), TWIN(10)}, 0, 0, -1},
    {NULL, "shot to 10, the twin's", {TWIN(10), TWIN(10)}, 0, 0, -1},
    {NULL, "shot to 9", {TWIN(9), TWIN(10)}, 0, 0, -1},
    {"the fused second wearing past the first's life", "set", {TWIN(10), TWIN(12)}, 1, 1, -1},
    {NULL, "shot to 11", {TWIN(10), TWIN(11)}, 1, 1, -1},
    {NULL, "shot to 10", {TWIN(10), TWIN(10)}, 1, 1, -1},
    {NULL, "shot to 9", {TWIN(10), TWIN(9)}, 1, 1, -1},
    {"two fuses, Fire first", "set", {TWIN(20), TWIN(20)}, 0, 0, 1},
    {NULL, "Fire's shot", {TWIN(19), TWIN(20)}, 0, 0, 1},
    {NULL, "Ice's equipped", {TWIN(19), TWIN(20)}, 1, 0, 1},
    {NULL, "Ice's shot to Fire's life", {TWIN(19), TWIN(19)}, 1, 0, 1},
    {NULL, "Ice's shot again", {TWIN(19), TWIN(18)}, 1, 0, 1},
    {"two fuses, Fire second", "set", {TWIN(20), TWIN(20)}, 1, 1, 0},
    {NULL, "Fire's shot", {TWIN(20), TWIN(19)}, 1, 1, 0},
    {NULL, "Ice's equipped", {TWIN(20), TWIN(19)}, 0, 1, 0},
    {NULL, "Ice's shot to Fire's life", {TWIN(19), TWIN(19)}, 0, 1, 0},
    {"an unfused twin equipped on purpose", "set", {TWIN(20), TWIN(20)}, 0, 0, -1},
    {NULL, "the twin equipped: the fuse stays on its bow", {TWIN(20), TWIN(20)}, 1, 0, -1},
    {NULL, "the twin shot", {TWIN(20), TWIN(19)}, 1, 0, -1},
    {NULL, "the fused equipped again", {TWIN(20), TWIN(19)}, 0, 0, -1},
    {NULL, "the fused shot to the twin's life", {TWIN(19), TWIN(19)}, 0, 0, -1},
    {"the fused first breaks", "set", {TWIN(1), TWIN(20)}, 0, 0, -1},
    {NULL, "broken: the fuse gone, not on the twin", {TWIN(20)}, -1, -1, -1},
    {"the fused second breaks", "set", {TWIN(20), TWIN(1)}, 1, 1, -1},
    {NULL, "broken: the fuse gone, not on the twin", {TWIN(20)}, -1, -1, -1},
    {"the unfused twin breaks", "set", {TWIN(20), TWIN(1)}, 1, 0, -1},
    {NULL, "broken: the fuse kept", {TWIN(20)}, -1, 0, -1},
    {"a bow before the twins breaks, the fused first", "set", {OTHER(1), TWIN(20), TWIN(20)}, 0, 1, -1},
    {NULL, "the twins moved up", {TWIN(20), TWIN(20)}, -1, 0, -1},
    {"a bow before the twins breaks, the fused second", "set", {OTHER(1), TWIN(20), TWIN(20)}, 0, 2, -1},
    {NULL, "the twins moved up", {TWIN(20), TWIN(20)}, -1, 1, -1},
    {"sorted, the fused twin after the other", "set", {TWIN(20), OTHER(30), TWIN(20)}, 2, 2, -1},
    {NULL, "the other first: the twins in their order", {OTHER(30), TWIN(20), TWIN(20)}, 2, 2, -1},
    {"sorted, the twins first, unequipped", "set", {OTHER(30), TWIN(20), TWIN(20)}, 0, 2, -1},
    {NULL, "the twins first, in their order", {TWIN(20), TWIN(20), OTHER(30)}, 2, 1, -1},
};

static int step_bows(const Step *s) {
    int n = 0;
    while (n < TWINS && s->bows[n].name) {
        n++;
    }
    return n;
}

/* a story's start: no tags (none stored), its bows read twice (nothing changed the second time), its tags set */
static void story_start(const Step *s) {
    char key[32];
    pouch_load_started();
    for (int i = 0; i < TWINS; i++) {
        snprintf(key, sizeof key, "tag.1.%d.twin", i);
        (void)sdk_store_set("sdk", key, "");
    }
    set_pouch(POUCH_CATEGORY_BOW, s->bows, step_bows(s), s->equip);
    frame(POUCH_CATEGORY_BOW);
    frame(POUCH_CATEGORY_BOW);
    check(s->story, s->fire < 0 || sdk_pouch_tag_set(POUCH_CATEGORY_BOW, s->fire, "twin", "Fire"));
    check(s->story, s->ice < 0 || sdk_pouch_tag_set(POUCH_CATEGORY_BOW, s->ice, "twin", "Ice"));
}

/* each step's bows read (the frame after the change), the tags where it says */
static void twins(void) {
    const char *story = "";
    char what[160];
    for (size_t k = 0; k < sizeof STORIES / sizeof STORIES[0]; k++) {
        const Step *s = &STORIES[k];
        if (s->story) {
            story = s->story;
            story_start(s);
        }
        set_pouch(POUCH_CATEGORY_BOW, s->bows, step_bows(s), s->equip);
        frame(POUCH_CATEGORY_BOW);
        const int fire = sdk_pouch_tag_index(POUCH_CATEGORY_BOW, "twin", "Fire");
        const int ice = sdk_pouch_tag_index(POUCH_CATEGORY_BOW, "twin", "Ice");
        snprintf(what, sizeof what, "twins, %s: %s (Fire at %d, Ice at %d)", story, s->what, fire, ice);
        check(what, fire == s->fire && ice == s->ice);
    }
}

/* a save loaded with a fuse on one of two twins: back on that one, and kept there as it is shot */
static void twins_loaded(void) {
    const int bow = POUCH_CATEGORY_BOW;
    for (int place = 0; place < 2; place++) {
        const Step full = {"loaded", "set", {TWIN(20), TWIN(20)}, place, place, -1};
        Fake shot[] = {TWIN(20), TWIN(20)};
        story_start(&full);
        frame(bow);
        pouch_load_started();
        loading = 1;
        frame(bow);
        loading = 0;
        pouch_loaded();
        frame(bow);
        check("twins, loaded: the tag back on its twin", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
        shot[place].life = 19;
        set_pouch(bow, shot, 2, place);
        frame(bow);
        check("twins, loaded: its twin shot, the tag stays", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
    }
}

/* a bow repaired (the campfire's Repair Gear): its life goes up, which only pouch_raised may explain. The tag stays on
   the repaired bow even when its twin now looks the same, and an unexplained rise is still another bow */
static void repaired(void) {
    const int bow = POUCH_CATEGORY_BOW;
    for (int place = 0; place < 2; place++) {
        for (int equip = 0; equip < 2; equip++) {
            const Step worn = {"repaired", "set", {TWIN(place ? 20 : 7), TWIN(place ? 7 : 20)}, equip, place, -1};
            const Fake whole[] = {TWIN(20), TWIN(20)};
            story_start(&worn);
            frame(bow);
            pouch_raised(bow, place, 20);
            frame(bow); /* the change not to be read yet */
            check("repaired: not read yet, the tag stays", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
            set_pouch(bow, whole, 2, equip);
            frame(bow);
            check("repaired: the tag stays on its bow", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
            check(
                "repaired: pouch_item says so",
                strstr(events, "\"field\": \"Life\", \"old\": 7, \"new\": 20") != NULL
            );
            frame(bow);
            check("repaired: and stays", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
        }
    }
    /* a repair taken back: the life rises, is seen, and falls again; the tag never leaves its bow */
    for (int place = 0; place < 2; place++) {
        const Step before_ = {"taken back", "set", {TWIN(7), TWIN(7)}, 1 - place, place, -1};
        Fake now[] = {TWIN(7), TWIN(7)};
        story_start(&before_);
        frame(bow);
        pouch_raised(bow, place, 20);
        now[place].life = 20;
        set_pouch(bow, now, 2, 1 - place);
        frame(bow);
        check("taken back: on it while repaired", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
        now[place].life = 7;
        set_pouch(bow, now, 2, 1 - place);
        frame(bow);
        check("taken back: still on it", sdk_pouch_tag_index(bow, "twin", "Fire") == place);
        check("taken back: stored there", stored(place ? "tag.1.1.twin" : "tag.1.0.twin"));
    }
    const Step worn = {"unexplained", "set", {TWIN(7)}, 0, 0, -1};
    const Fake other[] = {TWIN(20)};
    story_start(&worn);
    frame(bow);
    pouch_raised(bow, 0, 19); /* another life than the one read */
    set_pouch(bow, other, 1, 0);
    frame(bow);
    check("another rise is another bow: the tag dropped", sdk_pouch_tag_index(bow, "twin", "Fire") == -1);
}

int main(void) {
    static ZNHost h;
    snprintf(dir, sizeof dir, "/tmp/pouch_test.%d", (int)getpid());
    if (mkdir(dir, 0700) != 0) {
        return 1;
    }
    h.size = sizeof h;
    h.keep = keep;
    h.keep_fresh = keep_fresh;
    h.data_path = data_path;
    h.log = say;
    h.emit = emit;
    h.on_request = on_request;
    zn_host = &h;
    char path[128];
    snprintf(path, sizeof path, "%s/enums.txt", dir);
    FILE *f = fopen(path, "w");
    if (f) {
        (void)fprintf(f, "E PouchCategory Weapon=0 Bow=1 Arrow=2 Shield=3 Armor=4 Material=5 Food=6 SpecialParts=7 ");
        (void)fprintf(f, "KeyItem=8 Rupee=9 Grain=10 SpecialPower=11\n");
        (void)fclose(f);
    }
    check("the enums", enums_load(path) == 1);
    check("the store", store_init(&h));
    check("the tags", pouch_init(&h));
    bows();
    empty_read();
    counted();
    load();
    twins();
    twins_loaded();
    repaired();
    (void)remove(path);
    (void)rmdir(dir);
    (void)printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
