/* follow_cam: the third-person camera in four places (docs/using.md): shoulder (0.38x, 0.55 m right), close (0.6x),
   the game's own (the default), far (1.5x), eased. A hook before freecam's (lookat_camera_update_site) moves the game's
   eye after its collision, rays checking out and sideways; the game's camera for events, lock-on, the Purah Pad, Link's
   special actions (follow_cam_bow off: bow aiming framed), eased for a climb, the paraglider, a shield surf, an
   ability; a menu holds it. follow_cam_select: Select held 0.4 s cycles, the right stick steps (sideways: the place's
   field of view, follow_cam_fov.h). Tests: tests/follow_cam*_test.c. */
#include <zonai/game.h>
#include <zonai/sdk.h>
#include <zonai/vec.h>

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <sys/stat.h>

enum {
    MODE_STOCK = 0,    /* the game's camera, untouched (kept memory's zero: the default) */
    MODE_FAR = 1,      /* farther back, centred */
    MODE_SHOULDER = 2, /* close, over the right shoulder */
    MODE_CENTER = 3,   /* close, centred */
    MODES = 4,         /* a press: the next (stock, far, shoulder, center, stock...) */
    STYLES = 5,        /* sizes: the game's controller reads (on_pad's style), a line, Link's actions (VERB_WORDS) */
    LINE = 160,
    ABILITY = 3,     /* VERB_WORDS' UseSpecialPower: his abilities (Ultrahand, Fuse...), yielded to as YIELD_FROM's */
    SUB_TO = 4,      /* VERB_WORDS up to here: the Sub slot's (SUB_SLOT): his scope, bow, abilities */
    YIELD_FROM = 14, /* VERB_WORDS from here: a climb, the paraglider, a shield surf; from KEEP_FROM a climb's moves */
    KEEP_FROM = 19,
    VERBS = 23,
};

static const char *const MODE_NAMES[MODES] = {"stock", "far", "shoulder", "center"};
static const char *const MODE_TITLES[MODES] =
    {"the game's own", "farther back", "close, over the shoulder", "close, centred"};
#include "follow_cam_fov.h" /* the right stick's steps and each place's field of view (MODE_*) */
/* Link's actions with a camera of their own (ActionVerb, docs/reference/enums.md): their values looked up by name;
   climbing, the paraglider, shield surfing (Surf: AI/Player.scheduler.shieldsurf's, the one verb with the Surf
   attribute; a raised shield's are others) and a climb's moves (his own main actions, Player.pack's
   AI/Player.scheduler.*) */
static const char VERB_WORDS[] =
    "Scope UseBow DrawnBow UseSpecialPower Throw ThrowWeapon ThrowMaterial TakingPhoto Observe UseTool "
    "InterruptSpecialPower Manipulate RideTelescopeBase Talk Climb ClimbLadder WaterfallClimbing ParasailGlide Surf "
    "WallJump WallSlip Clamber DashUp";
static char verb_names[VERBS][24]; /* VERB_WORDS' words */
/* ZNNpad.buttons' bits by name, bit i the i-th word (as tools/zn pad names them) */
static const char BUTTON_WORDS[] = "a b x y lstick rstick l r zl zr plus minus left up right down";
static const uint64_t HOLD_BIT = 1ULL << 63; /* "hold": holding Select (Minus), not a chord (the default) */
static const uint64_t TAKEN = ZN_BUTTON_PLUS | ZN_BUTTON_MINUS;         /* stowed_gear's chord, the menus */
static const uint64_t UPSTREAM = ZN_BUTTON_STICK_L | ZN_BUTTON_STICK_R; /* upstream's settings */
static const uint64_t WAIT_NS = ZN_MS(80);       /* a binding's buttons: pressed within this of the first */
static const uint64_t HOLD_NS = ZN_MS(400);      /* Select held this long: a hold (from when follow_cam sees it) */
static const uint64_t OWED_NS = ZN_MS(70);       /* a tap given to the game late: held this long */
static const uint64_t PRESS_GAP_NS = ZN_MS(250); /* one cycle for one press (each style's reads see it) */
static const uint64_t STALE_NS = ZN_MS(500);     /* the camera's numbers older than this: no rays */
static const double GUARD_SECS = 0.15;           /* back to the game's camera when something special starts */
static const uint64_t YIELD_NS = ZN_MS(500); /* a yield's hold after its last move (a mantle, landing, letting go) */
static const double MARGIN = 0.4;            /* metres kept from a hit */
static const double RISE = 2.0;              /* a clear ray lets the offset out this much a second (of all of it) */
static const uint64_t RIGHT_STICK_BITS = 0xfULL << 20; /* its directions as buttons (left, up, right, down) */
static const double CHEST_M = 1.3, FIRST_M = 1.0;      /* Link's chest above his feet; the eye this near: zoom */
static const double MAX_RAY_M = 30;           /* a ray longer than this, or not finite, is never cast: a wall */
static const double NEAR_M = 0.3, FAR_M = 80; /* the game's eye this near its look-at point or this far: left alone */
static const int EYE_AT_REGS[6] = {1, 2, 0, 3, 4, 5}; /* eye x y z in d1 d2 d0, look-at x y z in d3 d4 d5 */
static const int SUB_SLOT = 1; /* game::bsa::ActionSlots Sub: Main, Sub, SP, SP2, SP3 (main+0x3637a40; docs/game.md) */
/* the queries with a camera of the game's own: the node, its bool output, what it is */
static const char *const SPECIAL_QUERIES[][3] = {
    {"QueryIsPlayingMainEvent", "IsPlayingMainEvent", "an event"},
    {"QueryGenericIsGameCameraLockOn", "IsLockOn", "lock-on"},
    {"SeqQueryIsUsingSheikahCamera", "IsUsing", "the Purah Pad's camera"},
    {"SeqQueryIsUsingCameraPointer", "IsUsing", "the camera pointer"},
};

