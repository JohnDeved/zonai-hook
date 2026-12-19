/* follow_cam's right stick and field of view: a part of mods/follow_cam.c (included after its places, MODE_*), kept
   apart for its size. In a finished Select hold the right stick steps the place (up nearer, down farther) or its field
   of view (left narrower, right wider). Each place has its own degrees on top of the game's field of view (0: the
   game's own), a live value each (the panel, zonai-values.txt), a push setting it through the loader's "value"
   command, so saved as the panel saves it. The camera's thread shows them through the controller's field of view
   (CONTROLLER_FOV, written in the camera hook as freecam does; no query): only while the game's own is an ordinary view
   (ZOOM_DEG..WIDE_DEG: its play's 45..60; a bow's 30, its zoom 20, the scope 10, a fast dive 30, another mod's zoom
   stay the game's), eased in and out; nothing written while they add nothing, the game's own put back once after.
   While freecam flies (its surface "freecam", its hook after this one) the field of view is freecam's: ours taken out
   at once, the game's own back, then nothing read or written till it has landed, the degrees eased in again after. */
#pragma once
#include <zonai/game.h>
#include <zonai/vec.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    STICK_LR = 2, /* stick_step's answers: 1 (up -1, down 1) the distance, 2 (left -2, right 2) the field of view */
};

static const int32_t STICK_PUSH = 21000, STICK_FREE = 9000; /* right stick past this: a step; within this: free */
static const int NEAR_ORDER[MODES] = {MODE_SHOULDER, MODE_CENTER, MODE_STOCK, MODE_FAR}; /* nearest first */
static const double FOV_STEP = 5;                                                        /* degrees a push */
static const double FOV_LO = -20, FOV_HI = 30;    /* degrees: a place's range (the game's 50: 30..80) */
static const double ZOOM_DEG = 40, WIDE_DEG = 65; /* the game's own outside these: not an ordinary view */
static const double FOV_MIN = 10, FOV_MAX = 120;  /* degrees: never written outside */
static const double FOV_SECS = 0.15;              /* the degrees eased out (a zoom) and in again */
static const double DEG = M_PI / 180;
static const uint64_t FOV_PENDING_NS = ZN_S(1); /* a step posted: the next one goes on from it for this long */
static const char *const FOV_KEYS[MODES] = {
    "follow_cam.fov_stock",
    "follow_cam.fov_far",
    "follow_cam.fov_shoulder",
    "follow_cam.fov_close",
};
static const char *const FOV_TITLES[MODES] = {
    "Field of view, the game's own place (degrees; 0 the game's)",
    "Field of view, farther back (degrees; 0 the game's)",
    "Field of view, over the shoulder (degrees; 0 the game's)",
    "Field of view, close (degrees; 0 the game's)",
};
static const double *v_fov[MODES];

/* freecam's surface ("freecam" 1, mods/freecam.c; its entry 0 while freecam is out): flying 1 from the moment its
   flight is wanted till it has landed */
typedef struct {
    int (*flying)(void);
} FreecamApi;

static const FreecamApi *freecam;

/* the pad's: a step posted, not in its value yet (the loader takes commands every 50 ms) */
static double fov_sent[MODES];
static uint64_t fov_sent_at[MODES];

/* The camera thread's (in follow_cam's kept memory: a reload goes on from it): the game's own field of view (radians,
   from the field: unchanged while the field holds ours), ours there last (0: none), a value of ours seen kept there
   with the game's own under it (a value of ours put back later, as freecam does on landing, is known by it), the
   degrees' weight (1 while the game's own is ordinary). */
typedef struct {
    float native, wrote, kept, kept_native;
    double w;
} FovView;

/* The right stick in a finished hold: up -1 (nearer), down 1 (farther), left -2 (narrower), right 2 (wider), 0 none.
   One step a push, its axis clearly ahead (4 to 3: within 37 degrees of it; a diagonal between waits for one), and
   only *armed: the stick back in the middle (both axes) since the last. */
