// The marks' shell and replaceable runtime through the loader's own entry points (h_marks, h_blips, marks_drop_stale,
// marks_say, renderer_command, runtime_command, renderer_frame), linked from the real sources (ui/marks.m,
// rt/marks_rt.m, verify.m, renderer/map.m) against signed fixtures in an offline data folder. No game: a thread plays
// the game's frames, an offscreen window (never shown) the game's. Checks: coalescing and timing; ABI, state layout,
// prepare and signature refusals; publishing at a frame; pending UI work on the new runtime; a call in flight holding
// retirement; a failed check rolled back; repeated swaps and rollbacks of runtime and renderer under concurrent
// updates; a pinned library's marks kept byte for byte throughout; the renderer's fault fallback; the exact known good
// built-in runtime and renderer (rev 3, round polygons masked).
// argv: data dir (gen/ and runtime-allow.txt made), fixtures dir
#include "loader/internal.h" /* the loader's own declarations of every entry point used here */
#include "loader/ui/marks_rt.h"
#include "loader/ui/ui_int.h"
#import <AppKit/AppKit.h>
#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <sys/stat.h>

// ---- the loader around the shell, stood in ----
char dir[1100];
static const char *fixtures;
static NSWindow *window;
static const void *volatile gone;
_Atomic uint64_t frames; /* the loader's (services.m): the runner's count, here the test's */
NSWindow *game_window(void) { return window; }
const void *image_of(const void *fn) { return fn; }
int image_in(const void *base) { return base != NULL && base != gone; }
uint64_t zn_frames(void) { return atomic_load(&frames); }
NSString *zn_string(const char *s) { return s ? [NSString stringWithUTF8String:s] : nil; }
static atomic_bool quiet;
__attribute__((format(printf, 1, 0))) static void logv(const char *fmt, va_list a) {
    if (!atomic_load(&quiet)) {
        vprintf(fmt, a);
        putchar('\n');
    }
}
void say(const char *fmt, ...) { va_list a; va_start(a, fmt); logv(fmt, a); va_end(a); }
void zn_say(const char *fmt, ...) { va_list a; va_start(a, fmt); logv(fmt, a); va_end(a); }

// ---- helpers ----
static void pump(void) {
    __block BOOL done = NO;
    dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
    while (!done) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    }
}

static void frame(void) { // the runner: the game's frame count, then the shell's frame work
    atomic_fetch_add(&frames, 1);
    renderer_frame();
}

static void settle(void) { // a published switch checked, a rollback after a failed check published and checked
    for (int i = 0; i < 4; i++) {
        frame();
        pump();
    }
}

static void place(const char *fixture, const char *as) {
    NSString *from = [zn_string(fixtures) stringByAppendingPathComponent:zn_string(fixture)];
    NSString *to = [zn_string(dir) stringByAppendingPathComponent:zn_string(as)];
    [NSFileManager.defaultManager removeItemAtPath:to error:nil];
    assert([NSFileManager.defaultManager copyItemAtPath:from toPath:to error:nil]);
}

static const char *const OWNERS[3] = {"lib-a", "lib-b", "lib-c"};
static const char *const PINNED = "lib-pinned"; // set once, never again: its marks must survive everything
static const char *const GONE = "lib-gone";

static void submit(const char *owner, float tag, int n) {
    ZNShapeMark m[2] = {{.fill = 0xffffffffU, .size = 16, .first = 0, .count = 1},
                        {.fill = 0xff0000ffU, .size = 16, .first = 1, .count = 1}};
    float xy[4] = {tag, 0, tag, 10};
    ZNMarkSet set = {m, xy, n, n, {0, 0, 0, 0}, 1};
    h_marks(owner, &set);
}

static const ZNMarksSlot *slot_of(const void *image) {
    ZNMarksState *s = marks_state();
    for (int i = 0; i < s->owned_n; i++) {
        if (s->owned[i].image == image) {
            return &s->owned[i];
        }
    }
    return NULL;
}

/* every set counted once: drawn over, or stored, or still waiting */
static void check_conserved(void) {
    ZNMarksState *s = marks_state();
    os_unfair_lock_lock(&s->lock);
    const uint64_t sets = atomic_load(&s->sets);
    const uint64_t sum = atomic_load(&s->superseded) + atomic_load(&s->stored) + (uint64_t)s->waiting_n;
    os_unfair_lock_unlock(&s->lock);
    assert(sets == sum);
}

static ZNMarksSlot pinned_copy;
static ZNShapeMark pinned_marks[3];
static float pinned_xy[8];

