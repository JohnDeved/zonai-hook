/* Markers in the world over the map icons that ask for one (map.icon_add3's option 2, through the SDK's surface
   "map_icons"): a small arrow down over the target with its distance in metres, only while the target can be seen, and
   nothing whenever that is not certain. A library of its own, apart from the maps' marks (its own set, uncut).

   A marker is drawn only while all of this holds, each asked of the game itself or read from its own files:
   - playing: the minimap drawn at rest, no pause menu, not in a shrine or a large dungeon;
   - its place in the picture (view.h: the game's own test's camera), clear of the edges and the minimap, 4 to 150 m
     from the player, or up to the distance set for this one marker (the command "world_marker distance");
   - from the camera's eye to its tip and to both upper corners no terrain and no fixed building, cliff or cave is hit
     (the mask STRUCTURE). Link, characters, plants and loose things do not hide it, and a wall behind one still does:
     the mask leaves them out of the ray itself, they are not its first hit;
   - by the same mask there is ground under it: where its collision is not loaded, or the mask would not know the
     terrain, a ray that hits nothing says nothing. (Not asked under the camera: a free camera may be anywhere.)
   One hidden answer hides it at once; it shows again after CLEAR_FIRST clear ones in a row.

   Work: at most NEAREST targets are looked at, one a frame (4 rays at most), SHOWN drawn, none over another. The game
   is only read, and asked through the SDK's node calls; nothing is hooked, patched or written. */
#include "../../src/sdk/map.c" /* NOLINT(bugprone-suspicious-include): the map screen's state, as the SDK reads it */
#include "label.h"
#include "view.h"
#include <zonai/map_icons.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    ICONS_MOST = 64,
    NEAREST = 4,      /* targets looked at */
    SHOWN = 3,        /* markers drawn at most */
    CLEAR_FIRST = 3,  /* clear answers in a row before one shows */
    STALE = 12,       /* frames an answer holds */
    SAY_AGAIN = 300,  /* frames between two lines about a change */
    PLACE_AGAIN = 30, /* frames the map screen and the stage are kept */
    SET_MARKS = SHOWN * LABEL_MARKS,
    SET_POINTS = SHOWN * LABEL_POINTS,
};

#define OVER       2.2    /* metres over the target's place: over its head */
#define FROM_M     4.0    /* nearer than this it says nothing */
#define TO_M       150.0  /* and farther than this, when it has no distance of its own */
#define REACH_MOST 9999.0 /* the label has four digits */
#define MOVED      1.5    /* metres the eye or the target may have moved since its answer */
#define GROUND_M   200.0  /* the ground looked for this far down */
#define EDGE_UI    40.0   /* kept clear of the picture's sides */
#define MINI_R     150.0  /* and of the minimap (its circle 124.5 about 765, -360) */
#define APART_UI   34.0   /* two markers' tips closer than this up and down, and their texts over each other: one */

/* the ray masks by the game's names (Phive/Config/PhiveConfig.byml; masks_test.py checks what is in them):
   STRUCTURE: GroundHighRes and GroundHighResSmooth, the terrain and the fixed bodies of buildings, cliffs and caves;
   the only one with these and neither trees nor GroundObject (felled trunks, planks, doors, large enemies' bodies, and
   the unseen helper volumes about houses). ANYTHING: all but the camera's own body. GROUND: STRUCTURE's, trees,
   objects. */
#define STRUCTURE "CanBeMiasma"
#define ANYTHING  "FilterCameraBody"
#define GROUND    "HitOnlyGround"

typedef struct {
    int id, clear; /* clear: answers in a row, 0: hidden */
    int sight;     /* the last answer (Sight) */
    int past;      /* the test's target, in sight: something that does not hide it is before it */
    uint64_t at;   /* the frame of the last answer */
    ZNVec3 eye, tip;
} Answer;

typedef struct {
    int id;
    ZNVec3 tip;
    uint32_t rgba;
    double ui[2], depth, metres;
} Target;

static const SDK *sdk;
static const ZNNodes *nodes;
static const ZNMapIcons *icons;
static const uint32_t *on;
static ViewPlaces places;
static Glyph glyphs[GLYPHS];
static _Atomic int menu;

