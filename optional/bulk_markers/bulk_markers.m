/* Bulk map markers: the places of one search on the game's maps, thousands at once (README.md). A library of its own:
   no hook, no patch, nothing written in the game, neither the loader's marks nor the SDK's shapes used or changed.

   Two ways onto the screen. In the game's own picture (picture.m), where the port and main are the ones known: marks
   and map are one picture, nothing trails. Else, or asked for ("bulk_markers path overlay", to compare), as an overlay
   in a layer of its own, shown at the display's next turn after a frame: it trails a moving map.

   The overlay's frame, by thread:
   - the game's main thread (frame): with a batch in, the map's view is read; when it, the batch or the window changed,
     it is left for the drawing thread, the newest in place of one still waiting. No batch: nothing is read;
     Where the batch has labels, the full map's cursor is part of the view;
   - the drawing thread (draw_now; a queue of its own, so that neither the game nor the Mac's main thread waits for a
     drawable): what the view shows is picked from the snapshot and drawn, two instanced draws,
     and the one tooltip of the mark under the cursor (hover.c), its text laid out when it is another;
   - the Mac's main thread: only when the layers come, go or change size.
   In the game's picture the drawing thread only makes ready what a draw of the game's shows (make_now).
   Commands arrive on the socket's thread: one request a batch, its markers in a file. */
#include "bulk.h"
#include <zonai/bulk_markers.h>

#import <Metal/Metal.h>
#include <os/lock.h>
#include <stdlib.h>
#include <unistd.h>

#define REACH_UI \
    6.0F /* pixels of a 1080p picture: the tooltip's reach past a mark's edge, and how much further it holds */
#define HOLD_UI 4.0F

static const uint32_t *on;
static const double *reach_ui, *hold_ui; /* live, in the loader's panel */
static dispatch_queue_t drawing;
static _Atomic int landing; /* the library is going */
static _Atomic int broken;  /* Metal gives no drawing here: said once, every batch refused from then on */

/* which way */
static int can_picture;           /* this port, this main */
static _Atomic int want_overlay;  /* asked for */
static _Atomic int in_picture;    /* the marks go that way now: the overlay is away */

/* left for the drawing thread */
static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static BulkView view_next; /* under lock */
static atomic_bool posted, again;

/* what is told (the command "bulk_markers status") */
static _Atomic int shown_view, shown_visible, shown_dots, shown_groups, shown_up, shown_down, shown_pieces;
static _Atomic uint32_t shown_height; /* the player's, a float's bits */
static _Atomic int shown_height_known;
static _Atomic uint64_t draws, missed, cpu_last, cpu_most;

/* ---- the drawing thread ---- */
static BulkPick pick;
static uint32_t pick_serial; /* what is in it: of which batch (0: nothing) */
static BulkView pick_view;   /* and view */

static void pick_now(const BulkSnap *s, const BulkView *v) {
    bulk_pick(s, v, &pick);
    pick_serial = s ? s->serial : 0;
    pick_view = *v;
}

/* the marks of this view, picked anew when it is another; then their chevrons for the player's height: 1 when one or
   the other changed */
static int picked(const BulkSnap *s, const BulkView *v, int anew) {
    if (anew || pick_serial != s->serial || !bulk_same_marks(v, &pick_view)) {
        pick_now(s, v);
        return 1;
    }
    return s->tall && bulk_heights(s, v, &pick);
}
static int drawn_view; /* the view whose layer has marks on it */

static uint32_t picked_serial; /* what pick is of (0: nothing), and the view and fit it was drawn for */
static BulkView picked_view;
static uint32_t picked_fit;

/* the one tooltip */
static BulkHover hover;
static float tip_px, tip_size[2]; /* its text as laid out: for this scale */
static char said[BULK_LABEL + 1]; /* its text, "" for none; under lock for the ones who ask */

/* a frame into a view's layer (p NULL: cleared): 1, or 0 when it has no drawable now */
static int present(const BulkPick *p, const BulkView *v, const float tip[2]) {
    float px = 0;
    CAMetalLayer *l = overlay_layer(v->view, &px);
    id<CAMetalDrawable> d = l ? [l nextDrawable] : nil;
    if (!d) {
        return 0;
    }
    id<MTLCommandBuffer> cb = draw_begin();
    draw_marks(cb, d.texture, p, v, px, tip);
    draw_end(cb, d);
    return 1;
}

