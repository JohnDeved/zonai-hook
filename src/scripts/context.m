/* scripts.dylib: JavaScript and TypeScript mods. Each <data>/zonai/scripts/<name>.js or .ts runs in a JavaScriptCore
   context of its own (a .ts file, or one with import / export, compiled first: typescript.m; modules from files.m),
   evaluated while this library installs, so what a script registers at its top level (patches, values, handlers) is
   staged like a C mod's. A script changed, added or taken out has the library installed again ("again scripts").
   Game calls (natives, nodes) run on the game's main thread only: in "frame" and event handlers and game.later
   callbacks (natives whose doc says "any thread" anywhere). zn.py install writes game.d.ts and tsconfig.json beside
   the scripts (tools/gen/docs.py --dts): an editor completes and checks them. This file: their contexts, the game
   object, the events; docs/js/api.md has the API in full. The API:
     game.<area>.<name>(...)
         the SDK's natives (include/zonai/natives.def); one with an out returns it, one with several an object by their
         names (game.pouch.item("Bow", 0) -> {name, count, effect, value}; undefined when the native returns 0):
         game.pouch.count("Item_Enemy_18"), game.player.pos() -> [x, y, z]; a {Type} argument takes its member's
         name: game.pouch.list("Bow")
     game.query.<Name>({Param: value, ...}, owner), game.oneshot.<Name>(...), game.seq.query.<Name>(...), ...
         a Query or OneShot node run (QueryGetResidentPlayerPos: game.query.GetResidentPlayerPos): its outputs in
         their types ([x, y, z], strings, booleans, numbers) and ok, false when the node reported a failure; an enum
         input by its member's name; throws why not (bridge.m's call_node). game.node(name, ...): the same by name
     game.execute.<Name>(...), game.seq.execute.<Name>(...), game.node.start(name, ...)
         an Execute node over frames: {id, state, done, outputs, stop(), then(fn)}
     game.enum.<Type>.<Member>, game.enum.name(Type, value)
         the game's enums (tools/zn enums): game.enum.PouchCategory.Bow -> 1
     game.pouch.items(category)
         the pouch's items: [{index, name, count, effect?, value?}]
     game.map.overlay(name?)
         markers (heights, labels) and routes of the script's own on the maps: {set({markers, routes}), clear(), state};
         they go with the script (map.overlay_set, for scripts)
     game.on(event, fn)
         at the top level: "frame" (each frame) and the SDK's events (include/zonai/events.def: an int's data a
         number, JSON's an object, else the text)
     game.later(fn)
         fn on the game's main thread at its next frame
     game.value(key, title, lo, hi, fallback)
         a live value in the panel (as <script>.<key>): a function reading it
     game.patch.prefix(name, fn), .postfix(name, fn), .hook(name, fn)
         at the top level, on a named place (data/names.txt): fn(ctx) on the game's thread there, 2000 calls a
         second at most (then it is left out); ctx.x(i), ctx.setX(i, v), ctx.ret(v) (a prefix: return v), ctx.arg(i)
         (a postfix: the arguments it was called with)
     game.note(text, bad), console.log(...)
   An error is a red note "<file>:<line>: <message>" and a log line. */
#include "scripts/scripts_int.h"
#include <zonai/entity_feed.h>
#include <zonai/game.h> /* game.offsets: their names */

static const uint32_t ALWAYS_ON = 1;
static int switches_made;                /* game.switch calls: the loader takes 8 a library */
static NSMutableSet<NSString *> *others;  /* game.modSwitch's keys: each may take one of the loader's 64 places */
const uint32_t *scripts_on = &ALWAYS_ON; /* the library's install sets it first */
const uint32_t *sdk_on = &ALWAYS_ON;

const SDK *sdk;
const ZNNodes *nodes_api;

JSVirtualMachine *vm;

NSMutableArray<JSContext *> *contexts;

NSMutableDictionary<NSString *, NSMutableArray<JSValue *> *> *handlers; /* event -> functions */

int installing_scripts; /* game.on and game.patch: only while the scripts are evaluated */

char signature[SIGNATURE];

int frame_count, asked_again;

/* ---- errors ---- */
/* errors while the scripts install: noted again after the commit (the install's own note covers them) */
static _Atomic int install_errors;
static char first_error[200];

void scripts_error(const char *text) {
    ZN_LOG("%s", text);
    zn_host->note(text, 1);
    if (installing_scripts && !atomic_fetch_add(&install_errors, 1)) {
        snprintf(first_error, sizeof first_error, "%s", text);
    }
}

