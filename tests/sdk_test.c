/* The SDK's parts that need no game: the node schema (nodes.c reading a nodes.txt), the invoker's binding (a node
   whose run is a function here: its input slots read, its output slot tagged as written), its refusals, the typed
   calls (calls.c's surface "nodes": values by type, a string in and out, refusals with why), the per-save
   store (store.c: values, a slot written and read back), the enums (enums.c: game_enums.h's hashes are murmur3 of their
   names; an enums.txt read, members by name and value), the mem natives and game.h's writers through the host's write,
   and a native's call (lib/natives_call.h: each kind of argument where AArch64 passes it, too many refused). Under the
   address and undefined-behaviour sanitizers. */
#include "lib/natives_call.h"
#include "sdk/sdk_int.h"
#include "sdk/spawn.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const ZNHost *zn_host;
static int fails;
static char dir[64];
static int loaded_slot = -1;

void loads_started(int slot) { /* store.c's: a load's start (src/sdk/loads.c in the library) */
    (void)slot;
}

static void check(const char *what, int ok) {
    if (!ok) {
        fails++;
        (void)printf("FAIL %s\n", what);
    }
}

/* ---- a host with what the SDK's parts use ---- */
static void *keep(const char *key, size_t size) {
    (void)key;
    return calloc(1, size);
}

static void data_path(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s/%s", dir, file);
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    (void)fmt;
}

static void emit(const char *name, const void *data, size_t n) {
    if (strcmp(name, "store_loaded") == 0 && n == sizeof(int)) {
        memcpy(&loaded_slot, data, sizeof(int));
    }
}

/* ---- a surface the SDK provides (the nodes') ---- */
static const void *provided;

static int provide(const char *name, int version, const void *table, size_t n) {
    (void)version;
    (void)n;
    if (strcmp(name, "nodes") == 0) {
        provided = table;
    }
    return 1;
}

/* ---- a node class whose run is here: Echo = the Text it was given, copied to text of its own (as the game's nodes
   point an output at theirs), which the host reads ---- */
static char echoed[SDK_NAME];

static void echo_run(uint8_t *node) {
    uint64_t in = 0;
    uint64_t out = 0;
    uint64_t text = 0; /* the input's char * */
    const uint64_t mine = (uint64_t)(uintptr_t)echoed;
    memcpy(&in, node + 0x20, 8);
    memcpy(&out, node + 0x28, 8);
    memcpy(&text, (const void *)(uintptr_t)(in & ~(uint64_t)3), 8);
    snprintf(echoed, sizeof echoed, "%s", (const char *)(uintptr_t)text);
    memcpy((void *)(uintptr_t)(out & ~(uint64_t)3), &mine, 8);
}

/* ---- a node class whose run is here: Out = In * 2 + Default, when Out's slot is tagged written ---- */
static void double_run(uint8_t *node) {
    uint64_t in = 0;
    uint64_t def = 0;
    uint64_t out = 0;
    memcpy(&in, node + 0x20, 8);
    memcpy(&def, node + 0x28, 8);
    memcpy(&out, node + 0x30, 8);
    if (out & 1) {
        *(int *)(uintptr_t)(out & ~(uint64_t)3) =
            (*(int *)(uintptr_t)(in & ~(uint64_t)3) * 2) + *(int *)(uintptr_t)(def & ~(uint64_t)3);
    }
}

/* ---- an Execute class here: done (success) on its third update; leave counted ---- */
static int updates, leaves;

static void walk_enter(uint8_t *node, const void *arg) {
    (void)arg;
    node[0x40] = 1; /* entered */
}

static void walk_update(uint8_t *node, const void *arg) {
    (void)arg;
    updates++;
    uint64_t out = 0;
    memcpy(&out, node + 0x30, 8);
    if (node[0x40] && (out & 1)) {
        *(int *)(uintptr_t)(out & ~(uint64_t)3) = updates;
    }
}

static uint32_t walk_result(const uint8_t *node) {
    (void)node;
    return updates >= 3 ? 2U : 1U;
}

static void walk_leave(const uint8_t *node, const void *arg) {
    (void)node;
    (void)arg;
    leaves++;
}