static void wipe(void) {
    if (drawn_view != BULK_VIEW_NONE) {
        const BulkView v = {.view = drawn_view};
        (void)present(NULL, &v, NULL);
        drawn_view = BULK_VIEW_NONE;
    }
}

static void tell(const BulkView *v, uint64_t ns) {
    atomic_store(&shown_view, v->view);
    atomic_store(&shown_visible, pick.visible);
    atomic_store(&shown_dots, pick.n - pick.groups);
    atomic_store(&shown_groups, pick.groups);
    atomic_store(&shown_up, pick.up);
    atomic_store(&shown_down, pick.down);
    atomic_store(&shown_pieces, pick.segments);
    atomic_store(&shown_height, zn_f32_bits(v->player_y));
    atomic_store(&shown_height_known, v->player_known);
    atomic_store(&cpu_last, ns);
    if (ns > atomic_load(&cpu_most)) {
        atomic_store(&cpu_most, ns);
    }
}

static void say_tip(const BulkSnap *s) {
    char text[BULK_LABEL + 1] = "";
    if (hover.on && hover.mark.count > 1) { /* a group's many labels are not one: its count */
        snprintf(text, sizeof text, "\u00d7 %u", hover.mark.count);
    } else if (hover.on) {
        snprintf(text, sizeof text, "%s", snap_label(s, hover.mark.label));
    }
    ZN_LOCKED(&lock) {
        memcpy(said, text, sizeof said);
    }
}

static float setting(const double *value, float fallback) {
    double v = 0;
    if (!value) {
        return fallback;
    }
    __atomic_load(value, &v, __ATOMIC_ACQUIRE); /* (the loader's: any thread) */
    return (float)v;
}

static float px_of_view(int view) {
    float px = 0;
    if (atomic_load(&in_picture)) {
        return picture_px(view);
    }
    (void)overlay_layer(view, &px);
    return px;
}

/* the tooltip for this view: 1 when it is another than the one drawn */
static int point(const BulkSnap *s, const BulkView *v) {
    const int other =
        bulk_hover(&pick, s ? s->serial : 0, v, setting(reach_ui, REACH_UI), setting(hold_ui, HOLD_UI), &hover);
    if (other) {
        say_tip(s);
    }
    const float px = px_of_view(BULK_VIEW_FULL);
    if (hover.on && px > 0 && (other || px != tip_px)) {
        draw_tip_text(said, px, tip_size);
        tip_px = px;
    }
    return other;
}

static int metal_ready(void) {
    char why[256] = "no Metal device";
    id<MTLDevice> d = draw_device();
    d = d ? d : can_picture ? picture_device() : nil; /* (the port's: the same) */
    d = d ? d : MTLCreateSystemDefaultDevice();
    if (d && draw_init(d, why, sizeof why)) {
        return 1;
    }
    ZN_LOG("%s: nothing is drawn", why);
    atomic_store(&broken, 1);
    layers_drop_all();
    return 0;
}

static void draw_view(const BulkSnap *s, const BulkView *v) {
    if (!metal_ready()) {
        return;
    }
    const uint64_t start = zn_now_ns();
    const uint32_t fitted = overlay_fitted();
    int same =
        picked_serial == s->serial && picked_fit == fitted && drawn_view == v->view && bulk_same_marks(v, &picked_view);
    same = !picked(s, v, !same) && same;
    const int pointed = point(s, v);
    const uint64_t took = zn_now_ns() - start;
    if (same && !pointed) {
        return; /* only the cursor moved, and it says nothing new */
    }
    if (drawn_view != v->view) {
        wipe();
    }
    overlay_show(v->view);
    float tip[2] = {0};
    if (hover.on) {
        bulk_tip_place(v, &hover, tip_size, tip);
    }
    picked_serial = 0;
    if (!pick.n && !pick.segments) {
        wipe();
    } else if (present(&pick, v, hover.on ? tip : NULL)) {
        drawn_view = v->view;
        picked_serial = s->serial;
        picked_view = *v;
        picked_fit = fitted;
        atomic_fetch_add(&draws, 1);
    } else { /* no window yet, or no drawable: the next frame asks again */
        atomic_store(&again, true);
        atomic_fetch_add(&missed, 1);
    }
    tell(v, took);
}

