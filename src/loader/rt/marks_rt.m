/* The marks' runtime (marks_rt.h): the libraries' sets queued from any thread, each owner's latest only, one drain on
   the main queue storing them and drawing once (a main thread that falls behind the game's frames draws the newest set
   once, never a backlog of older sets in turn), the timing the command "marks" reports, and the drawing's composition
   (one layer per set from the active renderer, in one transaction without implicit animation). Built into the loader
   (zn_marks_rt_builtin: the known good runtime) and as a plugin (MARKS_RT_PLUGIN: zn_marks_runtime in marks-rt.dylib).
   Keeps no state of its own: everything is the shell's state block. Test builds: MARKS_RT_REVISION, MARKS_RT_REFUSE (a
   prepare that refuses), MARKS_RT_CHECK_FAILS (a check that fails once published), MARKS_RT_STATE, MARKS_RT_ABI. */
#include "loader/ui/marks_rt.h"

#import <AppKit/AppKit.h>
#include <stdlib.h>
#include <string.h>

#ifndef MARKS_RT_REVISION
#define MARKS_RT_REVISION 1
#endif
#ifndef MARKS_RT_STATE
#define MARKS_RT_STATE ZN_MARKS_STATE
#endif
#ifndef MARKS_RT_ABI
#define MARKS_RT_ABI ZN_MARKS_RT_ABI
#endif

static const CGFloat UI_W = 1920, UI_H = 1080; /* the game's UI (its layouts' root pane) */

static void slot_free(ZNMarksSlot *s) {
    free(s->marks);
    free(s->xy);
    *s = (ZNMarksSlot){0};
}

static void most(_Atomic uint64_t *m, uint64_t v) {
    uint64_t was = atomic_load(m);
    while (v > was && !atomic_compare_exchange_weak(m, &was, v)) {
    }
}

static int rt_prepare(const ZNMarksShell *s) {
#ifdef MARKS_RT_REFUSE
    s->say("marks runtime %d: refusing to prepare (test build)", MARKS_RT_REVISION);
    return 0;
#else
    return s->abi == ZN_MARKS_RT_ABI && s->bytes == sizeof(ZNMarksShell) && s->state
        && s->state->version == MARKS_RT_STATE && s->state->bytes == sizeof(ZNMarksState);
#endif
}

/* the state's invariants as this runtime keeps them (main thread) */
static int rt_check(const ZNMarksShell *s) {
#ifdef MARKS_RT_CHECK_FAILS
    s->say("marks runtime %d: failing its check (test build)", MARKS_RT_REVISION);
    return 0;
#else
    const ZNMarksState *m = s->state;
    int ok = m->owned_n >= 0 && m->owned_n <= MARKS_OWNERS_MOST;
    for (int i = 0; ok && i < m->owned_n; i++) {
        const ZNMarksSlot *o = &m->owned[i];
        ok = o->image && o->n > 0 && o->n <= MARKS_MOST && o->points >= 0 && o->points <= MARKS_POINTS_MOST && o->marks;
    }
    return ok;
#endif
}

static int set_sane(const ZNMarkSet *set) {
    return !set
        || (set->n >= 0 && set->n <= MARKS_MOST && set->points >= 0 && set->points <= MARKS_POINTS_MOST
            && (!set->n || set->marks) && (!set->points || set->xy));
}