/* ---- a Trigger class here: its work (bumps) as IsDrive (+0x28) rises, its last value at +0x20, as the base's ---- */
static int bumps;

static void trigger_enter(uint8_t *node, const void *arg) {
    (void)arg;
    node[0x20] = 0;
}

static void trigger_update(uint8_t *node, const void *arg) {
    (void)arg;
    uint64_t drive = 0;
    memcpy(&drive, node + 0x28, 8);
    uint8_t now = 0;
    memcpy(&now, (const void *)(uintptr_t)(drive & ~(uint64_t)3), 1);
    if (now && !node[0x20]) {
        node[0x20] = now;
        bumps++;
    }
}

static void no_leave(const uint8_t *node, const void *arg) {
    (void)node;
    (void)arg;
}

static uint32_t no_result(const uint8_t *node) {
    (void)node;
    return 0;
}

/* ---- a Hold class here: updated each frame till stopped (ticks), left once ---- */
static int ticks, held_leaves;

static void hold_enter(const uint8_t *node, const void *arg) {
    (void)node;
    (void)arg;
    ticks = 0;
}

static void hold_update(const uint8_t *node, const void *arg) {
    (void)node;
    (void)arg;
    ticks++;
}

static void hold_leave(const uint8_t *node, const void *arg) {
    (void)node;
    (void)arg;
    held_leaves++;
}

/* the game's sead strings these used to stand for, now the enums file's */
uint64_t sdk_actor_find(const char *name) {
    (void)name;
    return 0;
}

int sdk_actor_name(uint64_t actor, char *out) {
    (void)actor;
    out[0] = 0;
    return 0;
}

static void schema(void) {
    char path[128];
    snprintf(path, sizeof path, "%s/nodes.txt", dir);
    FILE *f = fopen(path, "w");
    if (!f) {
        check("nodes.txt written", 0);
        return;
    }
    /* sorted by name, as tools/gen/nodes.py writes it; host->main is 0, so a run's "offset" is its address */
    (void)fprintf(f, "# test\nN ExecuteLoop Execute 0x10 0 0 1\n");
    (void)fprintf(f, "N OperateAdd Operate 0x10 0 0 1 0x50 0 0 0 0 0 0 operate.Add\n");
    (void)fprintf(f, "N QueryDouble Query 0x10 %#llx 0 1\n", (unsigned long long)(uintptr_t)double_run);
    (void)fprintf(f, "P In int in 0x20\nP Default int in 0x28 5\nP Out int out 0x30\n");
    (void)fprintf(f, "N QueryEcho Query 0x10 %#llx 0 1\n", (unsigned long long)(uintptr_t)echo_run);
    (void)fprintf(f, "P Text string in 0x20\nP Echo string out 0x28\n");
    (void)fprintf(f, "N QueryLinked Query 0x10 0x20 0 0\nP Actor ptr out 0x38\n");
    (void)fprintf(
        f,
        "N TriggerBump Trigger 0x10 0 0 1 0x50 %#llx %#llx %#llx %#llx 0 0 trigger.Bump\nP IsDrive bool in 0x28 0\n",
        (unsigned long long)(uintptr_t)trigger_enter,
        (unsigned long long)(uintptr_t)trigger_update,
        (unsigned long long)(uintptr_t)no_leave,
        (unsigned long long)(uintptr_t)no_result
    );
    (void)fprintf(
        f,
        "N ZExecuteDeep Execute 0x10 0 0 1 0x50 %#llx %#llx %#llx %#llx 0 1\n",
        (unsigned long long)(uintptr_t)walk_enter,
        (unsigned long long)(uintptr_t)walk_update,
        (unsigned long long)(uintptr_t)walk_leave,
        (unsigned long long)(uintptr_t)walk_result
    );
    (void)fprintf(
        f,
        "N ZExecuteWalk Execute 0x10 0 0 1 0x50 %#llx %#llx %#llx %#llx 0 0\n",
        (unsigned long long)(uintptr_t)walk_enter,
        (unsigned long long)(uintptr_t)walk_update,
        (unsigned long long)(uintptr_t)walk_leave,
        (unsigned long long)(uintptr_t)walk_result
    );
    (void)fprintf(f, "P Slot int in 0x20 1 enum=PouchCategory\nP Updates int out 0x30\n");
    (void)fprintf(
        f,
        "N ZHoldTick Hold 0x10 0 0 1 0x50 %#llx %#llx %#llx %#llx 0 0 hold.Tick\n",
        (unsigned long long)(uintptr_t)hold_enter,
        (unsigned long long)(uintptr_t)hold_update,
        (unsigned long long)(uintptr_t)hold_leave,
        (unsigned long long)(uintptr_t)no_result
    );
    (void)fclose(f);
    check("nine classes read", nodes_load(path) == 9);
}