static void draw_now(void *none) {
    (void)none;
    @autoreleasepool {
        BulkView v = {0};
        atomic_store(&posted, false); /* a view from now on posts a drawing of its own */
        ZN_LOCKED(&lock) {
            v = view_next;
        }
        BulkSnap *s = *on && !atomic_load(&landing) && !atomic_load(&in_picture) ? snap_take() : NULL;
        if (s && v.view != BULK_VIEW_NONE) {
            draw_view(s, &v);
        } else {
            const BulkView nothing = {0};
            wipe();
            overlay_show(s ? BULK_VIEW_NONE : BULK_OVERLAY_OFF);
            if (!atomic_load(&in_picture)) {
                pick_now(NULL, &nothing);
                (void)point(NULL, &nothing);
                tell(&nothing, 0);
            }
            picked_serial = 0;
        }
        snap_release(s);
    }
}

static void post_draw(void) {
    if (!atomic_exchange(&posted, true)) {
        dispatch_async_f(drawing, NULL, draw_now);
    }
}

/* ---- in the game's picture: what its last draw shows, made ready for the pictures of it ---- */
static atomic_bool making;

static void make_now(void *none) {
    (void)none;
    @autoreleasepool {
        BulkFrame f;
        atomic_store(&making, false);
        BulkSnap *s = atomic_load(&in_picture) && *on && !atomic_load(&landing) ? snap_take() : NULL;
        if (s && frames_last(&f) && f.family == s->family && f.v.view != BULK_VIEW_NONE && metal_ready()) {
            const uint64_t start = zn_now_ns();
            f.serial = s->serial; /* (the batch's newest snapshot, whichever that draw saw) */
            int same = picture_same(&f);
            same = !picked(s, &f.v, !same) && same;
            const int pointed = point(s, &f.v);
            if (!same || pointed) {
                picture_put(&f, &pick, &hover, tip_size);
            }
            tell(&f.v, zn_now_ns() - start);
        }
        snap_release(s);
    }
}

static void post_make(void) { /* the game's main thread, as its draw ends */
    if (!atomic_exchange(&making, true)) {
        dispatch_async_f(drawing, NULL, make_now);
    }
}

/* ---- the game's own icons as a batch: a ring round each, by the marks' own way (to compare) ---- */
enum {
    PINS_MOST = 1024
};
static atomic_int pins_asked; /* 1 asked, 2 there */
static BulkPin pins[PINS_MOST];
static int pins_n, pins_layer;
static _Atomic uint32_t pins_serial; /* the batch made of them */

static void pins_read(void) { /* the game's main thread */
    if (atomic_load(&pins_asked) == 1) {
        BulkView v;
        view_read(&v, 0);
        pins_n = view_pins(pins, PINS_MOST);
        pins_layer = v.layer;
        atomic_store(&pins_asked, 2);
    }
}

/* while the rings are in, each draw says how far the icons' own matrices are off where we would put them */
static void pins_compared(uint32_t serial) {
    static uint32_t comparing;
    const uint32_t want = atomic_load(&in_picture) && serial == atomic_load(&pins_serial) ? serial : 0;
    if (want != comparing) {
        picture_watch(pins, want ? pins_n : 0);
        comparing = want;
    }
}

/* ---- the game's main thread, once a frame ---- */
static void overlay_frame(uint32_t serial);

static void frame(void) {
    static int said_in;
    if (!said_in) { /* (its surface answers from here) */
        said_in = 1;
        zn_host->emit("map_overlays", NULL, 0);
    }
    pins_read();
    const uint32_t serial = *on && !atomic_load(&landing) ? snap_serial() : 0;
    view_height(serial && snap_tall());
    const int picture = serial && can_picture && !atomic_load(&want_overlay) && picture_on(post_make);
    if (picture) {
        picture_frame();
    } else if (can_picture) {
        picture_off();
    }
    if (atomic_exchange(&in_picture, picture) != picture) {
        atomic_store(&again, true); /* the other way's drawings go, or come */
        if (!picture && !serial) {
            post_draw(); /* (nothing is told of a view any more) */
        }
    }
    pins_compared(serial);
    overlay_frame(picture ? 0 : serial);
}