/* a place on the game's camera: the eye's distance from the look-at point x scale, both shift m right, +fov degrees */
typedef struct {
    double scale, shift, fov;
} Look;

/* the game's eye and look-at point; the eye's distance scaled from pivot (the look-at point, or Link's chest) */
typedef struct {
    ZNVec3 eye, at, pivot;
} Sight;

/* Kept memory ("follow_cam.2"; a new layout needs a new key): the mode, the ease, the camera's numbers. */
typedef struct {
    Look from, to; /* the ease: from a look at t0 to another over secs */
    uint64_t t0;
    double secs;
    double eye[3], at[3];         /* the game's own eye and look-at point at the camera's last update */
    uint64_t seen_at;             /* when */
    double clear_out, clear_side; /* the frame's rays: how much of the outward, the sideways offset is clear (0..1) */
    double used_out, used_side;   /* what the camera's thread applies: down at once, up at RISE */
    uint64_t used_at;
    FovView view;        /* the field of view shown (the camera's thread; follow_cam_fov.h) */
    os_unfair_lock lock; /* all of the above between the frame and the camera's thread */
    _Atomic int mode;    /* MODE_* */
} Kept;

/* a chord in one style's reads: buttons before; waiting for the rest; pressed, kept; a tap owed till; first down */
typedef struct {
    uint64_t last, waiting, held, owed, first, owed_until;
} Bind;

static const Look STOCK = {1, 0, 0}; /* the game's own place */
static Kept *kept;
static uint32_t *on, *on_select; /* the switches follow_cam, follow_cam_select */
static const SDK *sdk;
static const ZNNodes *nodes;
static const double *v_close, *v_far, *v_shoulder, *v_near, *v_ease; /* v_near: the shoulder's distance */
static const _Atomic uint64_t *game_cam;
static int verbs[VERBS], verbs_known;
static _Atomic int menu_open, stopping, landed;
static _Atomic uint64_t bind_mask, pressed_at, stepped_at, file_at, told_at;
static _Atomic int cam_special; /* the frame's: the camera is the game's or held (a menu): the stick stays the game's */
static const char *guard_why = "", *guard_logged = ""; /* why the camera is the game's now, as logged (the frame's) */
static uint64_t yield_until;                           /* the frame's: the game's camera held till then */
static const char *yield_why = verb_names[YIELD_FROM]; /* the frame's: the action that started the yield */
static uint64_t file_stamp = 1; /* follow_cam.txt's time when last read (the frame's; 0: none, 1: not read yet) */
static Bind binds[STYLES];

/* "hold Select" in one style's reads */
enum {
    HOLD_IDLE, /* Minus up */
    HOLD_WAIT, /* Minus down, kept from the game: a tap or a hold */
    HOLD_DONE, /* a hold: cycled, Minus kept from the game till let go */
    HOLD_PASS, /* the game's (a menu, Plus, a press from before): untouched till let go */
};

typedef struct {
    uint64_t since, owed_until; /* when the press began; a tap given late: Minus held for the game till then */
    int state, was, armed;      /* HOLD_*; Minus down at the read before; the stick seen free in this hold */
} Hold;

static Hold holds[STYLES];
static _Atomic uint64_t cam_live;           /* the gameplay camera's last update (zn_now_ns): the world runs */
static const uint64_t LIVE_NS = ZN_MS(250); /* no update for this long: the world stands (a menu, the map, a load) */
static os_unfair_lock bind_lock = OS_UNFAIR_LOCK_INIT;
static uint32_t *lock_native, *bow_native; /* follow_cam_lockon, follow_cam_bow: on (the default), the game's camera */
static int lock_keep;                      /* locked on with the distance kept (the frame's, under kept->lock) */
static ZNVec3 link_chest;                  /* Link's chest then (the frame's, under kept->lock) */
static double pivot_w;                     /* the camera thread's: 0 the look-at point .. 1 Link's chest, eased */
static _Atomic int bow_want;          /* the frame's: ordinary bow aiming in the shoulder place, follow_cam_bow off */
static double bow_w, fov_w, bow_dist; /* the camera thread's: the bow pose's, the field of view's weight; distance */
static float bow_fov;                 /* the field of view before aiming (radians), held while framed */
static int bow_ok; /* the camera thread's last answer, logged as it changes (an aim's start and end) */

/* the i-th word of a list into out (n bytes): 1, or 0 past the last */
static int word_at(const char *list, int i, char *out, size_t n) {
    const char *w = list;
    for (int k = 0; k < i && w; k++) {
        w = strchr(w, ' ') ? strchr(w, ' ') + 1 : NULL;
    }
    const size_t len = w ? strcspn(w, " ") : 0;
    (void)snprintf(out, n, "%.*s", (int)len, w ? w : "");
    return len > 0;
}

/* the look of a place (MODE_*), with its field of view */
static Look preset(int mode) {
    const Look looks[MODES] = {STOCK, {*v_far, 0, 0}, {*v_near, *v_shoulder, 0}, {*v_close, 0, 0}};
    Look l = mode > MODE_STOCK && mode < MODES ? looks[mode] : STOCK;
    l.fov = fov_deg(mode);
    return l;
}

static int same_look(Look a, Look b) {
    return fabs(a.scale - b.scale) < 1e-6 && fabs(a.shift - b.shift) < 1e-6 && fabs(a.fov - b.fov) < 1e-6;
}

/* 1 when a look moves the game's eye (its field of view aside) */
static int placed(Look l) {
    return !same_look((Look){l.scale, l.shift, 0}, STOCK);
}

/* the look t of the way from a to b, eased (smoothstep) */
static Look blend(Look a, Look b, double t) {
    const double x = zn_clamp(t, 0, 1);
    const double s = x * x * (3 - (2 * x));
    const Look d = {b.scale - a.scale, b.shift - a.shift, b.fov - a.fov};
    return (Look){a.scale + (d.scale * s), a.shift + (d.shift * s), a.fov + (d.fov * s)};
}

