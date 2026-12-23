/* Between sdk.dylib's files (zn_host: the host): the node invoker (nodes.c), the natives (natives.c), the socket
 * (sdk.c). */
#pragma once
#include "lib/text.h"
#include <zonai/game.h>
#include <zonai/sdk.h>

/* ---- natives.c: the natives as sdk_<area>_<name> ---- */
#define NATIVE(area, name, ret, params, sig, doc) \
    ret sdk_##area##_##name params; /* NOLINT(bugprone-macro-parentheses) */
#include <zonai/natives.def>
#undef NATIVE

/* a PouchCategory's name ("Bow") into out (SDK_NAME bytes): 1, or 0 */
static inline int sdk_category_name(int category, char *out) {
    return sdk_enums_name("PouchCategory", category, out);
}

void natives_init(const ZNHost *h); /* the game's places the natives use, by name */

/* ---- enums.c: <data>/zonai/enums.txt (tools/gen/enums.py data) ---- */
int enums_load(const char *path); /* its lines read, or -1 */
uint32_t sdk_murmur3(const char *s);
/* an enum argument: a number, or a member of the enum type: 1, or 0 */
int enum_arg(const char *type, const char *word, int *value);
int enums_list(const char *start, char *out, size_t n); /* the enums whose names start so, a line each: how many */
/* a game data enum's member by its hash (value_hash: that value's members only; 0: any's): 1 when there is one */
int gd_enum_member(uint32_t value_hash, uint32_t member_hash, char *out, size_t n);

/* ---- gamedata.c: game data by path (the natives gd.*) ---- */
void gamedata_init(const ZNHost *h); /* the game's getters and setters, by name */
/* the record of the entry holding a struct path's last part ("Pouch.Bow.Content[0].Name": the bows' items'), or 0 */
uint64_t gd_record(const char *path);
/* a struct path's last part: the game data, its entry and its hash; 0 for a top-level value or none */
int gd_field(const char *path, void **data, GDEntry *e, uint32_t *hash);

/* ---- icons.c: captured icons (icon.compose, icon.drop); menu.c: the pause menu's details drawn again ---- */
int icons_init(const ZNHost *h);
void icons_frame(void); /* once a frame: icon.texture's loads asked for and bound, as the pause menu's cells do */
void menu_init(const ZNHost *h);
void map_init(const ZNHost *h); /* map.c: the places map.cursor and map.state read through */

/* map.c: the map drawn now as the screen holds it: map.state's state; while the full map (4 to 6) or the minimap at
   rest is drawn, which, its layer, the view's centre (x, -z), the zoom's scale (a UI unit a world unit times scale
   times 3, times the minimap's 0.9), the minimap's heading (degrees, 0 north up; 0 on the full map) and the panes' fade
 */
enum {
    MAP_VIEW_NONE = 0,
    MAP_VIEW_FULL = 1,
    MAP_VIEW_MINI = 2,
};

typedef struct {
    int state, view, layer;
    float centre[2];
    float scale, heading, alpha;
} MapView;

uint64_t map_screen_now(void);             /* the map screen, from the UI's index (0: none) */
int map_view(uint64_t screen, MapView *v); /* 1 while the full map or the minimap is drawn */
void blips_init(const ZNHost *h);
void blips_frame(void);
void shapes_init(const ZNHost *h);   /* shapes.c: the map shapes' table (kept across reloads) */
int shapes_provide(const ZNHost *h); /* "map_icons" provided (include/zonai/map_icons.h): 1, or 0 */
void shapes_frame(void);             /* once a frame: the shapes on the drawn map handed to the loader's marks */
void menu_closed(void);              /* events.c: the menu closed (its object let go) */

/* ---- fields.c: game data fields answered by the SDK (the "gdfields" surface, gd.fake) ---- */
int fields_init(const ZNHost *h); /* the getters replaced, the surface provided */

/* ---- world.c: the pouch's calls, equipment, positions, spawning, text; events.c: the game's events ---- */
void world_init(const ZNHost *h);
void world_frame(void);            /* once a frame: the player's EquipmentUser kept for player.equip_user */
void events_init(const ZNHost *h); /* pouch_changed, menu_open, menu_close: their hooks */

uint64_t sdk_player_now(void); /* the player's actor at the last frame (0: none) */