static void overlay_frame(uint32_t serial) {
    static BulkView told;
    static uint32_t told_serial;
    static uint32_t told_fit;
    if (!serial && !told_serial) {
        return; /* (no batch: the game not read) */
    }
    BulkView v = {0};
    if (serial) {
        view_read(&v, snap_labelled());
    }
    const uint32_t fitted = overlay_fitted();
    if (serial == told_serial && fitted == told_fit && bulk_same_view(&v, &told) && !atomic_exchange(&again, false)) {
        return;
    }
    told = v;
    told_serial = serial;
    told_fit = fitted;
    ZN_LOCKED(&lock) {
        view_next = v;
    }
    post_draw();
}

/* ---- the batch in and out: any thread ---- */
/* owner's batch from now on (one reference, taken over): 1, or 0 and why, and the one before stays */
static int put_in(const char *owner, BulkSnap *s, char *why, size_t size) {
    if (atomic_load(&broken) || atomic_load(&landing)) {
        snprintf(why, size, "no drawing here (the log)");
        snap_release(s);
        return 0;
    }
    return layers_put(owner, s, why, size);
}

/* the search's (owner "") */
static int put_search(BulkSnap *s) {
    char why[128] = "";
    const int n = s->n; /* (published, it may go at once) */
    if (put_in("", s, why, sizeof why)) {
        return n;
    }
    ZN_LOG("batch refused, the one before stays: %s", why);
    return -1;
}

static int count_now(void) {
    int n = 0;
    int routes = 0;
    int hidden = 0;
    (void)layers_state("", &n, &routes, &hidden);
    return n;
}

static int batch_clear(void) {
    const int n = count_now();
    (void)layers_drop("");
    return n;
}

/* ---- an owner's own (the SDK's map.overlay_*) ---- */
static os_unfair_lock refused_lock = OS_UNFAIR_LOCK_INIT;
static struct {
    char owner[BULK_OWNER], why[160];
} refused; /* the last one, till that owner's next is taken */

static int owner_ok(const char *owner) {
    size_t n = 0;
    while (owner && owner[n] > ' ' && owner[n] != 0x7f && n < BULK_OWNER) {
        n++;
    }
    return n > 0 && n < BULK_OWNER && !owner[n];
}

static int overlay_set(const char *owner, const char *text) {
    char why[160] = "an owner's name: 1 to 31 letters without spaces";
    int ok = owner_ok(owner);
    if (ok) {
        BulkSnap *s = text ? snap_parse(text, strlen(text), why, sizeof why) : NULL;
        ok = s && put_in(owner, s, why, sizeof why);
    }
    if (!ok) {
        ZN_LOG("%s: refused, its overlay before stays: %s", owner ? owner : "-", why);
    }
    ZN_LOCKED(&refused_lock) {
        if (!ok) {
            snprintf(refused.owner, sizeof refused.owner, "%s", owner ? owner : "");
            snprintf(refused.why, sizeof refused.why, "%s", why);
        } else if (strcmp(refused.owner, owner) == 0) {
            refused.owner[0] = refused.why[0] = 0;
        }
    }
    return ok;
}

static int overlay_clear(const char *owner) {
    return owner_ok(owner) && layers_drop(owner);
}

static int overlay_state(const char *owner, int *markers, int *routes, int *hidden, char *why) {
    *markers = *routes = *hidden = 0;
    why[0] = 0;
    if (owner && *owner) {
        (void)layers_state(owner, markers, routes, hidden);
        ZN_LOCKED(&refused_lock) {
            if (strcmp(refused.owner, owner) == 0) {
                snprintf(why, sizeof refused.why, "%s", refused.why);
            }
        }
    }
    return !atomic_load(&broken) && !atomic_load(&landing); /* (0: also from a library that is out) */
}

static int batch_replace(const ZNBulkMarker *m, int n, const uint32_t *colors, int ncolors);
static int batch_replace_all(const ZNBulkBatch *b);