void scripts_errors_again(void) {
    const int n = atomic_exchange(&install_errors, 0);
    if (n) {
        char text[300];
        snprintf(text, sizeof text, "%d script error%s: %s", n, n == 1 ? "" : "s", first_error);
        zn_host->note(text, 1);
    }
}

static void report(JSContext *cx, JSValue *e) {
    NSString *file = e[@"sourceURL"].isString ? scripts_relative([e[@"sourceURL"] toString]) : nil;
    file = file ? file : [cx[@"__file"] toString];
    NSString *text = [NSString stringWithFormat:@"%@:%@: %@", file, [e[@"line"] toString], [e toString]];
    scripts_error(text.UTF8String);
}

JSValue *fail(JSContext *cx, NSString *why) {
    cx.exception = [JSValue valueWithNewErrorFromMessage:why inContext:cx];
    return [JSValue valueWithUndefinedInContext:cx];
}

/* ---- handlers on the game's main thread ---- */
void call_handlers(NSString *event, NSArray *args) {
    if (!scripts_live() || !handlers[event].count) {
        return;
    }
    scripts_run(
        ^{
            for (JSValue *fn in [handlers[event] copy]) {
                [fn callWithArguments:args];
            }
        },
        1
    );
}

typedef struct {
    char name[32];
    int slot;
    char text[]; /* the event's data as text, whole */
} Event;

/* an event whose data is an int (events.def's C data says "(int)": store_loaded, game_loaded; the scripts' key) */
static int int_event(const char *name) {
    if (strcmp(name, "key") == 0) {
        return 1;
    }

    static const struct {
        const char *name, *c_data;
    } events_data[] = {

#define EVENT(event, c_data, ts_handler, thread, what) {#event, c_data},
#include <zonai/events.def>
#undef EVENT
    };
    for (size_t i = 0; i < sizeof events_data / sizeof events_data[0]; i++) {
        if (strcmp(name, events_data[i].name) == 0) {
            return strstr(events_data[i].c_data, "(int)") != NULL;
        }
    }
    return 0;
}

static void event_on_game(void *arg) {
    Event *e = arg;
    NSString *text = @(e->text);
    NSString *name = @(e->name);
    NSArray *args = @[ text ? text : @"" ];
    if (int_event(e->name)) {
        args = @[ @(e->slot) ];
    } else if (e->text[0] == '{' || e->text[0] == '[') { /* JSON: an object, an array */
        NSData *json = [text dataUsingEncoding:NSUTF8StringEncoding];
        id object = json ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
        args = object ? @[ object ] : args;
    }
    call_handlers(name ? name : @"", args);
    free(e);
}

/* an event from any thread: handed to the game's main thread */
void event_in(const char *name, const void *data, size_t n) {
    Event *e = calloc(1, sizeof *e + n + 1);
    if (!e) {
        return;
    }
    snprintf(e->name, sizeof e->name, "%s", name);
    if (int_event(name) && n >= sizeof(int)) {
        memcpy(&e->slot, data, sizeof(int));
    } else if (n) {
        memcpy(e->text, data, n); /* text, NUL-terminated by the emitter or by the byte calloc added */
    }
    if (!zn_host->on_game_thread(event_on_game, e)) {
        free(e);
    }
}

/* game.later's function, taken back (and let go) on the scripts' thread only: a JSValue let go on a thread makes
   JavaScriptCore keep that thread (thread.m) */
static void later_on_game(void *arg) {
    const int on = scripts_live();
    scripts_run(
        ^{
            JSValue *fn = (__bridge_transfer JSValue *)arg;
            if (on) {
                [fn callWithArguments:@[]];
            }
        },
        on
    );
}

/* ---- the DualSense adaptive triggers: game.dualsense ---- */
static _Atomic(ZNSlope) slope_original; /* the loader's own call, the same for every trigger */
static _Atomic(void *) seen[4];         /* the triggers the handlers saw: the only ones slope takes */
static _Atomic unsigned nseen;

static void saw(void *t) {
    for (int k = 0; k < 4; k++) {
        if (atomic_load(&seen[k]) == t) {
            return;
        }
    }
    atomic_store(&seen[atomic_fetch_add(&nseen, 1) % 4], t);
}

static int known(void *t) {
    for (int k = 0; k < 4; k++) {
        if (t && atomic_load(&seen[k]) == t) {
            return 1;
        }
    }
    return 0;
}

