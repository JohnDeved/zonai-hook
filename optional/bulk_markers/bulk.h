/* Bulk map markers, between the library's files (README.md): the batch of one search as an immutable snapshot
   (store.c), what of it a map view shows within its budget (select.c), its drawing (draw.m, overlay.m). */
#pragma once
#include <zonai/zonai.h>

#include <stdatomic.h>

enum {
    BULK_FULL = 2048,        /* marks drawn on the full map at most: dots, and groups standing for the rest */
    BULK_MINI = 32,          /* on the minimap */
    BULK_LAYERS = 3,         /* sky, surface, depths (sdk.h's SDK_MAP_*) */
    BULK_CATEGORIES = 32,    /* colours of a batch at most */
    BULK_LABEL = 255,        /* bytes of a label at most (UTF-8) */
    BULK_ROUTES = 256,       /* routes of a batch at most, */
    BULK_POINTS = 16384,     /* and their places together: more is refused whole */
    BULK_ID = 64,            /* an item's ID with its end */
    BULK_ITEMS = 4096,       /* things a batch's markers name at most, */
    BULK_IDS = 16384,        /* and IDs for them */
    BULK_DOTS_MOST = 1 << 20 /* a batch with more is refused whole, never cut */
};

/* ---- store.c: the batch ---- */
typedef struct {
    float x, z;     /* world */
    uint32_t rgba;  /* its category's colour, 0xRRGGBBAA */
    uint32_t place; /* its place in the batch as it was given (0 the first) */
    uint32_t label; /* its label in the batch's text, 0 for none */
    float y;        /* its height in the world, while */
    int tall;       /* it is known: else 0 */
} BulkDot;

typedef struct {
    float x, z, along; /* world; along: metres of the route before it */
} BulkPoint;

typedef struct {
    int first, count, layer; /* its places in the batch's points, 2 at least, no two running the same */
    uint32_t rgba;           /* opaque */
    float width;             /* UI units */
    int dashed;
} BulkRoute;

/* a thing to be had at a marker: he has it when he has any one of its IDs (a piece of armor: as found, and as upgraded) */
typedef struct {
    uint32_t label;   /* in the batch's text, 0 for none */
    int first, count; /* in the batch's ids */
} BulkItem;

typedef struct {
    uint32_t place;   /* the marker's place in the batch */
    int first, count; /* its things in the batch's items */
} BulkWant;

/* never changed once published; the last one to let go frees it */
typedef struct {
    _Atomic int refs;
    uint32_t serial;            /* a snapshot's number, never 0 */
    uint32_t family;            /* the batch's: its first snapshot's; the same while what is drawn goes on (layers.c) */
    int n;                      /* its dots: every one given */
    int first[BULK_LAYERS + 1]; /* a layer's dots are dot[first[layer]] to dot[first[layer + 1] - 1] */
    uint32_t text;              /* bytes of text after the dots: "", then each label once, its end with it; 1: none */
    int tall;                   /* how many dots have a height */
    int8_t *shown;              /* by place: the chevron drawn last (heights.c; the drawing thread's) */
    BulkRoute *route;
    BulkPoint *point;
    int routes, points;
    BulkItem *item;
    uint32_t *id; /* in the batch's text */
    BulkWant *want;
    int items, ids, wants;
    BulkDot dot[];
} BulkSnap;

/* a batch file (README.md) made a snapshot (one reference, the caller's), or NULL and why not in one line */
BulkSnap *snap_parse(const char *text, size_t size, char *why, size_t n);
BulkSnap *snap_load(const char *path, char *why, size_t n);
/* n dots in any order of layers, layer[i] each one's, text their labels' (bytes, as BulkSnap has it; NULL, 0: none) */
BulkSnap *
snap_make(const BulkDot *dots, const uint8_t *layer, int n, const char *text, uint32_t bytes, char *why, size_t size);
/* routes given to a snapshot nobody has yet: count and first of each by its places in point (along is made here, places
   twice running left out). n may be 0 in snap_make_any, for a batch of routes alone */
BulkSnap *snap_make_any(
    const BulkDot *dots,
    const uint8_t *layer,
    int n,
    const char *text,
    uint32_t bytes,
    const BulkRoute *route,
    int routes,
    const BulkPoint *point,
    char *why,
    size_t size
);
const char *snap_label(const BulkSnap *s, uint32_t label); /* its text ("" for none) */