static int batch_replace(const ZNBulkMarker *m, int n, const uint32_t *colors, int ncolors) {
    char why[128] = "no markers, or no colours";
    BulkSnap *s = NULL;
    BulkLabels labels = {0};
    const int asked = m && colors && ncolors > 0 && n > 0 && n <= BULK_DOTS_MOST;
    BulkDot *dot = asked ? malloc(sizeof *dot * (size_t)n) : NULL;
    uint8_t *layer = asked ? malloc((size_t)n) : NULL;
    if (dot && layer) {
        int i = 0;
        while (i < n && m[i].color >= 0 && m[i].color < ncolors) {
            dot[i] = (BulkDot){.x = m[i].x, .z = m[i].z, .rgba = colors[m[i].color]};
            const char *label = m[i].label;
            if (label && *label && !(dot[i].label = labels_add(&labels, label, strnlen(label, BULK_LABEL + 1)))) {
                break;
            }
            layer[i] = m[i].layer >= 0 && m[i].layer < BULK_LAYERS ? (uint8_t)m[i].layer : UINT8_MAX;
            i++;
        }
        snprintf(why, sizeof why, "marker %d: no such colour, or a label that is none", i + 1);
        s = i == n ? snap_make(dot, layer, n, labels.text, labels.bytes, why, sizeof why) : NULL;
    }
    labels_free(&labels);
    free(dot);
    free(layer);
    if (!s) {
        ZN_LOG("batch refused, the one before stays: %s", why);
        return 0;
    }
    const int in = put_search(s);
    return in > 0 ? in : 0;
}

/* the routes of a batch from another library into ours: 1, or 0 when one is not as it should be (all of it is checked
   again as the snapshot is made) */
static int routes_from(const ZNBulkBatch *b, BulkRoute *route, BulkPoint *point) {
    int points = 0;
    for (int r = 0; r < b->nroutes; r++) {
        const ZNBulkRoute *from = &b->routes[r];
        if (!from->xz || from->points < 2 || from->points > BULK_POINTS - points || from->color < 0
            || from->color >= b->ncolors) {
            return 0;
        }
        route[r] = (BulkRoute){
            .first = points,
            .count = from->points,
            .layer = from->layer,
            .rgba = b->colors[from->color],
            .width = from->width,
            .dashed = from->dashed != 0
        };
        for (int i = 0; i < from->points; i++) {
            point[points++] = (BulkPoint){.x = from->xz[2 * i], .z = from->xz[(2 * i) + 1]};
        }
    }
    return 1;
}

static int batch_replace_all(const ZNBulkBatch *b) {
    char why[128] = "no markers and no routes, too many, or no colours";
    BulkSnap *s = NULL;
    BulkLabels labels = {0};
    const int asked = b && b->colors && b->ncolors > 0 && b->nplaces >= 0 && b->nplaces <= BULK_DOTS_MOST
                   && b->nroutes >= 0 && b->nroutes <= BULK_ROUTES && b->nplaces + b->nroutes > 0
                   && (b->places || !b->nplaces) && (b->routes || !b->nroutes);
    const size_t n = asked ? (size_t)b->nplaces : 0;
    BulkDot *dot = asked ? calloc(n + 1, sizeof *dot) : NULL;
    uint8_t *layer = asked ? malloc(n + 1) : NULL;
    BulkRoute *route = asked ? calloc(BULK_ROUTES, sizeof *route) : NULL;
    BulkPoint *point = asked ? calloc(BULK_POINTS, sizeof *point) : NULL;
    if (dot && layer && route && point) {
        size_t i = 0;
        for (; i < n && b->places[i].color >= 0 && b->places[i].color < b->ncolors; i++) {
            const ZNBulkPlace *from = &b->places[i];
            dot[i] = (BulkDot){
                .x = from->x,
                .z = from->z,
                .rgba = b->colors[from->color],
                .y = from->y,
                .tall = from->y == from->y /* (a NaN: not known) */
            };
            if (from->label && *from->label
                && !(dot[i].label = labels_add(&labels, from->label, strnlen(from->label, BULK_LABEL + 1)))) {
                break;
            }
            layer[i] = from->layer >= 0 && from->layer < BULK_LAYERS ? (uint8_t)from->layer : UINT8_MAX;
        }
        snprintf(why, sizeof why, "marker %zu: no such colour, or a label that is none", i + 1);
        if (i == n && !routes_from(b, route, point)) {
            snprintf(why, sizeof why, "a route: two places or more, a colour, %d places in all at most", BULK_POINTS);
        } else if (i == n) {
            s = snap_make_any(
                dot,
                layer,
                (int)n,
                labels.text,
                labels.bytes,
                route,
                b->nroutes,
                point,
                why,
                sizeof why
            );
        }
    }
    labels_free(&labels);
    free(dot);
    free(layer);
    free(route);
    free(point);
    if (!s) {
        ZN_LOG("batch refused, the one before stays: %s", why);
        return 0;
    }
    return put_search(s) >= 0;
}