/* the game sets a trigger's slope effect (on the thread it sets it from): a script that returns true takes it over */
/* the handlers in order until one returns true: 1 then */
static int first_taker(NSArray<JSValue *> *fns, NSDictionary *effect) {
    for (JSValue *fn in fns) {
        if ([[fn callWithArguments:@[ effect ]] toBool]) {
            return 1;
        }
    }
    return 0;
}

int scripts_slope(void *t, float s, float e, float lo, float hi, ZNSlope original) {
    atomic_store(&slope_original, original);
    saw(t);
    if (!scripts_live()) {
        return 0;
    }
    __block int taken = 0;
    scripts_run(
        ^{
            NSArray<JSValue *> *fns = [handlers[@"dualsense.slope"] copy];
            if (fns.count) {
                NSDictionary *effect = @{
                    @"trigger" : @((double)(uintptr_t)t),
                    @"start" : @(s),
                    @"end" : @(e),
                    @"lo" : @(lo),
                    @"hi" : @(hi)
                };
                taken = first_taker(fns, effect);
            }
        },
        0
    );
    return taken;
}

/* the game turns a trigger's effect off */
void scripts_off(void *t) {
    saw(t);
    if (!scripts_live()) {
        return;
    }
    scripts_run(
        ^{
            for (JSValue *fn in [handlers[@"dualsense.off"] copy]) {
                [fn callWithArguments:@[ @((double)(uintptr_t)t) ]];
            }
        },
        0
    );
}

static JSValue *on_dualsense(NSString *what, JSValue *fn) {
    JSContext *cx = [JSContext currentContext];
    if (!installing_scripts || !fn.isObject) {
        return fail(
            cx,
            [NSString stringWithFormat:@"game.dualsense.%@: at a script's top level, with a function", what]
        );
    }
    NSString *key = [@"dualsense." stringByAppendingString:[what isEqualToString:@"onSlope"] ? @"slope" : @"off"];
    if (!handlers[key]) {
        handlers[key] = [NSMutableArray array];
    }
    [handlers[key] addObject:fn];
    return [JSValue valueWithBool:YES inContext:cx];
}

static void add_dualsense(JSValue *game) {
    JSValue *ds = [JSValue valueWithNewObjectInContext:game.context];
    ds[@"onSlope"] = ^JSValue *(JSValue *fn) {
        return on_dualsense(@"onSlope", fn);
    };
    ds[@"onOff"] = ^JSValue *(JSValue *fn) {
        return on_dualsense(@"onOff", fn);
    };
    /* the effect on a trigger the handlers saw, through the loader's own call, on the Mac's main queue */
    ds[@"slope"] = ^JSValue *(double trigger, double s, double e, double lo, double hi) {
        JSContext *cx = [JSContext currentContext];
        void *t = (void *)(uintptr_t)trigger;
        const ZNSlope original = atomic_load(&slope_original);
        if (!original || !known(t)) {
            return fail(cx, @"game.dualsense.slope: not a trigger the handlers saw");
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            original(t, (float)s, (float)e, (float)lo, (float)hi);
        });
        return [JSValue valueWithBool:YES inContext:cx];
    };
    game[@"dualsense"] = ds;
}

/* game.h's named offsets and constants (game_offsets.inc, made from it by tools/gen/docs.py) */
static const struct {
    const char *name;
    long long value;
} OFFSETS[] = {

#include "game_offsets.inc"
};

static void add_offsets(JSValue *game) {
    JSValue *offsets = [JSValue valueWithNewObjectInContext:game.context];
    for (size_t i = 0; i < sizeof OFFSETS / sizeof OFFSETS[0]; i++) {
        offsets[@(OFFSETS[i].name)] = @((double)OFFSETS[i].value);
    }
    game[@"offsets"] = offsets;
}

/* ---- the game object ---- */
/* the events game.on takes: the scripts' own and the SDK's (events.def) */
#define EVENT(name, c_data, ts_handler, thread, what) @ #name,
static NSArray<NSString *> *const EVENTS = @[
    @"frame",
    @"ready",
    @"stop",
    @"key",
    @"tick",
    @"command",
#include <zonai/events.def>
];
#undef EVENT