static int stick_step(int *armed, int32_t rx, int32_t ry) {
    const int64_t y = ry < 0 ? -(int64_t)ry : ry;
    const int64_t x = rx < 0 ? -(int64_t)rx : rx;
    const int64_t most = x > y ? x : y;
    const int64_t least = x > y ? y : x;
    if (!*armed || most < STICK_PUSH || least * 4 > most * 3) {
        *armed = *armed || most <= STICK_FREE;
        return 0;
    }
    *armed = 0;
    if (y > x) {
        return ry > 0 ? -1 : 1;
    }
    return rx < 0 ? -STICK_LR : STICK_LR;
}

/* the place one step nearer (-1) or farther (1) in NEAR_ORDER, the ends stopping it */
static int step_mode(int mode, int dir) {
    int i = 0;
    while (i < MODES - 1 && NEAR_ORDER[i] != mode) {
        i++;
    }
    return NEAR_ORDER[(int)zn_clamp(i + dir, 0, MODES - 1)];
}

/* a place's degrees (0: none set, no such place, no value) */
static double fov_deg(int mode) {
    return mode >= 0 && mode < MODES && v_fov[mode] ? zn_clamp(*v_fov[mode], FOV_LO, FOV_HI) : 0;
}

/* the values, one a place, and freecam's surface (none: never flying): 1 when all the values are there */
static int fov_values(const ZNHost *h) {
    int all = 1;
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = h->value(FOV_KEYS[i], FOV_TITLES[i], FOV_LO, FOV_HI, 0);
        all &= v_fov[i] != NULL;
    }
    freecam = ZN_HAS(h, use) ? h->use("freecam", 1) : NULL;
    return all;
}

/* degrees for a note: ", field of view +5 degrees", or "" (0: the game's own) */
static void fov_text(double deg, char *out, size_t n) {
    out[0] = 0;
    if (deg != 0) {
        (void)snprintf(out, n, ", field of view %+g degrees", deg);
    }
}

/* A push sideways (dir -1 narrower, 1 wider): the place's degrees a step on, posted as the loader's "value" command (as
   the panel sets one: saved), noted (title: the place's); the ends stop it. */
static void fov_step(int mode, int dir, const char *title, uint64_t now) {
    if (mode < 0 || mode >= MODES || !v_fov[mode]) {
        return;
    }
    const int pending = fov_sent_at[mode] && now - fov_sent_at[mode] < FOV_PENDING_NS;
    const double was = pending ? fov_sent[mode] : fov_deg(mode);
    const double to = zn_clamp(was + (dir * FOV_STEP), FOV_LO, FOV_HI);
    char line[96];
    if (to != was) {
        (void)snprintf(line, sizeof line, "value %s %g", FOV_KEYS[mode], to);
        zn_host->post(line);
        fov_sent[mode] = to;
        fov_sent_at[mode] = now;
    }
    char view[64];
    fov_text(to, view, sizeof view);
    const char *end = dir < 0 ? ", the narrowest" : ", the widest";
    ZN_NOTE(
        0,
        "Camera: %s%s%s (right stick)",
        title,
        to != 0 ? view : ", the game's field of view",
        to != was ? "" : end
    );
}

/* a float's bits */
static uint32_t fov_bits(float f) {
    uint32_t b = 0;
    memcpy(&b, &f, sizeof b);
    return b;
}

/* the same float, bit for bit (a NaN is itself; 0: none) */
static int fov_is(float a, float b) {
    return fov_bits(a) == fov_bits(b);
}

/* ours marked in its last bits (under 0.003 degrees): never one of the game's own round ones (50 + 5 is its 55) */
static float fov_mark(float v) {
    const uint32_t b = (fov_bits(v) & ~0xffU) | 0x5aU;
    memcpy(&v, &b, sizeof v);
    return v;
}

/* the game's own from the field as found (f): kept while it holds ours, the one under a value of ours put back (as
   freecam does on landing), else the game's: 1 when it holds ours */