static const ZNBulkMarkers SURFACE = {
    batch_replace,
    batch_clear,
    count_now,
    batch_replace_all,
    overlay_set,
    overlay_clear,
    overlay_state
};

/* ---- the socket's request ---- */
static int say_status(char *out, size_t n) {
    static const char *const VIEWS[] = {"none", "the full map", "the minimap"};
    BulkSnap *s = snap_take();
    if (!s) {
        snprintf(out, n, "no markers");
        return 1;
    }
    const int *first = s->first;
    char tip[sizeof said];
    ZN_LOCKED(&lock) {
        memcpy(tip, said, sizeof tip);
    }
    snprintf(
        out,
        n,
        "markers %d: sky %d, surface %d, depths %d\n"
        "drawn on %s: %d in view, %d dots, %d groups for the rest\n"
        "draws %llu, without a drawable %llu, picking %.3f ms (most %.3f)\n"
        "tooltip: %s\n",
        s->n,
        first[1] - first[0],
        first[2] - first[1],
        first[3] - first[2],
        VIEWS[atomic_load(&shown_view)],
        atomic_load(&shown_visible),
        atomic_load(&shown_dots),
        atomic_load(&shown_groups),
        (unsigned long long)atomic_load(&draws),
        (unsigned long long)atomic_load(&missed),
        (double)atomic_load(&cpu_last) / 1e6,
        (double)atomic_load(&cpu_most) / 1e6,
        tip[0] ? tip : "none"
    );
    size_t used = strlen(out);
    used += (size_t)layers_status(out + used, n - used);
    if (s->tall) {
        used += (size_t)snprintf(out + used, n - used, "heights known: %d; the player's ", s->tall);
        used += (size_t)snprintf(
            out + used,
            n - used,
            atomic_load(&shown_height_known) ? "%.1f, %d marks above it, %d below\n" : "not known: plain marks\n",
            (double)zn_bits_f32(atomic_load(&shown_height)),
            atomic_load(&shown_up),
            atomic_load(&shown_down)
        );
    }
    if (s->routes) {
        used += (size_t)snprintf(
            out + used,
            n - used,
            "routes %d of %d places, %d pieces drawn\n",
            s->routes,
            s->points,
            atomic_load(&shown_pieces)
        );
    }
    snap_release(s);
    if (atomic_load(&in_picture)) {
        (void)picture_status(out + used, n - used);
    } else {
        snprintf(
            out + used,
            n - used,
            "as an overlay in a layer of its own%s: it trails a moving map",
            can_picture ? "" : " (this port or main is not the one known: the log)"
        );
    }
    return 1;
}

/* a ring round each of the game's own icons on the map now, in place of the batch: put by where in the world the icon
   is, as any mark; the icons themselves are only read */
static int load_pins(char *out, size_t n) {
    static const uint32_t RING[] = {0xff2bd600U};
    static ZNBulkMarker m[PINS_MOST]; /* (the socket's thread) */
    int none = 0;
    if (!atomic_compare_exchange_strong(&pins_asked, &none, 1)) {
        atomic_store(&pins_asked, 1);
    }
    for (int i = 0; i < 2000 && atomic_load(&pins_asked) != 2; i++) {
        usleep(1000);
    }
    if (atomic_exchange(&pins_asked, 0) != 2 || pins_n < 1) {
        snprintf(out, n, "no icons of the game's are shown: open the map (or let the minimap show)");
        return 0;
    }
    for (int i = 0; i < pins_n; i++) {
        m[i] = (ZNBulkMarker){.x = pins[i].x, .z = pins[i].z, .layer = pins_layer, .label = "native icon"};
    }
    const int in = batch_replace(m, pins_n, RING, 1);
    atomic_store(&pins_serial, in > 0 ? snap_serial() : 0);
    snprintf(out, n, "rings round %d of the game's own icons, in place of the batch before", in);
    return in > 0;
}

