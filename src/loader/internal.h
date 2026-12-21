/* The loader's core, shared between its files (the UI and the socket see loader.h only). See README.md for which
   file does what. Locks: lock (start.m) is the outer one (the libraries, the patch table, the switches, the values,
   the events; the command thread holds it while it stages and commits). surface_lock and work_lock (services.m),
   takers_lock (takers.m) and posted_lock (commands.m) are leaves: each is private to its file and taken alone or
   inside lock, never with another inside it. */

#pragma once

#include "game_build.h"
#include "hook/hook.h"
#include "hook/scan.h"
#include "loader/layout.h"
#include "loader/loader.h"

#import <AppKit/AppKit.h>
#import <GameController/GameController.h>

#include <dirent.h>
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <limits.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/mach_vm.h>
#include <math.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    MAX = 64,
    LIBS = 16,
    PATCHES = 256,
    SITES = 128,
    HOOKS = 96, /* hook uses per generation */
    REPLS = 32, /* replacements per generation */
    FAR_SIZE = 1 << 20,
    FREE = -1,   /* a table entry no one patches */
    CHAINS = -2, /* a table entry the hook chains own (a hook or replace site's branch) */
    BLOCKS = 64,
    EVENTS = 10,
    TEXT = MAIN_TEXT_END,
    VIEW = MAIN_IMAGE,
};

typedef struct Gen Gen;

/* ---- the switches: named slots (stable addresses for veneers), each 1 when it and its parent are on ---- */
typedef struct {
    char key[40];
    int parent, want, used;
} Switch;

/* ---- the live values: stable slots, clamped, kept in zonai-values.txt ---- */
typedef struct {
    char key[40], title[80], owner[96];
    double lo, hi;
    int used;
} ValueInfo;

typedef struct {
    char key[40];
    double v;
} SavedValue;

/* ---- libraries, generations, the patch table ---- */
typedef struct {
    uint64_t off;
    size_t n;
    uint8_t bytes[8];
    int mod;
} Patch;

typedef struct {
    uint64_t at;
    size_t size;
    int mod, k, shared;
    const char *modkey;
    uint8_t *shadow;
} Block;

typedef struct {
    uint64_t site;
    void (*fn)(ZNContext *);
    int mod, kind; /* kind: ZN_LINK_BEFORE (a hook, a prefix, an after) or ZN_LINK_POSTFIX */
} HookUse;

typedef struct {
    uint64_t func;
    const void *with;
    int mod;
    uint64_t link; /* its "original": on to the next replacement, or the trampoline */
} ReplUse;

enum {
    H_PAD,
    H_KEY,
    H_TICK,
    H_PROMPT,
    H_SLOPE,
    H_OFF,
    H_CMD,
    H_FRAME,
    H_EVENT,
    H_REQ,
    H_TOGGLE,
    H_KINDS,
};

typedef struct {
    void *fn;
    int kind, mod, order;
    char name[32]; /* an event's, a request's first word, a toggle's command */
    int flags;     /* a toggle's inputs */
} Handler;

typedef struct {
    char name[32];
    int version, mod, n;
    const void *table;
} Provide; /* a surface this generation provides */

struct Gen {
    int lib, n, nmods, in[MAX], bad, empty, start;
    const ZNMod *mods[MAX];
    char why[MAX][160];
    Patch patches[PATCHES];
    int npatch;
    Block blocks[BLOCKS];
    int nblocks;
    HookUse hooks[HOOKS];
    int nhooks;
    ReplUse repls[REPLS];
    int nrepls;
    Handler handlers[64];
    int nhandlers;
    Provide provides[8];
    int nprovides;
    const void *base;                      /* its image's (queued work from it is dropped once it is no longer in) */
    char sw_keys[8][40], sw_titles[8][96]; /* its switches beside its mods (add_switch) */
    int nsw;
    int (*stop)(void);
    void (*save)(void); /* zn_save: before it is replaced */
    uint8_t uuid[16];
    char path[1100], copy[1300];
    time_t at;
};

typedef struct {
    char name[32];
    _Atomic(Gen *) active;
    int gens;
    char dev_path[1100];
} Lib; /* dev_path: its last build from elsewhere ("latest") */

typedef struct {
    uint64_t off;
    size_t n;
    uint8_t original[8];
    int owner;
} TableEntry;

typedef struct {
    uint64_t site, stub;
    ZNHookRecord *rec;
    int patched; /* its branch in (the table entry the chains' own) */
} HookSite;

typedef struct {
    uint64_t func, stub, tramp; /* the stub (near) jumps to the first replacement, or the trampoline (far) */
    int patched;
} ReplSite;

typedef struct {
    char lib[32], key[48];
    uint64_t func, link;
} Link; /* a replacement's link (its "original"), one per library, mod and function: kept for good */

typedef struct {
    long at;
    char text[240];
    int bad;
} RecentEvent;

typedef void (*PadFn)(int, int, ZNNpad *);

typedef void (*KeyFn)(int);

typedef void (*TickFn)(const ZNPad *, int);

typedef int (*PromptFn)(int, unsigned);

