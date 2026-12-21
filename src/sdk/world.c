/* The natives on the game's own functions (data/names.txt): the pouch's items (game data paths, gamedata.c) and its
   calls, the player's equipment, an actor's position, spawning actors, localized text. */
#include "sdk_int.h"
#include "spawn.h"

#include <stdatomic.h>
#include <string.h>

enum {
    TAG = 0x0e,     /* a message's tag: TAG, group, type, size, size bytes */
    TAG_END = 0x0f, /* a tag's end: TAG_END, group, type */
    TAG_UNITS = 4,
    TAG_END_UNITS = 3,
    MSG_UNITS = 2048, /* a message's UTF-16 units read at most */
    PATH = 128,
};

typedef struct {
    uint64_t text; /* const char16_t * into the loaded message file */
    uint32_t len;  /* its units (the game's own "not found" texts: with their NUL) */
    uint32_t pad;
    int64_t attr;
} MsgText;

/* the game's places (AAPCS64's stack arguments are 8-byte slots: actor_request_create's as 64 bits) */
#define PLACES(X, F)                                                                           \
    X(g_pouch_mgr)                                                                             \
    X(g_actor_creator)                                                                         \
    F(pouch_cursor_item, uint64_t, (void *mgr, int *category, int *index))                     \
    F(pouch_count_by_name, int, (void *mgr, const char **name, int))                           \
    F(pouch_use, uint64_t, (void *mgr, int index, int category))                               \
    F(pouch_can_remove_by_name, int, (void *mgr, const char **name, int n, int, int))          \
    F(pouch_remove_by_name, void, (void *mgr, const char **name, int n, int, int reason, int)) \
    F(pouch_destroy_attachment, void, (void *mgr, uint32_t category, int index))               \
    F(equipment_nocked_arrow, uint64_t, (uint64_t user))                                       \
    F(msg_get, uint64_t, (void *out, const char **file, const char **label))                   \
    F(actor_request_create,                                                                    \
      uint64_t,                                                                                \
      (uint64_t creator,                                                                       \
       const char **name,                                                                      \
       void *arg,                                                                              \
       void **handle,                                                                          \
       uint64_t priority,                                                                      \
       uint64_t res,                                                                           \
       uint64_t info,                                                                          \
       uint64_t x7,                                                                            \
       uint64_t flag,                                                                          \
       uint32_t *err,                                                                          \
       void **res_out))
ZN_PLACES(world, PLACES)

void world_init(const ZNHost *h) {
    (void)h;
    (void)world_resolve(); /* a missing one: its natives answer 0 */
}

static void *pouch_mgr(void) {
    return world.at.g_pouch_mgr ? (void *)(uintptr_t)game_u64(game_global(world.at.g_pouch_mgr)) : NULL;
}

/* "Pouch.<Category>.Content" (out PATH bytes): 1, or 0 for a category the enums do not name */
static int content_path(int category, char *out) {
    char cat[SDK_NAME];
    if (!sdk_category_name(category, cat)) {
        return 0;
    }
    snprintf(out, PATH, "Pouch.%s.Content", cat);
    return 1;
}

/* the item at index i of a category's Content: 1 (its fields set), or 0 for an empty place */
static int item_at(const char *content, int i, char *name, int *count, char *effect, int *value) {
    char path[PATH * 2];
    snprintf(path, sizeof path, "%s[%d].Name", content, i);
    *count = *value = 0;
    snprintf(effect, SDK_NAME, "None");
    if (!sdk_gd_get_string(path, name) || !name[0]) {
        return 0;
    }
    snprintf(path, sizeof path, "%s[%d].StockNum", content, i);
    if (!sdk_gd_get_int(path, count)) {
        snprintf(path, sizeof path, "%s[%d].Life", content, i);
        (void)sdk_gd_get_int(path, count);
    }
    snprintf(path, sizeof path, "%s[%d].Effect.Type", content, i);
    if (sdk_gd_get_enum(path, effect) && strcmp(effect, "None") != 0) {
        snprintf(path, sizeof path, "%s[%d].Effect.Value", content, i);
        (void)sdk_gd_get_int(path, value);
    }
    return 1;
}

/* one item's line: "index name count [effect value]": its length, 0 for an empty place */
static size_t item_line(const char *content, int i, char *out, size_t n) {
    char name[SDK_NAME];
    char effect[SDK_NAME];
    int count = 0;
    int value = 0;
    if (!item_at(content, i, name, &count, effect, &value)) {
        return 0;
    }
    if (strcmp(effect, "None") != 0) {
        return (size_t)snprintf(out, n, "%d %s %d %s %d\n", i, name, count, effect, value);
    }
    return (size_t)snprintf(out, n, "%d %s %d\n", i, name, count);
}

