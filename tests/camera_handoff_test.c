/* follow_cam's place field of view and the free camera on one controller, as the game runs them: mods/follow_cam.c and
   mods/freecam.c each in a unit of its own as two libraries are (this file twice: HANDOFF_FREECAM builds freecam's
   half), their hooks at lookat_camera_update_site in the loader's order (follow_cam's 9, then freecam's 10), freecam's
   surface "freecam" through a host's provide and use as the loader's (one stable table). The shoulder place with +10
   degrees on the game's 50, the game writing its own once or every frame: a flight starts from the game's own 50,
   never the place's 60; follow_cam leaves freecam's zoom alone (in its ordinary band too) and learns nothing from it;
   landing gives the game's own back, then the place's degrees ease in again on it (its value untouched, no drift); the
   next flight starts from 50 again, not the last zoom. The controller and the menus: no take-off in a menu (the place's
   view untouched), a menu while it flies giving the controller back with its zoom held and follow_cam's degrees kept
   out, taken back after it with the Plus that closed it left out, landing with the toggle in a menu done once the world
   runs; the toggle coming between the two hooks (another thread) still starts from 50. */
#ifdef HANDOFF_FREECAM
#define zn_stop handoff_freecam_stop /* each library has its own; here two share a program */
#endif
#include <zonai/zonai.h>

/* freecam's half for the other: its install, its state, its camera's clock, the world standing for its frames */
typedef struct {
    int want, active, restoring;
    float fov, game_fov;
} Flight;

int handoff_install(const ZNHost *h);
Flight handoff_flight(void);
void handoff_clock(void); /* its camera's last update 50 ms ago: the next one's dt (its zoom goes by it) */
int handoff_stand(void);  /* the world stands: its camera's last update a second ago; the frames a stand takes */

#ifdef HANDOFF_FREECAM
#include "../mods/freecam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, driven */

int handoff_install(const ZNHost *h) {
    return freecam_install(h);
}

Flight handoff_flight(void) {
    return (Flight){atomic_load(&fc->want), fc->active, fc->restoring, fc->fov, fc->game_fov};
}

void handoff_clock(void) {
    fc->last = zn_now_ns() - ZN_MS(50);
}

int handoff_stand(void) {
    atomic_store(&seen_at, zn_now_ns() - ZN_S(1));
    return STAND_FRAMES;
}

#else
#include "../mods/follow_cam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, driven */

#include <stdarg.h>
#include <stdlib.h>

const ZNHost *zn_host; /* both libraries' (each sets it as it installs: the same host) */

static int checks, misses;

static void check(int ok, const char *what) {
    checks++;
    if (!ok) {
        misses++;
        (void)fprintf(stderr, "FAIL %s\n", what);
    }
}

/* ---- the loader: values, switches, kept memory, the take, the surface, what each library registers ---- */
static char value_keys[16][48];
static double value_slots[16];
static int nvalue;
static uint32_t switch_on = 1, switch_off;
static void *freecam_memory;
static void (*fc_hook)(ZNContext *);
static void (*fc_frame)(void);
static void (*fc_toggle)(int input);
static void (*fc_menu)(const char *name, const void *data, size_t n);

static int no_flight(void) { /* the surface's entry while its provider is out */
    return 0;
}

static FreecamApi surface = {no_flight};

static struct {
    int taken;
    ZNPadNow now; /* the taken controller as the loader has it */
} loader_pad;

static int input_ours = 1;
static char log_text[16384], last_note[256];

static const double *host_value(const char *key, const char *title, double lo, double hi, double fallback) {
    (void)title;
    (void)lo;
    (void)hi;
    for (int i = 0; i < nvalue; i++) {
        if (strcmp(value_keys[i], key) == 0) {
            return &value_slots[i];
        }
    }
    (void)snprintf(value_keys[nvalue], sizeof value_keys[0], "%s", key);
    value_slots[nvalue] = fallback;
    return &value_slots[nvalue++];
}

static uint32_t *host_switch(const char *key) {
    return strcmp(key, "freecam") == 0 ? &switch_on : &switch_off;
}

static void *host_keep(const char *key, size_t size, int *fresh) {
    (void)key;
    *fresh = freecam_memory == NULL;
    freecam_memory = freecam_memory ? freecam_memory : calloc(1, size);
    return freecam_memory;
}

static _Alignas(16) uint8_t vr_cams[16]; /* upstream's g_vr_cam: the gameplay camera at + 8 */
static void *headlook = vr_cams;         /* upstream's g_vr_headlook: there */

static void *host_upstream(const char *name) {
    if (strcmp(name, "g_vr_headlook") == 0) {
        return (void *)&headlook;
    }
    return strcmp(name, "g_vr_cam") == 0 ? vr_cams : NULL;
}

