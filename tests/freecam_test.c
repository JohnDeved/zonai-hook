/* mods/freecam.c's hold on the controller against a host of its own (its source included): no take-off while a menu
   has the game (the world standing: no gameplay camera update for frames; the pause menu's item pages up; the input
   not the game's), the take the camera hook's alone, given back at a frame once a menu comes while it flies (not for
   one long frame, nor for quick frames), taken back as the world runs with the buttons held then left out (a menu
   closed with Plus does not land), landing always (the toggle in a menu, Plus once let go and pressed again, an
   unload), and a reload keeping only a take that was on. The surface "freecam" (flying from the toggle till let go,
   the take-over a camera update later) and the field of view (from the game's own play view, never the last flight's
   zoom; a zoom found gives the game's default; the d-pad, A, the game's own put back on landing). The host's take and
   reads are the loader's (takers.m). */
#include "../mods/freecam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, tested */

#include <stdarg.h>
#include <stdlib.h>

const ZNHost *zn_host;

static int failures;

static void expect(int ok, const char *what) {
    if (!ok) {
        (void)fprintf(stderr, "FAIL %s\n", what);
        failures++;
    }
}

/* ---- the host: upstream's gameplay camera, the loader's take and reads, the log and notes ---- */
static _Alignas(16) uint8_t vr[16];            /* upstream's g_vr_cam: the gameplay camera at + 8 */
static _Alignas(16) uint8_t controller[0x200]; /* the hook's x19 (its field of view at CONTROLLER_FOV) */
static _Alignas(16) uint8_t cam_obj[0x200];    /* the hook's x20: the gameplay camera */
static void *headlook = vr;                    /* upstream's g_vr_headlook: set */
static uint32_t sw_on = 1, sw_off;
static double values[3];
static FC *kept;
static int input_game = 1;
static int pad_taken, takes;
static ZNPadNow pad;      /* the taken controller as the loader has it */
static uint64_t raw_held; /* the controller's buttons now (the game reads them) */
static char logs[16384], note_text[256];

static void *upstream(const char *name) {
    if (strcmp(name, "g_vr_cam") == 0) {
        return vr;
    }
    return strcmp(name, "g_vr_headlook") == 0 ? (void *)&headlook : NULL;
}

static void *keep_fresh(const char *key, size_t size, int *fresh) {
    (void)key;
    *fresh = !kept;
    if (!kept) {
        kept = calloc(1, size);
    }
    return kept;
}

static uint32_t *sw(const char *key) {
    return strcmp(key, "freecam") == 0 ? &sw_on : &sw_off;
}

static const double *value(const char *key, const char *title, double lo, double hi, double fallback) {
    (void)title;
    (void)lo;
    (void)hi;
    int i = strcmp(key, "freecam.boost") == 0 ? 1 : 2;
    i = strcmp(key, "freecam.speed") == 0 ? 0 : i;
    values[i] = fallback;
    return &values[i];
}

static uint64_t sym(const char *name) {
    (void)name;
    return 0x1000;
}

static int hook(uint64_t site, void (*fn)(ZNContext *)) {
    (void)site;
    (void)fn;
    return 1;
}

static void on_frame(void (*fn)(void)) {
    (void)fn;
}

static void on_event(const char *name, void (*fn)(const char *name, const void *data, size_t n)) {
    (void)name;
    (void)fn;
}

static void on_toggle(int inputs, const char *command, void (*fn)(int input)) {
    (void)inputs;
    (void)command;
    (void)fn;
}

/* the loader's take_pad: a take starts with no presses */
static int take_pad(const char *key, int want) {
    (void)key;
    takes++;
    pad_taken = want;
    pad.pressed = want ? 0 : pad.pressed;
    return 1;
}

static int pad_now(const char *key, ZNPadNow *out, size_t n) {
    (void)key;
    memcpy(out, &pad, n < sizeof pad ? n : sizeof pad);
    pad.pressed = 0;
    return pad_taken;
}

static int pad_read(const char *key, ZNPadIn *out) {
    ZNPadNow now;
    const int t = pad_now(key, &now, sizeof now);
    *out = (ZNPadIn){.held = now.held, .pressed = now.pressed, .at = now.at};
    return t;
}

static int game_input(void) {
    return input_game;
}

/* the surface it provides (the loader's provide: its name, version, table) */
static char surface_name[32];
static int surface_version;
static const FreecamApi *surface;

