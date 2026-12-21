/* Map blips (map.blip_add, blip_move, blip_remove, blip_clear, blip_place): temporary marks the mods keep on the full
   map at a world x, z on a layer. They are the mods', never the game's: kept here only (never saved, gone with
   sdk.dylib), each owned by the name its mod gave, and drawn by the loader over the game picture (h->marks) where the
   game draws that place on its map: at (place - the view's centre) * the zoom's scale * 3 in the game's UI, the
   projection map_cursor_offset puts the cursor with (the map's layout: Pa_Map_00 36002 x 30002 at the UI's centre,
   three UI units a world unit at scale 1). A blip is drawn while the full map is shown on its layer (map.state 4 or
   5: not under a message dialog) and its place is on the screen. Nothing in the game is written, and nothing read but
   the map screen's view (map.c); the game's own icons, pins and stamps are left alone. */
#include "sdk_int.h"

#include <math.h>
#include <os/lock.h>
#include <string.h>

enum {
    BLIPS_MOST = 64,          /* blips of all mods at most */
    OWNER = 32,               /* an owner's name and its end */
    SCREEN_AGAIN = 30,        /* frames the map screen found is kept before it is looked up again */
    BLIP_RGB = 0xff4fd8,      /* a blip's colour: none of the map's own */
    ID_GENERATIONS = 1 << 24, /* ids: a generation of the table times BLIPS_MOST, plus the slot's place and 1 */
};

#define UI_HALF_W   960.0F /* the game's UI: 1920 x 1080 (its layouts' root pane), its centre 0, 0 */
#define UI_HALF_H   540.0F
#define UI_PER_UNIT 3.0F  /* UI units a world unit at scale 1 (Pa_Map_00: 36002 x 30002 for 12000 x 10000) */
#define UI_MARGIN   16.0F /* a blip this far past the screen's edge still drawn (its dot reaches in) */
#define WORLD_X     6000.0F
#define WORLD_Z     5000.0F

typedef struct {
    int id; /* 0: a free slot */
    char owner[OWNER];
    float x, z;
    int layer;
} Blip;

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static Blip blips[BLIPS_MOST]; /* under lock */
static int generation;         /* under lock */

/* the frame's side (the game's main thread): the screen found, the marks last handed to the loader */
static uint64_t found; /* the map screen as last looked up */
static int found_age;
static ZNMark drawn[BLIPS_MOST];
static int drawn_n = -1; /* -1: none handed yet */

void blips_init(const ZNHost *h) {
    (void)h;
    ZN_LOCKED(&lock) {
        memset(blips, 0, sizeof blips);
    }
    found = 0;
    found_age = 0;
    drawn_n = -1;
}

static int place_ok(float x, float z, int layer) {
    return fabsf(x) <= WORLD_X && fabsf(z) <= WORLD_Z && layer >= SDK_MAP_SKY && layer <= SDK_MAP_DEPTHS;
}

/* the slot of a blip id (under lock): its place, or -1 */
static int slot_of(int id) {
    const int s = id > 0 ? (id - 1) % BLIPS_MOST : -1;
    return s >= 0 && blips[s].id == id ? s : -1;
}

int sdk_map_blip_add(const char *owner, float x, float z, int layer) {
    int id = 0;
    if (!owner || !*owner || strlen(owner) >= OWNER || !place_ok(x, z, layer)) {
        return 0;
    }
    ZN_LOCKED(&lock) {
        for (int s = 0; s < BLIPS_MOST && !id; s++) {
            if (!blips[s].id) {
                generation = (generation + 1) % ID_GENERATIONS;
                id = (generation * BLIPS_MOST) + s + 1;
                blips[s] = (Blip){.id = id, .x = x, .z = z, .layer = layer};
                memcpy(blips[s].owner, owner, strlen(owner) + 1);
            }
        }
    }
    return id;
}