static uint64_t host_sym(const char *name) {
    return strcmp(name, "lookat_camera_update_site") == 0 ? 0x628828 : 0;
}

static int host_hook(uint64_t site, void (*fn)(ZNContext *)) {
    fc_hook = site == 0x628828 ? fn : fc_hook;
    return fc_hook == fn;
}

static void host_on_frame(void (*fn)(void)) {
    fc_frame = fn;
}

static void host_on_event(const char *name, void (*fn)(const char *name, const void *data, size_t n)) {
    fc_menu = strncmp(name, "menu_", 5) == 0 ? fn : fc_menu;
}

static void host_on_toggle(int inputs, const char *command, void (*fn)(int input)) {
    (void)inputs;
    (void)command;
    fc_toggle = fn;
}

/* the loader's take (takers.m): the game gets a pad at rest; a take starts with no presses */
static int host_take(const char *key, int on_now) {
    (void)key;
    if (on_now && !loader_pad.taken) {
        loader_pad.now.pressed = 0;
    }
    loader_pad.taken = on_now;
    return 1;
}

static int host_pad_now(const char *key, ZNPadNow *out, size_t n) {
    (void)key;
    memcpy(out, &loader_pad.now, sizeof loader_pad.now < n ? sizeof loader_pad.now : n);
    loader_pad.now.pressed = 0;
    return loader_pad.taken;
}

static int host_pad_read(const char *key, ZNPadIn *out) {
    (void)key;
    *out = (ZNPadIn){.held = loader_pad.now.held, .pressed = loader_pad.now.pressed, .at = loader_pad.now.at};
    loader_pad.now.pressed = 0;
    return loader_pad.taken;
}

static int host_input(void) {
    return input_ours;
}

__attribute__((format(printf, 1, 2))) static void host_log(const char *fmt, ...) {
    const size_t at = strlen(log_text);
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(log_text + at, sizeof log_text - at, fmt, ap);
    va_end(ap);
    (void)snprintf(log_text + strlen(log_text), sizeof log_text - strlen(log_text), "\n");
}

static void host_note(const char *text, int bad) {
    (void)bad;
    (void)snprintf(last_note, sizeof last_note, "%s", text);
}

/* provide and use: one stable table, its entry the provider's once it is in */
static int host_provide(const char *name, int version, const void *table, size_t size) {
    const int ok = strcmp(name, "freecam") == 0 && version == 1 && size == sizeof surface;
    if (ok) {
        memcpy(&surface, table, sizeof surface);
    }
    return ok;
}

static const void *host_use(const char *name, int version) {
    return strcmp(name, "freecam") == 0 && version == 1 ? (const void *)&surface : NULL;
}

static ZNHost host = {
    .size = sizeof(ZNHost),
    .upstream = host_upstream,
    .keep_fresh = host_keep,
    .sw = host_switch,
    .value = host_value,
    .sym = host_sym,
    .hook = host_hook,
    .on_frame = host_on_frame,
    .on_event = host_on_event,
    .on_toggle = host_on_toggle,
    .take_pad = host_take,
    .pad_read = host_pad_read,
    .pad_now = host_pad_now,
    .game_input = host_input,
    .log = host_log,
    .note = host_note,
    .provide = host_provide,
    .use = host_use,
};

/* ---- the game: its controller, its camera, its field of view (written once, or every frame) ---- */
static _Alignas(16) uint8_t game_controller[0x200]; /* the hook's x19: its field of view at CONTROLLER_FOV */
static _Alignas(16) uint8_t game_camera[0x200];     /* the hook's x20: the gameplay camera */
static Kept place_kept;                             /* follow_cam's kept memory */
static ZNContext regs;
static int game_every;              /* the game writes its own field of view every frame (else once) */
static void (*between_hooks)(void); /* once, between follow_cam's hook and freecam's */
static uint64_t game_btn;           /* the controller's buttons now */
static const double PANEL[5] = {0.38, 0.55, 0.45, 0.6, 1.5}; /* shoulder, right, ease, close, far */

static float rad(double d) {
    return (float)(d * DEG);
}

static float field(void) {
    return GAME(float, (uint64_t)(uintptr_t)game_controller + CONTROLLER_FOV);
}

static void game_fov(float f) {
    GAME(float, (uint64_t)(uintptr_t)game_controller + CONTROLLER_FOV) = f;
}

static uint32_t bits_of(float f) {
    uint32_t b = 0;
    memcpy(&b, &f, sizeof b);
    return b;
}

/* the field shows about d degrees (follow_cam's own marked in its last bits: under 0.003 degrees) */
static int near_deg(double d) {
    return fabs((double)field() - (d * DEG)) < 5e-5;
}

/* the field is exactly this (bit for bit) */
static int field_is(float f) {
    return bits_of(field()) == bits_of(f);
}