static int fov_native(FovView *v, float f) {
    const int ours = !fov_is(v->wrote, 0) && fov_is(f, v->wrote);
    if (ours) {
        v->kept = f;
        v->kept_native = v->native;
    } else {
        v->native = !fov_is(v->kept, 0) && fov_is(f, v->kept) ? v->kept_native : f;
    }
    return ours;
}

/* the degrees to show on the game's own now (radians; 0 when it is no number), their weight eased by dt: 1 while the
   game's own is an ordinary view, 0 while not */
static double fov_add(FovView *v, double deg, double dt) {
    const double n = (double)v->native;
    const int ordinary = n >= ZOOM_DEG * DEG && n <= WIDE_DEG * DEG; /* a NaN is not */
    v->w = zn_clamp(v->w + ((ordinary ? 1 : -1) * dt / FOV_SECS), 0, 1);
    return isfinite(n) ? deg * DEG * v->w : 0;
}

/* the field as fov_begin found it, and whether ours is in play this update (degrees shown, or a value of ours there):
   only then is the bow's write ours to follow; away: freecam's (the field as fov_away left it) */
typedef struct {
    float found;
    int live, away;
} FovSeen;

/* Freecam flying: the field of view its own. Ours taken out (where the field holds ours, or a value of ours put back:
   the game's own under it, so freecam starts from the game's own), then nothing of ours there, and nothing learnt from
   the field (freecam's zoom is no game's own); the degrees eased in again once it has landed (as after a zoom). The
   field as left, for fov_end to keep (the bow's write undone). */
static FovSeen fov_away(FovView *v, uint64_t at, float f) {
    float out = f;
    if (!fov_is(v->wrote, 0) || !fov_is(v->kept, 0)) {
        (void)fov_native(v, f);
        out = v->native;
    }
    if (!fov_is(out, f)) {
        GAME(float, at) = out;
    }
    v->wrote = v->kept = 0;
    v->w = 0;
    return (FovSeen){out, 0, 1};
}

/* Before the bow's (the camera thread's): the game's own from the field at (fov_native), deg shown on it (fov_add),
   the game's own put back once when they end (a value it wrote itself); freecam flying: fov_away. The field as found,
   for fov_end (at 0: no controller, nothing). */
static FovSeen fov_begin(FovView *v, uint64_t at, double deg, double dt) {
    if (!at) {
        return (FovSeen){0, 0, 0};
    }
    const float f = GAME(float, at);
    if (freecam && freecam->flying()) {
        return fov_away(v, at, f);
    }
    const int ours = fov_native(v, f);
    const double add = fov_add(v, deg, dt);
    float out = ours ? v->native : f; /* let go: the game's own back where it left ours */
    if (fabs(add) > 1e-6) {
        out = fov_mark((float)zn_clamp((double)v->native + add, FOV_MIN * DEG, FOV_MAX * DEG));
    }
    if (!fov_is(out, f)) {
        GAME(float, at) = out;
    }
    return (FovSeen){f, ours || fabs(add) > 1e-6 || (!fov_is(v->kept, 0) && fov_is(f, v->kept)), 0};
}

/* After the bow's: the field is ours while it holds something other than the game's own that we (or the bow, on top
   of ours) put there: written now, or ours kept. With none of ours in play the bow's hold is its own (its view before
   aiming can be the game's own bit for bit: taken as ours, the game writing it again would look like ours). Freecam
   flying: the field as fov_away left it */
static void fov_end(FovView *v, uint64_t at, FovSeen seen) {
    if (!at) {
        return;
    }
    const float f = GAME(float, at);
    if (seen.away) {
        if (!fov_is(f, seen.found)) {
            GAME(float, at) = seen.found;
        }
        return;
    }
    const int ours = seen.live && (!fov_is(f, seen.found) || fov_is(f, v->wrote) || fov_is(f, v->kept));
    v->wrote = ours && !fov_is(f, v->native) ? f : 0;
}
