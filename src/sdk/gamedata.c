/* Game data by path, through the game's own getters and setters (data/names.txt game_data_*):
     "Name"                       a top-level value       "Name[3]"   a top-level array's
     "Pouch.Bow.EquipIndex"       a struct's field        "Pouch.Bow.Content[2].Life"   an array of structs' item's
   The root is the shortest prefix that is a top-level struct (game_data_struct_by_hash); each further part is a field
   (game_data_struct_field) or an array item (game_data_item_at); the last part the value's name. A path with no struct
   root is a top-level value's full name. Each part is murmur3-hashed as the game's names are. Reads go through the
   game's own readers: any thread. A write is queued: readers see it once the game's frame commits it (checked live:
   a flag set in a handler reads its old value at once, the new one a frame on). gd_enum_top and gd_uint_top read a
   top-level enum or UInt by its name's hash for the SDK's own files (quests.c). */
#include "sdk_int.h"

#include <stdlib.h>
#include <string.h>

enum {
    PARTS = 16,
    PATH = 256,
    ARRAY_SIZE = 0x18, /* a struct record's: its array's size (1: not an array) */
};

typedef struct {
    int top;       /* 1: a top-level value (hash, index); 0: the field hash of the entry e */
    uint32_t hash; /* the value's hash */
    int index;     /* a top-level array's item, or -1 */
    GDEntry e;
} Place;

/* the game's getters and setters by name (0 / NULL: unknown, or the game's word there changed) */
#define PLACES(X, F)                                                                                        \
    X(g_game_data)                                                                                          \
    F(game_data_struct_by_hash, uint64_t, (void *data, GDEntry *out, uint32_t hash))                        \
    F(game_data_struct_field, uint64_t, (void *data, GDEntry *out, const GDEntry *in, uint32_t hash))       \
    F(game_data_item_at, uint64_t, (void *data, GDEntry *out, const GDEntry *in, uint32_t hash, int index)) \
    F(game_data_int, uint64_t, (void *data, void *out, const GDEntry *e, uint32_t hash))                    \
    F(game_data_bool, uint64_t, (void *data, void *out, const GDEntry *e, uint32_t hash))                   \
    F(game_data_float, uint64_t, (void *data, void *out, const GDEntry *e, uint32_t hash))                  \
    F(game_data_enum, uint64_t, (void *data, void *out, const GDEntry *e, uint32_t hash))                   \
    F(game_data_item_name, uint64_t, (void *data, void *out, const GDEntry *e, uint32_t hash))              \
    F(game_data_int_top, uint64_t, (void *data, void *out, uint32_t hash))                                  \
    F(game_data_int_top_at, uint64_t, (void *data, void *out, uint32_t hash, int index))                    \
    F(game_data_bool_top, uint64_t, (void *data, void *out, uint32_t hash))                                 \
    F(game_data_float_top, uint64_t, (void *data, void *out, uint32_t hash))                                \
    F(game_data_enum_top, uint64_t, (void *data, void *out, uint32_t hash))                                 \
    F(game_data_uint_top, uint64_t, (void *data, void *out, uint32_t hash))                                 \
    F(game_data_string_top, uint64_t, (void *data, void *out, uint32_t hash))                               \
    F(game_data_vec3_top, uint64_t, (void *data, void *out, uint32_t hash))                                 \
    F(game_data_set_int, void, (void *data, int32_t v, const GDEntry *e, uint32_t hash))                    \
    F(game_data_set_bool, void, (void *data, int32_t v, const GDEntry *e, uint32_t hash))                   \
    F(game_data_set_enum, void, (void *data, int32_t v, const GDEntry *e, uint32_t hash))                   \
    F(game_data_set_float, void, (void *data, const GDEntry *e, uint32_t hash, float v))                    \
    F(game_data_set_string, void, (void *data, const void *v, const GDEntry *e, uint32_t hash))             \
    F(game_data_set_int_top, void, (void *data, int32_t v, uint32_t hash))                                  \
    F(game_data_set_int_top_at, void, (void *data, int32_t v, uint32_t hash, int index))                    \
    F(game_data_set_bool_top, void, (void *data, int32_t v, uint32_t hash))                                 \
    F(game_data_set_enum_top, void, (void *data, int32_t v, uint32_t hash))                                 \
    F(game_data_set_float_top, void, (void *data, uint32_t hash, float v))                                  \
    F(game_data_set_string_top, void, (void *data, const void *v, uint32_t hash))
ZN_PLACES(gd, PLACES)