/* the ease's look at now (the lock held) */
static Look look_now(uint64_t now) {
    if (kept->secs <= 0 || now <= kept->t0) {
        return now <= kept->t0 && kept->secs > 0 ? kept->from : kept->to;
    }
    return blend(kept->from, kept->to, (double)(now - kept->t0) / 1e9 / kept->secs);
}

/* an ease toward to over secs from the look now (none when it goes there already) */
static void ease_to(Look to, double secs, uint64_t now) {
    ZN_LOCKED(&kept->lock) {
        if (!same_look(kept->to, to)) {
            kept->from = look_now(now);
            kept->to = to;
            kept->t0 = now;
            kept->secs = secs;
        }
    }
}

/* 1 when the look now is the game's own, the ease over and the game's field of view back */
static int at_stock(uint64_t now) {
    int stock = 0;
    ZN_LOCKED(&kept->lock) {
        stock = same_look(look_now(now), STOCK) && same_look(kept->to, STOCK) && kept->view.wrote == 0;
    }
    return stock;
}

/* (the camera's thread from here: no game calls) the offset's part in use: down at once to what's clear, up at RISE */
static double follow(double used, double clear, double dt) {
    return clear <= used ? clear : fmin(clear, used + (RISE * dt));
}

/* the eye and look-at point for a look (out, side: the clear parts of its offsets): 1, or 0 to leave the game's */
static int place(const Sight *g, Look l, double out, double side, double *e2, double *a2) {
    const ZNVec3 v = zn_v3_sub(g->eye, g->pivot);
    const double len = zn_v3_len(v);
    if (!(len > NEAR_M && len < FAR_M)) {
        return 0;
    }
    const double s = l.scale > 1 ? 1 + ((l.scale - 1) * out) : l.scale;
    const ZNVec3 r = zn_v3_norm(zn_v3(v.z, 0, -v.x)); /* the camera's right: (-f.z, 0, f.x) for f = -v */
    const double h = l.shift * side;
    const ZNVec3 e = zn_v3_add(g->pivot, zn_v3_add(zn_v3_scale(v, s), zn_v3_scale(r, h)));
    const ZNVec3 a = zn_v3_add(g->at, zn_v3_scale(r, h));
    if (!isfinite(e.x + e.y + e.z + a.x + a.y + a.z)) { /* a NaN or an infinity in any */
        return 0;
    }
    memcpy(e2, &e, sizeof e); /* ZNVec3: the memory of a double[3] */
    memcpy(a2, &a, sizeof a);
    return 1;
}

/* Bow framing: the eye forward on the game's line of sight (the reticle's ray) to dist from Link's chest (pivot), kept
   when nearer; 0 (the game's): its eye within FIRST_M of him (a zoom, first person), never that near, not sane */
static int bow_place(const Sight *g, double dist, double *e2) {
    const ZNVec3 ray = zn_v3_sub(g->at, g->eye);
    const ZNVec3 w = zn_v3_sub(g->eye, g->pivot);
    const double len = zn_v3_len(ray);
    const double from_link = zn_v3_len(w);
    const double b = zn_v3_dot(w, ray) / len;
    const double t = from_link > dist ? -b - sqrt((b * b) - (from_link * from_link) + (dist * dist)) : 0; /* at dist */
    const ZNVec3 e = zn_v3_add(g->eye, zn_v3_scale(ray, t / len));
    const int sane = len > NEAR_M && len < FAR_M && isfinite(e.x + e.y + e.z);
    if (!(sane && from_link >= FIRST_M && dist >= FIRST_M && t >= 0 && t < len)) {
        return 0; /* forward only, short of the look-at point */
    }
    memcpy(e2, &e, sizeof e);
    return 1;
}

/* the hook's registers and the camera's own copies, as the game stored them just before (doubles, then floats) */
static void write_camera(ZNContext *c, uint64_t cam, const double d[6]) {
    float f[6];
    for (int i = 0; i < 6; i++) {
        f[i] = (float)d[i];
        zn_set_q_d(c, EYE_AT_REGS[i], d[i]);
    }
    memcpy((uint8_t *)(uintptr_t)cam + CAMERA_EYE_AT_D, d, 6 * sizeof(double));
    memcpy((uint8_t *)(uintptr_t)cam + CAMERA_EYE_AT, f, sizeof f);
}

/* the field of view eased to the one before aiming while the line of sight is framed (ok), written as freecam does */
static void bow_fov_hold(const ZNContext *c, int want, int ok, double dt) {
    const uint64_t at = c->x[19] ? c->x[19] + CONTROLLER_FOV : 0;
    const float fov = at ? GAME(float, at) : 0;
    if (!want && fov_w <= 0) { /* not aiming: the field of view as it is */
        bow_fov = fov > 0.05F && fov < 3.0F ? fov : 0;
    }
    fov_w = zn_clamp(fov_w + ((ok ? 1 : -1) * dt / GUARD_SECS), 0, 1);
    if (at && fov_w > 0) {
        GAME(float, at) = fov + ((bow_fov - fov) * (float)fov_w);
    }
}

/* The bow pose (bow_place; the game's own where it has none) blended by bow_w over p2 (eye, look-at point: the shoulder
   placement when moved, else the game's), its distance kept while not aiming: 1: the camera to be written (lock held)
 */
static int bow_blend(ZNContext *c, const Sight *g, int moved, double dt, double p2[6]) {
    const int want = atomic_load_explicit(&bow_want, memory_order_relaxed);
    if (!want && bow_w <= 0) {
        bow_dist = moved ? zn_v3_len(zn_v3_sub(zn_v3(p2[0], p2[1], p2[2]), zn_v3(p2[3], p2[4], p2[5]))) : 0;
    }
    bow_w = zn_clamp(bow_w + ((want ? 1 : -1) * dt / GUARD_SECS), 0, 1);
    const Sight b = {g->eye, g->at, link_chest};
    double pose[6] = {g->eye.x, g->eye.y, g->eye.z, g->at.x, g->at.y, g->at.z}; /* the game's own, or the bow's */
    const int ok = (want || bow_w > 0) && bow_fov > 0 && bow_place(&b, bow_dist, pose); /* let go: eased out too */
    bow_fov_hold(c, want, want && ok, dt);
    if (ok != bow_ok) {
        ZN_LOG("bow: %s (eye %.2f m from Link)", ok ? "framed" : "the game's", zn_v3_len(zn_v3_sub(g->eye, b.pivot)));
        bow_ok = ok;
    }
    if (bow_w <= 0) {
        return moved;
    }
    for (int i = 0; i < 6; i++) {
        p2[i] += (pose[i] - p2[i]) * bow_w;
    }
    return 1;
}

