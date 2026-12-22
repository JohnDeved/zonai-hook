/* The SDK for mod libraries (sdk.dylib: src/sdk): the game's natives and its script nodes, as the surface "sdk".
     const SDK *sdk = sdk_use(h);          (in a mod's install; the table is valid for good)
     int n = sdk->pouch_count("Item_Enemy_18");
   Every entry runs game code: call it on the game's main thread (h->on_frame, h->on_game_thread). While sdk.dylib is
   out every entry returns 0. The list is natives.def; tools/zn call <area.name> ... and tools/zn natives use it too. */
#pragma once
#include <zonai/zonai.h>

#include <stdarg.h>

#define SDK_VERSION 1

enum {
    SDK_NAME = 64,   /* an S out: a name */
    SDK_LINE = 256,  /* an L out: a stored value */
    SDK_TEXT = 4096, /* a T out: a node's outputs */
};

typedef struct SDK {
#define NATIVE(area, name, ret, params, sig, doc) ret(*area##_##name) params; /* NOLINT(bugprone-macro-parentheses) */
#include "natives.def"
#undef NATIVE
} SDK;

static inline const SDK *sdk_use(const ZNHost *h) {
    return (const SDK *)h->use("sdk", SDK_VERSION);
}

/* Game data and the store with their paths and keys formatted: sdk_gd_intf(sdk, &v, "Pouch.Bow.Content[%d].Life", i) */
enum {
    SDK_PATH = 256,
};