int sdk_pouch_item(int category, int index, char *name, int *count, char *effect, int *value) {
    char content[PATH];
    name[0] = 0;
    return content_path(category, content) && index >= 0 && item_at(content, index, name, count, effect, value);
}

int sdk_pouch_index(int category, const char *item) {
    char content[PATH];
    if (!item || !content_path(category, content)) {
        return -1;
    }
    const int size = sdk_gd_size(content);
    for (int i = 0; i < size; i++) {
        char path[PATH * 2];
        char name[SDK_NAME];
        snprintf(path, sizeof path, "%s[%d].Name", content, i);
        if (sdk_gd_get_string(path, name) && strcmp(name, item) == 0) {
            return i;
        }
    }
    return -1;
}

int sdk_pouch_count_now(const char *item) {
    void *mgr = pouch_mgr();
    return mgr && world.pouch_count_by_name && item ? world.pouch_count_by_name(mgr, &item, 0) : 0;
}

static _Atomic uint64_t player_now;  /* the player's actor at the last frame */
static _Atomic uint64_t player_user; /* its EquipmentUser */

void world_frame(void) {
    const uint64_t player = sdk_player_actor();
    atomic_store_explicit(&player_now, player, memory_order_relaxed);
    atomic_store_explicit(&player_user, player ? game_equip_user(player) : 0, memory_order_relaxed);
}

uint64_t sdk_player_nocked_arrow(void) {
    const uint64_t user = sdk_player_equip_user();
    return user && world.equipment_nocked_arrow ? game_link_actor(world.equipment_nocked_arrow(user)) : 0;
}

int sdk_actor_arrow_material(uint64_t arrow, char *out) {
    return game_arrow_material(arrow, out, SDK_NAME);
}

uint64_t sdk_player_now(void) {
    return atomic_load_explicit(&player_now, memory_order_relaxed);
}

uint64_t sdk_player_equip_user(void) {
    return atomic_load_explicit(&player_user, memory_order_relaxed);
}

uint64_t sdk_gd_record(const char *path) {
    return gd_record(path);
}

int sdk_pouch_list(int category, char *out) {
    char content[PATH];
    out[0] = 0;
    if (!content_path(category, content)) {
        return 0;
    }
    const int size = sdk_gd_size(content);
    size_t used = 0;
    int count = 0;
    for (int i = 0; i < size && used < SDK_TEXT; i++) {
        const size_t len = item_line(content, i, out + used, SDK_TEXT - used);
        used += len;
        count += len > 0;
    }
    return count;
}

int sdk_pouch_equipped(int category) {
    char cat[SDK_NAME];
    char path[PATH];
    int index = -1;
    if (!sdk_category_name(category, cat)) {
        return -1;
    }
    snprintf(path, sizeof path, "Pouch.%s.EquipIndex", cat);
    return sdk_gd_get_int(path, &index) ? index : -1;
}

int sdk_pouch_use(int category, int index) {
    void *mgr = pouch_mgr();
    if (!mgr || !world.pouch_use || index < 0) {
        return 0;
    }
    (void)world.pouch_use(mgr, index, category);
    return 1;
}

int sdk_pouch_remove(const char *item, int n, int reason) {
    void *mgr = pouch_mgr();
    if (!mgr || !world.pouch_can_remove_by_name || !world.pouch_remove_by_name || !item || n <= 0
        || !world.pouch_can_remove_by_name(mgr, &item, n, 0, 1)) {
        return 0;
    }
    world.pouch_remove_by_name(mgr, &item, n, 1, reason, 0);
    return 1;
}

int sdk_pouch_destroy_attachment(int category, int index) {
    void *mgr = pouch_mgr();
    if (!mgr || !world.pouch_destroy_attachment || index < 0) {
        return 0;
    }
    world.pouch_destroy_attachment(mgr, (uint32_t)category, index);
    return 1;
}

int sdk_pouch_cursor(char *out) {
    void *mgr = pouch_mgr();
    uint64_t (*const cursor)(void *, int *, int *) = world.pouch_cursor_item;
    int category = -1;
    int index = -1;
    char cat[SDK_NAME];
    out[0] = 0;
    if (!mgr || !cursor) {
        return 0;
    }
    (void)cursor(mgr, &category, &index);
    if (index < 0 || !sdk_category_name(category, cat)) {
        return 0;
    }
    snprintf(out, SDK_NAME, "%s %d", cat, index);
    return 1;
}

uint64_t sdk_player_equipped(int slot) {
    const uint64_t player = sdk_player_actor();
    return player ? game_equipped(game_equip_user(player), (enum DynamicEquipmentSlot)slot) : 0;
}

