/* Marks: dots and polygons the libraries keep over the game picture (marks; the SDK's map shapes), their points in the
   game's own UI (1920 x 1080, 0, 0 its centre, y up, as its layouts place panes) scaled to the window as the picture
   is: the UI's 16:9 fitted into the window's content and centred. A library's set is replaced whole at each call (its
   points, a clip rectangle they are cut to, an alpha they are drawn at), is its library's by the owner it gave (a
   string literal of the library's: its image), and goes once it is out (marks_drop_stale, at the commit). Set from any
   thread; drawn on the Mac's main thread at its next turn, in one layer over the game's that lets every click through,
   each change without Core Animation's implicit animation.

   This file is the marks' resident shell (never replaced while the game runs; marks_rt.h): the state block, the
   overlay view, the entries the libraries call, the main queue's blocks, and two replaceable parts behind ABI checks,
   each loaded only as a verified copy (verify.m) and switched at the game's frame (renderer_frame, from the runner):
   - the renderer (map.dylib: ZNMapRenderer, the command "renderer"; the built-in one is the same source);
   - the marks' runtime (marks-rt.dylib: ZNMarksRuntime, the command "runtime"; the built-in one is rt/marks_rt.m):
     the queue, its coalescing and timing, the drawing's composition.
   The gate: a call into the runtime counts itself in the generation current when it starts (active), checks it is
   still current (else counts itself out and takes the new one), runs, counts itself out. A generation switched away
   from retires at the first frame its active count is 0: no thread in its code, and none can enter it again. No image
   is ever unloaded (as the loader keeps every library's): retirement is proven idleness, not unmapping. */

#include "loader/internal.h"
#include "loader/ui/marks_rt.h"
#include "loader/ui/ui_int.h"

#import <QuartzCore/QuartzCore.h>

@interface ZNMarksView : NSView
@end

@implementation ZNMarksView

- (NSView *)hitTest:(NSPoint)point {
    (void)point;
    return nil; /* the game keeps every click */
}

- (BOOL)isFlipped {
    return NO; /* y up, as the game's UI */
}

@end

static ZNMarksState state = {.version = ZN_MARKS_STATE, .bytes = sizeof(ZNMarksState), .lock = OS_UNFAIR_LOCK_INIT};
static ZNMarksView *overlay; /* Mac main thread */

/* ---- the renderer: map.dylib or the built-in one (main thread: active, previous) ---- */
static const ZNMapRenderer *active = &zn_map_builtin, *previous;

/* main thread: a set drawn by the active renderer; one that throws is put back to the built-in renderer */
static CALayer *render(const ZNMarkSet *set, CGSize size) {
    @try {
        return active->draw(set, size);
    } @catch (NSException *e) {
        zn_say("renderer: revision %u failed (%s): back to the built-in revision %u", active->revision,
               e.name.UTF8String, zn_map_builtin.revision);
        if (active != &zn_map_builtin) {
            previous = active;
            active = &zn_map_builtin;
            return zn_map_builtin.draw(set, size);
        }
        return nil;
    }
}

/* ---- the overlay (main thread) ---- */
static CALayer *overlay_layer(CGSize *size) {
    NSWindow *w = game_window();
    if (!w) {
        return nil;
    }
    NSView *content = w.contentView;
    if (!overlay || overlay.superview != content) {
        [overlay removeFromSuperview];
        overlay = [[ZNMarksView alloc] initWithFrame:content.bounds];
        overlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        overlay.wantsLayer = YES;
        [content addSubview:overlay positioned:NSWindowAbove relativeTo:nil];
    }
    *size = content.bounds.size;
    return overlay.layer;
}

static void overlay_off(void) {
    [overlay removeFromSuperview];
    overlay = nil;
}

/* ---- the runtime's generations and the gate ---- */
enum { RT_GENS_MOST = 16 }; /* runtimes loaded in one process (none ever unloaded): beyond, a restart */

static RtGen gens[RT_GENS_MOST] = {[0] = {.rt = &zn_marks_rt_builtin, .state = RT_CURRENT, .cdhash = "built-in"}};
static _Atomic int ngens = 1; /* published after its generation is filled in (the command thread, under switching) */
static _Atomic(RtGen *) current = &gens[0];
static _Atomic(RtGen *) pending, came_from;
static atomic_bool switching; /* a switch staged, published or being checked */
_Atomic uint64_t rt_backouts, rt_retire_waits;