void gamedata_init(const ZNHost *h) {
    (void)h;
    (void)gd_resolve(); /* a missing one: its natives answer 0 */
}

static void *game_data(void) {
    return gd.at.g_game_data ? (void *)(uintptr_t)game_u64(game_global(gd.at.g_game_data)) : NULL;
}

/* a part "Name" or "Name[3]": its name into out, its index (-1 for none) */
static int part_index(const char *part, char *out, size_t n) {
    const char *open = strchr(part, '[');
    snprintf(out, n, "%.*s", (int)(open ? open - part : (long)strlen(part)), part);
    return open ? (int)strtol(open + 1, NULL, 10) : -1;
}

/* from the root's entry through parts[from..n-2], the last part's hash into p */
static int walk(void *data, char *const *parts, int from, int n, Place *p) {
    char name[PATH];
    const GDItemFn item = gd.game_data_item_at;
    const GDFieldFn field = gd.game_data_struct_field;
    for (int i = from; i < n - 1; i++) {
        GDEntry next = {0};
        const int index = part_index(parts[i], name, sizeof name);
        if (!item || !field) {
            return 0;
        }
        const uint64_t ok = index >= 0 ? item(data, &next, &p->e, sdk_murmur3(name), index)
                                       : field(data, &next, &p->e, sdk_murmur3(name));
        if (!(ok & 1)) {
            return 0;
        }
        p->e = next;
    }
    if (part_index(parts[n - 1], name, sizeof name) >= 0) {
        return 0; /* an array's item is a part of its own (a struct field holds the array) */
    }
    p->hash = sdk_murmur3(name);
    return 1;
}

/* a path's place: its struct root and parts, or a top-level value */
static int resolve(const char *path, Place *p, void **data) {
    char copy[PATH];
    char prefix[PATH] = "";
    char *parts[PARTS];
    int n = 0;
    const GDStructFn root = gd.game_data_struct_by_hash;
    *data = game_data();
    memset(p, 0, sizeof *p);
    if (!*data || !path || !root || strlen(path) >= sizeof copy) {
        return 0;
    }
    snprintf(copy, sizeof copy, "%s", path);
    for (char *save = NULL, *w = strtok_r(copy, ".", &save); w && n < PARTS; w = strtok_r(NULL, ".", &save)) {
        parts[n++] = w;
    }
    for (int k = 0; k < n - 1 && !strchr(parts[k], '['); k++) {
        const size_t used = strlen(prefix);
        snprintf(prefix + used, sizeof prefix - used, "%s%s", k ? "." : "", parts[k]);
        if (root(*data, &p->e, sdk_murmur3(prefix)) & 1) {
            return walk(*data, parts, k + 1, n, p);
        }
    }
    char name[PATH];
    p->top = 1;
    p->index = part_index(path, name, sizeof name);
    p->hash = sdk_murmur3(name);
    return 1;
}

int gd_field(const char *path, void **data, GDEntry *e, uint32_t *hash) {
    Place p;
    if (!resolve(path, &p, data) || p.top) {
        return 0;
    }
    *e = p.e;
    *hash = p.hash;
    return 1;
}

/* a value read: the entry getter g (a struct path), or the top-level one (top, top_at: an array's item) */
static int get(const char *path, GDGetFn entry_get, GDGetTopFn top_get, GDGetTopAtFn at_get, void *out) {
    Place p;
    void *data = NULL;
    if (!resolve(path, &p, &data)) {
        return 0;
    }
    if (!p.top) {
        return entry_get && (entry_get(data, out, &p.e, p.hash) & 1);
    }
    if (p.index >= 0) {
        return at_get && (at_get(data, out, p.hash, p.index) & 1);
    }
    return top_get && (top_get(data, out, p.hash) & 1);
}

int sdk_gd_get_int(const char *path, int *value) {
    return get(path, gd.game_data_int, gd.game_data_int_top, gd.game_data_int_top_at, value);
}

int sdk_gd_get_bool(const char *path, int *value) {
    uint8_t b = 0;
    const int ok = get(path, gd.game_data_bool, gd.game_data_bool_top, NULL, &b);
    *value = ok ? b != 0 : 0;
    return ok;
}

int sdk_gd_get_float(const char *path, float *value) {
    return get(path, gd.game_data_float, gd.game_data_float_top, NULL, value);
}