/* the game's main thread's */
static uint64_t frame_now;
static Answer answers[ICONS_MOST];
static ZNShapeMark marks[SET_MARKS];
static float points[SET_POINTS][2];
static int told;
static const char *why; /* the last reason nothing is drawn at all (the command "world_marker") */

/* the test's own target: one fixed place in the world (the command "world_marker"), its id below 0, a new one each time
 */
enum {
    TEST_LEFT = 1, /* on good ground 8 to 12 m left of the player, a little forward */
    TEST_HERE,     /* where the player stands */
    TEST_AT,       /* at the place given (asked_at) */
    TEST_CLEAR,
};

static _Atomic int test_asked;
static float asked_at[3];                     /* written before test_asked */
static _Atomic float test_most = (float)TO_M; /* its distance */
static ZNWorldIcon test_icon;
static int ntests;
static int anchor_try = -1; /* the next place looked at (one a frame), -1: none asked */
static ZNVec3 anchor_kept;  /* the first good place out of the picture */
static int anchor_has;

/* the last answers, for the command and the log */
typedef enum {
    SIGHT_NONE,
    SIGHT_CLEAR,
    SIGHT_HIT,
    SIGHT_NO_ANSWER,
    SIGHT_NO_GROUND,
} Sight;

static const char *const SIGHT_WORDS[] = {
    "not asked yet",
    "in clear sight",
    "terrain or a building on the way",
    "the physics gave no answer",
    "no ground found under it",
};
static ViewRaw raw; /* the view object's values last read */
static ViewWhy view_why = VIEW_NO_OBJECT;
static unsigned view_reads[VIEW_REASONS]; /* how often each since this library came in */

int sdk_gd_get_bool(const char *path, int *value) { /* map.c's */
    return sdk->gd_get_bool(path, value);
}

/* ---- what the game is asked ---- */
/* a node's one yes or no: 1, 0, -1 for no answer */
static int ask(const char *node, const char *out) {
    ZNNode *k = nodes->begin(node);
    int v = 0;
    const int ok = k && nodes->run(k, 0) == 1 && nodes->get_bool(k, out, &v);
    nodes->end(k);
    return ok ? v != 0 : -1;
}

/* a ray through the game's physics (the node follow_cam's camera uses): 1 it hits (hit_at, when given: where), 0
   nothing in the way, -1 no answer */
static int ray(ZNVec3 a, ZNVec3 b, const char *mask, float *hit_at) {
    const float from[3] = {(float)a.x, (float)a.y, (float)a.z};
    const float to[3] = {(float)b.x, (float)b.y, (float)b.z};
    if (!isfinite(zn_v3_len(zn_v3_sub(b, a)))) {
        return -1;
    }
    ZNNode *k = nodes->begin("QueryPhysicsRayCastEntity");
    int hit = 0;
    const int ok = k && nodes->set_vec3(k, "StartPos", from) && nodes->set_vec3(k, "EndPos", to)
                && nodes->set_text(k, "LayerHitMask", mask) && nodes->run(k, 0) == 1
                && nodes->get_bool(k, "IsHit", &hit);
    const int placed_ok = ok && (!hit || !hit_at || nodes->get_vec3(k, "Position", hit_at));
    nodes->end(k);
    return placed_ok ? hit != 0 : -1;
}

/* the physics has ground under a place, by the mask the line of sight uses: so that one knows what stands here */
static int grounded(ZNVec3 p) {
    return ray(p, zn_v3(p.x, p.y - GROUND_M, p.z), STRUCTURE, NULL) == 1;
}

/* what hides a place from the eye */
static Sight line_sight(ZNVec3 eye, ZNVec3 to) {
    const int hit = ray(eye, to, STRUCTURE, NULL);
    return hit == 0 ? SIGHT_CLEAR : hit > 0 ? SIGHT_HIT : SIGHT_NO_ANSWER;
}

/* a target's tip and its text's upper corners, all seen from the eye, over ground that is there: SIGHT_CLEAR, or the
   first thing against it */