/* ---- store.c ---- */
int store_init(const ZNHost *h);                   /* its memory (kept across reloads) */
void store_save_file(const char *path, int write); /* the game opened a save file */

typedef struct {
    char key[48], value[SDK_LINE];
} StoreValue;

/* a mod's values whose keys start with prefix, copied into out: how many */
int store_matching(const char *mod, const char *prefix, StoreValue *out, int most);

/* ---- loads.c: a save's load, to game_loaded ---- */
void loads_started(int slot); /* the slot's progress.sav read (store.c, the game's file thread) */
int sdk_loading(void);        /* 1 from then until game_loaded */
void loads_frame(void);       /* once a frame: game_loaded once the load is applied */

/* ---- entities.c: loaded entities and tracked spawns on a binding (include/zonai/entity_feed.h) ---- */
int entities_init(const ZNHost *h); /* "entity_feed" provided, "entity_source" taken: 1, or 0 (not provided) */
void entities_frame(void);          /* once a frame, on the game's main thread: the snapshot, the requests' clocks */

/* ---- pouch.c: pouch_item, the tags (pouch_tag) ---- */
int pouch_init(const ZNHost *h);
void pouch_dirty(int category); /* the game's setters touched it: read it at the next frame */
/* the campfire repairs a place: its life is about to read as life, so its tags stay on it (the main thread) */
void pouch_raised(int category, int index, int life);
void pouch_frame(void);        /* once a frame: the touched and due categories read, compared, tags moved */
void pouch_load_started(void); /* the tags off while a save loads */
void pouch_loaded(void);       /* the slot's tags from the store (at game_loaded) */

/* ---- nodes.c ---- */
/* the schema (<data>/zonai/nodes.txt, tools/gen/nodes.py): the classes read, or -1 */
int nodes_load(const char *path);
/* a node by name run now (the game's main thread): args "Param=value ...", owner the actor (0 none); its outputs as
   "Param = value" lines into out (why not, when 0) */
int node_run_text(const char *name, const char *args, uint64_t owner, char *out, size_t n, int force);
/* an Execute node started over frames (enter now; each frame an update till it is done): its id (its state says why
   when it was refused), 0 when 16 run already */
int node_start(const char *name, const char *args, uint64_t owner, int force);
int node_state(int id, char *out, size_t n); /* "<Name>: busy|success|failure|stopped ... after N frames" + outputs */
int node_stop(int id);                       /* left (slot 27) and forgotten: 1 when it was there */
void nodes_frame(void);                      /* the running ones' update (on_frame) */
/* the classes matching an extended regex, with their parameters, into out: how many */
int nodes_list(const char *regex, char *out, size_t n);

typedef struct ZNNode Call;         /* a node being called (sdk.h's ZNNode) */
int nodes_provide(const ZNHost *h); /* the surface "nodes" (sdk.h's ZNNodes) */
/* the game's own node that selects a quest, for good (not till an event ends): 1 ran, which does not say that the game
   had the quest (it reports success either way), -1 failed, 0 refused, not run */
int node_select_quest(const char *id, uint64_t owner);
/* a typed run: begin (0: no such node), set inputs, run, read outputs (each 0 when the name is not one of its) */
Call *call_begin(const char *name);
int call_set_int(Call *k, const char *param, int v);
int call_set_string(Call *k, const char *param, const char *v);
int call_run(Call *k, uint64_t owner); /* 1 when it ran and did not report a failure */
int call_get_int(const Call *k, const char *param, int *v);
int call_get_vec3(const Call *k, const char *param, float v[3]);
void call_end(Call *k);

int gd_enum_top(uint32_t hash, uint32_t *out);
int gd_uint_top(uint32_t hash, uint32_t *out);
int rails_load(const char *path);        /* rails.c: <data>/zonai/rails.txt (tools/gen/world.py): how many, or -1 */
int places_load(const char *path);       /* <data>/zonai/places.txt (the same): how many, or -1 */
int finds_load(const char *path);        /* <data>/zonai/finds.txt (the same): how many places, or -1 */
void overlays_init(const ZNHost *h);     /* overlays.c: map.overlay_*, through the surface "bulk_markers" */
int quests_load(const char *path);       /* <data>/zonai/quests.txt (tools/gen/catalogs.py): its quests, or -1 */
int quests_journal(char *out, size_t n); /* the journal now as text (tools/zn quests): its quests, or -1 (why in out) */
