/* When the preludes' timers run (game.after, and then() of a started node: prelude.ts): each says when it wants to be
   called next, the library keeps the soonest and compares it with the clock in C, once a frame on the game's main
   thread. JavaScript runs only once that time has come: nothing while no timer is due and no node is waited for. */
#include "scripts/scripts_int.h"

#include <math.h>

static NSString *const DUE = @"timers.due";       /* the preludes' functions, in handlers */
static _Atomic double soonest = (double)INFINITY; /* ms as Date.now() has them; written on the scripts' thread only */

void timers_install(void) {
    atomic_store(&soonest, (double)INFINITY);
}

/* game.__due(fn): fn once a time asked for has come; game.__wake(at): not later than at. The prelude takes both away */
void add_timers(JSValue *game) {
    game[@"__due"] = ^(JSValue *fn) {
        if (!handlers[DUE]) {
            handlers[DUE] = [NSMutableArray array];
        }
        [handlers[DUE] addObject:fn];
    };
    game[@"__wake"] = ^(double at) {
        if (at < atomic_load(&soonest)) { /* (no number: never) */
            atomic_store(&soonest, at);
        }
    };
}

void timers_frame(void) {
    if (!scripts_live() || NSDate.date.timeIntervalSince1970 * 1000 < atomic_load(&soonest)) {
        return;
    }
    scripts_run(
        ^{
            atomic_store(&soonest, (double)INFINITY); /* each asks again for what it has left */
            for (JSValue *fn in [handlers[DUE] copy]) {
                [fn callWithArguments:@[]];
            }
        },
        GAME_CALLS_MAIN
    );
}