/* labels gathered for a batch, each text kept once */
typedef struct {
    char *text;
    uint32_t bytes, room;
    uint32_t *slot; /* a table of where each begins, by its hash */
    uint32_t slots, used;
} BulkLabels;

/* a label of n bytes in: its place in the text, 0 for one that is no label (longer than BULK_LABEL, not UTF-8, a
   control character) or no memory */
uint32_t labels_add(BulkLabels *l, const char *label, size_t n);
void labels_free(BulkLabels *l);
void snap_release(BulkSnap *s); /* (NULL: nothing) */

/* the one owner's batch: replaced whole, or taken out (NULL). The old one goes once nobody draws it */
void snap_publish(BulkSnap *s);
BulkSnap *snap_take(void);  /* a reference to the batch now, NULL for none */
uint32_t snap_serial(void); /* its number, 0 for none (no lock) */
uint32_t snap_family(void);
int snap_labelled(void);    /* the batch now has labels (no lock) */
int snap_tall(void);        /* the batch now has heights (no lock) */

/* what is to be had at the markers of a snapshot nobody has yet, copied: 1, 0 for no memory */
int snap_wants(
    BulkSnap *s,
    const BulkItem *item,
    int items,
    const uint32_t *id,
    int ids,
    const BulkWant *want,
    int wants
);

/* ---- owned.c: a batch without what the player has ---- */
typedef struct {
    uint8_t *has, *missed; /* by item */
    int known, pieces;     /* an inventory was read, so many in it */
    int nothing;           /* readings of none in a row */
} BulkOwned;

int owned_init(BulkOwned *o, const BulkSnap *s); /* 1, 0 for no memory */
void owned_free(BulkOwned *o);
int owned_forget(BulkOwned *o, const BulkSnap *s);
int owned_read(BulkOwned *o, const BulkSnap *s, const char (*name)[BULK_ID], int n);

/* ---- owners: each one's batch as given ---- */
enum {
    BULK_OWNER = 32,  /* an owner's name with its end */
    BULK_OWNERS = 17, /* the search's batch ("") and 16 more */
};

typedef struct {
    char owner[BULK_OWNER];
    BulkSnap *whole; /* NULL: none */
    BulkOwned owned;
    int hidden; /* its markers left out now */
} BulkLayer;

BulkSnap *layers_left(BulkLayer *l, int n, char *why, size_t size);

/* ---- layers.c: the owners' batches put together and published, the inventory on a thread of its own ---- */
int layers_init(const ZNHost *h);
/* s (one reference, taken over) is owner's batch from now on: 1, or 0, why, and the one before stays */
int layers_put(const char *owner, BulkSnap *s, char *why, size_t size);
int layers_drop(const char *owner); /* 1 when it had one */
void layers_drop_all(void);
void layers_stop(void); /* unloaded: none, now or later, and no reading under way */
int layers_state(const char *owner, int *markers, int *routes, int *hidden); /* 1 while it has one */
int layers_status(char *out, size_t n);

/* ---- select.c: a view's marks ---- */
enum {
    BULK_VIEW_NONE,
    BULK_VIEW_FULL,
    BULK_VIEW_MINI
};

typedef struct {
    int view, layer;
    float centre[2];             /* x, -z, as the game's map screen has it */
    float scale, heading, alpha; /* (map.c's MapView) */
    int pointing;                /* the full map's cursor is the player's to move, at cursor (x, -z) */
    float cursor[2];
    int player_known; /* the player's height is */
    float player_y;   /* this */
    int exact;  /* m is the matrix the game draws its own map icons with (view.c) */
    float m[6]; /* UI = {m0 m1; m3 m4} * (3 x, -3 z) + (m2, m5): an nn::ui2d pane's global matrix, its z left out */
} BulkView;

typedef struct {
    float x, z;     /* world: drawn there by the GPU, whatever the view */
    float radius;   /* UI units, its ring too */
    uint32_t rgba;  /* 0xRRGGBBAA */
    uint32_t count; /* 1 a dot, more a group of so many */
    uint32_t place; /* the dot's (a group's first dot's) place in the batch */
    uint32_t label; /* the dot's; a group's is not 0 when one of its dots has one */
    float low, high; /* its dots' heights, while */
    int tall;        /* all of them are known */
    int chevron;     /* 1 up, -1 down, 0 none; twice that: a white one (a group's: on its rim) */
} BulkMark;

enum {
    BULK_HAS_BEFORE = 1,
    BULK_HAS_AFTER = 2
};