static void invoker(void) {
    char out[SDK_TEXT];
    check("a run: In * 2 + the default", node_run_text("QueryDouble", "In=21", 0, out, sizeof out, 0));
    check("its output as text", strstr(out, "Out = 47\n") != NULL);
    check(
        "a default overridden",
        node_run_text("QueryDouble", "In=1 Default=0", 0, out, sizeof out, 0) && strstr(out, "Out = 2\n")
    );
    check(
        "a parameter it does not have",
        !node_run_text("QueryDouble", "Nope=1", 0, out, sizeof out, 0) && strstr(out, "Nope")
    );
    check("not its type", !node_run_text("QueryDouble", "In=x", 0, out, sizeof out, 0));
    check(
        "an Execute node refused",
        !node_run_text("ExecuteLoop", "", 0, out, sizeof out, 0) && strstr(out, "Execute")
    );
    check(
        "member objects refused",
        !node_run_text("QueryLinked", "", 0, out, sizeof out, 0) && strstr(out, "member objects")
    );
    check("no such node", !node_run_text("QueryNone", "", 0, out, sizeof out, 0));
    check("listed by a regex", nodes_list("Double$", out, sizeof out) == 1 && strstr(out, "  Default int in = 5\n"));
}

static void enums(void) {
    check("murmur3: Name", sdk_murmur3("Name") == GD_HASH_NAME);
    check("murmur3: Content", sdk_murmur3("Content") == GD_HASH_CONTENT);
    check("murmur3: EquipIndex", sdk_murmur3("EquipIndex") == GD_HASH_EQUIP_INDEX);
    check("murmur3: SerialNumber (no tail)", sdk_murmur3("SerialNumber") == GD_HASH_SERIAL_NUMBER);
    check("murmur3: Combined", sdk_murmur3("Combined") == GD_HASH_COMBINED);
    check("murmur3: IsValid", sdk_murmur3("IsValid") == GD_HASH_IS_VALID);
    check(
        "murmur3: Effect, Type, Value, Life",
        sdk_murmur3("Effect") == GD_HASH_EFFECT && sdk_murmur3("Type") == GD_HASH_TYPE
            && sdk_murmur3("Value") == GD_HASH_VALUE && sdk_murmur3("Life") == GD_HASH_LIFE
    );
    char path[128];
    snprintf(path, sizeof path, "%s/enums.txt", dir);
    FILE *f = fopen(path, "w");
    if (!f) {
        check("enums.txt written", 0);
        return;
    }
    (void)fprintf(f, "# test\nE PouchCategory Weapon=0 Bow=1 Arrow=2\nE BodyType Primitive=0 Swarm=1 CubeSparse=10\n");
    (void)fprintf(f, "G 0x%08x Close Open\n", (unsigned)sdk_murmur3("Door.State"));
    (void)fclose(f);
    int v = -1;
    char name[SDK_NAME];
    char text[SDK_TEXT];
    check("three lines read", enums_load(path) == 3);
    check("a member's value", sdk_enums_value("PouchCategory", "Bow", &v) && v == POUCH_CATEGORY_BOW);
    check("an explicit value", sdk_enums_value("BodyType", "CubeSparse", &v) && v == 10);
    check("not a member", !sdk_enums_value("PouchCategory", "Bo", &v) && !sdk_enums_value("Nope", "Bow", &v));
    check("a value's member", sdk_enums_name("PouchCategory", 2, name) && strcmp(name, "Arrow") == 0);
    check("members", sdk_enums_members("BodyType", text) == 3 && strstr(text, "CubeSparse = 10\n"));
    check(
        "an argument by name or number",
        enum_arg("PouchCategory", "Arrow", &v) && v == 2 && enum_arg("PouchCategory", "7", &v) && v == 7
    );
    check("listed by start", enums_list("Pouch", text, sizeof text) == 1 && strcmp(text, "PouchCategory\n") == 0);
    check(
        "a game data enum's member by hash",
        gd_enum_member(sdk_murmur3("Door.State"), sdk_murmur3("Open"), name, sizeof name) && strcmp(name, "Open") == 0
    );
}