static void pin(void) {
    // a minimap polygon on the round minimap plus a dot: the marks a library set once and expects to stay
    pinned_marks[0] = (ZNShapeMark){.fill = 0x40c0ff80U, .line = 0x40c0ffffU, .size = 3, .first = 0, .count = 3};
    pinned_marks[1] = (ZNShapeMark){.fill = 0xff4fd8ffU, .line = 0x000000b0U, .size = 16, .first = 3, .count = 1};
    const float xy[8] = {700, -300, 880, -300, 765, -480, 765, -360};
    memcpy(pinned_xy, xy, sizeof xy);
    ZNMarkSet set = {pinned_marks, pinned_xy, 2, 4, {765, -360, 249, 249}, 0.75F};
    h_marks(PINNED, &set);
    pump();
    const ZNMarksSlot *p = slot_of(PINNED);
    assert(p && p->n == 2 && p->points == 4);
    pinned_copy = *p;
}

static void check_pinned(void) {
    const ZNMarksSlot *p = slot_of(PINNED);
    assert(p && p->seq == pinned_copy.seq && p->n == 2 && p->points == 4 && p->alpha == 0.75F);
    assert(!memcmp(p->marks, pinned_marks, sizeof pinned_marks[0] * 2) && !memcmp(p->xy, pinned_xy, sizeof pinned_xy));
    assert(!memcmp(p->clip, pinned_copy.clip, sizeof p->clip));
}

/* the overlay's layers: one per set drawn, the pinned set's polygon masked to the minimap's disc */
static CALayer *overlay_root(void) {
    for (NSView *v in window.contentView.subviews) {
        if ([NSStringFromClass([v class]) isEqualToString:@"ZNMarksView"]) {
            return v.layer;
        }
    }
    return nil;
}

static void check_drawn_round(void) {
    CALayer *root = overlay_root();
    assert(root && (int)root.sublayers.count == marks_state()->owned_n);
    int masked = 0;
    for (CALayer *set in root.sublayers) {
        for (CALayer *mark in set.sublayers) {
            masked += mark.mask != nil;
        }
    }
    assert(masked == 1); // only the pinned minimap polygon: dots and the full map's marks are never masked
}

static void refused(const char *what, const char *fixture) {
    RtGen *was = rt_current();
    const uint64_t sets = atomic_load(&marks_state()->sets);
    place(fixture, "marks-rt.dylib");
    printf("-- %s:\n", what);
    runtime_command("reload");
    settle();
    assert(rt_current() == was && atomic_load(&marks_state()->sets) == sets);
    check_pinned();
}

static RtGen *reload(const char *fixture, unsigned revision) {
    place(fixture, "marks-rt.dylib");
    runtime_command("reload");
    settle();
    RtGen *g = rt_current();
    assert(g->rt->revision == revision && atomic_load(&g->state) == RT_CURRENT);
    return g;
}

// ---- 1. coalescing and timing through h_marks, the built-in runtime ----
static atomic_bool producing;
static void *produce(void *arg) {
    (void)arg;
    for (int i = 1; i <= 120; i++) {
        atomic_fetch_add(&frames, 1);
        submit(OWNERS[0], (float)i, 1);
        usleep(16667);
    }
    atomic_store(&producing, false);
    return NULL;
}

static void timing(const char *name, int stall_ms) {
    ZNMarksState *s = marks_state();
    const uint64_t sets0 = atomic_load(&s->sets);
    const uint64_t over0 = atomic_load(&s->superseded);
    atomic_store(&s->frames_most, 0);
    atomic_store(&producing, true);
    pthread_t t;
    assert(pthread_create(&t, NULL, produce, NULL) == 0);
    uint64_t last = zn_now_ns();
    while (atomic_load(&producing)) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
        if (stall_ms && zn_now_ns() - last >= 200000000ULL) {
            usleep((useconds_t)stall_ms * 1000U);
            last = zn_now_ns();
        }
    }
    pthread_join(t, NULL);
    pump();
    const uint64_t sets = atomic_load(&s->sets) - sets0;
    const uint64_t over = atomic_load(&s->superseded) - over0;
    printf("timing %s: %llu sets, %llu drawn over, lag most %llu frames %.2f ms\n", name, (unsigned long long)sets,
           (unsigned long long)over, (unsigned long long)atomic_load(&s->frames_most),
           (double)atomic_load(&s->ns_most) / 1e6);
    assert(sets == 120 && slot_of(OWNERS[0])->xy[0] == 120.0F);
    if (stall_ms) {
        assert(over > 0 && atomic_load(&s->frames_most) >= 2 && atomic_load(&s->frames_most) <= 6);
    } else {
        assert(atomic_load(&s->frames_most) <= 1);
    }
    check_conserved();
}

// ---- 6. the race ----
enum { FINAL = 100000 }; // each library's last set: the one that must be shown
static atomic_bool racing, submitting;
static _Atomic int submitters_done;

static void *game_thread(void *arg) {
    (void)arg;
    while (atomic_load(&racing)) {
        frame();
        usleep(100);
    }
    return NULL;
}