/* a route's piece between two places, for the GPU */
typedef struct {
    float before[2], a[2], b[2], after[2]; /* world x, z; before and after: the neighbours' other ends */
    float from, to;                        /* metres along the route */
    uint32_t rgba;
    float half, dash; /* half its width in UI units; metres of a dash with its gap, 0: solid */
    uint32_t ends;    /* BULK_HAS_* */
} BulkSegment;

typedef struct {
    BulkMark mark[BULK_FULL]; /* the dots, then the groups */
    int n, groups;
    int visible; /* the batch's dots in the view: always the dots drawn and the groups' counts together */
    int up, down; /* the marks with a chevron */
    float dot_radius;
    int segments;                     /* the routes' pieces, under the marks */
    BulkSegment segment[BULK_POINTS]; /* (a route of n places has n - 1) */
} BulkPick;

/* the map's projection: UI = origin + turn((x - centre.x, -z - centre.y) * per_unit) */
typedef struct {
    float centre[2], per_unit, cos_r, sin_r;
    float origin[2];          /* where centre is, in the UI */
    float mid[2], half[2];    /* the picture's part drawn on, in UI units: its middle, half its sides */
    float disc;               /* the minimap's radius, 0 for the full map */
} BulkXf;

BulkXf bulk_xf(const BulkView *v);
void bulk_project(const BulkXf *f, float x, float z, float ui[2]);
/* s may be NULL: nothing. One thread at a time (its grid is a static) */
void bulk_pick(const BulkSnap *s, const BulkView *v, BulkPick *out);
/* the marks' chevrons for the player's height in the view: 1 when one changed */
int bulk_heights(const BulkSnap *s, const BulkView *v, BulkPick *p);
/* the routes' pieces (BULK_POINTS at most), of the view's layer and near it. One thread at a time */
int bulk_segments(const BulkSnap *s, const BulkView *v, BulkSegment *out);
int bulk_same_view(const BulkView *a, const BulkView *b);  /* the cursor and the player's height too */
int bulk_same_marks(const BulkView *a, const BulkView *b); /* all but the cursor */

/* ---- hover.c: the mark under the full map's cursor ---- */
typedef struct {
    int on;
    uint32_t serial; /* its batch */
    BulkMark mark;
    float ui[2]; /* where the mark is */
} BulkHover;

/* reach: UI units (pixels of a 1080p picture) past a mark's edge that still count as on it; hold: as many more before
   it lets go. h: the last answer in, this one out: 1 when it is another */
int bulk_hover(const BulkPick *p, uint32_t serial, const BulkView *v, float reach, float hold, BulkHover *h);
/* the middle of a box of size over (or under) the mark, on the map */
void bulk_tip_place(const BulkView *v, const BulkHover *h, const float size[2], float mid[2]);

/* ---- view.c: the map drawn now, read by the SDK's own map.c ---- */
int view_init(const ZNHost *h);
void view_read(BulkView *v, int cursor); /* the game's main thread; cursor: the cursor too */
int view_matrices(void);                 /* the panes' places in this main are the ones known: 1 */
/* the same as the game's draw ends, with the matrix it drew its map icons with (v->exact). Calls nothing of the game:
   its game data flags are as view_flags read them last. apart: UI units the ground's matrix is off the icons' */
void view_drawn(BulkView *v, int cursor, float *apart);
void view_flags(void); /* the game's main thread, once a frame */
void view_height(int wanted); /* the same: the player's height for the views read from now on, asked of the SDK */

/* the game's own map icons, only read: where in the world each is, and where it is drawn */
typedef struct {
    uint64_t pane;
    float x, z;  /* world */
    float ui[2]; /* its pane's own global matrix */
} BulkPin;

int view_pins(BulkPin *out, int most);             /* the game's main thread: the icons shown on the map drawn now */
int view_pin_again(BulkPin *p);                    /* where it is drawn now: 1, or 0 when it is gone or moved */

/* ---- frames.c: which picture of the game shows which view ---- */
enum {
    FRAMES_KEPT = 32, /* pictures between the game's draw and the screen: 4 at most */
};

/* one draw of the game's */
typedef struct {
    uint64_t seq;                /* the draws seen, 1 the first */
    uint64_t drawn_ns, given_ns; /* its commands all recorded; the picture given to the renderer */
    uint32_t serial, family;     /* the batch then */
    float apart, pin_off;        /* UI units: the ground's matrix, and the game's icons, off ours */
    BulkView v;
} BulkFrame;

/* the renderer's counters (the port's mtl_sr_counters, mtl_present_count) at one picture going to the screen */
typedef struct {
    uint64_t shown, generated, merged;
} BulkCounts;