/* the gameplay camera's update: its eye (d1 d2 d0), look-at point (d3 d4 d5) kept for the rays, then moved */
static void camera(ZNContext *c) {
    const uint64_t cam = atomic_load_explicit(game_cam, memory_order_relaxed);
    if (!cam || c->x[20] != cam) {
        return;
    }
    const uint64_t now = zn_now_ns();
    const uint64_t fov_at = c->x[19] ? c->x[19] + CONTROLLER_FOV : 0;   /* the controller's field of view */
    const ZNVec3 eye = zn_v3(zn_q_d(c, 1), zn_q_d(c, 2), zn_q_d(c, 0)); /* ZNVec3: the memory of a double[3] */
    const ZNVec3 at = zn_v3(zn_q_d(c, 3), zn_q_d(c, 4), zn_q_d(c, 5));
    double p2[6] = {eye.x, eye.y, eye.z, at.x, at.y, at.z}; /* the game's own unless placed */
    int moved = 0;
    ZN_LOCKED(&kept->lock) {
        const double dt = kept->used_at && now > kept->used_at ? (double)(now - kept->used_at) / 1e9 : 0;
        const Look l = look_now(now);
        memcpy(kept->eye, &eye, sizeof kept->eye);
        memcpy(kept->at, &at, sizeof kept->at);
        kept->seen_at = kept->used_at = now;
        atomic_store_explicit(&cam_live, now, memory_order_relaxed);
        kept->used_out = follow(kept->used_out, kept->clear_out, fmin(dt, 0.1));
        kept->used_side = follow(kept->used_side, kept->clear_side, fmin(dt, 0.1));
        pivot_w = zn_clamp(pivot_w + ((lock_keep ? 1 : -1) * fmin(dt, 0.1) / GUARD_SECS), 0, 1);
        const Sight g = {eye, at, zn_v3_lerp(at, link_chest, pivot_w)};
        moved = placed(l) && place(&g, l, kept->used_out, kept->used_side, p2, p2 + 3);
        const FovSeen fov_seen = fov_begin(&kept->view, fov_at, l.fov, fmin(dt, 0.1)); /* the bow's goes on from it */
        moved = bow_blend(c, &g, moved, fmin(dt, 0.1), p2);
        fov_end(&kept->view, fov_at, fov_seen);
    }
    if (moved) {
        write_camera(c, cam, p2);
    }
}

/* (the game's main thread from here) a query that did not answer, in the log (every 10 s at most) */
static void told(const char *node, int r) {
    if (zn_every(&told_at, ZN_S(10))) {
        const char *why = r < 0 ? "the node reported a failure" : nodes->why();
        ZN_LOG("%s did not answer: %s (the camera stays the game's)", node, why ? why : "");
    }
}

/* a query's output as owner: a bool (slot < 0) or an int (slot: its ActionSlot input); -1 for no answer */
static int ask(const char *node, const char *output, int slot, uint64_t owner) {
    ZNNode *k = nodes->begin(node);
    const int r = k && (slot < 0 || nodes->set_int(k, "ActionSlot", slot)) ? nodes->run(k, owner) : 0;
    int v = -1;
    const int got = slot < 0 ? r == 1 && nodes->get_bool(k, output, &v) : r == 1 && nodes->get_int(k, output, &v);
    if (!got) {
        v = -1;
        told(node, r);
    }
    nodes->end(k);
    return v;
}

/* VERB_WORDS' name for an ActionVerb value among the first n ("" none) */
static const char *verb_in(int verb, int n) {
    for (int i = 0; i < n; i++) {
        if (verb >= 0 && verb == verbs[i]) {
            return verb_names[i];
        }
    }
    return "";
}

/* Link's action with a camera of its own ("" none), the special ones' values by name once the SDK's enums are there:
   his main action's (slot 0); only an ordinary one asks the Sub slot, for his bow or scope */
static const char *action_why(uint64_t player) {
    int n = 0;
    for (int i = 0; !verbs_known && i < VERBS; i++) {
        verbs[i] = -1;
        (void)word_at(VERB_WORDS, i, verb_names[i], sizeof verb_names[i]);
        n += sdk->enums_value("ActionVerb", verb_names[i], &verbs[i]) != 0;
    }
    verbs_known = verbs_known || n == VERBS;
    const int verb = verbs_known ? ask("QueryBSAGetActionVerb", "ActionVerb", 0, player) : -1; /* Main */
    const char *why = verb_in(verb, VERBS);
    const int sub = verb >= 0 && !why[0] ? ask("QueryBSAGetActionVerb", "ActionVerb", SUB_SLOT, player) : 0;
    why = why[0] ? why : verb_in(sub, SUB_TO);
    return verb < 0 || sub < 0 ? "Link's action unknown" : why; /* no answer: the game's camera */
}

/* why the camera is the game's now ("" none); *locked: lock-on with follow_cam_lockon off (kept, not special) */
static const char *special(uint64_t player, int *locked) {
    if (!player) {
        return "no player";
    }
    for (size_t i = 0; i < sizeof SPECIAL_QUERIES / sizeof SPECIAL_QUERIES[0]; i++) {
        const int yes = ask(SPECIAL_QUERIES[i][0], SPECIAL_QUERIES[i][1], -1, player);
        *locked |= yes > 0 && i == 1 && lock_native && !*lock_native;
        if (yes && !(yes > 0 && *locked && i == 1)) {
            return yes < 0 ? "a query not answered" : SPECIAL_QUERIES[i][2];
        }
    }
    return action_why(player);
}