/* calls.c's surface: values set and read by type, why when not */
static void typed_values(const ZNNodes *n) {
    ZNNode *k = n->begin("QueryDouble");
    int v = 0;
    check(
        "an int set and read, a default kept",
        k && n->set_int(k, "In", 21) && n->run(k, 0) == 1 && n->get_int(k, "Out", &v) && v == 47
    );
    check(
        "another type refused, why says so",
        !n->set_float(k, "In", 1.0F) && strstr(n->why(), "In takes another type")
    );
    check("an output is no input", !n->set_int(k, "Out", 1) && strstr(n->why(), "Out is not one of its inputs"));
    check("no such parameter", !n->get_int(k, "Nope", &v) && strstr(n->why(), "Nope is not one of its parameters"));
    check("a number as text", n->set_text(k, "In", "2") && n->run(k, 0) == 1 && n->get_int(k, "Out", &v) && v == 9);
    n->end(k);
    ZNNodeParam ps[8];
    const int got = n->params("QueryDouble", ps, 8);
    check("a class's parameters", got == 3 && strcmp(ps[1].name, "Default") == 0 && ps[2].dir == ZN_NODE_OUT);
    check("their types", got == 3 && ps[0].type == ZN_NODE_INT && n->params("QueryNone", ps, 8) == -1);
}

/* a string in (spaces too) and out: read where the node's output points */
static void typed_strings(const ZNNodes *n) {
    ZNNode *e = n->begin("QueryEcho");
    char text[SDK_NAME] = "";
    const int ran = e && n->set_string(e, "Text", "two words") && n->run(e, 0) == 1;
    check(
        "a string in with spaces, read back out",
        ran && n->get_string(e, "Echo", text) && !strcmp(text, "two words")
    );
    char long_text[200];
    memset(long_text, 'x', sizeof long_text - 1);
    long_text[sizeof long_text - 1] = 0;
    check("a string past 127 bytes refused", !n->set_string(e, "Text", long_text) && strstr(n->why(), "127 bytes"));
    n->end(e);
}

/* (after enums(): PouchCategory is known) */
static void typed_refusals(const ZNNodes *n) {
    check("no such node", !n->begin("QueryNone") && strstr(n->why(), "no such node"));
    ZNNode *l = n->begin("QueryLinked");
    check("member objects refused", l && n->run(l, 0) == 0 && strstr(n->why(), "member objects"));
    n->end(l);
    ZNNode *w = n->begin("ZExecuteWalk");
    check("an enum input by member", w && n->set_text(w, "Slot", "Arrow"));
    check(
        "a member it lacks: why names the enum",
        !n->set_text(w, "Slot", "Nope") && strstr(n->why(), "PouchCategory")
    );
    check("an Execute node is not run once", w && n->run(w, 0) == 0);
    check("it starts over frames (the runner's from then on)", w && n->start(w, 0) > 0);
}

static void typed_calls(void) {
    check("the surface provided", nodes_provide(zn_host) && provided);
    if (provided) {
        typed_values(provided);
        typed_strings(provided);
        typed_refusals(provided);
    }
}

/* the logic graphs' kinds, by their calls: a Trigger once (its work as IsDrive rises), a Hold held till stopped (past
   the Execute nodes' limit), an operator refused */