/* the clock past its last tick (microseconds on macOS): a frame here takes less, and a read in the same tick as the
   take before it would be taken as from before the take (its buttons left out) */
static uint64_t next_tick(void) {
    const uint64_t was = zn_now_ns();
    uint64_t t = was;
    while (t == was) {
        t = zn_now_ns();
    }
    return t;
}

/* one frame of a running world, 20 Hz: the frame (freecam's on_frame), the controller read (the loader's take: only
   while taken), the game's camera and field of view, then the hooks in the loader's order */
static void frame_runs(int n) {
    for (int i = 0; i < n; i++) {
        fc_frame();
        if (loader_pad.taken) {
            loader_pad.now.pressed |= game_btn & ~loader_pad.now.held;
            loader_pad.now.held = game_btn;
            loader_pad.now.at = next_tick();
        }
        if (game_every) {
            game_fov(rad(50));
        }
        const double game_eye_at[6] = {-5, 0, 2.4, 0, 1.6, 0}; /* d0 eye z, d1 x, d2 y; d3..d5 its look-at point */
        for (int r = 0; r < 6; r++) {
            zn_set_q_d(&regs, r, game_eye_at[r]);
        }
        place_kept.used_at = zn_now_ns() - ZN_MS(50); /* each clock 50 ms back just before its hook */
        camera(&regs);                                /* follow_cam's, order 9 */
        if (between_hooks) {                          /* another thread's moment */
            between_hooks();
            between_hooks = NULL;
        }
        handoff_clock();
        fc_hook(&regs); /* freecam's, order 10 */
    }
}

/* frames with these buttons held */
static void with(uint64_t buttons, int n) {
    game_btn = buttons;
    frame_runs(n);
}

/* the world stands (a menu, the map): no camera update, frames only, enough for a stand */
static void stands(void) {
    const int n = handoff_stand();
    for (int i = 0; i < n; i++) {
        fc_frame();
    }
}

static void menu(const char *name) {
    fc_menu(name, "", 1);
    menu_event(name, "", 1); /* follow_cam's too */
}

static int flight_fov_is(float f) {
    return bits_of(handoff_flight().fov) == bits_of(f);
}

/* follow_cam in the shoulder place, +10 degrees (the panel's), freecam installed; the game's own 50 written */
static void start(int every) {
    free(freecam_memory); /* each run from a fresh install */
    freecam_memory = NULL;
    zn_host = &host;
    game_every = every;
    game_btn = 0;
    const uint64_t cam = (uint64_t)(uintptr_t)game_camera;
    memcpy(vr_cams + ZN_VR_CAM_GAMEPLAY, &cam, sizeof cam);
    regs.x[19] = (uint64_t)(uintptr_t)game_controller;
    regs.x[20] = cam;
    check(fov_values(&host) && freecam == &surface, "follow_cam: its values, freecam's surface (\"freecam\" 1)");
    value_slots[2] = 10; /* follow_cam.fov_shoulder (the third registered) */
    check(strcmp(value_keys[2], "follow_cam.fov_shoulder") == 0, "the shoulder's value");
    v_near = &PANEL[0];
    v_shoulder = &PANEL[1];
    v_ease = &PANEL[2];
    v_close = &PANEL[3];
    v_far = &PANEL[4];
    place_kept = (Kept){.from = preset(MODE_SHOULDER), .to = preset(MODE_SHOULDER), .clear_out = 1, .clear_side = 1};
    atomic_store(&place_kept.mode, MODE_SHOULDER);
    kept = &place_kept;
    on = &switch_on;
    game_cam = (const _Atomic uint64_t *)(void *)(vr_cams + ZN_VR_CAM_GAMEPLAY);
    check(handoff_install(&host) && fc_hook && fc_frame && fc_toggle && fc_menu, "freecam installed");
    game_fov(rad(50));
    frame_runs(5);
    check(near_deg(60) && bits_of(place_kept.view.native) == bits_of(rad(50)), "the shoulder: +10 on the game's 50");
}

/* entering from the place's 60: the game's own 50 back at the toggle's first camera update, the flight from it */
static void enters(const char *when) {
    fc_toggle(0);
    with(0, 1);
    check(field_is(rad(50)) && !handoff_flight().active && surface.flying(), when);
    with(0, 1);
    check(handoff_flight().active && flight_fov_is(rad(50)) && field_is(rad(50)), "the flight from the game's own 50");
    with(0, 1); /* a read after the take: a press from then on is new */
}