static void add_events(JSValue *game) {
    game[@"on"] = ^JSValue *(NSString *event, JSValue *fn) {
        JSContext *cx = [JSContext currentContext];
        if (!installing_scripts || !fn.isObject) {
            return fail(cx, @"game.on: at a script's top level, with a function");
        }
        if (![EVENTS containsObject:event] && !take_event(event)) { /* another: a library's (game.emit, h->emit) */
            return fail(cx, @"game.on: an event name of 1 to 31 characters");
        }
        if (!handlers[event]) {
            handlers[event] = [NSMutableArray array];
        }
        if ([event isEqualToString:@"tick"]) {
            atomic_store(&wants_tick, 1);
        }
        [handlers[event] addObject:fn];
        return [JSValue valueWithBool:YES inContext:cx];
    };
    game[@"later"] = ^(JSValue *fn) {
        void *kept = (__bridge_retained void *)fn;
        if (!zn_host->on_game_thread(later_on_game, kept)) {
            (void)(__bridge_transfer JSValue *)kept; /* let go here, on the scripts' thread */
            ZN_LOG("game.later: the queue is full");
        }
    };
}

/* why game.switch cannot make full now, or nil */
static NSString *switch_refusal(NSString *full) {
    if (!installing_scripts) {
        return @"at a script's top level";
    }
    if (!ZN_HAS(zn_host, add_switch)) {
        return @"this loader has no switches for scripts";
    }
    if (full.length >= 40) {
        return [NSString stringWithFormat:@"%@: a key of 39 characters at most", full];
    }
    return switches_made >= SWITCHES ? @"8 switches for all scripts, all made" : nil;
}

/* why game.modSwitch cannot read key, or nil */
static NSString *other_refusal(NSString *key) {
    others = others ? others : [NSMutableSet set];
    if (!installing_scripts) {
        return @"at a script's top level";
    }
    NSRange bad = [key rangeOfString:@"^[A-Za-z0-9_.]{1,39}$" options:NSRegularExpressionSearch];
    if (bad.location == NSNotFound) {
        return @"a switch's key: 1 to 39 letters, digits, _ and .";
    }
    return ![others containsObject:key] && others.count >= OTHERS ? @"16 other mods' switches for all scripts" : nil;
}

/* why game.value cannot make one now, or nil */
static NSString *value_refusal(double lo, double hi, double fallback) {
    if (!installing_scripts) {
        return @"at a script's top level";
    }
    if (!(lo < hi)) {
        return @"lo below hi";
    }
    return isfinite(fallback) ? nil : @"a number as its fallback";
}

static void add_switch_and_value(JSValue *game, NSString *stem) {
    game[@"switch"] = ^JSValue *(NSString *title, JSValue *key) {
        NSString *full = [NSString stringWithFormat:@"%@.%@", stem, key.isString ? [key toString] : @"on"];
        JSContext *cx = [JSContext currentContext];
        NSString *why = switch_refusal(full);
        if (why) {
            return fail(cx, [@"game.switch: " stringByAppendingString:why]);
        }
        switches_made++;
        const uint32_t *on = zn_host->add_switch(full.UTF8String, title.UTF8String);
        return [JSValue
            valueWithObject:^BOOL {
                return *on != 0;
            }
                  inContext:cx];
    };
    game[@"modSwitch"] = ^JSValue *(NSString *key) {
        JSContext *cx = [JSContext currentContext];
        NSString *why = other_refusal(key);
        if (why) {
            return fail(cx, [@"game.modSwitch: " stringByAppendingString:why]);
        }
        [others addObject:key];
        const uint32_t *on = zn_host->sw(key.UTF8String); /* (only read: nothing here writes it) */
        return [JSValue
            valueWithObject:^BOOL {
                return __atomic_load_n(on, __ATOMIC_RELAXED) != 0;
            }
                  inContext:cx];
    };
    game[@"value"] = ^JSValue *(NSString *key, NSString *title, double lo, double hi, double fallback) {
        NSString *full = [NSString stringWithFormat:@"%@.%@", stem, key];
        JSContext *cx = [JSContext currentContext];
        NSString *why = value_refusal(lo, hi, fallback);
        const double *v = why ? NULL : zn_host->value(full.UTF8String, title.UTF8String, lo, hi, fallback);
        if (!v) {
            return fail(
                cx,
                [@"game.value: " stringByAppendingString:why ? why : @"no value slot left (64 for all mods)"]
            );
        }
        return [JSValue
            valueWithObject:^double {
                return *v;
            }
                  inContext:cx];
    };
}

/* the HUD's rows of each script (its stem): game.hud.clear() takes them out */
static NSMutableDictionary<NSString *, NSMutableSet<NSString *> *> *hud_keys;
static pthread_mutex_t hud_lock = PTHREAD_MUTEX_INITIALIZER; /* the scripts' thread; a stop's */

