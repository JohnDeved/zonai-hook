/* The scripts' library, shared between its files (README.md: which does what). */

#pragma once

#include <zonai/sdk.h>

#import <Foundation/Foundation.h>

#import <JavaScriptCore/JavaScriptCore.h>
#include <stdatomic.h>
#include <sys/stat.h>

enum {
    PATCHES = 32,
    RATE = 2000,           /* a patch's calls a second, at most */
    WATCH_FRAMES = 60,     /* the scripts' folder looked at this often */
    OUTS = 4,              /* its outs */
    SIGNATURE = 8192,      /* the scripts' names and times */
    JS_STACK = 256 * 1024, /* the stack JavaScriptCore is given room for, at least */
    SWITCHES = 8,          /* game.switch: the loader's add_switch takes 8 a library */
    NUMBERS = 64,          /* game.value's told of changes: as many as the loader has values */
    OTHERS = 16,           /* game.modSwitch: other mods' switches read, all scripts */
};

typedef struct {
    const char *area, *name, *params, *sig, *doc;
} Native;

enum {
    REACH_MAIN, /* a native's: the game's main thread only (a handler) */
    REACH_GAME, /* "(the game's threads)": a patch too, on the thread it hit */
    REACH_ANY,  /* "(any thread)": anywhere, called at once */
};

/* ---- shared state (defined in the file named) ---- */

/* context.m */
extern const uint32_t *scripts_on; /* the Scripts switch */
extern const uint32_t *sdk_on;     /* the SDK's: the scripts are its users */

/* the scripts run (handlers, patches, timers, the DualSense's) while Scripts and the SDK are both on */
static inline int scripts_live(void) {
    return *scripts_on && *sdk_on;
}

extern const SDK *sdk;
extern const ZNNodes *nodes_api; /* the SDK's nodes as calls */
extern JSVirtualMachine *vm;
extern NSMutableArray<JSContext *> *contexts;
extern NSMutableDictionary<NSString *, NSMutableArray<JSValue *> *> *handlers;
extern NSMutableArray<JSValue *> *patch_fns; /* patches.m */
extern int installing_scripts;
extern char signature[SIGNATURE];
extern int frame_count, asked_again;

/* ---- shared functions ---- */

/* context.m */
JSValue *fail(JSContext *cx, NSString *why);

/* bridge.m: the natives (and game.call's functions): a call by its signature, where reach allows it */
void add_natives(JSValue *game);
JSValue *call_with(const Native *n, uintptr_t fn, uint8_t reach, NSArray<JSValue *> *args, JSContext *cx);
/* gamedata.m: game.data, game data as properties from the schema (<data>/zonai/gamedata.txt) */
void add_gamedata(JSContext *cx, JSValue *game);

/* the nodes the scripts started, ended with them: kept memory at the install, all stopped (the game's main thread),
   at an unload 1 once none is left (their stop queued) */
void started_install(void);
void started_stop_all(void);
int started_stopped(void);

/* a node by name, its values in their own types: run (outputs and ok) or start (an Execute node's id); throws why */
JSValue *call_node(NSString *name, JSValue *params, JSValue *owner, BOOL start, JSContext *cx);

/* context.m */
void call_handlers(NSString *event, NSArray *args);
void event_in(const char *name, const void *data, size_t n);

/* reach.m: game.mem's other types, game.sym, game.upstream, game.call, game.shared, game.emit; game.on's other events
 */
void reach_install(void);
void add_reach(JSValue *game);
int take_event(NSString *name); /* a library's event for game.on (h->on_event): 1, or 0 for a name that cannot be one */

/* patches.m: game.patch */
void patches_install(void);
void add_patches(JSValue *game);

/* context.m */
JSContext *new_context(NSString *file);

/* typescript.m: code as JavaScript to run (TypeScript and modules compiled; plain JavaScript as it is), or nil and why
   ("file:line: message") */
NSString *scripts_compile(NSString *code, NSString *file, NSString **why);

/* files.m: a file's path (or file:// URL) inside the scripts' folder, from there; nil outside it */
NSString *scripts_relative(NSString *url);

/* context.m: the DualSense handlers (h->on_slope, h->on_trigger_off): the scripts' game.dualsense */
int scripts_prompt(int device, unsigned codepoint); /* input.m: game.prompts.onDraw's handlers (h->on_prompt) */
int scripts_slope(void *t, float s, float e, float lo, float hi, ZNSlope original);
void scripts_off(void *t);

/* thread.m: every line of JavaScript on the scripts' own thread. scripts_run: run there, this thread waiting and making
   the game calls it asks for meanwhile (calls: which may be made); scripts_game_call: on that thread, a game call
   (natives, nodes) made on the waiting thread; game_calls: what the JavaScript running may call;
   scripts_game_thread: the game's main thread is this one (frame) */
enum {
    GAME_CALLS_NONE, /* none: the install's top level, the DualSense's handlers */
    GAME_CALLS_MAIN, /* every native and node: a handler on the game's main thread */
    GAME_CALLS_GAME, /* "(the game's threads)" natives and game.call: a patch, on the thread it hit */
};

void scripts_run(void (^run)(void), int calls);
void scripts_game_call(void (^call)(void));
void scripts_game_thread(void);
void scripts_hud_clear(void); /* context.m: every script's rows of the HUD out */
extern int game_calls;

/* switches.m: game.switch: a script's part of game; a game.value's onChange, put on its reader; onChange's functions
   told what changed (each frame, the game's main thread), and no more once "stop" is said (before its handlers: the
   command thread) */
void switches_install(void);
void add_switches(JSValue *game, NSString *stem);
void add_value_changes(JSValue *reader, const double *v);
void switches_frame(void);
void switches_stop(int unloading);

/* timers.m: when the preludes' timers run: a script's part of game (taken away by the prelude), and those due run (each
   frame, the game's main thread) */
void timers_install(void);
void add_timers(JSValue *game);
void timers_frame(void);

/* marks.m: game.marks, dots and polygons over the picture: installed, a script's part of game, the switch looked at (each
   frame, the scripts' thread), all taken out (stopping: any thread) */
void marks_install(void);
void add_marks(JSValue *game, NSString *stem);
void marks_live(int live);
void scripts_marks_clear(void);

/* input.m: game.pad, game.input, game.buttons, game.keys, game.keep; the key, tick and command events */
void input_install(const ZNHost *h); /* the events' handlers, game.keep's last objects */
void add_input(JSValue *game, NSString *stem);
void keep_save(void);          /* game.keep's objects into the loader's kept memory (the scripts' thread) */
extern _Atomic int wants_tick; /* a script takes "tick" */

/* context.m: an error (a log line and a red note; one made while the scripts install is noted again once they are in:
   scripts_errors_again, each frame) */
void scripts_error(const char *text);
void scripts_errors_again(void);