/* collision, rays from the game's eye: 1 when one may go to the game's physics: its ends finite, MAX_RAY_M long at most
 */
static int ray_ok(ZNVec3 from, ZNVec3 to) {
    const double len = zn_v3_len(zn_v3_sub(to, from));
    return isfinite(from.x + from.y + from.z) && isfinite(len) && len <= MAX_RAY_M;
}

/* how much of from -> to is clear, MARGIN kept from a hit (a ray not allowed or not answering: none) */
static double ray_clear(ZNVec3 from, ZNVec3 to) {
    const ZNVec3 d = zn_v3_sub(to, from);
    const double len = zn_v3_len(d);
    if (!ray_ok(from, to) || len < 0.01) {
        return ray_ok(from, to); /* not allowed: none; that short: clear */
    }
    const ZNVec3 end = zn_v3_add(to, zn_v3_scale(d, MARGIN / len));
    const float s[3] = {(float)from.x, (float)from.y, (float)from.z};
    const float e[3] = {(float)end.x, (float)end.y, (float)end.z};
    ZNNode *k = nodes->begin("QueryPhysicsRayCastEntity");
    const int set = k && nodes->set_vec3(k, "StartPos", s) && nodes->set_vec3(k, "EndPos", e)
                 && nodes->set_text(k, "LayerHitMask", "FilterCameraBody");
    const int r = set ? nodes->run(k, 0) : 0;
    int hit = 1;
    float dist = 0;
    const int ok = r == 1 && nodes->get_bool(k, "IsHit", &hit) && (!hit || nodes->get_float(k, "Distance", &dist));
    nodes->end(k);
    if (!ok) {
        told("QueryPhysicsRayCastEntity", r);
        return 0;
    }
    return hit ? zn_clamp(((double)dist - MARGIN) / len, 0, 1) : 1;
}

/* rays out from the game's eye, then sideways; none (kept) while it is the game's, held or old; bad numbers: a wall */
static void collision(uint64_t now, int rays) {
    double eye[3];
    ZNVec3 a = {0, 0, 0};
    Look l = STOCK;
    uint64_t seen = 0;
    ZN_LOCKED(&kept->lock) {
        memcpy(eye, kept->eye, sizeof eye);
        a = zn_v3_lerp(zn_v3(kept->at[0], kept->at[1], kept->at[2]), link_chest, pivot_w);
        seen = kept->seen_at;
        l = look_now(now);
    }
    if (!rays || !seen || now - seen >= STALE_NS || !placed(l)) {
        return;
    }
    const ZNVec3 v = zn_v3_sub(zn_v3(eye[0], eye[1], eye[2]), a);
    const double len = zn_v3_len(v);
    const int sane = len > NEAR_M && len < FAR_M; /* as place() takes them (a NaN fails) */
    double out = sane ? 1.0 : 0.0;
    double side = out;
    if (sane) {
        if (l.scale > 1) {
            out = ray_clear(zn_v3_add(a, v), zn_v3_add(a, zn_v3_scale(v, l.scale)));
        }
        const ZNVec3 base = zn_v3_add(a, zn_v3_scale(v, l.scale > 1 ? 1 + ((l.scale - 1) * out) : l.scale));
        if (fabs(l.shift) > 0.01) {
            side = ray_clear(base, zn_v3_add(base, zn_v3_scale(zn_v3_norm(zn_v3(v.z, 0, -v.x)), l.shift)));
        }
    }
    ZN_LOCKED(&kept->lock) {
        kept->clear_out = out;
        kept->clear_side = side;
    }
}

/* the binding (<data>/zonai/follow_cam.txt): a button's bit by its name, HOLD_BIT for "hold" (0: none) */
static uint64_t button_named(const char *name) {
    char w[16];
    for (int i = 0; word_at(BUTTON_WORDS, i, w, sizeof w); i++) {
        if (strcmp(name, w) == 0) {
            return 1ULL << i;
        }
    }
    return strcmp(name, "hold") == 0 ? HOLD_BIT : 0;
}

/* 1 when a binding is one this mod may take; else 0 and why */
static int bind_allowed(uint64_t mask, char *why, size_t n) {
    const char *no = "";
    if (mask & HOLD_BIT) {
        no = mask == HOLD_BIT ? "" : "hold goes alone (holding Select)";
    } else if (mask & TAKEN) {
        no = "Plus and Minus are stowed_gear's (Minus + Plus) and the menus'";
    } else if (mask == UPSTREAM) {
        no = "lstick+rstick opens upstream's settings";
    } else if (__builtin_popcountll(mask) < 2) {
        no = "two buttons at least (one alone would be taken from the game)";
    }
    (void)snprintf(why, n, "%s", no);
    return !no[0];
}

/* buttons named, joined by + ("rstick+down", any case; "none"): 1 and their bits in *mask, or 0 and why */
static int bind_parse(const char *text, uint64_t *mask, char *why, size_t n) {
    char word[16] = "";
    size_t len = 0;
    int bad = 0;
    *mask = 0;
    for (const char *p = text; !bad && (p == text || p[-1]); p++) { /* its last 0 too */
        const int end = *p == 0;
        if (isalnum((unsigned char)*p) && len + 1 < sizeof word) {
            word[len++] = (char)tolower((unsigned char)*p);
        } else if (*p == '+' || end) {
            word[len] = 0;
            const uint64_t bit = button_named(word);
            bad = !bit && !(*mask == 0 && end && strcmp(word, "none") == 0); /* "none" only alone */
            *mask |= bit;
            len = 0;
        }
    }
    if (bad) {
        (void)snprintf(why, n, "no button \"%s\" (a b x y l r zl zr up down left right lstick rstick)", word);
        return 0;
    }
    return *mask == 0 || bind_allowed(*mask, why, n);
}