static inline int sdk_gd_intf(const SDK *sdk, int *v, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static inline int sdk_gd_stringf(const SDK *sdk, char *out, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static inline int sdk_gd_enumf(const SDK *sdk, char *out, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static inline int sdk_store_getf(const SDK *sdk, const char *mod, char *out, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
static inline int sdk_store_setf(const SDK *sdk, const char *mod, const char *value, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

#define SDK_FORMATTED(path, fmt)                       \
    char path[SDK_PATH];                               \
    do {                                               \
        va_list ap_ = NULL;                            \
        va_start(ap_, fmt);                            \
        (void)vsnprintf(path, sizeof(path), fmt, ap_); \
        va_end(ap_);                                   \
    } while (0)

static inline int sdk_gd_intf(const SDK *sdk, int *v, const char *fmt, ...) {
    SDK_FORMATTED(path, fmt);
    return sdk->gd_get_int(path, v);
}

static inline int sdk_gd_stringf(const SDK *sdk, char *out, const char *fmt, ...) {
    SDK_FORMATTED(path, fmt);
    return sdk->gd_get_string(path, out);
}

static inline int sdk_gd_enumf(const SDK *sdk, char *out, const char *fmt, ...) {
    SDK_FORMATTED(path, fmt);
    return sdk->gd_get_enum(path, out);
}

static inline int sdk_store_getf(const SDK *sdk, const char *mod, char *out, const char *fmt, ...) {
    SDK_FORMATTED(key, fmt);
    return sdk->store_get(mod, key, out);
}

static inline int sdk_store_setf(const SDK *sdk, const char *mod, const char *value, const char *fmt, ...) {
    SDK_FORMATTED(key, fmt);
    return sdk->store_set(mod, key, value);
}

/* The mod's own store values, its library's name as the mod (ZN_LIB), the value formatted and scanned:
     sdk_store_putf(sdk, "fuse.3", "%s %d", material, icon);   sdk_store_scanf(sdk, "fuse.3", "%63s %d", m, &icon) */
static inline int sdk_store_putf(const SDK *sdk, const char *key, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static inline int sdk_store_scanf(const SDK *sdk, const char *key, const char *fmt, ...)
    __attribute__((format(scanf, 3, 4)));

static inline int sdk_store_putf(const SDK *sdk, const char *key, const char *fmt, ...) {
    char value[SDK_LINE];
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(value, sizeof value, fmt, ap);
    va_end(ap);
    return sdk->store_set(ZN_LIB, key, value);
}

/* the fields scanned from the value (vsscanf's count), or 0 when there is none */
static inline int sdk_store_scanf(const SDK *sdk, const char *key, const char *fmt, ...) {
    char value[SDK_LINE];
    if (!sdk->store_get(ZN_LIB, key, value) || !value[0]) {
        return 0;
    }
    va_list ap = NULL;
    va_start(ap, fmt);
    const int n = vsscanf(value, fmt, ap);
    va_end(ap);
    return n > 0 ? n : 0;
}

/* The full map's cursor (map.cursor, map.state; src/sdk/map.c), read only: its layer, and the map's state. The cursor
   is valid in SDK_MAP_OPEN, SDK_MAP_MENU and SDK_MAP_DIALOG (the map shown, the cursor on it; in the last two the game
   holds it where it is). */
enum {
    SDK_MAP_SKY = 0, /* map.cursor's layer: the map's own (its layer tabs), as its height tiles name them */
    SDK_MAP_SURFACE = 1,
    SDK_MAP_DEPTHS = 2,
};

enum {
    SDK_MAP_NONE = 0,    /* no map screen (the title, before the first load, sdk.dylib's places missing) */
    SDK_MAP_OFF = 1,     /* the map's update off: loading, a warp, the map handing over to the Adventure Log or the
                            Compendium, the screen closing */
    SDK_MAP_CLOSED = 2,  /* the minimap: playing, the pause menu, the map opening or closing */
    SDK_MAP_DUNGEON = 3, /* a large dungeon's floor map (the full map's or the minimap's): no world cursor */
    SDK_MAP_OPEN = 4,    /* the full map open, its cursor the player's to move */
    SDK_MAP_MENU = 5,    /* the full map open with its stamp box, action window or sensor box up */
    SDK_MAP_DIALOG = 6,  /* a message dialog over the full map (game data MapData.IsOpenMessageDialog) */
};

/* A map icon's options (map.icon_add3, map.icon_options), each opted in on its own. */
enum {
    SDK_ICON_ALTITUDE = 1, /* on the maps: a chevron inside its dot while it is above or below the player */
    SDK_ICON_WORLD = 2,    /* in the world: a small marker over it with its distance, while it can be seen */
};

/* Game data fields answered by a library instead of the game: the SDK replaces the game data getters (int, bool,
   float, enum, string, a struct's field) once, and asks each library's fn for its fields first.
     const GDFields *f = sdk_gdfields(h);   f->add(record, -1, GD_HASH_NAME, GD_FIELD_STRING, my_name);
   record: the entry's record (0: any), index: its item (-1: any). fn(entry, hash, out) answers into out (an int,
   a u8 bool, a float, an enum member's hash, a const char * whose text stays, a struct field's entry) and returns 1,
   or 0 for the game's own answer. Any thread, often: keep it short. A library takes its fields out in ZN_STOP; an
   add for the same field replaces it (a reload). */
enum {
    GD_FIELD_INT,
    GD_FIELD_BOOL,
    GD_FIELD_FLOAT,
    GD_FIELD_ENUM,
    GD_FIELD_STRING,
    GD_FIELD_STRUCT,
    GD_FIELD_KINDS,
};

struct GDEntry; /* game.h's */
typedef int (*GDAnswerFn)(const struct GDEntry *e, uint32_t hash, void *out);

typedef struct {
    int (*add)(uint64_t record, int index, uint32_t hash, int kind, GDAnswerFn fn); /* 1, or 0 when 32 are taken */
    int (*remove)(uint64_t record, int index, uint32_t hash, int kind);             /* 1 when it was there */
} GDFields;

#define GDFIELDS_VERSION 1

static inline const GDFields *sdk_gdfields(const ZNHost *h) {
    return (const GDFields *)h->use("gdfields", GDFIELDS_VERSION);
}

/* The game's script nodes as calls (the surface "nodes"; docs/sdk/nodes.md; every node: docs/reference/nodes):
     const ZNNodes *n = sdk_nodes(h);
     ZNNode *k = n->begin("QueryGetResidentPlayerPos");
     float pos[3];
     if (k && n->run(k, 0) > 0 && n->get_vec3(k, "Pos", pos)) { ... }
     n->end(k);
   A node is named by its class (QueryGetResidentPlayerPos) or its call, as scripts write it
   (query.GetResidentPlayerPos, trigger.GameDataAddInt, hold.WmGetDateTime: docs/reference/nodes). A parameter is set
   and read by its name in its own type: each set_ and get_ is 0 for no such parameter or another type (n->why() says
   which). set_text takes any input as text: an enum's member name, "1,2,3" for a vec3. A string is copied (127 bytes at
   most, spaces too); a string output is read into SDK_NAME bytes. run (Query, OneShot, Trigger): 1 when it ran, -1 when
   the node reported a failure (its outputs as it left them), 0 refused (why). start (Execute, Hold: a Hold runs till
   stopped): its id, run over frames from then on (sdk->node_state, node_stop; the call is the runner's: no end), 0
   refused. owner: the actor it runs as (0: none; a node that reads its owner needs one). begin to end on the game's
   main thread (h->on_frame, h->on_game_thread); params and why on any (why: the calling thread's last refusal). */
enum {
    ZN_NODE_BOOL,
    ZN_NODE_INT,
    ZN_NODE_FLOAT,
    ZN_NODE_STRING,
    ZN_NODE_VEC3,
    ZN_NODE_PTR,
    ZN_NODE_UNKNOWN,
};

enum {
    ZN_NODE_IN,
    ZN_NODE_OUT,
    ZN_NODE_FIXED, /* an input given once, as the node is made */
};

typedef struct ZNNode ZNNode;

typedef struct {
    char name[48];
    char en[48]; /* its enum's name (game.enum's), "" for none */
    int type, dir;
} ZNNodeParam;

typedef struct {
    ZNNode *(*begin)(const char *name); /* NULL: no such node */
    int (*set_int)(ZNNode *k, const char *param, int v);
    int (*set_bool)(ZNNode *k, const char *param, int v);
    int (*set_float)(ZNNode *k, const char *param, float v);
    int (*set_vec3)(ZNNode *k, const char *param, const float *v);
    int (*set_string)(ZNNode *k, const char *param, const char *v);
    int (*set_ptr)(ZNNode *k, const char *param, uint64_t v);
    int (*set_text)(ZNNode *k, const char *param, const char *v);
    int (*run)(ZNNode *k, uint64_t owner);
    int (*start)(ZNNode *k, uint64_t owner);
    int (*get_int)(const ZNNode *k, const char *param, int *v);
    int (*get_bool)(const ZNNode *k, const char *param, int *v);
    int (*get_float)(const ZNNode *k, const char *param, float *v);
    int (*get_vec3)(const ZNNode *k, const char *param, float *v);
    int (*get_string)(const ZNNode *k, const char *param, char *out); /* SDK_NAME bytes */
    int (*get_ptr)(const ZNNode *k, const char *param, uint64_t *v);
    void (*end)(ZNNode *k);
    const char *(*why)(void);
    int (*params)(const char *name, ZNNodeParam *out, int most); /* how many (-1: no such node) */
} ZNNodes;

#define NODES_VERSION 1

static inline const ZNNodes *sdk_nodes(const ZNHost *h) {
    return (const ZNNodes *)h->use("nodes", NODES_VERSION);
}

/* A pouch category's items in order, as game.pouch.items has them: sdk_pouch_items(sdk, POUCH_CATEGORY_BOW, bows, 14)
 */
typedef struct {
    char name[SDK_NAME];
    int count; /* StockNum; a weapon's, bow's or shield's: its Life */
    char effect[SDK_NAME];
    int value; /* the effect's */
} SDKItem;

static inline int sdk_pouch_items(const SDK *sdk, int category, SDKItem *out, int most) {
    int n = 0;
    while (n < most && sdk->pouch_item(category, n, out[n].name, &out[n].count, out[n].effect, &out[n].value)) {
        n++;
    }
    return n;
}