int sdk_map_blip_move(int id, float x, float z, int layer) {
    int moved = 0;
    if (!place_ok(x, z, layer)) {
        return 0;
    }
    ZN_LOCKED(&lock) {
        const int s = slot_of(id);
        if (s >= 0) {
            blips[s].x = x;
            blips[s].z = z;
            blips[s].layer = layer;
            moved = 1;
        }
    }
    return moved;
}

int sdk_map_blip_remove(int id) {
    int removed = 0;
    ZN_LOCKED(&lock) {
        const int s = slot_of(id);
        if (s >= 0) {
            blips[s] = (Blip){0};
            removed = 1;
        }
    }
    return removed;
}

int sdk_map_blip_clear(const char *owner) {
    int n = 0;
    ZN_LOCKED(&lock) {
        for (int s = 0; s < BLIPS_MOST; s++) {
            if (blips[s].id && owner && strcmp(blips[s].owner, owner) == 0) {
                blips[s] = (Blip){0};
                n++;
            }
        }
    }
    return n;
}

/* a blip on the shown map: its place in the game's UI, 1 when on the screen (v: map_view's, shown) */
static int project(const Blip *b, const MapView *v, float ui[2]) {
    ui[0] = (b->x - v->centre[0]) * v->scale * UI_PER_UNIT;
    ui[1] = ((0.0F - b->z) - v->centre[1]) * v->scale * UI_PER_UNIT; /* north up: the map's -z */
    return b->layer == v->layer && fabsf(ui[0]) <= UI_HALF_W + UI_MARGIN && fabsf(ui[1]) <= UI_HALF_H + UI_MARGIN;
}

/* the full map shown where blips are drawn: open, or a panel up (not under a message dialog): 1, v filled */
static int view_drawn(uint64_t at, MapView *v) {
    return map_view(at, v) && (v->state == SDK_MAP_OPEN || v->state == SDK_MAP_MENU);
}

int sdk_map_blip_place(int id, float *xyz) {
    MapView v;
    const int shown = view_drawn(map_screen_now(), &v);
    int on = 0;
    float ui[2] = {NAN, NAN};
    ZN_LOCKED(&lock) {
        const int s = slot_of(id);
        on = s >= 0 && shown && project(&blips[s], &v, ui);
    }
    if (xyz) {
        xyz[0] = on ? ui[0] : NAN;
        xyz[1] = on ? ui[1] : NAN;
        xyz[2] = on ? v.scale : NAN;
    }
    return on;
}

/* the marks of the blips on the shown map (none while it is not), into out: how many */
static int marks_now(ZNMark *out) {
    if (++found_age >= SCREEN_AGAIN || !found) {
        found = map_screen_now();
        found_age = 0;
    }
    MapView v;
    const int shown = view_drawn(found, &v);
    int n = 0;
    ZN_LOCKED(&lock) {
        for (int s = 0; s < BLIPS_MOST && shown; s++) {
            float ui[2];
            if (blips[s].id && project(&blips[s], &v, ui)) {
                out[n++] = (ZNMark){ui[0], ui[1], BLIP_RGB};
            }
        }
    }
    return n;
}

static int same_marks(const ZNMark *a, int n) {
    int same = n == drawn_n;
    for (int i = 0; i < n && same; i++) {
        same = a[i].x == drawn[i].x && a[i].y == drawn[i].y && a[i].rgb == drawn[i].rgb;
    }
    return same;
}

void blips_frame(void) {
    ZNMark now[BLIPS_MOST];
    int any = 0;
    ZN_LOCKED(&lock) {
        for (int s = 0; s < BLIPS_MOST && !any; s++) {
            any = blips[s].id != 0;
        }
    }
    const int n = any ? marks_now(now) : 0;
    if (!ZN_HAS(zn_host, marks) || same_marks(now, n)) {
        return; /* (a frame with no blips and none drawn reads nothing of the game) */
    }
    zn_host->marks(ZN_LIB, now, n);
    memcpy(drawn, now, sizeof now[0] * (size_t)n);
    drawn_n = n;
}