int sdk_gd_get_string(const char *path, char *out) {
    const char *s = NULL;
    out[0] = 0;
    if (!get(path, gd.game_data_item_name, gd.game_data_string_top, NULL, (void *)&s) || !s) {
        return 0;
    }
    if (!zn_host->read((uint64_t)(uintptr_t)s, out, SDK_NAME - 1)) {
        out[0] = 0;
        return 0;
    }
    out[SDK_NAME - 1] = 0;
    return 1;
}

int sdk_gd_get_enum(const char *path, char *out) {
    uint32_t v = 0;
    out[0] = 0;
    return get(path, gd.game_data_enum, gd.game_data_enum_top, NULL, &v) && gd_enum_member(0, v, out, SDK_NAME);
}

/* a top-level 32-bit value by its name's hash through the getter get: 1 when there is one (out 0 when not) */
static int top_u32(GDGetTopFn get, uint32_t hash, uint32_t *out) {
    void *data = game_data();
    *out = 0;
    return data && get && (get(data, out, hash) & 1);
}

int gd_enum_top(uint32_t hash, uint32_t *out) {
    return top_u32(gd.game_data_enum_top, hash, out);
}

int gd_uint_top(uint32_t hash, uint32_t *out) {
    return top_u32(gd.game_data_uint_top, hash, out);
}

int sdk_gd_get_vec3(const char *path, float *xyz) {
    return get(path, NULL, gd.game_data_vec3_top, NULL, xyz);
}

int sdk_gd_size(const char *path) {
    void *data = game_data();
    const GDStructFn root = gd.game_data_struct_by_hash;
    GDEntry e = {0};
    uint32_t size = 0;
    if (!data || !path || !root || !(root(data, &e, sdk_murmur3(path)) & 1)
        || !zn_host->read(e.record + ARRAY_SIZE, &size, 4)) {
        return 0;
    }
    return (int)size;
}

/* a value written: the entry setter, or the top-level one; 1 when there was one to call */
static int
set_int_like(const char *path, int32_t v, GDSetIntFn entry_set, GDSetIntTopFn top_set, GDSetIntTopAtFn at_set) {
    Place p;
    void *data = NULL;
    if (!resolve(path, &p, &data)) {
        return 0;
    }
    if (!p.top && entry_set) {
        entry_set(data, v, &p.e, p.hash);
    } else if (p.top && p.index >= 0 && at_set) {
        at_set(data, v, p.hash, p.index);
    } else if (p.top && p.index < 0 && top_set) {
        top_set(data, v, p.hash);
    } else {
        return 0;
    }
    return 1;
}

int sdk_gd_set_int(const char *path, int value) {
    return set_int_like(path, value, gd.game_data_set_int, gd.game_data_set_int_top, gd.game_data_set_int_top_at);
}

int sdk_gd_set_bool(const char *path, int value) {
    return set_int_like(path, value != 0, gd.game_data_set_bool, gd.game_data_set_bool_top, NULL);
}

int sdk_gd_set_enum(const char *path, const char *member) {
    char check[SDK_NAME];
    const uint32_t h = member ? sdk_murmur3(member) : 0;
    return h && gd_enum_member(0, h, check, sizeof check)
        && set_int_like(path, (int32_t)h, gd.game_data_set_enum, gd.game_data_set_enum_top, NULL);
}

int sdk_gd_set_float(const char *path, float value) {
    Place p;
    void *data = NULL;
    if (!resolve(path, &p, &data) || (p.top && p.index >= 0)) {
        return 0;
    }
    const GDSetFloatFn entry_set = gd.game_data_set_float;
    const GDSetFloatTopFn top_set = gd.game_data_set_float_top;
    if (!p.top && entry_set) {
        entry_set(data, &p.e, p.hash, value);
    } else if (p.top && top_set) {
        top_set(data, p.hash, value);
    } else {
        return 0;
    }
    return 1;
}

int sdk_gd_set_string(const char *path, const char *value) {
    Place p;
    void *data = NULL;
    const char *v = value ? value : "";
    if (strlen(v) >= SDK_NAME || !resolve(path, &p, &data) || (p.top && p.index >= 0)) {
        return 0;
    }
    const GDSetPtrFn entry_set = gd.game_data_set_string;
    const GDSetPtrTopFn top_set = gd.game_data_set_string_top;
    if (!p.top && entry_set) {
        entry_set(data, (const void *)&v, &p.e, p.hash);
    } else if (p.top && top_set) {
        top_set(data, (const void *)&v, p.hash);
    } else {
        return 0;
    }
    return 1;
}

uint64_t gd_record(const char *path) {
    Place p;
    void *data = NULL;
    return resolve(path, &p, &data) && !p.top ? p.e.record : 0;
}