static int request_path(const char *way, char *out, size_t n) {
    const int overlay = strcmp(way, "overlay") == 0;
    if (!overlay && strcmp(way, "picture") != 0) {
        snprintf(out, n, "bulk_markers path picture | overlay");
        return 0;
    }
    if (!overlay && !can_picture) {
        snprintf(out, n, "this port or main is not the one known (the log): only the overlay");
        return 0;
    }
    atomic_store(&want_overlay, overlay);
    snprintf(out, n, overlay ? "from the next frame: an overlay" : "from the next frame: in the game's own picture");
    return 1;
}

/* "shots <n> </folder>" */
static int request_shots(const char *rest, char *out, size_t n) {
    char *folder = NULL;
    const long frames = strtol(rest, &folder, 10);
    if (*folder != ' ' || folder[1] != '/') {
        snprintf(out, n, "bulk_markers shots <how many> </whole/folder>");
        return 0;
    }
    return picture_shots((int)frames, folder + 1, out, n);
}

/* "bulk_markers load <file> | clear | status | pins | path picture | overlay | trace <file> | shots <n> <folder>" */
static int request(const char *line, char *out, size_t n) {
    const char *rest = strchr(line, ' ');
    rest = rest ? rest + 1 : "status";
    if (strcmp(rest, "status") == 0) {
        return say_status(out, n);
    }
    if (strcmp(rest, "clear") == 0) {
        snprintf(out, n, "%d markers cleared", batch_clear());
        return 1;
    }
    if (strncmp(rest, "load ", 5) == 0 && rest[5] == '/') {
        BulkSnap *s = snap_load(rest + 5, out, n);
        const int routes = s ? s->routes : 0; /* (published, it may go at once) */
        const int in = s ? s->n : 0;
        if (!s || !put_in("", s, out, n)) {
            return 0;
        }
        snprintf(
            out,
            n,
            routes ? "%d markers and %d routes in, in place of the batch before"
                   : "%d markers in, in place of the batch before",
            in,
            routes
        );
        return 1;
    }
    if (strcmp(rest, "pins") == 0) {
        return load_pins(out, n);
    }
    if (strncmp(rest, "path ", 5) == 0) {
        return request_path(rest + 5, out, n);
    }
    if (strncmp(rest, "trace /", 7) == 0) {
        return picture_trace(rest + 6, out, n);
    }
    if (strncmp(rest, "shots ", 6) == 0) {
        return request_shots(rest + 6, out, n);
    }
    snprintf(
        out,
        n,
        "bulk_markers load </whole/path> | clear | status | pins | path picture | path overlay | "
        "trace </whole/path> | shots <n> </whole/folder>"
    );
    return 0;
}

/* unloaded: the batch gone, then done once the layers are out of the window */
ZN_STOP {
    if (!atomic_exchange(&landing, 1)) {
        layers_stop();
    }
    picture_off();
    post_draw();
    return !overlay_up() && picture_idle();
}

/* loaded again: the next generation starts without a batch (it is temporary), this one's layers go */
ZN_SAVE {
    layers_drop_all();
    picture_off(); /* (the next one goes in over nothing of ours) */
    post_draw();
}

ZN_MOD(bulk_markers, 92, "bulk_markers", "Search results on the map, thousands at once", "Map", NULL) {
    on = h->sw("bulk_markers");
    drawing = dispatch_queue_create(
        "zonai.bulk_markers",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0)
    );
    reach_ui = h->value("bulk_markers.reach", "Map label: reach past a dot (px at 1080p)", 0, 40, (double)REACH_UI);
    hold_ui = h->value("bulk_markers.hold", "Map label: how much further it stays (px)", 0, 20, (double)HOLD_UI);
    if (!on || !drawing || !view_init(h) || !layers_init(h)) {
        ZN_LOG("needs the SDK and the map's places (data/names.txt)");
        return 0;
    }
    can_picture = picture_init(h);
    if (!h->provide("bulk_markers", ZN_BULK_VERSION, &SURFACE, sizeof SURFACE)) {
        return 0;
    }
    h->on_request("bulk_markers", request);
    h->on_frame(frame);
    return 1;
}