RtGen *rt_enter(void) {
    for (;;) {
        RtGen *g = atomic_load(&current);
        atomic_fetch_add(&g->active, 1);
        if (atomic_load(&current) == g) {
            atomic_fetch_add(&g->entries, 1);
            return g;
        }
        atomic_fetch_sub(&g->active, 1); /* switched meanwhile: never ran, counted out */
        atomic_fetch_add(&rt_backouts, 1);
    }
}

void rt_leave(RtGen *g) {
    atomic_fetch_sub(&g->active, 1);
}

RtGen *rt_current(void) {
    return atomic_load(&current);
}

ZNMarksState *marks_state(void) {
    return &state;
}

static atomic_bool drain_posted;

static void post_drain(void) {
    if (atomic_exchange(&drain_posted, true)) {
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        atomic_store(&drain_posted, false); /* a set from now on posts a drain of its own */
        RtGen *g = rt_enter();
        g->rt->drain(&shell_table);
        rt_leave(g);
    });
}

/* main thread: the marks shown drawn again by the runtime current now */
static void redraw_now(void) {
    RtGen *g = rt_enter();
    g->rt->redraw(&shell_table);
    rt_leave(g);
}

static uint64_t shell_frames(void) {
    return zn_frames();
}

const ZNMarksShell shell_table = {ZN_MARKS_RT_ABI, sizeof(ZNMarksShell), &state, post_drain, shell_frames,
                                  overlay_layer,   overlay_off,          render, zn_say};

/* ---- the entries the libraries call (ZNHost's), and the commit's ---- */
static void submit(const char *owner, const ZNMarkSet *set, int legacy) {
    const void *image = owner ? image_of(owner) : NULL;
    if (!image) {
        zn_say("marks: an owner that is a string of the library's own (ZN_LIB)");
        return;
    }
    RtGen *g = rt_enter();
    g->rt->submit(&shell_table, image, legacy, set);
    rt_leave(g);
}

void h_marks(const char *owner, const ZNMarkSet *set) {
    submit(owner, set, 0);
}

/* Retain the original loader slot and keep its dots independent from the shape layer. */
void h_blips(const char *owner, const ZNMark *marks, int n) {
    if (n < 0 || n > MARKS_MOST || (n && !marks)) {
        return;
    }
    ZNShapeMark dots[MARKS_MOST];
    float xy[2 * MARKS_MOST];
    for (int i = 0; i < n; i++) {
        xy[2 * i] = marks[i].x;
        xy[2 * i + 1] = marks[i].y;
        dots[i] = (ZNShapeMark){.fill = (marks[i].rgb << 8) | 255U, .line = 0x000000b0U,
                                .size = 12.0F, .first = (uint16_t)i, .count = 1};
    }
    const ZNMarkSet set = {.marks = dots, .xy = xy, .n = n, .points = n, .alpha = 1.0F};
    submit(owner, &set, 1);
}

/* at a commit: the marks of libraries no longer in */
void marks_drop_stale(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        RtGen *g = rt_enter();
        g->rt->drop_stale(&shell_table, image_in);
        rt_leave(g);
    });
}

/* the command "marks" */
void marks_say(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        const NSSize size = game_window().contentView.bounds.size;
        RtGen *g = rt_enter();
        g->rt->say(&shell_table, size);
        rt_leave(g);
    });
}

/* ---- the renderer's switches (renderer_command: the command thread; renderer_frame: the game's) ---- */
static atomic_bool renderer_switching;
static _Atomic(const ZNMapRenderer *) renderer_pending;
static const ZNMapRenderer rollback_request = {0};
static const ZNMapRenderer good_request = {0};

static const ZNMapRenderer *prepare_map(int optional) {
    char source[1300];
    char why[512];
    char cdhash[41] = "";
    snprintf(source, sizeof source, "%s/map.dylib", dir);
    if (optional && access(source, F_OK) != 0) {
        return NULL;
    }
    void *handle = image_load_verified(source, "map", cdhash, why, sizeof why);
    if (!handle) {
        say("renderer: refused %s", why);
        return NULL;
    }
    const ZNMapRenderer *r = dlsym(handle, "zn_map_renderer");
    if (!r || r->abi != ZN_MAP_ABI || r->bytes != sizeof *r || r->set_bytes != sizeof(ZNMarkSet)
        || r->mark_bytes != sizeof(ZNShapeMark) || !r->draw) {
        say("renderer: rejected incompatible map ABI");
        return NULL;
    }
    say("renderer: revision %u verified (cdhash %s)", r->revision, cdhash);
    return r;
}