static void kinds(void) {
    char out[SDK_TEXT];
    check(
        "a Trigger by its call: its work once",
        node_run_text("trigger.Bump", "", 0, out, sizeof out, 0) && bumps == 1
    );
    check("a Trigger again: once more", node_run_text("TriggerBump", "", 0, out, sizeof out, 0) && bumps == 2);
    const int t = node_start("trigger.Bump", "", 0, 0);
    check("a Trigger is not started", t && node_state(t, out, sizeof out) && strstr(out, "it runs once"));
    check("an operator refused", !node_run_text("operate.Add", "", 0, out, sizeof out, 0) && strstr(out, "operator"));
    check("a Hold is not run once", !node_run_text("hold.Tick", "", 0, out, sizeof out, 0) && strstr(out, "Hold node"));
    const int h = node_start("hold.Tick", "", 0, 0);
    for (int i = 0; i < 30005; i++) {
        nodes_frame();
    }
    check("a Hold held past the frames' limit", h && node_state(h, out, sizeof out) && strstr(out, "held after 30005"));
    check("updated each frame", ticks == 30005);
    check("stopped: left once", node_stop(h) && held_leaves == 1);
    check("no such call", !node_run_text("query.None", "", 0, out, sizeof out, 0) && strstr(out, "no such node"));
}

/* after enums(): PouchCategory is known */
static void frames(void) {
    char out[SDK_TEXT];
    check("an Execute node is not run once", !node_run_text("ZExecuteWalk", "", 0, out, sizeof out, 0));
    const int deep = node_start("ZExecuteDeep", "", 0, 0);
    check("one reading its instance refused", deep && node_state(deep, out, sizeof out) && strstr(out, "refused"));
    check("its enum parameter by name", node_start("ZExecuteWalk", "Slot=Nope", 0, 0) > 0);
    const int id = node_start("ZExecuteWalk", "Slot=Arrow", 0, 0);
    check("started", id > 0 && node_state(id, out, sizeof out) && strstr(out, "none"));
    for (int i = 0; i < 5; i++) {
        nodes_frame();
    }
    check("three updates, then left once", updates == 3 && leaves == 1);
    check(
        "its result and outputs",
        node_state(id, out, sizeof out) && strstr(out, "success, done after 3 frames") && strstr(out, "Updates = 3")
    );
    check("stopped and forgotten", node_stop(id) && !node_state(id, out, sizeof out) && leaves == 1);
}

static void store(void) {
    char v[SDK_LINE];
    check("the store's memory", store_init(zn_host));
    check("a value set", sdk_store_set("mod", "key", "a value"));
    check("read back", sdk_store_get("mod", "key", v) && strcmp(v, "a value") == 0);
    check("no tabs in keys", !sdk_store_set("mod", "k\tey", "x"));
    check("another mod's", !sdk_store_get("other", "key", v));
    store_save_file("save:/slot_03/caption.jpg", 1); /* not a progress.sav: nothing */
    store_save_file("save:/slot_03/progress.sav", 1);
    check("taken out", sdk_store_set("mod", "key", "") && !sdk_store_get("mod", "key", v));
    store_save_file("save:/slot_03/progress.sav", 0);
    check("a slot read back", sdk_store_get("mod", "key", v) && strcmp(v, "a value") == 0);
    check("its slot", sdk_store_slot() == 3 && loaded_slot == 3);
    store_save_file("save:/slot_04/progress.sav", 0);
    check("a slot never written: empty", !sdk_store_get("mod", "key", v) && sdk_store_slot() == 4);
}