static void hud_row(NSString *stem, NSString *key, NSString *spec) {
    if (!ZN_HAS(zn_host, hud)) {
        return;
    }
    pthread_mutex_lock(&hud_lock);
    if (!hud_keys) {
        hud_keys = [NSMutableDictionary dictionary];
    }
    if (!hud_keys[stem]) {
        hud_keys[stem] = [NSMutableSet set];
    }
    if (spec.length) {
        [hud_keys[stem] addObject:key];
    } else {
        [hud_keys[stem] removeObject:key];
    }
    pthread_mutex_unlock(&hud_lock);
    zn_host->hud(ZN_LIB, [NSString stringWithFormat:@"%@.%@", stem, key].UTF8String, spec.UTF8String);
}

/* game.hud.set(key, row), game.hud.clear(key?): the script's rows of the HUD (the loader's, over the game) */
static void add_hud(JSValue *game, NSString *stem) {
    JSValue *hud = [JSValue valueWithNewObjectInContext:game.context];
    hud[@"set"] = ^(NSString *key, JSValue *row) {
        JSValue *json = [[JSContext currentContext][@"JSON"] invokeMethod:@"stringify" withArguments:@[ row ]];
        hud_row(stem, key, json.isString ? [json toString] : @"");
    };
    hud[@"clear"] = ^(JSValue *key) {
        pthread_mutex_lock(&hud_lock);
        NSArray<NSString *> *keys = key.isString ? @[ [key toString] ] : [hud_keys[stem] allObjects];
        pthread_mutex_unlock(&hud_lock);
        for (NSString *k in keys) {
            hud_row(stem, k, @"");
        }
    };
    game[@"hud"] = hud;
}

/* every script's rows of the HUD out (its library stopping, or installed again) */
void scripts_hud_clear(void) {
    pthread_mutex_lock(&hud_lock);
    [hud_keys removeAllObjects];
    pthread_mutex_unlock(&hud_lock);
    if (ZN_HAS(zn_host, hud)) {
        zn_host->hud(ZN_LIB, NULL, NULL);
    }
}

static void add_tools(JSValue *game, NSString *stem) {
    JSValue *natives = game[@"node"]; /* node.state, stop: kept on the function (start: the prelude's) */
    game[@"node"] = ^JSValue *(NSString *name, JSValue *params, JSValue *owner) {
        return call_node(name, params, owner, NO, [JSContext currentContext]);
    };
    for (NSString *key in @[ @"state", @"stop" ]) {
        game[@"node"][key] = natives[key];
    }
    game[@"__node"] = ^JSValue *(NSString *name, JSValue *params, JSValue *owner, BOOL start) {
        return call_node(name, params, owner, start, [JSContext currentContext]);
    };
    game[@"note"] = ^(NSString *text, BOOL bad) {
        zn_host->note(text.UTF8String, bad);
    };
    add_switch_and_value(game, stem);
    add_hud(game, stem);
    add_patches(game);
}

/* JavaScript over the natives: game.enum (each enum made on its first use from game.enums.members), game.pouch.items,
   game.map.overlay and the rest. Written in prelude.ts; prelude.inc is made from it (npm run build), its types taken
   out, as C strings */
static NSString *const PRELUDE = @""
#include "prelude.inc"
    ;

JSContext *new_context(NSString *file) {
    JSContext *cx = [[JSContext alloc] initWithVirtualMachine:vm];
    NSString *stem = file.stringByDeletingPathExtension;
    cx[@"__file"] = file;
    cx.exceptionHandler = ^(JSContext *c, JSValue *e) {
        report(c, e);
    };
    JSValue *game = [JSValue valueWithNewObjectInContext:cx];
    add_natives(game);
    add_events(game);
    add_tools(game, stem);
    add_dualsense(game);
    add_offsets(game);
    add_input(game, stem);
    add_marks(game, stem);
    add_reach(game);
    [[cx evaluateScript:PRELUDE] callWithArguments:@[ game ]];
    add_gamedata(cx, game);
    cx[@"game"] = game;
    cx[@"console"] = @{};
    static const char *const levels[][2] = {{"log", ""}, {"warn", "warning: "}, {"error", "error: "}};
    for (size_t l = 0; l < sizeof levels / sizeof levels[0]; l++) {
        const char *prefix = levels[l][1];
        cx[@"console"][@(levels[l][0])] = ^{
            NSArray *parts = [[JSContext currentArguments] valueForKey:@"toString"];
            zn_host->log("script %s: %s%s", file.UTF8String, prefix, [parts componentsJoinedByString:@" "].UTF8String);
        };
    }
    return cx;
}