static Sight seen(const View *v, const Target *g) {
    const double half = (double)label_wide(glyphs, (int)lround(g->metres)) / 2;
    const double top = g->ui[1] + (double)(LABEL_OVER + LABEL_TALL);
    const double left[2] = {g->ui[0] - half, top};
    const double right[2] = {g->ui[0] + half, top};
    const ZNVec3 ends[3] = {g->tip, view_place(v, left, g->depth), view_place(v, right, g->depth)};
    for (int i = 0; i < 3; i++) {
        const Sight one = line_sight(v->eye, ends[i]);
        if (one != SIGHT_CLEAR) {
            return one;
        }
    }
    return grounded(g->tip) ? SIGHT_CLEAR : SIGHT_NO_GROUND;
}

/* ---- the frame ---- */
/* playing in the open world with the minimap up: its fade, 0 for none (why says it) */
static float playing(void) {
    static uint64_t screen;
    static uint64_t asked;
    static int open_world;
    if (!asked || frame_now - asked >= PLACE_AGAIN) {
        asked = frame_now;
        screen = map_screen_now();
        open_world = ask("QueryIsInSmallDungeon", "Bool") == 0 && ask("QueryIsLargeDungeonMapMode", "IsMode") == 0;
    }
    MapView v;
    if (atomic_load(&menu) || !map_view(screen, &v) || v.view != MAP_VIEW_MINI || !(v.alpha > 0.0F)) {
        why = "the minimap is not up (a menu, the map, a scene)";
        return 0.0F;
    }
    if (!open_world) {
        why = "in a shrine or a large dungeon, or the game does not say";
        return 0.0F;
    }
    return v.alpha;
}

static int in_picture(const Target *g) {
    const double half = (double)label_wide(glyphs, (int)lround(g->metres)) / 2;
    return fabs(g->ui[0]) + half <= 960 - EDGE_UI && g->ui[1] >= EDGE_UI - 540
        && g->ui[1] + (double)(LABEL_OVER + LABEL_TALL) <= 540 - EDGE_UI
        && hypot(g->ui[0] - 765, g->ui[1] + 360) > MINI_R + half;
}

/* ---- how far from the player a marker shows, each its own (the map's icons know nothing of it) ---- */
typedef struct {
    int id;      /* the marker's (map.icon_add3's answer), 0: a free place */
    double most; /* metres */
} Reach;

static Reach reaches[ICONS_MOST]; /* the game's main thread's */

static int reach_ok(double metres) { /* (no number: no) */
    return metres > FROM_M && metres <= REACH_MOST;
}

static Reach *reach_find(int id) {
    for (int i = 0; i < ICONS_MOST; i++) {
        if (reaches[i].id == id) {
            return &reaches[i];
        }
    }
    return NULL;
}

static double reach_of(int id) {
    const Reach *r = id > 0 ? reach_find(id) : NULL;
    return id < 0 ? (double)atomic_load(&test_most) : r ? r->most : TO_M;
}

/* the distances of markers no longer there, out */
static void reaches_tidy(void) {
    static ZNWorldIcon all[ICONS_MOST];
    const int n = icons ? icons->world(all, ICONS_MOST) : 0;
    for (int i = 0; i < ICONS_MOST; i++) {
        int there = 0;
        for (int k = 0; k < n && k < ICONS_MOST; k++) {
            there |= all[k].id == reaches[i].id;
        }
        reaches[i].id = there ? reaches[i].id : 0;
    }
}

/* one marker's distance, sent by the command */
static void reach_set(void *sent) {
    const Reach r = *(const Reach *)sent;
    free(sent);
    Reach *at = reach_find(r.id);
    if (!at && !reach_find(0)) {
        reaches_tidy();
    }
    at = at ? at : reach_find(0);
    if (!at) {
        ZN_LOG("no room for marker %d's distance (%d have one)", r.id, ICONS_MOST);
        return;
    }
    *at = r.most == TO_M ? (Reach){0} : r;
    ZN_LOG("marker %d: up to %g m from the player", r.id, r.most);
}