/* Plus once let go (landing), back to Link: the game's own 50 exactly, then the place's +10 eased in again on it */
static void lands_back(const char *what) {
    with(0, 1);
    with(ZN_BUTTON_PLUS, 1);
    with(0, 1);
    check(!handoff_flight().active && field_is(rad(50)), "landed: the game's own 50 back exactly");
    with(0, 1);
    check(field() > rad(51) && field() < rad(59), "then the place's degrees easing in (not at once)");
    with(0, 3);
    check(near_deg(60) && bits_of(place_kept.view.native) == bits_of(rad(50)) && value_slots[2] == 10, what);
}

/* from a place with degrees of its own: in, zoomed (into follow_cam's ordinary band, and past it), out, in again */
static void test_flights(int every) {
    start(every);
    enters("the toggle: the game's own 50 back at once (the place's 60 out), no take-over yet");
    with(ZN_BUTTON_RIGHT, 3); /* 0.9 a second for 0.15 s: about 44 degrees */
    const float band = handoff_flight().fov;
    check(band < rad(50) && band > rad(40) && field_is(band), "zoomed in a little (into follow_cam's band): its own");
    with(ZN_BUTTON_RIGHT, 8); /* about 30 */
    check(handoff_flight().fov < rad(35) && field_is(handoff_flight().fov), "zoomed in more: its own");
    with(ZN_BUTTON_LEFT, 8); /* about 44 again */
    check(handoff_flight().fov > rad(40) && handoff_flight().fov < rad(50), "out again into the band");
    check(place_kept.view.wrote == 0 && bits_of(place_kept.view.native) == bits_of(rad(50)), "follow_cam learnt none");
    lands_back("the shoulder's +10 on the game's 50 again, its value kept");
    enters("again: the game's own 50 back at the toggle");
    with(ZN_BUTTON_RIGHT, 4);
    lands_back("and the place's again");
}

static void toggle_now(void) {
    fc_toggle(0);
}

/* the toggle between the two hooks (key 0 and the touchpad come on the Mac's thread): follow_cam saw no flight at
   that update, so freecam waits for its next one, which hands the game's own 50 back first: never the place's 60 */
static void test_race(int every) {
    start(every);
    between_hooks = toggle_now;
    with(0, 1);
    check(handoff_flight().want && !handoff_flight().active && near_deg(60), "toggled between the hooks: no take-over");
    with(0, 1);
    check(
        handoff_flight().active && flight_fov_is(rad(50)) && field_is(rad(50)),
        "the next update: from the game's 50"
    );
    with(0, 1);
    lands_back("landed: the place's again");
}

/* the controller and the menus: no take-off in one; one while it flies; landing with the toggle in one */
static void test_menus(int every) {
    start(every);
    stands();
    fc_toggle(0);
    check(!handoff_flight().want && !surface.flying() && strstr(last_note, "not now") != NULL, "a menu: no take-off");
    with(0, 2);
    check(near_deg(60) && !loader_pad.taken, "the world back: the place's 60 untouched, the controller the game's");
    enters("the toggle in the world: the game's own 50 back");
    with(0, 1);
    with(ZN_BUTTON_RIGHT, 6);
    const float zoom = handoff_flight().fov;
    stands();
    check(!loader_pad.taken && handoff_flight().want && field_is(zoom), "a menu: the controller back, the zoom held");
    menu("menu_open");
    with(ZN_BUTTON_RIGHT, 3); /* the world runs with the pause menu's pages up */
    check(!loader_pad.taken && flight_fov_is(zoom) && field_is(zoom), "its pages up: the game's controller, zoom kept");
    check(place_kept.view.wrote == 0, "nothing of follow_cam's on it");
    menu("menu_close");
    with(ZN_BUTTON_PLUS, 3); /* Plus closed it, still held */
    check(loader_pad.taken && handoff_flight().want && flight_fov_is(zoom), "taken back: Plus left out, still flying");
    with(0, 1);
    with(ZN_BUTTON_RIGHT, 3);
    check(handoff_flight().fov < zoom && field_is(handoff_flight().fov), "zooming on");
    stands();
    fc_toggle(0);
    check(!handoff_flight().want && handoff_flight().active, "the toggle in a menu: landing, the camera as it was");
    with(0, 1);
    check(!handoff_flight().active && field_is(rad(50)), "the world back: landed, the game's own 50 exactly");
    with(0, 4);
    check(near_deg(60) && bits_of(place_kept.view.native) == bits_of(rad(50)), "the place's +10 eased in again");
    enters("a flight after: the game's own 50 back, not the last zoom");
    lands_back("landed: the place's again");
}

int main(void) {
    for (int every = 0; every < 2; every++) {
        test_flights(every);
        test_race(every);
        test_menus(every);
    }
    if (misses) {
        (void)fprintf(stderr, "%s\n", log_text);
    }
    (void)printf("camera_handoff: %d checks, %s\n", checks, misses ? "FAILED" : "all passed");
    return misses != 0;
}
#endif