/* a binding's buttons' names ("rstick+down"; "none") into out (n bytes) */
static void bind_name(uint64_t mask, char *out, size_t n) {
    (void)snprintf(out, n, "%s", mask ? "" : "none");
    if (mask == HOLD_BIT) {
        (void)snprintf(out, n, "hold Select (Minus) %.1f s", (double)HOLD_NS / 1e9);
        return;
    }
    char w[16];
    for (int i = 0; word_at(BUTTON_WORDS, i, w, sizeof w); i++) {
        const size_t used = strlen(out);
        if ((mask & (1ULL << i)) && used + 1 < n) {
            (void)snprintf(out + used, n - used, "%s%s", used ? "+" : "", w);
        }
    }
}

/* the file's "cycle = ..." line into *mask (# starts a comment; no such line: the default): 1, or 0 and why */
static int bind_file(FILE *f, uint64_t *mask, char *why, size_t n) {
    char line[LINE];
    *mask = HOLD_BIT;
    while (fgets(line, (int)sizeof line, f)) {
        char *rest = line;
        (void)strsep(&rest, "#"); /* a comment cut off */
        const char *key = line + strspn(line, " \t");
        const char *eq = strchr(key, '=');
        if (eq && strncmp(key, "cycle", 5) == 0 && strspn(key + 5, " \t") == (size_t)(eq - key - 5)) {
            return bind_parse(eq + 1, mask, why, n);
        }
    }
    return 1;
}

/* follow_cam.txt again when it changed (the frame's, once a second): a bad one keeps the binding there was */
static void bind_reread(void) {
    char path[PATH_MAX];
    char why[LINE] = "";
    char name[LINE];
    struct stat st;
    zn_host->data_path("follow_cam.txt", path, sizeof path);
    const int present = stat(path, &st) == 0;
    const uint64_t stamp = present ? ((uint64_t)st.st_mtimespec.tv_sec << 30) ^ (uint64_t)st.st_mtimespec.tv_nsec : 0;
    if (stamp == file_stamp) {
        return;
    }
    file_stamp = stamp;
    uint64_t mask = HOLD_BIT;
    FILE *f = present ? fopen(path, "r") : NULL;
    const int from_file = f != NULL;
    const int good = !from_file || bind_file(f, &mask, why, sizeof why);
    if (from_file) {
        (void)fclose(f);
    }
    atomic_store(&bind_mask, good ? mask : atomic_load(&bind_mask));
    bind_name(atomic_load(&bind_mask), name, sizeof name);
    if (good) {
        ZN_LOG("binding: %s (%s)", name, from_file ? "follow_cam.txt" : "the default");
    } else {
        ZN_NOTE(1, "follow_cam.txt: %s; the binding stays %s", why, name);
    }
}

/* a chord's read: 1 when pressed (presses the game has not seen; one let go early, or late: the game's, a tap owed) */
static int bind_read(Bind *b, uint64_t held, uint64_t want, uint64_t now) {
    const uint64_t down = held & ~b->last & want;
    b->last = held;
    b->held &= held & want;
    b->waiting &= want;
    if (down) {
        b->first = b->waiting ? b->first : now;
        b->waiting |= down;
    }
    const int pressed = b->waiting && ((b->waiting | b->held) & want) == want;
    const uint64_t let_go = b->waiting & ~held;
    if (pressed) {
        b->held |= b->waiting;
        b->waiting = 0;
    } else if (let_go || (b->waiting && now >= b->first + WAIT_NS)) {
        b->owed |= let_go;
        b->owed_until = now + OWED_NS;
        b->waiting = 0;
    }
    b->owed = now < b->owed_until ? b->owed : 0;
    return pressed;
}

/* the place now mode (MODE_*), noted on screen with what changed it */
static void go_to(int mode, const char *by) {
    const char *title = MODE_TITLES[mode];
    char view[LINE];
    atomic_store(&kept->mode, mode);
    fov_text(fov_deg(mode), view, sizeof view);
    ZN_NOTE(0, "Camera: %s%s (%s)%s", title, view, by, *on ? "" : "; follow_cam is switched off");
}

/* a "hold Select" read (active: the binding live): 1 when a hold came, once a hold */
static int hold_read(Hold *h, uint64_t buttons, int active, uint64_t now) {
    const int minus = (buttons & ZN_BUTTON_MINUS) != 0;
    const int plus = (buttons & ZN_BUTTON_PLUS) != 0;
    const int fresh = minus && !h->was;
    h->was = minus;
    if (!minus) {
        h->owed_until = h->state == HOLD_WAIT ? now + OWED_NS : h->owed_until; /* let go before a hold: a tap */
        h->state = HOLD_IDLE;
        return 0;
    }
    if (fresh) {
        h->state = active && !plus ? HOLD_WAIT : HOLD_PASS;
        h->since = now;
        h->owed_until = 0; /* a tap still given ends: the game sees it let go before this press */
    } else if (h->state == HOLD_IDLE) {
        h->state = HOLD_PASS; /* down from before: the game's */
    }
    if (h->state == HOLD_WAIT && (!active || plus)) {
        h->state = HOLD_PASS; /* a menu, or Plus too (the chord, further apart): no cycle, Minus the game's from now */
    } else if (h->state == HOLD_WAIT && now - h->since >= HOLD_NS) {
        h->state = HOLD_DONE;
        return 1;
    }
    return 0;
}

/* a hold's read: 1 when a hold came; Minus kept from the game while waiting or done, given while a tap is owed */
static int hold_step(Hold *h, uint64_t buttons, int active, uint64_t now, uint64_t *hide, uint64_t *give) {
    const int came = hold_read(h, buttons, active, now);
    const int kept_back = h->state == HOLD_WAIT || h->state == HOLD_DONE;
    *hide = kept_back ? ZN_BUTTON_MINUS : 0;
    *give = !kept_back && now < h->owed_until ? ZN_BUTTON_MINUS : 0;
    return came;
}