static void *submitter(void *arg) {
    const int k = (int)(intptr_t)arg;
    for (int i = 1; atomic_load(&submitting); i++) {
        submit(OWNERS[k], (float)i, 1 + (i & 1));
        if (k == 2 && i % 50 == 0) {
            h_blips(OWNERS[k], &(ZNMark){(float)i, 0, 0xffffff}, 1); // the legacy slot beside it
        }
        if (i % 32 == 0) {
            usleep(200);
        }
    }
    submit(OWNERS[k], (float)FINAL, 1);
    atomic_fetch_add(&submitters_done, 1);
    return NULL;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 3);
        setvbuf(stdout, NULL, _IONBF, 0);
        assert(strlcpy(dir, argv[1], sizeof dir) < sizeof dir);
        fixtures = argv[2];
        [NSApplication sharedApplication];
        window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1920, 1080)
                                             styleMask:NSWindowStyleMaskBorderless
                                               backing:NSBackingStoreBuffered
                                                 defer:YES]; // never ordered front

        // 0. startup: no marks-rt.dylib (the built-in runtime stays), the rev 3 renderer verified and published
        runtime_command("startup");
        place("map.dylib", "map.dylib");
        renderer_command("startup");
        settle();
        RtGen *builtin = rt_current();
        assert(builtin->rt == &zn_marks_rt_builtin && builtin->handle == NULL);
        assert(renderer_active() != &zn_map_builtin && renderer_active()->revision == 3);
        assert(zn_map_builtin.revision == 3); // the known good renderer built in: the same rev 3 source

        // 1. coalescing and timing
        pin();
        check_drawn_round();
        timing("free main thread", 0);
        timing("main stalls 50 ms every 200 ms", 50);
        check_pinned();

        // 2. refusals: nothing changes
        refused("tampered", "rt-tampered.dylib");
        refused("unlisted", "rt-unlisted.dylib");
        refused("ABI", "rt-abi2.dylib");
        refused("state layout", "rt-state2.dylib");
        refused("prepare", "rt-refuse.dylib");
        {
            char allow[1200];
            char moved[1200];
            snprintf(allow, sizeof allow, "%s/runtime-allow.txt", dir);
            snprintf(moved, sizeof moved, "%s/runtime-allow.moved", dir);
            assert(rename(allow, moved) == 0);
            refused("no allow list", "rt-v2.dylib");
            assert(rename(moved, allow) == 0 && chmod(allow, 0666) == 0);
            refused("allow list writable by others", "rt-v2.dylib");
            assert(chmod(allow, 0600) == 0);
            const ZNMapRenderer *r = renderer_active();
            place("map-bad.dylib", "map.dylib");
            printf("-- renderer ABI:\n");
            renderer_command("reload");
            settle();
            assert(renderer_active() == r);
        }

        // 3. a switch with UI work pending: the drain queued under the built-in runtime runs v2's code
        submit(OWNERS[1], 20, 1); // its drain queued, not run
        place("rt-v2.dylib", "marks-rt.dylib");
        runtime_command("reload");
        frame(); // published before the main thread ran that drain
        RtGen *v2 = rt_current();
        assert(v2->rt->revision == 2);
        // nothing in flight in it: retired at the very frame it was switched from (the gate keeps late callers out)
        assert(atomic_load(&builtin->state) == RT_RETIRED && builtin->retired);
        const uint64_t builtin_calls = atomic_load(&builtin->entries);
        submit(OWNERS[0], 11, 1);
        pump();
        settle();
        assert(atomic_load(&builtin->entries) == builtin_calls); // nothing ran in it after the switch
        assert(builtin->retired && builtin->entries_at_retire == builtin_calls);
        assert(slot_of(OWNERS[0])->xy[0] == 11.0F && slot_of(OWNERS[1])->xy[0] == 20.0F);
        check_pinned();
        check_conserved();
        check_drawn_round();

        // 4. a call in flight in v2 holds its retirement; new calls reach v3 meanwhile
        RtGen *in_v2 = rt_enter();
        assert(in_v2 == v2);
        place("rt-v3.dylib", "marks-rt.dylib");
        runtime_command("reload");
        frame();
        RtGen *v3 = rt_current();
        assert(v3->rt->revision == 3 && atomic_load(&v2->state) == RT_DRAINING);
        const uint64_t waits = atomic_load(&rt_retire_waits);
        settle();
        assert(!v2->retired && atomic_load(&rt_retire_waits) > waits);
        submit(OWNERS[0], 12, 1);
        pump();
        assert(slot_of(OWNERS[0])->xy[0] == 12.0F);
        rt_leave(in_v2);
        frame();
        assert(v2->retired && atomic_load(&v2->state) == RT_RETIRED);
        check_pinned();

        // 5. a runtime failing its check once published: back to v3 at the next frame, marks kept, never again
        place("rt-checkfail.dylib", "marks-rt.dylib");
        runtime_command("reload");
        settle();
        assert(rt_current() == v3);
        RtGen *bad = NULL;
        for (RtGen *g = v3 + 1; g < v3 + 4; g++) {
            bad = g->rt && g->rt->revision == 7 ? g : bad;
        }
        assert(bad && atomic_load(&bad->state) == RT_FAILED);
        runtime_command("rollback"); // came_from is the failed one: refused
        settle();
        assert(rt_current() == v3);
        check_pinned();
        check_conserved();

        // 6. repeated rollbacks (v3 <-> v2) and renderer requests under a game thread's frames and three libraries
        reload("rt-v2.dylib", 2); // a fresh v2 copy (its own generation)
        atomic_store(&racing, true);
        atomic_store(&submitting, true);
        atomic_store(&quiet, true);
        pthread_t game;
        pthread_t subs[3];
        assert(pthread_create(&game, NULL, game_thread, NULL) == 0);
        for (int k = 0; k < 3; k++) {
            assert(pthread_create(&subs[k], NULL, submitter, (void *)(intptr_t)k) == 0);
        }
        int requests = 0;
        int renders = 0;
        int swaps = 0;
        RtGen *seen = rt_current();
        const ZNMapRenderer *seen_r = renderer_active();
        int renderer_swaps = 0;
        while (swaps < 40 || renderer_swaps < 6) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.003, true);
            runtime_command("rollback"); // refused while one is pending or being checked
            requests++;
            if (requests % 15 == 0) {
                place(renders % 2 ? "map.dylib" : "map-v2.dylib", "map.dylib");
                renderer_command("reload"); // refused while one is pending
                renders++;
            }
            swaps += rt_current() != seen;
            seen = rt_current();
            renderer_swaps += renderer_active() != seen_r;
            seen_r = renderer_active();
        }
        atomic_store(&submitting, false);
        for (int k = 0; k < 3; k++) {
            pthread_join(subs[k], NULL);
        }
        for (int i = 0; i < 50; i++) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        }
        atomic_store(&racing, false);
        pthread_join(game, NULL);
        settle();
        atomic_store(&quiet, false);
        runtime_command("status");
        for (int k = 0; k < 3; k++) {
            assert(slot_of(OWNERS[k])->xy[0] == (float)FINAL); // each library's newest set shown
        }
        check_pinned();
        check_conserved();
        RtGen *now = rt_current();
        for (RtGen *g = builtin; g < builtin + 16 && g->rt; g++) {
            if (g != now) {
                assert(g->retired && atomic_load(&g->active) == 0);
                assert(atomic_load(&g->entries) == g->entries_at_retire); // never entered once retired
            }
        }
        printf("race: %d rollback requests, %d runtime swaps seen, %d renderer reload requests, %d renderer swaps seen, "
               "%llu sets, %llu turned away at a switch, %llu retirements put off for calls in flight\n",
               requests, swaps, renders, renderer_swaps, (unsigned long long)atomic_load(&marks_state()->sets), (unsigned long long)atomic_load(&rt_backouts),
               (unsigned long long)atomic_load(&rt_retire_waits));
        // pump before the window's check: the renderer requests' redraws
        pump();
        check_drawn_round();

        // 7. a renderer that throws: the built-in one (rev 3) takes over, the marks still drawn, round still masked
        place("map-throw.dylib", "map.dylib");
        renderer_command("reload");
        settle();
        submit(OWNERS[0], 13, 1);
        pump();
        assert(renderer_active() == &zn_map_builtin);
        check_drawn_round();

        // 8. the exact known good: the built-in runtime and renderer, from any state
        reload("rt-v3.dylib", 3);
        place("map.dylib", "map.dylib");
        renderer_command("reload");
        settle();
        assert(renderer_active() != &zn_map_builtin);
        runtime_command("good");
        renderer_command("good");
        settle();
        assert(rt_current() == builtin && rt_current()->rt == &zn_marks_rt_builtin);
        assert(renderer_active() == &zn_map_builtin);
        check_pinned();
        check_conserved();
        check_drawn_round();

        // 9. the commit's drop and the command "marks" still go through the current runtime
        submit(GONE, 1, 1);
        pump();
        gone = GONE;
        marks_drop_stale();
        pump();
        assert(!slot_of(GONE) && slot_of(PINNED));
        marks_say();
        pump();
        check_pinned();
        puts("PASS coalescing/timing, signature/ABI/state/prepare refusals, frame-safe publish, pending UI work on the "
             "new runtime, in-flight call holds retirement, failed check rolled back, swaps and rollbacks under "
             "concurrent updates, pinned marks kept, renderer fault fallback, exact built-in known good (rev 3)");
    }
}
