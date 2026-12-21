/* The marks' runtime ABI: the resident loader (marks.m, the shell: never replaced while the game runs) and the marks'
   runtime (rt/marks_rt.m: the submission queue, its coalescing, its timing and the drawing's composition), replaceable
   while the game runs (the command "runtime"). The loader holds a built-in copy of the runtime (the known good one) and
   loads a newer one from <data>/zonai/marks-rt.dylib: a verified copy in gen/, its ABI and state layout checked.

   The shell keeps everything that has to outlive a runtime: the state block below (the marks shown, the sets waiting,
   the counters), the overlay view (its class), the renderer, the main queue's blocks and the entries the libraries
   call (h_marks, h_blips: ZNHost's). A runtime keeps nothing of its own: no statics with state, no blocks, timers,
   classes or hooks. Every call into it goes through the shell's gate, so a runtime no longer current is idle once its
   count of calls in flight is 0, and none can enter it again.

   Compatible runtime: ZN_MARKS_RT_ABI, sizeof ZNMarksRuntime and sizeof ZNMarksShell equal, and ZN_MARKS_STATE (the
   state block's layout) equal. Anything else needs this file, the loader and a game restart. */
#pragma once
#include "renderer/map.h" /* zonai.h, ZNMapRenderer, QuartzCore */

#include <os/lock.h>
#include <stdatomic.h>

enum {
    ZN_MARKS_RT_ABI = 1,
    ZN_MARKS_STATE = 1,      /* ZNMarksState's layout */
    MARKS_OWNERS_MOST = 8,   /* libraries with marks at most */
    MARKS_WAITING_MOST = 16, /* sets waiting at most: an owner's marks and its legacy dots */
    MARKS_MOST = 256,        /* a set's marks at most */
    MARKS_POINTS_MOST = 8192 /* a set's points at most (the SDK: 64 shapes of 80 cut corners at most) */
};

/* one library's set: its own copy of the marks and points (malloc'd by a runtime, freed by whichever runtime replaces
   or drops it), its submission's sequence number, game frame and time (a set drawn over keeps the first one's) */
typedef struct {
    const void *image;
    int legacy;
    ZNShapeMark *marks;
    float *xy;
    int n, points;
    float clip[4], alpha;
    uint64_t seq, frame, ns;
} ZNMarksSlot;

/* The shell's, for good. waiting: under lock, from any thread. owned: the Mac's main thread only. Counters: any thread.
   Every set submitted is counted once in sets and then exactly once more: drawn over while waiting (superseded) or
   moved into owned (stored). sets == superseded + stored + waiting is the no-loss, no-duplicate invariant. */
typedef struct {
    uint32_t version, bytes;
    os_unfair_lock lock;
    int waiting_n;
    ZNMarksSlot waiting[MARKS_WAITING_MOST];
    int owned_n;
    ZNMarksSlot owned[MARKS_OWNERS_MOST];
    _Atomic uint64_t seq, sets, superseded, stored, drains, frames_last, frames_most, ns_last, ns_most;
} ZNMarksState;

/* what the shell gives a runtime */
typedef struct {
    uint32_t abi, bytes;
    ZNMarksState *state;
    void (*post_drain)(void); /* one drain on the main queue, run by the runtime current when it runs */
    uint64_t (*frames)(void);
    /* main thread: the overlay's root layer over the game picture and its size (made when missing); nil: no window */
    CALayer *(*overlay)(CGSize *size);
    void (*overlay_off)(void); /* main thread: the overlay taken away */
    /* main thread: a set drawn by the active renderer (map.dylib or the built-in), guarded: nil when it failed (the
       renderer is then put back to the built-in one) */
    CALayer *(*render)(const ZNMarkSet *set, CGSize size);
    void (*say)(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
} ZNMarksShell;

/* what a runtime gives: zn_marks_runtime in a plugin, zn_marks_rt_builtin in the loader */
typedef struct {
    uint32_t abi, bytes, shell_bytes, state, revision;
    /* ready to run over the shell's state: no side effect, nothing scheduled. 1, or 0 (refused: the current one
       stays) */
    int (*prepare)(const ZNMarksShell *s);
    /* main thread, after it was published: 1 healthy, 0 (the shell rolls back to the runtime before it) */
    int (*check)(const ZNMarksShell *s);
    /* any thread: owner's set (NULL or none: its marks taken out) queued in place of its own still waiting */
    void (*submit)(const ZNMarksShell *s, const void *image, int legacy, const ZNMarkSet *set);
    /* main thread: every waiting set stored, then drawn once */
    void (*drain)(const ZNMarksShell *s);
    /* main thread: the sets of images no longer in taken out (and drawn again when one was) */
    void (*drop_stale)(const ZNMarksShell *s, int (*in)(const void *image));
    /* main thread: the command "marks": the timing, then each set and mark a line in the log */
    void (*say)(const ZNMarksShell *s, CGSize size);
    /* main thread: the marks shown drawn again (a renderer or runtime switched) */
    void (*redraw)(const ZNMarksShell *s);
} ZNMarksRuntime;

#ifdef MARKS_RT_PLUGIN
extern const ZNMarksRuntime zn_marks_runtime;
#else
extern const ZNMarksRuntime zn_marks_rt_builtin;

/* ---- the shell's side (marks.m), for the loader and its tests ---- */
enum { RT_FREE, RT_STAGED, RT_CURRENT, RT_DRAINING, RT_RETIRED, RT_FAILED };

typedef struct {
    void *handle; /* NULL: the built-in runtime */
    const ZNMarksRuntime *rt;
    _Atomic int64_t active;   /* calls in its code through the gate now */
    _Atomic uint64_t entries; /* calls ever run in it */
    _Atomic int state;
    int retired;                /* idle once no longer current (the game thread's) */
    uint64_t entries_at_retire; /* its calls then: never more while it stays retired */
    char cdhash[41];
} RtGen;

extern const ZNMarksShell shell_table;
extern _Atomic uint64_t rt_backouts, rt_retire_waits;
RtGen *rt_enter(void);
void rt_leave(RtGen *g);
RtGen *rt_current(void);
ZNMarksState *marks_state(void);
void runtime_command(const char *action); /* reload | rollback | good | status | startup */
const ZNMapRenderer *renderer_active(void);
int image_verify(const char *path, char cdhash[41], char *why, size_t n);
void *image_load_verified(const char *source, const char *stem, char cdhash[41], char *why, size_t n);
#endif