typedef int (*SlopeFn)(void *, float, float, float, float, ZNSlope);

typedef void (*OffFn)(void *);

typedef void (*CmdFn)(const char *);

/* ---- the handlers of all libraries in one list per kind, by order: rebuilt at each commit, never changed or freed
 * ---- */
typedef struct {
    void *fn[H_KINDS][32];
    char name[H_KINDS][32][32];
    int flags[H_KINDS][32];
    int n[H_KINDS];
} Handlers;

/* ---- services: the runner (the game's main thread, once a frame), surfaces, events, requests, names ---- */
enum {
    RUNNER_SITE = 0x2dab78, /* framework_frame_between: between the frame's draw (+0xe8) and calc (+0xf0) */
    WORK = 256,
    RUN_BUDGET_NS = 2000000,
    SURFACES = 32,
    ENTRIES = 256, /* a surface's functions (the SDK's natives: one each) */
    PROVIDES = 8,
};

typedef void (*FrameFn)(void);

typedef void (*EventFn)(const char *, const void *, size_t);

typedef int (*RequestFn)(const char *, char *, size_t);

/* the loader's own hooks: first in their site's chain, never out */
typedef struct {
    uint64_t site;
    void (*fn)(ZNContext *);
} CoreHook;

/* ---- the chains: every site's mods from every library's running generation, in the mods' order ---- */
typedef struct {
    int order, lib;
    ZNLink link;
    const void *with;
    uint64_t own;
    int mod; /* in its library's running generation (lib -1: the loader's) */
} Use;

enum {
    CHAIN_MOST = 64,
};

/* ---- shared state (defined in the file named) ---- */

/* start.m */
extern char dir[1100], logpath[1200], mods_dir[1200];
extern FILE *logfile;
extern pthread_mutex_t lock;
extern uint8_t *main_base;
extern mach_vm_address_t view, arena, arena_view;
extern size_t room, vroom, perm_lo;
extern Gen *staging;
extern int staging_mod, staging_k, conflict, no_reuse;
extern char staging_line[160];

/* log.m */
extern __thread int reply_fd;

/* settings.m */
extern Switch switches[MAX];
extern uint32_t sw_on[MAX], sw_none;
extern char settings[1200];
extern ValueInfo value_info[MAX];
extern double vals[MAX];
extern SavedValue saved[MAX];
extern int nsaved;

/* space.m */
extern uint64_t shared_at;

/* libraries.m */
extern Lib libs[LIBS];
extern int nlibs;
extern char start_keys[MAX][40];
extern int nstart_keys, starting;
extern TableEntry table[PATCHES];
extern int ntable;
extern HookSite hook_sites[SITES];
extern int nhook_sites;
extern ReplSite repl_sites[SITES];
extern int nrepl_sites;
extern Link links[SITES * 2];
extern int nlinks;
extern Gen *batch_gens[LIBS];
extern int nbatch;
extern RecentEvent events[EVENTS];
extern int nevents;

/* patches.m */
extern int (*game_input_fn)(void);
extern ZNHost host;

/* services.m */
extern const uint32_t RUNNER_WORD;
extern CoreHook core_hooks[2];
extern int ncore_hooks;
extern _Atomic uint64_t frames, work_done, work_dropped;
extern const void *loader_base;
extern int nsurfaces;
extern char data_dir[1100];

/* dispatch.m */
extern void (*slope_imp)(id, SEL, float, float, float, float);
extern void (*off_imp)(id, SEL);

/* ---- shared functions ---- */

/* log.m */
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void save_file(const char *path, const char *text);

/* settings.m */
int sw_index(const char *key);
void sw_derive(void);
void values_read(void);
double clampv(int i, double v);
int value_find(const char *key);

/* space.m */
int region(mach_vm_address_t *a, mach_vm_size_t *size, vm_prot_t *prot);
uint32_t word(uint64_t off);
uint8_t *find_main(void);
int make_space(void);
void put_raw(uint64_t at, const void *bytes, size_t n);
uint64_t perm_alloc(size_t bytes);
uint64_t far_alloc(size_t bytes);
void far_put(uint64_t at, const void *bytes, size_t n);
void jump_retarget(uint64_t jump, uint64_t to);
void range_free(size_t off, size_t size);
uint64_t block_alloc(size_t bytes);
void block_retire(uint64_t at, size_t size, int calls);