int sdk_actor_pos(uint64_t actor, float *xyz) {
    Call *k = actor ? call_begin("QueryActorGetPosition") : NULL;
    const int ok = k && call_run(k, actor) && call_get_vec3(k, "Position", xyz);
    call_end(k);
    return ok;
}

int sdk_actor_spawn(const char *name, const float *xyz) {
    uint8_t arg[CREATE_ARG] = {0};
    const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float scale[3] = {1, 1, 1};
    const uint64_t label = (uint64_t)(uintptr_t)""; /* const char *: none */
    const uint32_t valid = CREATE_HAS_ALL;
    uint32_t err = 0;
    __typeof__(world.actor_request_create) create = world.actor_request_create;
    const uint64_t creator = game_global(world.at.g_actor_creator);
    if (!create || !creator || !name || !name[0] || !sdk_player_actor()) {
        return 0;
    }
    memcpy(arg, xyz, 12);
    memcpy(arg + CREATE_ROT, rot, sizeof rot);
    memcpy(arg + CREATE_SCALE, scale, sizeof scale);
    memcpy(arg + CREATE_LABEL, &label, 8);
    arg[CREATE_IS_SLEEP] = 1;
    memset(arg + CREATE_FLAGS, 1, 4);
    memcpy(arg + CREATE_VALID, &valid, 4);
    const uint64_t ok = create(creator, &name, arg, NULL, PRIORITY, 0, 0, 0, 0, &err, NULL);
    if (!(ok & 1)) {
        ZN_LOG("actor.spawn %s: the game said no (%u)", name, err);
    }
    return (int)(ok & 1);
}

int sdk_actor_spawn_awake(const char *name, const float *xyz) {
    uint8_t arg[CREATE_ARG];
    float player[3];
    if (!spawn_type(name) || sdk_loading() || !sdk_player_actor() || !sdk_player_pos(player)
        || !spawn_arg(arg, xyz, player)) {
        return 0;
    }
    uint32_t err = 0;
    __typeof__(world.actor_request_create) create = world.actor_request_create;
    const uint64_t creator = game_global(world.at.g_actor_creator);
    if (!create || !creator || sdk_loading()) {
        return 0;
    }
    const uint64_t ok = create(creator, &name, arg, NULL, PRIORITY, 0, 0, 0, 0, &err, NULL);
    if (!(ok & 1)) {
        ZN_LOG("actor.spawn_awake %s: the game said no (%u)", name, err);
    }
    return (int)(ok & 1);
}

/* a code point as UTF-8 into out (4 bytes free): its length */
static size_t put_utf8(uint32_t c, char *out) {
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(0xc0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3f));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(0xe0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3f));
        out[2] = (char)(0x80 | (c & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | (c >> 18));
    out[1] = (char)(0x80 | ((c >> 12) & 0x3f));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3f));
    out[3] = (char)(0x80 | (c & 0x3f));
    return 4;
}

/* the units a tag at s[i] takes (0: not a tag) */
static size_t tag_units(const uint16_t *s, size_t i, size_t n) {
    if (s[i] == TAG) {
        return TAG_UNITS + (i + 3 < n ? (s[i + 3] + 1U) / 2U : 0);
    }
    return s[i] == TAG_END ? TAG_END_UNITS : 0;
}

/* UTF-16 (n units) into UTF-8 without the message's tags: its length */
static size_t utf8_untagged(const uint16_t *s, size_t n, char *out, size_t size) {
    size_t used = 0;
    for (size_t i = 0; i < n && s[i] && used + 4 < size;) {
        const size_t tag = tag_units(s, i, n);
        if (tag) {
            i += tag;
            continue;
        }
        uint32_t c = s[i++];
        const int pair = c >= 0xd800 && c < 0xdc00 && i < n && s[i] >= 0xdc00 && s[i] < 0xe000;
        if (pair) {
            c = 0x10000 + ((c - 0xd800) << 10) + (s[i++] - 0xdc00U);
        }
        used += put_utf8(c, out + used);
    }
    out[used] = 0;
    return used;
}

int sdk_msg_text(const char *file, const char *label, char *out) {
    static uint16_t units[MSG_UNITS];
    MsgText o = {0, 0, 0, -1};
    uint64_t (*const get)(void *, const char **, const char **) = world.msg_get;
    out[0] = 0;
    if (!get || !file || !label || !(get(&o, &file, &label) & 1) || !o.text || o.len < 1) {
        return 0;
    }
    const size_t n = o.len < MSG_UNITS ? o.len : MSG_UNITS; /* its units (a NUL ends it too) */
    if (!zn_host->read(o.text, units, n * 2)) {
        return 0;
    }
    (void)utf8_untagged(units, n, out, SDK_TEXT);
    return 1;
}