/* an icon as a target: 1 when it is near enough and in the picture */
static int target_of(const View *v, const ZNWorldIcon *icon, ZNVec3 player, Target *g) {
    const ZNVec3 place = zn_v3((double)icon->xyz[0], (double)icon->xyz[1], (double)icon->xyz[2]);
    *g = (Target){.id = icon->id, .rgba = icon->rgba, .metres = zn_v3_len(zn_v3_sub(place, player))};
    g->tip = zn_v3_add(place, zn_v3(0, OVER, 0));
    return g->metres >= FROM_M && g->metres <= reach_of(icon->id) && view_project(v, g->tip, g->ui, &g->depth)
        && in_picture(g);
}

/* the nearest targets in the picture, nearest first: how many */
static int gather(const View *v, ZNVec3 player, Target out[NEAREST]) {
    static ZNWorldIcon all[ICONS_MOST + 1];
    int n = icons ? icons->world(all, ICONS_MOST) : 0;
    n = n < 0 || n > ICONS_MOST ? 0 : n;
    if (ntests) {
        all[n++] = test_icon;
    }
    int kept = 0;
    for (int i = 0; i < n; i++) {
        Target g;
        if (!target_of(v, &all[i], player, &g)) {
            continue;
        }
        int at = kept;
        while (at > 0 && out[at - 1].metres > g.metres) {
            at--;
        }
        if (at < NEAREST) {
            kept += kept < NEAREST;
            memmove(&out[at + 1], &out[at], sizeof g * (size_t)(kept - 1 - at));
            out[at] = g;
        }
    }
    return kept;
}

static Answer *answer_of(int id) {
    Answer *oldest = &answers[0];
    for (int i = 0; i < ICONS_MOST; i++) {
        if (answers[i].id == id) {
            return &answers[i];
        }
        oldest = answers[i].at < oldest->at ? &answers[i] : oldest;
    }
    *oldest = (Answer){.id = id};
    return oldest;
}

/* its answer holds for this frame: recent, the eye and it about where they were */
static int holds(const Answer *a, const View *v, const Target *g) {
    return a->clear >= CLEAR_FIRST && frame_now - a->at <= STALE && zn_v3_len(zn_v3_sub(a->eye, v->eye)) <= MOVED
        && zn_v3_len(zn_v3_sub(a->tip, g->tip)) <= MOVED;
}

/* the one asked longest ago is asked now */
static void look(const View *v, const Target *t, int n) {
    if (!n) {
        return;
    }
    int pick = 0;
    for (int i = 1; i < n; i++) {
        pick = answer_of(t[i].id)->at < answer_of(t[pick].id)->at ? i : pick;
    }
    Answer *a = answer_of(t[pick].id);
    const int fresh = frame_now - a->at <= STALE;
    a->sight = (int)seen(v, &t[pick]);
    const int clear = a->sight == (int)SIGHT_CLEAR;
    a->clear = !clear ? 0 : !fresh ? 1 : a->clear < CLEAR_FIRST ? a->clear + 1 : a->clear;
    a->past = clear && a->id < 0 && ray(v->eye, t[pick].tip, ANYTHING, NULL) == 1; /* (the test's report alone) */
    a->at = frame_now;
    a->eye = v->eye;
    a->tip = t[pick].tip;
}

static int apart(const Target *a, const Target *b) {
    const double wide =
        (double)(label_wide(glyphs, (int)lround(a->metres)) + label_wide(glyphs, (int)lround(b->metres))) / 2;
    return fabs(a->ui[0] - b->ui[0]) > wide + 6 || fabs(a->ui[1] - b->ui[1]) > APART_UI;
}

/* the markers of this frame into the marks: how many */
static int draw(const View *v, const Target *t, int n, Pen *pen) {
    const Target *drawn[SHOWN];
    int k = 0;
    for (int i = 0; i < n && k < SHOWN; i++) {
        int free_place = holds(answer_of(t[i].id), v, &t[i]);
        for (int j = 0; j < k && free_place; j++) {
            free_place = apart(drawn[j], &t[i]); /* the nearer one stays */
        }
        /* (a quarter of a UI unit: a camera at rest tells the loader nothing new) */
        if (free_place
            && label_draw(
                pen,
                glyphs,
                (float)(round(t[i].ui[0] * 4) / 4),
                (float)(round(t[i].ui[1] * 4) / 4),
                (int)lround(t[i].metres),
                t[i].rgba
            )) {
            drawn[k++] = &t[i];
        }
    }
    return k;
}