/* libraries.m */
void event(int bad, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int overlaps(uint64_t a, size_t an, uint64_t b, size_t bn);
void original_bytes(uint64_t off, uint8_t *out, size_t n);
uint32_t original_word(uint64_t off);
const char *owner_of(uint64_t off, size_t n);
void write_main(uint64_t off, const uint8_t *bytes, size_t n);

/* host.m */
int installing(const char *what);
uint32_t h_word(uint64_t off);
int h_expect(uint64_t off, uint32_t want);
void h_patch(uint64_t off, const void *bytes, size_t n);
int h_jump(uint64_t site, uint64_t to);

/* patches.m */
int hook_site(uint64_t site);
int h_hook(uint64_t site, void (*fn)(ZNContext *));
int h_prefix(uint64_t func, void (*fn)(ZNContext *));
int h_postfix(uint64_t func, void (*fn)(ZNContext *));
int h_after(uint64_t site, void (*fn)(ZNContext *));
void *h_replace(uint64_t func, const void *with);
uint64_t h_space(size_t bytes);
void h_put(uint64_t at, const void *bytes, size_t n);
void *h_keep_fresh(const char *key, size_t size, int *fresh);
uint32_t *h_add_switch(const char *key, const char *title);
void *h_keep(const char *key, size_t size);
uint32_t *h_sw(const char *key);
const double *h_value(const char *key, const char *title, double lo, double hi, double fallback);
int h_read(uint64_t a, void *out, size_t n);
int h_write(uint64_t a, const void *bytes, size_t n);
void *h_upstream(const char *name);
void on_named(int kind, const char *name, void *fn);
void on(int kind, void *fn);
void h_on_pad(PadFn f);
void h_on_key(KeyFn f);
void h_on_tick(TickFn f);
void h_on_prompt(PromptFn f);
void h_on_slope(SlopeFn f);
void h_on_off(OffFn f);
void h_note(const char *text, int bad);
void h_on_cmd(CmdFn f);

/* handlers.m */
void handlers_publish(void);
Handlers *hs(void);

/* services.m */
const void *image_of(const void *fn);
int h_on_game_thread(void (*fn)(void *), void *arg);
int image_in(const void *base);
void work_drop_stale(void);
void runner(ZNContext *c);
void h_on_frame(FrameFn f);
void surfaces_publish(void);
int h_provide(const char *name, int version, const void *fns, size_t size);
const void *h_use(const char *name, int version);
void h_on_event(const char *name, EventFn f);
void h_emit(const char *name, const void *data, size_t n);
void h_on_request(const char *word, RequestFn f);
void names_read(void);
uint64_t h_sym(const char *name);
void h_data_path(const char *file, char *out, size_t n);
int h_path(int root, const char *file, char *out, size_t n);
int h_input_free(int input);
uint64_t h_find(const char *pattern);

/* stage.m */
void rollback(Gen *g, int m);
int calls_out(const Block *b);
int was_in(const Gen *g, const char *key);
void stage(Gen *g);

/* commit.m */
void release_sites(Gen **gs, int n);
void arm(const Gen *g);
int table_slot(const Patch *x);
void claim_sites(Gen **gs, int n);
void retire_space(const Gen *g, const Gen *old);
void set_parents(const Gen *g);

/* chains.m */
int hook_uses(uint64_t site, Use *us);
int repl_uses(uint64_t func, Use *us);
void rebuild_chains(void);
void commit(Gen **gs, int n);

/* batch.m */
int read_uuid(const char *path, uint8_t uuid[16]);
int lib_slot(const char *name);
void batch(char paths[][1100], const int *force, int n, const char *verb);
int lib_index(const char *name);
void unload(const char *name);
void keep(const char *name);
void load_start(int only_lib, const char *name);

/* inputs.m: toggles (on_toggle), the analog triggers (pad_now) */
int h_pad_now(const char *key, ZNPadNow *out, size_t n);
void h_on_toggle(int inputs, const char *command, void (*fn)(int input));
void inputs_key(int code);                  /* a key down (zn_key): key 0's toggles */
void inputs_tick(const ZNPad *pads, int n); /* a tick (zn_tick): the triggers, touchpad taps' toggles */
int inputs_command(const char *line);       /* a command line: its toggles; 1 when one took it */

/* timers.m: delay */
int h_delay(uint64_t ns, int where, void (*fn)(void *), void *arg);
int h_cancel_delay(int id);
void timers_frame(void);      /* the game's main thread: the due ZN_ON_GAME ones */
void timers_drop_stale(void); /* at a commit: those of generations no longer in */

/* ui/hud.m */
void h_hud(const char *owner, const char *key, const char *spec);
void hud_drop_stale(void); /* at a commit: the rows of libraries no longer in */
void hud_say(void);        /* the command "hud": its rows in the log */
void h_blips(const char *owner, const ZNMark *marks, int n);
void h_marks(const char *owner, const ZNMarkSet *set);
void renderer_command(const char *action); /* reload | rollback | good | status | startup */
void runtime_command(const char *action);  /* the marks' runtime: the same */
void renderer_frame(void);
void marks_drop_stale(void); /* at a commit: the marks of libraries no longer in */
void marks_say(void);        /* the command "marks": each mark in the log */

/* takers.m */
int h_take_pad(const char *key, int on);
int h_pad_read(const char *key, ZNPadIn *out);
void h_hold_back(uint64_t buttons);
void pad_takers(int style, int n, ZNNpad *o);
void takers_state(void);
void takers_drop_stale(void); /* the controller's takers (below) */

/* dispatch.m */
void slope(id self, SEL cmd, float s, float e, float lo, float hi);
void off(id self, SEL cmd);
void install_core(void);
void install_dispatchers(void);

/* commands.m */
void chomp(char *s);
void *commands(void *path);