/* the host's read here: only the test's own bytes (the game's is fault-safe the same way) */
static uint8_t bytes[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
static const char READ_ONLY[16] = "not writable"; /* __TEXT,__const */

/* a player as the game lays it out (game.h): its actor, component table, life component and entries, stamina */
enum {
    V_TABLE = 0x400,
    V_LIFE = 0x800,
    V_ENTRY = 0x3000,
    V_MAX_ENTRY = 0x3010,
    V_STAMINA = 0x3100,
    V_SIZE = 0x4600,
};

static _Alignas(8) uint8_t vit[V_SIZE];
static uint64_t player_here;

static int in_region(uint64_t address, size_t n, const void *region, size_t size) {
    const uint64_t lo = (uint64_t)(uintptr_t)region;
    return address >= lo && address + n <= lo + size;
}

uint64_t sdk_player_actor(void) {
    return player_here;
}

int sdk_gd_get_float(const char *path, float *value) {
    *value = 1400;
    return strcmp(path, "PlayerStatus.MaxStamina") == 0;
}

static int read_bytes(uint64_t address, void *out, size_t n) {
    const uint64_t lo = (uint64_t)(uintptr_t)bytes;
    const int in_echo = in_region(address, n, echoed, sizeof echoed) || in_region(address, n, vit, sizeof vit);
    if (!in_echo && (address < lo || address + n > lo + sizeof bytes)) {
        return 0;
    }
    memcpy(out, (const void *)(uintptr_t)address, n);
    return 1;
}

/* the mem natives: each size little-endian, none where the host cannot read, writes where writable only */
static void memory(void) {
    const uint64_t at = (uint64_t)(uintptr_t)bytes;
    uint64_t v = 0;
    float f = 0;
    double d = 0;
    check("mem.u8", sdk_mem_u8(at, &v) && v == 0x11);
    check("mem.u16", sdk_mem_u16(at, &v) && v == 0x2211);
    check("mem.u32", sdk_mem_u32(at, &v) && v == 0x44332211);
    check("mem.u64", sdk_mem_u64(at, &v) && v == 0x8877665544332211ULL);
    check("mem: none where it cannot be read", !sdk_mem_u32(8, &v));
    check("mem.set_u32", sdk_mem_set_u32(at + 8, 0xdeadbeef) && sdk_mem_u32(at + 8, &v) && v == 0xdeadbeef);
    check("mem.set_u8 leaves the next byte", sdk_mem_set_u8(at + 8, 0x7f) && sdk_mem_u16(at + 8, &v) && v == 0xbe7f);
    check("mem.set_f32", sdk_mem_set_f32(at, 1.5F) && sdk_mem_f32(at, &f) && (double)f > 1.49 && (double)f < 1.51);
    check("mem.set_f64", sdk_mem_set_f64(at + 8, 2.25) && sdk_mem_f64(at + 8, &d) && d > 2.249 && d < 2.251);
    check("mem: no write where the memory is not writable", !sdk_mem_set_u8((uint64_t)(uintptr_t)READ_ONLY, 1));
    check("mem: no write where nothing is mapped", !sdk_mem_set_u64(8, 1));
}

/* the host's write here: only the test's own bytes, counted */
static int writes;

static int write_here(uint64_t address, const void *in, size_t n) {
    const uint64_t lo = (uint64_t)(uintptr_t)bytes;
    writes++;
    if (!in_region(address, n, vit, sizeof vit) && (address < lo || address + n > lo + sizeof bytes)) {
        return 0;
    }
    memcpy((void *)(uintptr_t)address, in, n);
    return 1;
}

/* a loader with the host's write: the mem natives and game.h's writers go through it, and read back */
static void host_write(ZNHost *h) {
    const uint64_t at = (uint64_t)(uintptr_t)bytes;
    uint64_t v = 0;
    uint32_t w = 0;
    h->size = sizeof *h;
    h->write = write_here;
    writes = 0;
    check("mem.set_u16 through the host's write", sdk_mem_set_u16(at + 2, 0xabcd) && writes == 1);
    check("read back", sdk_mem_u16(at + 2, &v) && v == 0xabcd);
    check("the host's write refused outside", !sdk_mem_set_u8(8, 1) && writes == 2);
    check("game_set_u8, game_u8", game_set_u8(at, 0x5a) && game_u8(at) == 0x5a);
    check("game_set_f32, game_f32", game_set_f32(at + 4, -3.5F) && game_f32(at + 4) == -3.5F);
    check("game_set_f64, game_f64", game_set_f64(at + 8, 0.125) && game_f64(at + 8) == 0.125);
    check(
        "game_set_u64, game_u64",
        game_set_u64(at + 8, 0x0102030405060708ULL) && game_u64(at + 8) == 0x0102030405060708ULL
    );
    check("game_read32: 0xffffffff read", game_set_u32(at, 0xffffffffU) && game_read32(at, &w) && w == 0xffffffffU);
    check("game_read32: none where it cannot be read", !game_read32(8, &w) && game_u32(8) == 0xffffffffU);
    check("game_write: none outside", !game_write(8, &w, sizeof w) && writes == 8);
}

/* ---- a native's call: natives here (fewer parameters than the frame passes, as the SDK's are) ---- */
static uint64_t got_x[ZN_CALL_ARGS];
static double got_fp[2];

__attribute__((no_sanitize("function"))) static uint64_t ints_floats(uint64_t a, uint64_t b, float s0, float s1) {
    got_x[0] = a;
    got_x[1] = b;
    got_fp[0] = (double)s0;
    got_fp[1] = (double)s1;
    return 7;
}

__attribute__((no_sanitize("function"))) static uint64_t int_doubles(uint64_t a, double d0, double d1) {
    got_x[0] = a;
    got_fp[0] = d0;
    got_fp[1] = d1;
    return 9;
}

__attribute__((no_sanitize("function"))) static uint64_t
six(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    const uint64_t x[ZN_CALL_ARGS] = {a, b, c, d, e, f};
    memcpy(got_x, x, sizeof x);
    return a + b + c + d + e + f;
}

/* a native's call: each kind of argument where AArch64 passes it */
static void native_calls(void) {
    ZNCallFrame k = {0};
    check(
        "ints and floats placed",
        zn_call_int(&k, 3) && zn_call_float(&k, 1.5F) && zn_call_int(&k, 4) && zn_call_float(&k, -2.0F)
    );
    check("x0, x1, s0, s1", zn_call_invoke((uintptr_t)ints_floats, &k) == 7 && got_x[0] == 3 && got_x[1] == 4);
    check("the floats in order", got_fp[0] == 1.5 && got_fp[1] == -2.0);
    k = (ZNCallFrame){0};
    check("doubles placed", zn_call_double(&k, 0.25) && zn_call_int(&k, 5) && zn_call_double(&k, 1e300));
    check("x0, d0, d1", zn_call_invoke((uintptr_t)int_doubles, &k) == 9 && got_x[0] == 5);
    check("the doubles kept whole", got_fp[0] == 0.25 && got_fp[1] == 1e300);
}

/* a native's call: as many as AArch64 passes in registers, no more */
static void native_limits(void) {
    ZNCallFrame k = {0};
    int placed = 1;
    for (uint64_t i = 1; i <= ZN_CALL_ARGS; i++) {
        placed &= zn_call_int(&k, i << 40);
    }
    check("six integers placed", placed && !zn_call_int(&k, 1));
    check("a seventh refused", k.nx == ZN_CALL_ARGS);
    check("x0..x5 whole", zn_call_invoke((uintptr_t)six, &k) == (21ULL << 40) && got_x[5] == 6ULL << 40);
    k = (ZNCallFrame){0};
    placed = zn_call_float(&k, 1) && zn_call_float(&k, 2) && zn_call_double(&k, 3) && zn_call_double(&k, 4);
    check("four floats or doubles at most", placed && !zn_call_float(&k, 5) && !zn_call_double(&k, 5));
}

/* natives.def's signature letters: which take an argument, which are outs */
static void native_letters(void) {
    check("the ins' letters", zn_sig_in('i') && zn_sig_in('v') && zn_sig_in('d') && !zn_sig_in('I') && !zn_sig_in(0));
    check("the outs' letters", zn_sig_out('S') && zn_sig_out('T') && !zn_sig_out('s') && !zn_sig_out('{'));
}

static void put_u64(size_t at, uint64_t v) {
    memcpy(vit + at, &v, sizeof v);
}

/* a player laid out in vit: its component table, the life's entries (20 of 44), the stamina (900) */
static void vitals_layout(void) {
    const uint64_t base = (uint64_t)(uintptr_t)vit;
    const uint32_t life = 20;
    const uint32_t max = 44;
    const float stamina = 900;
    put_u64(ACTOR_COMPONENTS, base + V_TABLE);
    put_u64(V_TABLE + COMPONENTS_LIFE, base + V_LIFE);
    put_u64(V_TABLE + COMPONENTS_STAMINA, base + V_STAMINA);
    put_u64(V_LIFE + LIFE_ENTRY, base + V_ENTRY);
    put_u64(V_LIFE + LIFE_MAX_ENTRY, base + V_MAX_ENTRY);
    memcpy(vit + V_ENTRY + LIFE_ENTRY_VALUE, &life, sizeof life);
    memcpy(vit + V_MAX_ENTRY + LIFE_ENTRY_VALUE, &max, sizeof max);
    memcpy(vit + V_STAMINA + STAMINA_OF_COMPONENT + STAMINA_NOW, &stamina, sizeof stamina);
}

/* the player's life and stamina through its components: read, set within the max, refused without a player */
static void vitals(void) {
    int now = 0;
    int most = 0;
    float s = 0;
    float extra = -1;
    vitals_layout();
    player_here = 0;
    check("player.life: none without a player", !sdk_player_life(&now, &most) && !sdk_player_set_life(4));
    player_here = (uint64_t)(uintptr_t)vit;
    check("player.life: the life and its max", sdk_player_life(&now, &most) && now == 20 && most == 44);
    check("player.set_life: at most the max", sdk_player_set_life(50) && sdk_player_life(&now, &most) && now == 44);
    check("player.set_life: set", sdk_player_set_life(12) && sdk_player_life(&now, &most) && now == 12);
    check("player.set_life: none below 0", !sdk_player_set_life(-1) && sdk_player_life(&now, &most) && now == 12);
    check("player.stamina: now and extra", sdk_player_stamina(&s, &extra) && s == 900 && extra == 0);
    (void)sdk_player_set_stamina(5000);
    check("player.set_stamina: at most the max", sdk_player_stamina(&s, &extra) && s == 1400);
    (void)sdk_player_set_stamina(-5);
    check("player.set_stamina: at least 0", sdk_player_stamina(&s, &extra) && s == 0);
    player_here = 0;
}

static void spawn(void) {
    uint8_t arg[CREATE_ARG];
    const float p[] = {1, 2, 3};
    float at[] = {2, 2, 3};
    check("missing ID", !spawn_name("") && !spawn_name(NULL));
    check("original IDs", spawn_name("Item_Fruit_A") && spawn_name("SkyObj_Pot_A_M_Act_01"));
    check("other IDs", spawn_name("Item_Ore_F") && spawn_name("Barrel") && spawn_name("SpObj_FlashLight_A_01"));
    check("game resolves IDs", spawn_name("Zn_Unlisted_FutureActor_22") && spawn_name("Mixed-Case_01"));
    check("missing or overlapping", !spawn_arg(arg, NULL, p) && !spawn_arg(arg, at, NULL) && !spawn_arg(arg, p, p));
    memset(arg, 0xff, sizeof arg);
    check("near point", spawn_arg(arg, at, p) && !memcmp(arg, at, sizeof at));
    check("awake without a drop owner", arg[0x48] == 0 && arg[0x90] == 7 && arg[0x4c] == 1 && arg[0x4f] == 1);
    for (int i = 0x58; i < 0x90; i++) {
        check("no borrowed initialization data", arg[i] == 0);
    }
    at[0] = 1.5F;
    check("inner edge", spawn_arg(arg, at, p));
    at[0] = 6;
    check("outer edge", spawn_arg(arg, at, p));
    at[0] = 6.01F;
    check("out of range", !spawn_arg(arg, at, p));
    for (int i = 0; i < 3; i++) {
        memcpy(at, p, sizeof at);
        at[i] = NAN;
        check("reject NaN", !spawn_arg(arg, at, p));
        at[i] = INFINITY;
        check("reject infinity", !spawn_arg(arg, at, p));
    }
}

int main(void) {
    static ZNHost h;
    snprintf(dir, sizeof dir, "/tmp/sdk_test.%d", (int)getpid());
    if (mkdir(dir, 0700) != 0) {
        return 1;
    }
    h.keep = keep;
    h.data_path = data_path;
    h.log = say;
    h.emit = emit;
    h.read = read_bytes;
    h.provide = provide;
    zn_host = &h;
    schema();
    invoker();
    store();
    enums();
    spawn();
    frames();
    typed_calls();
    kinds();
    memory();
    host_write(&h);
    vitals();
    native_calls();
    native_limits();
    native_letters();
    const char *const files[] = {"store/slot_03.txt", "store", "nodes.txt", "enums.txt", ""};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        char path[128];
        data_path(files[i], path, sizeof path);
        (void)remove(path);
    }
    (void)printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