void renderer_command(const char *action) {
    if (!strcmp(action, "status")) {
        dispatch_async(dispatch_get_main_queue(), ^{
            zn_say("renderer: active %u%s previous %u busy %d", active->revision,
                   active == &zn_map_builtin ? " (built-in)" : "", previous ? previous->revision : 0,
                   (int)atomic_load(&renderer_switching));
        });
        return;
    }
    const int rollback = !strcmp(action, "rollback");
    const int good = !strcmp(action, "good");
    const int startup = !strcmp(action, "startup");
    if (!rollback && !good && !startup && strcmp(action, "reload")) {
        say("renderer: use reload, rollback, good or status");
        return;
    }
    if (atomic_exchange(&renderer_switching, true)) {
        say("renderer: switch pending");
        return;
    }
    const ZNMapRenderer *next = rollback ? &rollback_request : good ? &good_request : prepare_map(startup);
    if (!next) {
        atomic_store(&renderer_switching, false);
        return;
    }
    atomic_store(&renderer_pending, next);
    say("renderer: queued %s for next frame", action);
}

/* ---- the runtime's switches ---- */
static const char *const STATE_NAMES[] = {"free", "staged", "current", "draining", "retired", "failed"};

static RtGen *stage_runtime(int optional, char *why, size_t n) {
    char source[1300];
    snprintf(source, sizeof source, "%s/marks-rt.dylib", dir);
    if (optional && access(source, F_OK) != 0) {
        snprintf(why, n, "none at %s: the built-in runtime stays", source);
        return NULL;
    }
    const int at = atomic_load(&ngens);
    if (at == RT_GENS_MOST) {
        snprintf(why, n, "%d runtimes loaded: a restart frees them", RT_GENS_MOST);
        return NULL;
    }
    char cdhash[41] = "";
    void *handle = image_load_verified(source, "marks-rt", cdhash, why, n);
    if (!handle) {
        return NULL;
    }
    const ZNMarksRuntime *rt = dlsym(handle, "zn_marks_runtime");
    if (!rt || rt->abi != ZN_MARKS_RT_ABI || rt->bytes != sizeof(ZNMarksRuntime)
        || rt->shell_bytes != sizeof(ZNMarksShell)) {
        snprintf(why, n,
                 "rejected incompatible marks runtime ABI %u (%u bytes): the loader's is %d (%zu): a loader "
                 "restart is needed",
                 rt ? rt->abi : 0, rt ? rt->bytes : 0, ZN_MARKS_RT_ABI, sizeof(ZNMarksRuntime));
        return NULL;
    }
    if (rt->state != state.version) {
        snprintf(why, n, "rejected marks state layout %u, the loader's %u: a loader restart is needed", rt->state,
                 state.version);
        return NULL;
    }
    if (!rt->prepare(&shell_table)) {
        snprintf(why, n, "revision %u refused to prepare: the current one stays", rt->revision);
        return NULL;
    }
    RtGen *g = &gens[at];
    g->handle = handle;
    g->rt = rt;
    snprintf(g->cdhash, sizeof g->cdhash, "%s", cdhash);
    atomic_store(&g->state, RT_STAGED);
    atomic_store(&ngens, at + 1);
    return g;
}

/* a generation already loaded staged again (rollback, good): prepare asked again */
static RtGen *restage(RtGen *g, char *why, size_t n) {
    if (!g || g == atomic_load(&current)) {
        snprintf(why, n, "nothing to go back to");
        return NULL;
    }
    if (atomic_load(&g->state) == RT_FAILED) {
        snprintf(why, n, "revision %u failed its check: not again", g->rt->revision);
        return NULL;
    }
    if (!g->rt->prepare(&shell_table)) {
        snprintf(why, n, "revision %u refuses the state now", g->rt->revision);
        return NULL;
    }
    return g;
}