/* ---- the test's one fixed target ---- */
static void test_put(ZNVec3 p, const char *how) {
    static int last_id;
    test_icon = (ZNWorldIcon){.id = --last_id, .xyz = {(float)p.x, (float)p.y, (float)p.z}, .rgba = 0xff4fd8ffU};
    ntests = 1;
    ZN_LOG("anchor: one fixed target at %.2f %.2f %.2f, %s", p.x, p.y, p.z, how);
}

/* a flat direction */
static ZNVec3 flat(double x, double z) {
    return zn_v3_norm(zn_v3(x, 0, z));
}

/* the ground of a place left of the player and ahead (metres): 1 when it is about as high as he stands, with nothing
   between his head and the marker over it */
static int anchor_ground(ZNVec3 player, ZNVec3 to_left, ZNVec3 ahead, double left, double forward, ZNVec3 *out) {
    const ZNVec3 p = zn_v3_add(player, zn_v3_add(zn_v3_scale(to_left, left), zn_v3_scale(ahead, forward)));
    float at[3] = {NAN, NAN, NAN};
    if (ray(zn_v3(p.x, p.y + 4, p.z), zn_v3(p.x, p.y - 4, p.z), GROUND, at) != 1
        || !(fabs((double)at[1] - player.y) <= 2.5)) {
        return 0;
    }
    *out = zn_v3(p.x, (double)at[1], p.z);
    const ZNVec3 tip = zn_v3_add(*out, zn_v3(0, OVER, 0));
    const ZNVec3 head = zn_v3_add(player, zn_v3(0, 1.6, 0));
    const ZNVec3 past_him =
        zn_v3_add(head, zn_v3_scale(zn_v3_norm(zn_v3_sub(tip, head)), 0.8)); /* out of his own body */
    return ray(past_him, tip, ANYTHING, NULL) == 0;
}

/* the next place for the anchor, one a frame: the first seen now is taken; else, all tried, the first good one */
static void anchor_step(const View *v, ZNVec3 player) {
    static const double LEFT[] = {8, 9, 10, 11, 12};
    static const double FORWARD[] = {5, 4, 6, 3, 2};

    enum {
        SIDES = 5,
        WAYS = 5
    };

    const ZNVec3 to_left = flat(0 - v->col[0][0], 0 - v->col[2][0]);
    const ZNVec3 ahead = flat(0 - v->col[0][2], 0 - v->col[2][2]);
    const double left = LEFT[(anchor_try / WAYS) % SIDES];
    const double forward = FORWARD[anchor_try % WAYS];
    ZNVec3 p = {0, 0, 0};
    char how[128];
    if (anchor_ground(player, to_left, ahead, left, forward, &p)) {
        const ZNWorldIcon icon = {.id = -1, .xyz = {(float)p.x, (float)p.y, (float)p.z}};
        Target g;
        if (target_of(v, &icon, player, &g) && seen(v, &g) == SIGHT_CLEAR) {
            anchor_try = -1;
            (void)snprintf(how, sizeof how, "%.0f m left and %.0f m forward, in sight now", left, forward);
            test_put(p, how);
            return;
        }
        if (!anchor_has) {
            anchor_has = 1;
            anchor_kept = p;
        }
    }
    if (++anchor_try < SIDES * WAYS) {
        return;
    }
    anchor_try = -1;
    if (!anchor_has) {
        ZN_LOG("anchor: no good ground 8 to 12 m left of %.1f %.1f %.1f; none put", player.x, player.y, player.z);
        return;
    }
    const ZNVec3 d = zn_v3_sub(anchor_kept, v->eye);
    const double turn = atan2(zn_v3_dot(d, to_left), zn_v3_dot(d, ahead)) * 57.29578;
    (void)snprintf(how, sizeof how, "not in sight now: about %.0f degrees left of the picture's middle", turn);
    test_put(anchor_kept, how);
}