/* why the binding leaves the controller to the game ("" when live): switch, input, menu, camera standing */
static const char *select_idle(int on_now, int input, int menu, uint64_t live_age) {
    const char *why = live_age >= LIVE_NS ? "the world stands (no gameplay camera update)" : "";
    why = menu ? "the pause menu" : why;
    why = input ? why : "the input is not the game's";
    return on_now ? why : "follow_cam_select off";
}

static const char *select_idle_now(uint64_t now) {
    const uint64_t live = atomic_load_explicit(&cam_live, memory_order_relaxed);
    const uint64_t age = live && now > live ? now - live : UINT64_MAX;
    return select_idle(on_select && *on_select, zn_host->game_input(), atomic_load(&menu_open), age);
}

/* the buttons a style's read keeps from the game and gives it: the hold's, or the chord's */
static int bind_step(int style, uint64_t buttons, uint64_t now, uint64_t *hide, uint64_t *give) {
    const uint64_t want = atomic_load(&bind_mask);
    const int active = select_idle_now(now)[0] == 0;
    int pressed = 0;
    ZN_LOCKED(&bind_lock) {
        if (want == HOLD_BIT) {
            pressed = hold_step(&holds[style], buttons, active, now, hide, give);
        } else {
            Bind *b = &binds[style];
            pressed = bind_read(b, buttons, active ? want : 0, now);
            *hide = b->waiting | b->held;
            *give = b->owed;
        }
    }
    return pressed;
}

/* a finished Select hold, the camera ours: the right stick steps (stick_step) and is kept from the game */
static int stick_take(int style, int n, ZNNpad *o) {
    int dir = 0;
    int take = 0;
    ZN_LOCKED(&bind_lock) {
        Hold *h = &holds[style];
        take = h->state == HOLD_DONE && atomic_load(&bind_mask) == HOLD_BIT && !atomic_load(&cam_special);
        h->armed &= take;
        dir = take ? stick_step(&h->armed, o[0].rx, o[0].ry) : 0;
    }
    for (int k = 0; take && k < n; k++) {
        o[k].rx = o[k].ry = 0;
        o[k].buttons &= ~RIGHT_STICK_BITS;
    }
    return dir;
}

/* each read of the controller (after stowed_gear's): the binding's buttons held back or given late */
static void pad(int style, int n, ZNNpad *o) {
    if (n < 1 || style < 0 || style >= STYLES) {
        return;
    }
    uint64_t hide = 0;
    uint64_t give = 0;
    const int pressed = bind_step(style, o[0].buttons, zn_now_ns(), &hide, &give);
    for (int i = 0; (hide | give) && i < n; i++) {
        o[i].buttons = (o[i].buttons & ~hide) | give;
    }
    if (pressed && zn_every(&pressed_at, PRESS_GAP_NS)) {
        go_to((atomic_load(&kept->mode) + 1) % MODES, atomic_load(&bind_mask) == HOLD_BIT ? "Select held" : "chord");
    }
    const int dir = stick_take(style, n, o);
    const int mode = atomic_load(&kept->mode);
    if (dir && zn_every(&stepped_at, PRESS_GAP_NS)) {
        if (dir == -STICK_LR || dir == STICK_LR) {
            fov_step(mode, dir / STICK_LR, MODE_TITLES[mode], zn_now_ns());
        } else {
            go_to(step_mode(mode, dir), "right stick");
        }
    }
}

/* the frame's: a menu up or closed (the SDK's events) */
static void menu_event(const char *name, const void *data, size_t n) {
    (void)data;
    (void)n;
    atomic_store(&menu_open, strcmp(name, "menu_open") == 0);
}

/* each hand-over in the log with why (no game query here: the fovy query crashed on a throw) */
static void hand_over(const char *who, int special_now, int mode) {
    if (strcmp(who, guard_logged) == 0) {
        return;
    }
    const char *lead = who[0] ? "" : "back to ";
    ZN_LOG("camera: %s%s", special_now ? "the game's for " : lead, who[0] ? who : MODE_NAMES[mode]);
    guard_logged = who;
}

/* Link's chest for lock-on kept (the pivot) and bow framing: why, or his place unknown; *keep: lock-on kept */
static const char *link_place(int locked, int bow, const char *why, int *keep) {
    float feet[3];
    const int known = (locked || bow) && sdk->player_pos(feet);
    ZN_LOCKED(&kept->lock) {
        lock_keep = locked && known;
        link_chest = known ? zn_v3((double)feet[0], (double)feet[1] + CHEST_M, (double)feet[2]) : link_chest;
    }
    atomic_store(&bow_want, bow && known);
    *keep = locked && known;
    return (locked || bow) && !known ? "Link's place unknown" : why;
}

/* the game's camera, eased (a yield): a climb (a wall, a ledge, a ladder, a waterfall), the paraglider open, a shield
   surf, an ability (UseSpecialPower); a climb's moves after (a jump off, a slip, a clamber, a dash up) and YIELD_NS
   more only keep it: the action that started it, or why ("" for those moves alone) */
static const char *yield_hold(const char *why, uint64_t now) {
    const uintptr_t w = (uintptr_t)why;
    const int moves = w >= (uintptr_t)verb_names[YIELD_FROM] && w <= (uintptr_t)verb_names[VERBS - 1];
    const int starts = (moves && w < (uintptr_t)verb_names[KEEP_FROM]) || why == verb_names[ABILITY];
    if (!starts && !((moves || !why[0]) && now < yield_until)) {
        return moves ? "" : why;
    }
    yield_until = starts || moves ? now + YIELD_NS : yield_until;
    yield_why = starts ? why : yield_why;
    return yield_why;
}

/* ordinary bow aiming (UseBow, DrawnBow) framed: the shoulder place, follow_cam_bow off (bow_place: zoom native) */
static int bow_frame(int mode, const char *why) {
    const int bow = strcmp(why, "UseBow") == 0 || strcmp(why, "DrawnBow") == 0;
    return bow && mode == MODE_SHOULDER && bow_native && !*bow_native;
}