static int provide(const char *name, int version, const void *table, size_t size) {
    (void)snprintf(surface_name, sizeof surface_name, "%s", name);
    surface_version = version;
    surface = size == sizeof(FreecamApi) ? table : NULL;
    return 1;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    const size_t used = strlen(logs);
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(logs + used, sizeof logs - used, fmt, ap);
    va_end(ap);
    (void)snprintf(logs + strlen(logs), sizeof logs - strlen(logs), "\n");
}

static void note(const char *text, int bad) {
    (void)bad;
    (void)snprintf(note_text, sizeof note_text, "%s", text);
}

static const ZNHost HOST = {
    .size = sizeof(ZNHost),
    .upstream = upstream,
    .keep_fresh = keep_fresh,
    .sw = sw,
    .value = value,
    .sym = sym,
    .hook = hook,
    .on_frame = on_frame,
    .on_event = on_event,
    .on_toggle = on_toggle,
    .take_pad = take_pad,
    .pad_read = pad_read,
    .pad_now = pad_now,
    .game_input = game_input,
    .log = say,
    .note = note,
    .provide = provide,
};

/* ---- the game: its controller reads (the loader's pad_takers: only while taken), frames, camera updates ---- */
static ZNContext ctx;

static void game_reads(uint64_t held) {
    raw_held = held;
    if (pad_taken) {
        pad.pressed |= held & ~pad.held;
        pad.held = held;
        pad.at = zn_now_ns();
    }
}

/* frames of a running world: the frame (on_frame), the controller read, the gameplay camera's update */
static void runs(int n) {
    for (int i = 0; i < n; i++) {
        watch();
        game_reads(raw_held);
        camera(&ctx);
    }
}

/* the world stands (a menu): the camera's last update a second ago, then frames with none */
static void stands_frames(int n) {
    atomic_store(&seen_at, zn_now_ns() - ZN_S(1));
    for (int i = 0; i < n; i++) {
        watch();
        game_reads(raw_held);
    }
}

static int flying(void) {
    return atomic_load(&kept->want);
}

static int logged(const char *what) {
    return strstr(logs, what) != NULL;
}

static void setup(void) {
    zn_host = &HOST;
    const uint64_t cam = (uint64_t)(uintptr_t)cam_obj;
    memcpy(vr + ZN_VR_CAM_GAMEPLAY, &cam, sizeof cam);
    GAME(float, (uint64_t)(uintptr_t)controller + CONTROLLER_FOV) = 0.9F;
    ctx.x[19] = (uint64_t)(uintptr_t)controller;
    ctx.x[20] = cam;
    zn_set_q_d(&ctx, 1, 10); /* the eye (x, y, z in d1, d2, d0) and a point ahead of it (d3, d4, d5) */
    zn_set_q_d(&ctx, 2, 20);
    zn_set_q_d(&ctx, 0, 30);
    zn_set_q_d(&ctx, 3, 10);
    zn_set_q_d(&ctx, 4, 20);
    zn_set_q_d(&ctx, 5, 31);
    expect(freecam_install(&HOST) && installed, "installed");
}

/* key 0 in a menu: the menu keeps the controller */
static void test_menu_refuses(void) {
    runs(3);
    stands_frames(STAND_FRAMES);
    logs[0] = 0;
    const int before = takes;
    toggle(ZN_INPUT_KEY0);
    expect(!flying() && !pad_taken && takes == before, "the world standing (a menu, the map): no take-off, no take");
    expect(logged("no take-off: no gameplay camera update"), "the refusal logged");
    expect(strstr(note_text, "Free camera: not now") != NULL, "and noted over the game");
    stands_frames(20);
    expect(!pad_taken, "the menu's frames: still the game's");
    runs(1);
    menu_event("menu_open", "", 1);
    toggle(ZN_INPUT_TOUCHPAD);
    expect(!flying() && !pad_taken && logged("the pause menu is up"), "the pause menu's item pages: no take-off");
    menu_event("menu_close", "", 1);
    input_game = 0;
    toggle(0);
    expect(!flying() && !pad_taken && logged("the input is not the game's"), "a settings panel: no take-off");
    input_game = 1;
}

/* key 0 in a running world: the camera's hook takes the controller, not the toggle */
static void test_take_off(void) {
    toggle(ZN_INPUT_KEY0);
    expect(flying() && !pad_taken, "taking off: the controller still the game's till the camera's hook");
    stands_frames(STAND_FRAMES * 4);
    expect(!pad_taken, "no camera update (a menu came first): never taken");
    runs(2);
    expect(pad_taken && kept->active && logged("on at"), "the camera's hook: taken, flying");
}