static void anchor_work(const View *v, ZNVec3 player) {
    const int asked = atomic_exchange(&test_asked, 0);
    if (asked == TEST_HERE) {
        test_put(player, "where the player stands");
    } else if (asked == TEST_AT) {
        test_put(zn_v3((double)asked_at[0], (double)asked_at[1], (double)asked_at[2]), "as given");
    } else if (asked == TEST_LEFT) {
        anchor_try = 0;
        anchor_has = 0;
    }
    if (anchor_try >= 0) {
        anchor_step(v, player);
    }
}

/* the markers now: how many (0: none, why says it when it is for all of them) */
static int markers_now(Pen *pen, float *alpha) {
    View v;
    float at[3] = {NAN, NAN, NAN};
    why = "no icon asks for one";
    if (!ntests && !atomic_load(&test_asked) && anchor_try < 0) {
        ZNWorldIcon any;
        if (!icons || icons->world(&any, 1) <= 0) {
            return 0; /* (the game not asked) */
        }
    }
    *alpha = playing();
    if (!(*alpha > 0.0F)) {
        return 0;
    }
    view_why = view_read(&places, &raw) ? view_from(&raw, &v) : VIEW_NO_OBJECT;
    view_reads[view_why]++;
    if (view_why != VIEW_OK) {
        why = VIEW_WHY[view_why];
        return 0;
    }
    if (!sdk->player_pos(at) || !isfinite(at[0] + at[1] + at[2])) {
        why = "no player";
        return 0;
    }
    const ZNVec3 player = zn_v3((double)at[0], (double)at[1], (double)at[2]);
    anchor_work(&v, player);
    Target near[NEAREST + 1];
    const int n = gather(&v, player, near);
    look(&v, near, n);
    why = n ? "none in the picture can be seen for certain"
            : "none in the picture and within its distance from the player";
    return draw(&v, near, n, pen);
}

/* ---- the report ---- */
static void report_camera(void) {
    ZN_LOG(
        "camera %s; fov %.3f (%.1f degrees), aspect %.4f, near %.4g, far %.6g",
        VIEW_WHY[view_why],
        (double)raw.fov,
        (double)raw.fov * 57.29578,
        (double)raw.aspect,
        (double)raw.near_z,
        (double)raw.far_z
    );
    const float *p = raw.projection;
    ZN_LOG(
        "projection %.5f %.5f %.5f %.5f / %.5f %.5f / %.5f %.5f; sides (%.4f %.4f %.4f) (%.4f %.4f %.4f) (%.4f %.4f "
        "%.4f) "
        "(%.4f %.4f %.4f)",
        (double)p[0],
        (double)p[2],
        (double)p[5],
        (double)p[6],
        (double)p[10],
        (double)p[11],
        (double)p[14],
        (double)p[15],
        (double)raw.sides[0][0],
        (double)raw.sides[0][1],
        (double)raw.sides[0][2],
        (double)raw.sides[1][0],
        (double)raw.sides[1][1],
        (double)raw.sides[1][2],
        (double)raw.sides[2][0],
        (double)raw.sides[2][1],
        (double)raw.sides[2][2],
        (double)raw.sides[3][0],
        (double)raw.sides[3][1],
        (double)raw.sides[3][2]
    );
    const float *m = raw.matrix;
    ZN_LOG(
        "view (%.5f %.5f %.5f %.5f) (%.5f %.5f %.5f %.5f) (%.5f %.5f %.5f %.5f) (%.3f %.3f %.3f %.5f)",
        (double)m[0],
        (double)m[1],
        (double)m[2],
        (double)m[3],
        (double)m[4],
        (double)m[5],
        (double)m[6],
        (double)m[7],
        (double)m[8],
        (double)m[9],
        (double)m[10],
        (double)m[11],
        (double)m[12],
        (double)m[13],
        (double)m[14],
        (double)m[15]
    );
    char counts[256] = "";
    for (int i = 0; i < VIEW_REASONS; i++) {
        if (view_reads[i]) {
            const size_t used = strlen(counts);
            (void)
                snprintf(counts + used, sizeof counts - used, "%s%u %s", used ? ", " : "", view_reads[i], VIEW_WHY[i]);
        }
    }
    ZN_LOG("camera readings: %s", counts[0] ? counts : "none yet");
}