/* why the camera is the game's now ("" none); *keep: lock-on kept; *held: a menu up (menu_open), the camera as is */
static const char *frame_guard(int stop, int mode, uint64_t now, int *keep, int *held) {
    int locked = 0;
    int bow = 0;
    const char *why = "";
    const int ours = mode != MODE_STOCK || fov_deg(MODE_STOCK) != 0; /* the game's own place: with its own view */
    *held = !stop && *on && ours && atomic_load(&menu_open);
    if (*held) {
        *keep = lock_keep;
        return why;
    }
    if (stop) {
        why = "unloading";
    } else if (!*on) {
        why = "switched off";
    } else if (ours) {
        why = yield_hold(special(sdk->player_actor(), &locked), now);
        bow = bow_frame(mode, why);
    }
    why = bow ? "" : why;
    return link_place(locked && !why[0], bow, why, keep);
}

/* the look to ease toward and how fast (special_now 2, a yield: eased as a place is): 0 for none (a menu: held) */
static int frame_plan(int held, int special_now, int keep, int mode, Look *to, double *secs) {
    if (held) {
        return 0;
    }
    *to = special_now ? STOCK : preset(mode);
    to->shift = keep ? 0 : to->shift; /* locked on: the game's framing of the enemy, no shoulder */
    *secs = special_now == 1 || keep ? GUARD_SECS : *v_ease; /* a yield (2) and back: the place's ease */
    return 1;
}

static void frame(void) {
    int keep = 0;
    int held = 0;
    Look to = STOCK;
    double secs = 0;
    const uint64_t now = zn_now_ns();
    const int stop = atomic_load(&stopping);
    const int mode = atomic_load(&kept->mode);
    if (zn_every(&file_at, ZN_S(1))) {
        bind_reread();
    }
    guard_why = frame_guard(stop, mode, now, &keep, &held);
    const int special_now = guard_why == yield_why ? 2 : guard_why[0] != 0; /* 2: a yield, eased */
    atomic_store(&cam_special, special_now || held);
    const char *who = keep ? "lock-on, the distance kept" : "";
    who = atomic_load(&bow_want) ? "aiming in the shoulder framing" : who;
    who = special_now ? guard_why : who;
    hand_over(held ? "held as it was for a menu" : who, special_now, mode);
    if (frame_plan(held, special_now, keep, mode, &to, &secs)) {
        ease_to(to, secs, now);
    }
    collision(now, special_now != 1 && !held && !atomic_load(&bow_want)); /* a yield: rays while it eases */
    atomic_store(&landed, stop && at_stock(now));
}

/* "follow_cam": the next place (twice from stock: the shoulder; the log has the camera's state) */
static void command(const char *line) {
    if (strcmp(line, "follow_cam") == 0) {
        go_to((atomic_load(&kept->mode) + 1) % MODES, "command");
    }
}

static const ZNSite SITES[] = {
    ZN_HOOK("lookat_camera_update_site", camera), /* the gameplay camera's eye and look-at point, freecam's place */
};

/* the places' live values (the panel), each one's field of view too: 1 when all are there */
static int places(const ZNHost *h) {
    v_close = h->value("follow_cam.close", "Close: the distance (x the game's)", 0.3, 1, 0.6);
    v_near = h->value("follow_cam.shoulder_close", "Over the shoulder: the distance (x the game's)", 0.25, 1, 0.38);
    v_far = h->value("follow_cam.far", "Farther: the distance (x the game's)", 1, 2.5, 1.5);
    v_shoulder = h->value("follow_cam.shoulder", "Over the shoulder: right (m; - left)", -1.5, 1.5, 0.55);
    v_ease = h->value("follow_cam.ease", "Ease between places (s)", 0.1, 2, 0.45);
    return v_close && v_far && v_shoulder && v_near && v_ease && fov_values(h);
}

/* order 9: before freecam's hook at the same place, so its camera wins while it flies */
ZN_MOD(follow_cam, 9, "follow_cam", "Camera places: close shoulder, close, the game's, far", "Follow camera", NULL) {
    int fresh = 0;
    uint8_t *vr = h->upstream("g_vr_cam");
    kept = h->keep_fresh("follow_cam.2", sizeof(Kept), &fresh);
    on = h->sw("follow_cam");
    sdk = sdk_use(h);
    nodes = sdk_nodes(h);
    if (!ZN_HAS(h, keep_fresh) || !vr || !kept || !places(h) || !sdk || !nodes) {
        return 0;
    }
    if (fresh) { /* zeroed: its lock as OS_UNFAIR_LOCK_INIT */
        kept->from = kept->to = STOCK;
    }
    game_cam = (const _Atomic uint64_t *)(void *)(vr + ZN_VR_CAM_GAMEPLAY);
    const char *lock_title = "Lock-on: the game's camera (off: keep your distance)";
    lock_native = ZN_HAS(h, add_switch) ? h->add_switch("follow_cam_lockon", lock_title) : NULL;
    bow_native = ZN_HAS(h, add_switch) ? h->add_switch("follow_cam_bow", "Bow aiming: the game's (off: framed)") : NULL;
    atomic_store(&bind_mask, HOLD_BIT);
    if (!ZN_SITES(SITES)) {
        return 0;
    }
    h->on_frame(frame);
    h->on_command(command);
    h->on_event("menu_open", menu_event);
    h->on_event("menu_close", menu_event);
    return 1;
}

/* order 75: the controller after stowed_gear's (70), which sees Minus and Plus first */
ZN_MOD(follow_cam_select, 75, "follow_cam_select", "Holding Select cycles them", "Follow camera", "follow_cam") {
    on_select = h->sw("follow_cam_select");
    if (!on_select || !kept) {
        return 0;
    }
    h->on_pad(pad);
    return 1;
}

/* before an unload: eased back to the game's camera first (the frames do it; up to a second) */
ZN_STOP {
    if (!kept) {
        return 1;
    }
    atomic_store(&stopping, 1);
    return atomic_load(&landed);
}