/* flying, then a menu: given back at a frame, not for one long frame or for quick frames */
static void test_menu_while_flying(void) {
    const int before = takes;
    stands_frames(1); /* a second-long frame, then the camera's update in the next */
    runs(1);
    expect(pad_taken && takes == before, "one long frame (a hitch): still the camera's, never given back");
    for (int i = 0; i < 20; i++) {
        watch();
    }
    runs(1);
    expect(pad_taken && takes == before, "quick frames without an update, little time: still the camera's");
    stands_frames(STAND_FRAMES - 2); /* the last frame short of a stand, then an update */
    runs(1);
    expect(pad_taken && takes == before, "one frame short of a stand: still the camera's");
    logs[0] = 0;
    stands_frames(STAND_FRAMES);
    expect(!pad_taken && flying(), "the world stands: the controller back to the game, still flying");
    expect(logged("the controller back to the game: no gameplay camera update"), "the hand-back logged");
}

/* the menu closed with Plus, held as the world runs again: taken back, Plus left out till let go */
static void test_back_from_menu(void) {
    game_reads(ZN_BUTTON_PLUS);
    logs[0] = 0;
    camera(&ctx);
    expect(pad_taken && flying() && logged("the controller taken back"), "the world runs: taken back");
    runs(3);
    expect(flying(), "Plus held from the menu: no landing");
    game_reads(ZN_BUTTON_B);
    runs(1);
    expect(flying(), "a button pressed after it: its own (B the boost)");
    game_reads(0);
    runs(1);
    game_reads(ZN_BUTTON_PLUS);
    runs(1);
    expect(!flying() && !pad_taken, "Plus let go and pressed again: landed, the controller given back");
    runs(1);
    expect(logged("off at"), "back to Link");
    game_reads(0);
}

/* the pause menu or a settings panel while the camera still updates: given back, the camera held */
static void test_held(void) {
    toggle(ZN_INPUT_KEY0);
    runs(2);
    expect(pad_taken, "flying again");
    double pos[3];
    memcpy(pos, kept->pos, sizeof pos);
    menu_event("menu_open", "", 1);
    logs[0] = 0;
    runs(1);
    expect(!pad_taken && logged("back to the game: the pause menu is up"), "the pause menu: given back");
    game_reads(ZN_BUTTON_R);
    runs(5);
    expect(!pad_taken && pos[0] == kept->pos[0] && pos[1] == kept->pos[1] && pos[2] == kept->pos[2], "held there");
    menu_event("menu_close", "", 1);
    runs(1);
    expect(pad_taken, "the menu gone: taken back");
    game_reads(0);
    input_game = 0;
    watch();
    expect(!pad_taken && logged("the input is not the game's"), "a settings panel: given back at the frame");
    runs(3);
    expect(!pad_taken, "and not taken while it is up");
    input_game = 1;
    runs(1);
    expect(pad_taken, "the panel gone: taken back");
}

/* landing always works: the toggle in a menu, an unload */
static void test_land_in_menu(void) {
    stands_frames(STAND_FRAMES);
    expect(!pad_taken, "a menu: given back");
    toggle(ZN_INPUT_KEY0);
    expect(!flying() && !pad_taken, "the toggle in the menu: landed");
    runs(1);
    expect(!pad_taken && !kept->active, "the world back: no take, back to Link");
    toggle(ZN_INPUT_KEY0);
    runs(2);
    expect(pad_taken && flying(), "flying");
    expect(!zn_stop() && !pad_taken && !flying(), "an unload: given back at once, landing");
    runs(1);
}

/* a reload: the take kept only when it was on */
static void test_reload(void) {
    toggle(ZN_INPUT_KEY0);
    runs(2);
    expect(freecam_install(&HOST) && pad_taken && atomic_load(&taken), "reloaded while it flies: still taken");
    stands_frames(STAND_FRAMES);
    expect(!pad_taken, "a menu: given back");
    expect(freecam_install(&HOST) && !pad_taken && !atomic_load(&taken), "reloaded in a menu: not taken again");
    runs(1);
    expect(pad_taken && flying(), "the world back: taken by the camera's hook");
    toggle(ZN_INPUT_KEY0);
    expect(freecam_install(&HOST) && !pad_taken, "reloaded landed: no take");
}

/* ---- the field of view: the controller's (CONTROLLER_FOV) ---- */
static float field_fov(void) {
    return GAME(float, (uint64_t)(uintptr_t)controller + CONTROLLER_FOV);
}

static void set_field(float f) {
    GAME(float, (uint64_t)(uintptr_t)controller + CONTROLLER_FOV) = f;
}

static float deg(double d) {
    return (float)(d * M_PI / 180);
}