/* any thread: the set copied, in place of its owner's still waiting (that one drawn over: its first time kept) */
static void rt_submit(const ZNMarksShell *s, const void *image, int legacy, const ZNMarkSet *set) {
    if (!image || !set_sane(set)) {
        s->say("marks: an owner that is a string of the library's own (ZN_LIB), %d marks, %d points at most",
               MARKS_MOST, MARKS_POINTS_MOST);
        return;
    }
    ZNMarksState *m = s->state;
    ZNMarksSlot o = {.image = image, .legacy = legacy, .frame = s->frames(), .ns = zn_now_ns()};
    if (set && set->n) {
        o.n = set->n;
        o.points = set->points;
        o.marks = malloc(sizeof *o.marks * (size_t)set->n);
        o.xy = malloc(2 * sizeof *o.xy * (size_t)(set->points ? set->points : 1));
        if (!o.marks || !o.xy) {
            slot_free(&o);
            s->say("marks: out of memory");
            return;
        }
        memcpy(o.marks, set->marks, sizeof *o.marks * (size_t)set->n);
        if (set->points) {
            memcpy(o.xy, set->xy, 2 * sizeof *o.xy * (size_t)set->points);
        }
        memcpy(o.clip, set->clip, sizeof o.clip);
        o.alpha = set->alpha;
    }
    ZNMarksSlot over = {0};
    int kept = 0;
    os_unfair_lock_lock(&m->lock);
    int at = 0;
    while (at < m->waiting_n && (m->waiting[at].image != image || m->waiting[at].legacy != legacy)) {
        at++;
    }
    if (at < MARKS_WAITING_MOST) {
        if (at < m->waiting_n) {
            over = m->waiting[at];
            o.frame = over.frame;
            o.ns = over.ns;
        }
        o.seq = atomic_fetch_add(&m->seq, 1) + 1;
        m->waiting[at] = o;
        m->waiting_n += at == m->waiting_n;
        atomic_fetch_add(&m->sets, 1); /* counted under the lock: a drain never sees it before it is counted */
        if (over.seq) {
            atomic_fetch_add(&m->superseded, 1);
        }
        kept = 1;
    }
    os_unfair_lock_unlock(&m->lock);
    slot_free(&over);
    if (!kept) {
        slot_free(&o);
        s->say("marks: %d libraries at most", MARKS_OWNERS_MOST);
        return;
    }
    s->post_drain();
}

/* main thread: a set into owned (none: its owner's taken out) */
static void store(const ZNMarksShell *s, ZNMarksSlot *o) {
    ZNMarksState *m = s->state;
    int at = 0;
    while (at < m->owned_n && (m->owned[at].image != o->image || m->owned[at].legacy != o->legacy)) {
        at++;
    }
    if (!o->n) {
        if (at < m->owned_n) {
            slot_free(&m->owned[at]);
            m->owned[at] = m->owned[--m->owned_n];
            m->owned[m->owned_n] = (ZNMarksSlot){0};
        }
        slot_free(o);
        return;
    }
    if (at == m->owned_n && m->owned_n == MARKS_OWNERS_MOST) {
        s->say("marks: %d libraries at most", MARKS_OWNERS_MOST);
        slot_free(o);
        return;
    }
    if (at < m->owned_n) {
        slot_free(&m->owned[at]);
    } else {
        m->owned_n++;
    }
    m->owned[at] = *o;
    *o = (ZNMarksSlot){0};
}