void frames_clear(void);
void frames_drawn(const BulkFrame *f);              /* the game's main thread, as its draw ends */
int frames_last(BulkFrame *f);                      /* the last draw seen: 1 when there is one */
int frames_given(uint64_t ticket, uint64_t now_ns); /* the draw's picture goes to the renderer under this number */
int frames_of(uint64_t ticket, BulkFrame *f);       /* the draw of that picture: 1, 0 when none was seen */
/* the number of the picture going to the screen now; between: it is the one MetalFX made to go before it */
uint64_t frames_ticket(const BulkCounts *now, const BulkCounts *before, int *between);

#define BULK_RIM 9.0F /* UI units: from a group's disc to the far side of its chevron */

#ifdef __OBJC__
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

/* ---- draw.m: marks into a texture, one thread at a time ---- */
enum {
    DRAW_FLIGHT = 3, /* frames the GPU may still be reading: a buffer each, made once */
    DRAW_DIGITS = 16384,
    DRAW_DIGIT = 44 /* bytes */
};

int draw_init(id<MTLDevice> device, char *why, size_t n);
id<MTLDevice> draw_device(void);
/* the one tooltip: its text laid out when it is another than the last, drawn over the marks at mid; size: its box */
void draw_tip_text(const char *utf8, float px_per_ui, float size[2]);

/* for picture.m's own encoder: a group's digits, their atlas for px pixels a UI unit, the tooltip's text */
int draw_digits(const BulkPick *p, float px_per_ui, void *out); /* how many (DRAW_DIGITS at most, DRAW_DIGIT bytes) */
id<MTLTexture> draw_atlas(void);
id<MTLTexture> draw_tip(float *px_per_ui);

/* the shaders' View, both ways of drawing */
typedef struct {
    float centre[2], turn[2], half[2], origin[2], mid[2];
    float per_unit, px, disc, alpha;
    float linear, white; /* 1: into a linear (HDR) picture, whose UI white is this much */
} BulkViewIn;

/* whole: into the game's whole picture; else into a layer of the view's own part */
BulkViewIn draw_view_in(const BulkView *v, float px_per_ui, int whole);
NSString *draw_shaders(void);

/* a frame's marks (NULL: cleared), and the tooltip at tip (NULL: none), encoded into target, px_per_ui its pixels a UI
   unit. draw_begin waits while DRAW_FLIGHT frames are in the GPU */
id<MTLCommandBuffer> draw_begin(void);
void draw_marks(
    id<MTLCommandBuffer> cb,
    id<MTLTexture> target,
    const BulkPick *p,
    const BulkView *v,
    float px_per_ui,
    const float tip[2]
);
void draw_end(id<MTLCommandBuffer> cb, id<MTLDrawable> drawable);

/* ---- overlay.m: the two layers over the game's picture ---- */
enum {
    BULK_OVERLAY_OFF = -1
};

void overlay_show(int view); /* any thread: the view's layer shown alone (BULK_VIEW_NONE: neither; off: taken away) */
int overlay_up(void);        /* any thread: 1 while it is in the window */
/* any thread: the view's layer and its pixels a UI unit; nil while there is none */
CAMetalLayer *overlay_layer(int view, float *px_per_ui);
uint32_t overlay_fitted(void); /* counts its fits to the window: another number, draw again */

/* ---- picture.m: into the game's own picture, in the frame that shows the map so ---- */
int picture_init(const ZNHost *h); /* 1: this port and this main are the ones known */
id<MTLDevice> picture_device(void);
float picture_px(int view); /* pixels a UI unit of the window's drawable now, 0 without one */
/* the drawing thread: the marks of a draw, ready for the frames that show it. tip: UI size of the text laid out */
void picture_put(const BulkFrame *f, const BulkPick *p, const BulkHover *h, const float tip[2]);
int picture_same(const BulkFrame *f); /* the marks put last are this draw's too */
/* the game's main thread: in place (the drawing thread told of each draw by drawn), or out again */
int picture_on(void (*drawn)(void));
void picture_off(void);
int picture_idle(void); /* out, and nothing of it on the GPU */
void picture_watch(const BulkPin *pins, int n); /* the game's icons compared with ours in each draw */
void picture_frame(void);                       /* the game's main thread, between draw and calc */
int picture_status(char *out, size_t n);
int picture_trace(const char *path, char *out, size_t n);
int picture_shots(int frames, const char *folder, char *out, size_t n);
#endif