void runtime_command(const char *action) {
    if (!strcmp(action, "status")) {
        RtGen *now = atomic_load(&current);
        say("runtime: active revision %u (%s) busy %d, %llu calls turned away at a switch, %llu retirements put off",
            now->rt->revision, now->cdhash, (int)atomic_load(&switching),
            (unsigned long long)atomic_load(&rt_backouts), (unsigned long long)atomic_load(&rt_retire_waits));
        for (int i = 0; i < atomic_load(&ngens); i++) {
            say("runtime: %d revision %u %s, %lld in flight, %llu calls (%s)", i, gens[i].rt->revision,
                STATE_NAMES[atomic_load(&gens[i].state)], (long long)atomic_load(&gens[i].active),
                (unsigned long long)atomic_load(&gens[i].entries), gens[i].cdhash);
        }
        return;
    }
    const int startup = !strcmp(action, "startup");
    const int rollback = !strcmp(action, "rollback");
    const int good = !strcmp(action, "good");
    if (!startup && !rollback && !good && strcmp(action, "reload")) {
        say("runtime: use reload, rollback, good or status");
        return;
    }
    if (atomic_exchange(&switching, true)) {
        say("runtime: switch pending");
        return;
    }
    char why[512] = "";
    RtGen *next = rollback ? restage(atomic_load(&came_from), why, sizeof why)
                : good     ? restage(&gens[0], why, sizeof why)
                           : stage_runtime(startup, why, sizeof why);
    if (!next) {
        say("runtime: %s: %s", action, why);
        atomic_store(&switching, false);
        return;
    }
    atomic_store(&pending, next);
    say("runtime: queued %s of revision %u for next frame", action, next->rt->revision);
}

/* main thread: the generation just published checked (counted in it while it runs), then the marks drawn by the one
   current; a failure goes back to the one before (or the built-in one) at the next frame */
static void check_published(RtGen *g, RtGen *before) {
    dispatch_async(dispatch_get_main_queue(), ^{
        atomic_fetch_add(&g->active, 1);
        const int ok = g->rt->check(&shell_table);
        atomic_fetch_sub(&g->active, 1);
        if (ok) {
            zn_say("runtime: revision %u (%s) checked", g->rt->revision, g->cdhash);
            redraw_now();
            atomic_store(&switching, false);
            return;
        }
        atomic_store(&g->state, RT_FAILED);
        RtGen *back = before && atomic_load(&before->state) != RT_FAILED ? before : &gens[0];
        zn_say("runtime: revision %u failed its check: back to revision %u at the next frame", g->rt->revision,
               back->rt->revision);
        atomic_store(&pending, back); /* switching stays set: the rollback's own check clears it */
    });
}

/* the game's main thread, at the runner (between the frame's draw and calc): a staged runtime published, idle
   generations retired, a staged renderer handed to the main thread */
void renderer_frame(void) {
    RtGen *next = atomic_exchange(&pending, NULL);
    if (next) {
        RtGen *was = atomic_exchange(&current, next);
        if (was != next) {
            atomic_store(&came_from, was);
            if (atomic_load(&was->state) != RT_FAILED) {
                atomic_store(&was->state, RT_DRAINING);
            }
            was->retired = 0;
        }
        atomic_store(&next->state, RT_CURRENT);
        zn_say("runtime: revision %u (%s) published at frame %llu", next->rt->revision, next->cdhash,
               (unsigned long long)zn_frames());
        check_published(next, was != next ? was : NULL);
    }
    RtGen *now = atomic_load(&current);
    for (int i = 0; i < atomic_load(&ngens); i++) {
        RtGen *g = &gens[i];
        const int s = atomic_load(&g->state);
        if (g == now || g->retired || (s != RT_DRAINING && s != RT_FAILED)) {
            continue;
        }
        if (atomic_load(&g->active) != 0) {
            atomic_fetch_add(&rt_retire_waits, 1);
            continue;
        }
        g->entries_at_retire = atomic_load(&g->entries);
        g->retired = 1;
        if (s == RT_DRAINING) {
            atomic_store(&g->state, RT_RETIRED);
        }
        zn_say("runtime: revision %u retired (idle after %llu calls)", g->rt->revision,
               (unsigned long long)g->entries_at_retire);
    }

    if (!atomic_load(&renderer_pending)) {
        return;
    }
    const ZNMapRenderer *r = atomic_exchange(&renderer_pending, NULL);
    if (!r) {
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        const ZNMapRenderer *target = r == &rollback_request ? previous : r == &good_request ? &zn_map_builtin : r;
        if (target && target != active) {
            previous = active;
            active = target;
            redraw_now(); /* the marks shown drawn by the new renderer now */
            zn_say("renderer: active revision %u%s", active->revision, active == &zn_map_builtin ? " (built-in)" : "");
        } else {
            zn_say(target ? "renderer: already active" : "renderer: no previous generation");
        }
        atomic_store(&renderer_switching, false);
    });
}

/* the renderer active now (main thread), for the tests and the command "renderer status" */
const ZNMapRenderer *renderer_active(void) {
    return active;
}