/* main thread: the marks drawn again (the overlay gone without any) */
static void draw(const ZNMarksShell *s) {
    const ZNMarksState *m = s->state;
    if (!m->owned_n) {
        s->overlay_off();
        return;
    }
    CGSize size = CGSizeZero;
    CALayer *root = s->overlay(&size);
    if (!root) {
        return;
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    NSMutableArray<CALayer *> *sets = [NSMutableArray array];
    for (int i = 0; i < m->owned_n; i++) {
        const ZNMarksSlot *o = &m->owned[i];
        ZNMarkSet set = {.marks = o->marks, .xy = o->xy, .n = o->n, .points = o->points, .alpha = o->alpha};
        memcpy(set.clip, o->clip, sizeof set.clip);
        CALayer *l = s->render(&set, size);
        if (l) {
            [sets addObject:l];
        }
    }
    root.sublayers = sets;
    [CATransaction commit];
}

static void rt_drain(const ZNMarksShell *s) {
    ZNMarksState *m = s->state;
    ZNMarksSlot got[MARKS_WAITING_MOST];
    os_unfair_lock_lock(&m->lock);
    const int n = m->waiting_n;
    memcpy(got, m->waiting, sizeof got[0] * (size_t)n);
    memset(m->waiting, 0, sizeof got[0] * (size_t)n);
    m->waiting_n = 0;
    atomic_fetch_add(&m->stored, (uint64_t)n); /* under the lock, as sets: the invariant holds between the two */
    os_unfair_lock_unlock(&m->lock);
    if (!n) {
        return;
    }
    const uint64_t frame = s->frames();
    const uint64_t ns = zn_now_ns();
    for (int i = 0; i < n; i++) {
        atomic_store(&m->frames_last, frame - got[i].frame);
        atomic_store(&m->ns_last, ns - got[i].ns);
        most(&m->frames_most, frame - got[i].frame);
        most(&m->ns_most, ns - got[i].ns);
        store(s, &got[i]);
    }
    atomic_fetch_add(&m->drains, 1);
    draw(s);
}

static void rt_drop_stale(const ZNMarksShell *s, int (*in)(const void *image)) {
    ZNMarksState *m = s->state;
    int kept = 0;
    for (int i = 0; i < m->owned_n; i++) {
        if (in(m->owned[i].image)) {
            m->owned[kept++] = m->owned[i];
        } else {
            slot_free(&m->owned[i]);
        }
    }
    for (int i = kept; i < m->owned_n; i++) {
        m->owned[i] = (ZNMarksSlot){0};
    }
    if (kept != m->owned_n) {
        m->owned_n = kept;
        draw(s);
    }
}

/* a UI point in a view of this size (the UI's 16:9 fitted and centred) */
static CGPoint ui_point(float x, float y, CGSize size) {
    const CGFloat k = fmin(size.width / UI_W, size.height / UI_H);
    return CGPointMake((size.width / 2) + ((CGFloat)x * k), (size.height / 2) + ((CGFloat)y * k));
}

static void rt_say(const ZNMarksShell *s, CGSize size) {
    const ZNMarksState *m = s->state;
    s->say("marks: runtime %d, timing %llu sets, %llu drawn over, %llu stored, %llu draws; submit to draw %llu frames "
           "(most %llu), %.2f ms (most %.2f)",
           MARKS_RT_REVISION, (unsigned long long)atomic_load(&m->sets),
           (unsigned long long)atomic_load(&m->superseded), (unsigned long long)atomic_load(&m->stored),
           (unsigned long long)atomic_load(&m->drains), (unsigned long long)atomic_load(&m->frames_last),
           (unsigned long long)atomic_load(&m->frames_most), (double)atomic_load(&m->ns_last) / 1e6,
           (double)atomic_load(&m->ns_most) / 1e6);
    if (!m->owned_n) {
        s->say("marks: none");
    }
    for (int i = 0; i < m->owned_n; i++) {
        const ZNMarksSlot *o = &m->owned[i];
        s->say("marks: a set of %d, clip %.0f %.0f %.0fx%.0f, alpha %.2f, window %.0fx%.0f", o->n, (double)o->clip[0],
               (double)o->clip[1], (double)o->clip[2], (double)o->clip[3], (double)o->alpha, size.width, size.height);
        for (int k = 0; k < o->n; k++) {
            const float *p = o->xy + ((size_t)2 * o->marks[k].first);
            const CGPoint at = ui_point(p[0], p[1], size);
            s->say("marks: %s of %d at ui %.1f %.1f window %.1f %.1f fill #%08x line #%08x",
                   o->marks[k].count == 1 ? "dot" : "polygon", o->marks[k].count, (double)p[0], (double)p[1], at.x,
                   at.y, o->marks[k].fill, o->marks[k].line);
        }
    }
}

static void rt_redraw(const ZNMarksShell *s) {
    draw(s);
}

#ifdef MARKS_RT_PLUGIN
__attribute__((visibility("default"))) const ZNMarksRuntime zn_marks_runtime =
#else
const ZNMarksRuntime zn_marks_rt_builtin =
#endif
    {MARKS_RT_ABI,  sizeof(ZNMarksRuntime), sizeof(ZNMarksShell), MARKS_RT_STATE, MARKS_RT_REVISION,
     rt_prepare,    rt_check,               rt_submit,            rt_drain,       rt_drop_stale,
     rt_say,        rt_redraw};