/* how it stands, whole (the game's main thread: what the frames left) */
static void report(void *arg) {
    (void)arg;
    ZN_LOG("%s%s", told ? "drawn" : "none drawn: ", told ? "" : why ? why : "no frame yet");
    report_camera();
    if (ntests) {
        ZN_LOG(
            "anchor at %.2f %.2f %.2f, shown up to %g m from the player",
            (double)test_icon.xyz[0],
            (double)test_icon.xyz[1],
            (double)test_icon.xyz[2],
            reach_of(test_icon.id)
        );
    }
    for (int i = 0; i < ICONS_MOST; i++) {
        const Answer *a = &answers[i];
        if (a->at && frame_now - a->at <= STALE) {
            ZN_LOG(
                "target %d: %s%s (%d in a row), tip %.1f %.1f %.1f",
                a->id,
                SIGHT_WORDS[a->sight],
                a->past ? ", past something that does not hide it (such as Link, a character, a tree, a loose thing or "
                          "water)"
                        : "",
                a->clear,
                a->tip.x,
                a->tip.y,
                a->tip.z
            );
        }
    }
}

/* a line in the log when a test's target is drawn or no longer, and when the camera is not read, with its numbers (one
   in SAY_AGAIN frames at most) */
static void changed(int n) {
    static const char *said;
    static uint64_t said_at;
    const char *now = n ? "drawn" : *on ? why : "switched off";
    if (!ntests && view_why == VIEW_OK) { /* an ordinary day: only the test, and a camera not read, are news */
        said = NULL;
        return;
    }
    if (now == said || (said_at && frame_now - said_at < SAY_AGAIN)) {
        return;
    }
    said = now;
    said_at = frame_now;
    ZN_LOG("%s%s", n ? "" : "none drawn: ", now);
    if (!n && view_why != VIEW_OK && now == VIEW_WHY[view_why]) {
        report_camera();
    }
}

static void frame(void) {
    static ZNShapeMark was_marks[SET_MARKS];
    static float was_points[SET_POINTS][2];
    static float was_alpha;
    frame_now++;
    float alpha = 0.0F;
    Pen pen = {.mark = marks, .xy = points, .marks_most = SET_MARKS, .points_most = SET_POINTS};
    int asked = TEST_CLEAR;
    if (atomic_compare_exchange_strong(&test_asked, &asked, 0)) {
        ntests = 0;
        anchor_try = -1;
    }
    const int n = *on ? markers_now(&pen, &alpha) : 0;
    changed(n);
    if (!n) {
        if (told) {
            zn_host->shape_marks(ZN_LIB, NULL);
            told = 0;
        }
        return;
    }
    if (told == pen.marks && alpha == was_alpha && memcmp(marks, was_marks, sizeof marks[0] * (size_t)pen.marks) == 0
        && memcmp(points, was_points, sizeof points[0] * (size_t)pen.points) == 0) {
        return;
    }
    const ZNMarkSet set = {.marks = marks, .xy = points[0], .n = pen.marks, .points = pen.points, .alpha = alpha};
    zn_host->shape_marks(ZN_LIB, &set);
    memcpy(was_marks, marks, sizeof marks[0] * (size_t)pen.marks);
    memcpy(was_points, points, sizeof points[0] * (size_t)pen.points);
    was_alpha = alpha;
    told = pen.marks;
}

static void menu_event(const char *name, const void *data, size_t n) {
    (void)data;
    (void)n;
    atomic_store(&menu, strcmp(name, "menu_open") == 0);
}

/* the test's target there, with a distance of its own when one is given: 1, or 0 for no such line */
static int test_at(const char *rest) {
    float at[3];
    float most = (float)TO_M;
    const int n = sscanf(rest, "test %f %f %f %f", &at[0], &at[1], &at[2], &most);
    if (n < 3 || !isfinite(at[0] + at[1] + at[2]) || !reach_ok((double)most)) {
        return 0;
    }
    memcpy(asked_at, at, sizeof at);
    atomic_store(&test_most, most);
    atomic_store(&test_asked, TEST_AT);
    return 1;
}