/* frames of a running world 50 ms apart on the camera's clock (its zoom and look go by it), these buttons held; each
   read a clock tick (a microsecond) after the frame before, as a real frame's is: a read in the take's own tick would
   count as from before the take */
static void flies(int n, uint64_t held) {
    for (int i = 0; i < n; i++) {
        for (const uint64_t was = zn_now_ns(); zn_now_ns() == was;) {
        }
        kept->last = zn_now_ns() - ZN_MS(50);
        game_reads(held);
        runs(1);
    }
}

/* back to Link, the put-back of the game's field of view over (its half second ended) */
static void landed(void) {
    runs(1);
    kept->restore_until = 0;
    runs(1);
}

/* the surface "freecam" 1: flying from the toggle on (before any camera update) till the hook has let go; the take-over
   a camera update after the toggle's first, so the hooks before it at the camera's place see the flight first */
static void test_surface(void) {
    landed();
    expect(strcmp(surface_name, "freecam") == 0 && surface_version == 1 && surface, "the surface \"freecam\" 1");
    expect(!surface->flying(), "landed: not flying");
    toggle(ZN_INPUT_KEY0);
    expect(surface->flying() && !kept->active, "wanted: flying at once, before the camera's hook");
    runs(1);
    expect(pad_taken && !kept->active, "the first camera update: the controller taken, no take-over yet");
    runs(1);
    expect(kept->active && surface->flying(), "the next: taken over");
    flies(1, 0); /* a read after the take: a press from then on is new */
    flies(1, ZN_BUTTON_PLUS);
    expect(!flying() && kept->active && surface->flying(), "Plus: landing, the camera still its own");
    flies(1, 0);
    expect(!kept->active && kept->restoring && !surface->flying(), "let go: not flying, its put-back running");
    landed();
}

/* Plus, then back to Link with the put-back over */
static void lands(void) {
    flies(1, 0);
    flies(1, ZN_BUTTON_PLUS);
    flies(1, 0);
}

/* The field of view: a flight starts from the game's own play view (Indoor 55) as found; the d-pad zooms, A goes back
   to the neutral one; landing puts the game's own back exactly; the next flight starts from it again, also with the
   field still holding the last flight's zoom (its put-back not taken); a zoom found (a bow's 30) starts at the game's
   default 50 instead, its 30 put back on landing */
static void test_fov(void) {
    set_field(deg(55));
    toggle(ZN_INPUT_KEY0);
    flies(2, 0);
    expect(kept->active && kept->fov == deg(55) && field_fov() == deg(55), "from the game's own 55");
    flies(10, ZN_BUTTON_RIGHT);
    expect(kept->fov < deg(40) && field_fov() == kept->fov, "the d-pad: zoomed in");
    flies(1, 0);
    flies(1, ZN_BUTTON_A);
    expect(kept->fov == deg(55) && field_fov() == deg(55), "A: back to the neutral 55");
    flies(10, ZN_BUTTON_LEFT);
    expect(kept->fov > deg(70), "zoomed out");
    lands();
    expect(!kept->active && field_fov() == deg(55), "landed: the game's own 55 back exactly");
    landed();
    toggle(ZN_INPUT_KEY0);
    flies(2, 0);
    flies(10, ZN_BUTTON_RIGHT);
    const float zoom = kept->fov;
    lands();
    expect(field_fov() == deg(55), "landed again: 55");
    landed();
    set_field(zoom); /* the put-back undone after its half second (another writer, a lost landing) */
    toggle(ZN_INPUT_KEY0);
    flies(2, 0);
    expect(kept->fov == deg(55) && kept->game_fov == deg(55), "the field still on the last zoom: from 55, not it");
    lands();
    landed();
    set_field(deg(30));
    toggle(ZN_INPUT_KEY0);
    flies(2, 0);
    expect(kept->fov == NEUTRAL_FOV && field_fov() == NEUTRAL_FOV, "a bow's 30 found: from the game's default 50");
    flies(1, ZN_BUTTON_A);
    expect(kept->fov == NEUTRAL_FOV, "A: back to 50, not the bow's 30");
    lands();
    expect(field_fov() == deg(30), "landed: its 30 put back");
    landed();
}

int main(void) {
    setup();
    test_menu_refuses();
    test_take_off();
    test_menu_while_flying();
    test_back_from_menu();
    test_held();
    test_land_in_menu();
    test_reload();
    test_surface();
    test_fov();
    if (failures) {
        (void)fprintf(stderr, "%s\n", logs);
    }
    (void)printf("%s\n", failures ? "freecam: FAILED" : "freecam: all passed");
    return failures != 0;
}
