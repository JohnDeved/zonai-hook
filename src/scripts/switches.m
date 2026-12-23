/* game.switch: a script's own switches in the panel (the loader's h->add_switch), read by a call and told by onChange;
   and the onChange of game.value's numbers. The loader writes a switch's or a value's slot whoever turns it (the panel,
   tools/zn's set and value, Scripts above a switch); the library compares the slots with what the scripts were told, in
   C, once a frame on the game's main thread, and runs JavaScript only where the two differ: at the first frame a script
   runs, then at each change. What goes off and on again between two frames is no change. */
#include "scripts/scripts_int.h"

#include <math.h>

enum {
    UNTOLD = -1, /* Own.told: nothing yet */
};

enum {
    RUNNING,
    REPLACED, /* "stop" said for an install: over, or running again when that install is refused */
    STOPPED,  /* "stop" said for an unload */
};

typedef struct {
    const uint32_t *slot;
    NSMutableArray<JSValue *> *fns;
    _Atomic int told; /* what fns were told last */
} Own;

/* a game.value with an onChange */
typedef struct {
    const double *slot;
    NSMutableArray<JSValue *> *fns;
    _Atomic double told; /* NAN: nothing yet (a slot is always a number) */
} Number;

static Own own[SWITCHES];
static int nown;
static Number numbers[NUMBERS];
static int nnumbers;
static _Atomic int phase;
static int resume_id; /* the command thread's */

void switches_install(void) {
    nown = 0;
    nnumbers = 0;
}

/* a switch as its script has it: on while the scripts run at all */
static int is_on(const uint32_t *slot) {
    return __atomic_load_n(slot, __ATOMIC_RELAXED) && scripts_live();
}

/* on the scripts' thread, so never after a "stop" handler. told first: a function that turns the switch itself is told
   at the next frame, not inside this call */
static void tell(Own *s) {
    const int on = is_on(s->slot);
    if (atomic_load(&phase) != RUNNING || on == atomic_load(&s->told)) {
        return;
    }
    atomic_store(&s->told, on);
    for (JSValue *fn in s->fns) {
        [fn callWithArguments:@[ on ? @YES : @NO ]];
    }
}

/* a script is told that Scripts went off too, though nothing else of it runs then: what it shows is to go. One that has
   not run yet has nothing to take back: it is told once it runs */
static int due(const Own *s) {
    const int told = atomic_load(&s->told);
    return s->fns.count && (told == UNTOLD ? scripts_live() : told != is_on(s->slot));
}

static double number_now(const Number *n) {
    double v = 0;
    __atomic_load(n->slot, &v, __ATOMIC_ACQUIRE);
    return v;
}

/* a value is told while the scripts run only: with Scripts off there is nothing to take back */
static int number_due(const Number *n) {
    return scripts_live() && number_now(n) != atomic_load(&n->told);
}

/* as tell, for a value */
static void tell_number(Number *n) {
    const double v = number_now(n);
    if (atomic_load(&phase) != RUNNING || v == atomic_load(&n->told)) {
        return;
    }
    atomic_store(&n->told, v);
    for (JSValue *fn in n->fns) {
        [fn callWithArguments:@[ @(v) ]];
    }
}

/* the switches first: a value's function finds its script told whether it is on */
static void tell_all(void) {
    for (int i = 0; i < nown; i++) {
        if (due(&own[i])) {
            tell(&own[i]);
        }
    }
    for (int i = 0; i < nnumbers; i++) {
        if (number_due(&numbers[i])) {
            tell_number(&numbers[i]);
        }
    }
}

void switches_frame(void) {
    int any = 0;
    for (int i = 0; i < nown; i++) {
        any |= due(&own[i]);
    }
    for (int i = 0; i < nnumbers; i++) {
        any |= number_due(&numbers[i]);
    }
    if (!any || atomic_load(&phase) != RUNNING) {
        return;
    }
    scripts_run(
        ^{
            tell_all();
        },
        GAME_CALLS_MAIN
    );
}

/* the install that was to replace these scripts did not (the loader drops this timer when it does): they are told
   again how their switches stand, since "stop" had them take everything back */
static void resume(void *arg) {
    (void)arg;
    int was = REPLACED;
    for (int i = 0; i < nown; i++) {
        atomic_store(&own[i].told, UNTOLD);
    }
    for (int i = 0; i < nnumbers; i++) {
        atomic_store(&numbers[i].told, (double)NAN);
    }
    atomic_compare_exchange_strong(&phase, &was, RUNNING);
}

void switches_stop(int unloading) {
    int next = STOPPED;
    if (ZN_HAS(zn_host, cancel_delay)) {
        (void)zn_host->cancel_delay(resume_id);
    }
    if (!unloading) {
        resume_id = ZN_HAS(zn_host, delay) ? zn_host->delay(ZN_S(2), ZN_ON_GAME, resume, NULL) : 0;
        next = resume_id ? REPLACED : RUNNING; /* (no timer: told on, sooner than never again) */
    }
    atomic_store(&phase, next);
}

/* why game.switch cannot make full now, or nil */
static NSString *refusal(NSString *full) {
    if (!installing_scripts) {
        return @"at a script's top level";
    }
    if (!ZN_HAS(zn_host, add_switch)) {
        return @"this loader has no switches for scripts";
    }
    if (full.length >= 40) {
        return [NSString stringWithFormat:@"%@: a key of 39 characters at most", full];
    }
    return nown >= SWITCHES ? @"8 switches for all scripts, all made" : nil;
}

static JSValue *new_switch(NSString *full, NSString *title, JSContext *cx) {
    NSString *why = refusal(full);
    if (why) {
        return fail(cx, [@"game.switch: " stringByAppendingString:why]);
    }
    Own *s = &own[nown++];
    const uint32_t *slot = zn_host->add_switch(full.UTF8String, title.UTF8String);
    s->slot = slot;
    s->fns = [NSMutableArray array];
    atomic_store(&s->told, UNTOLD);
    JSValue *reader = [JSValue
        valueWithObject:^BOOL {
            return is_on(slot);
        }
              inContext:cx];
    reader[@"onChange"] = ^JSValue *(JSValue *fn) {
        JSContext *c = [JSContext currentContext];
        if (!installing_scripts || !fn.isObject) {
            return fail(c, @"game.switch: onChange: at a script's top level, with a function");
        }
        [s->fns addObject:fn];
        return [JSValue valueWithBool:YES inContext:c];
    };
    return reader;
}

/* onChange on a game.value's reader; its place here is taken at the first one */
void add_value_changes(JSValue *reader, const double *v) {
    __block Number *n = NULL;
    reader[@"onChange"] = ^JSValue *(JSValue *fn) {
        JSContext *c = [JSContext currentContext];
        if (!installing_scripts || !fn.isObject) {
            return fail(c, @"game.value: onChange: at a script's top level, with a function");
        }
        if (!n && nnumbers == NUMBERS) {
            return fail(c, @"game.value: onChange: 64 values for all scripts, all taken");
        }
        if (!n) {
            n = &numbers[nnumbers++];
            n->slot = v;
            n->fns = [NSMutableArray array];
            atomic_store(&n->told, (double)NAN);
        }
        [n->fns addObject:fn];
        return [JSValue valueWithBool:YES inContext:c];
    };
}

void add_switches(JSValue *game, NSString *stem) {
    game[@"switch"] = ^JSValue *(NSString *title, JSValue *key) {
        NSString *full = [NSString stringWithFormat:@"%@.%@", stem, key.isString ? [key toString] : @"on"];
        return new_switch(full, title, [JSContext currentContext]);
    };
}