/* "distance <id> <metres | default>", "distance test ...": 1, or 0 for no such line */
static int distance_line(const char *rest) {
    char whose[16];
    char far[16];
    char more[2];
    char *end = NULL;
    if (sscanf(rest, "distance %15s %15s %1s", whose, far, more) != 2) {
        return 0;
    }
    Reach r = {.most = strcmp(far, "default") == 0 ? TO_M : strtod(far, &end)};
    if ((end && *end) || !reach_ok(r.most)) {
        return 0;
    }
    if (strcmp(whose, "test") == 0) {
        atomic_store(&test_most, (float)r.most);
        ZN_LOG("the test's target: up to %g m from the player", r.most);
        return 1;
    }
    const long id = strtol(whose, &end, 10);
    if (*end || id <= 0 || id > INT_MAX) {
        return 0;
    }
    r.id = (int)id;
    Reach *sent = malloc(sizeof *sent);
    if (sent) {
        *sent = r;
        if (!zn_host->on_game_thread(reach_set, sent)) {
            free(sent);
        }
    }
    return 1;
}

/* "world_marker": how it stands, with the camera's numbers. "world_marker test": one fixed target on good ground 8 to
   12 m left of the player; "test <x> <y> <z> [<metres>]": there; "here": where he stands; "clear": out again.
   "distance <id> <metres>": how far from the player that one marker shows */
static void command(const char *line) {
    if (strncmp(line, "world_marker", 12) != 0 || (line[12] && line[12] != ' ')) {
        return;
    }
    const char *rest = line[12] ? line + 13 : "";
    if (strcmp(rest, "test") == 0 || strcmp(rest, "here") == 0) {
        atomic_store(&test_most, (float)TO_M);
        atomic_store(&test_asked, *rest == 't' ? TEST_LEFT : TEST_HERE);
    } else if (strcmp(rest, "clear") == 0) {
        atomic_store(&test_asked, TEST_CLEAR);
    } else if (*rest && !test_at(rest) && !distance_line(rest)) {
        ZN_LOG(
            "world_marker [test [<x> <y> <z> [<metres>]] | here | clear | distance <id | test> <metres | default>] "
            "(metres: over %g, up to %g)",
            FROM_M,
            REACH_MOST
        );
    } else if (!*rest) {
        (void)zn_host->on_game_thread(report, NULL);
    }
}

ZN_MOD(
    world_marker,
    91,
    "world_marker",
    "Markers in the world over map icons that ask for one",
    "World markers",
    NULL
) {
    sdk = sdk_use(h);
    nodes = sdk_nodes(h);
    icons = map_icons_use(h);
    on = h->sw("world_marker");
    if (!ZN_HAS(h, shape_marks) || !sdk || !nodes || !on || !map_resolve()) {
        ZN_LOG("needs the loader's shape_marks, the SDK and the map's places");
        return 0;
    }
    if (!glyphs_make(glyphs)) {
        ZN_LOG("its letters are not whole");
        return 0;
    }
    const uint64_t code = h->find(VIEW_CODE);
    const uint64_t writer = h->find(VIEW_WRITER);
    if (!code || !writer || !view_places(code, writer, h->word, &places)) {
        ZN_LOG("the game's own test of a place in the picture not found: no camera");
        return 0;
    }
    ZN_LOG(
        "camera by main+%#llx and main+%#llx: view main+%#llx, matrix +%#x, projection +%#x, near +%#x, fov +%#x; "
        "hidden by terrain and buildings alone (" STRUCTURE ")",
        (unsigned long long)code,
        (unsigned long long)writer,
        (unsigned long long)places.slot,
        places.matrix,
        places.projection,
        places.near_z,
        places.fov
    );
    h->on_event("menu_open", menu_event);
    h->on_event("menu_close", menu_event);
    h->on_command(command);
    h->on_frame(frame);
    return 1;
}
