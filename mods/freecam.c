/* The free camera: a hook on the look-at camera update (lookat_camera_update_site; x19 the controller, x20 the camera)
   drives the gameplay camera (the one upstream's head-look hook publishes, g_vr_cam + 8) while it flies; the controller
   is the loader's while it flies (take_pad, pad_now with the analog triggers): the camera gets it, the game a pad at
   rest, and buttons held as it lets go stay away until released. Key 0, a touchpad tap (each when bound to nothing;
   the touchpad not the settings button) and the command "freecam" toggle it (the loader's on_toggle). A menu keeps
   the controller the game's (not_ours): no take-off while the world stands (no gameplay camera update for STAND_FRAMES
   frames and STAND_NS: the pause menu, the map, a load), the pause menu's item pages are up (the SDK's menu_open) or
   the input is not the game's (a settings panel); only the camera's hook takes the controller, in a running world, and
   each frame (on_frame) gives it back once one of those comes while it flies, the camera held where it is till the
   hook takes it again (the buttons held then left out till let go). Its whole state lives in the loader's kept memory,
   so a reload keeps it flying; unloaded, it lands first (zn_stop). The field of view (CONTROLLER_FOV): a flight starts
   from the game's own neutral one (neutral: never a mod's degrees or an earlier zoom), the d-pad zooms, landing puts
   the game's own back; the surface "freecam" (airborne) tells the mods whose hooks run before its own at the camera's
   place (follow_cam's place degrees) that the field of view is the camera's from the moment the flight is wanted till
   it has landed, and the take-over waits one camera update so they hand it back first. Live values: the start speed,
   the boost while B is held, the look speed. Sub-mods: the minimap follows the camera (a prefix on minimap_follow_site
   that returns the camera's place), the world streams in around it (hooks around the call world_stream_call). */
#include <zonai/game.h>
#include <zonai/vec.h>

#include <math.h>
#include <os/lock.h>
#include <stdatomic.h>

/* The whole state, in the loader's kept memory ("freecam.4"): its layout stays as it is, or a reload would read
   another one's (a new layout needs a new key). The controller is the loader's while it flies in a running world
   (take_pad: the take's state is this generation's, below). */
typedef struct {
    os_unfair_lock lock;
    _Atomic int want;
    int active, restoring, reported;
    unsigned calls;
    double pos[3], vel[3], yaw, pitch, yaw_rate, pitch_rate, speed, fine_held;
    float fov, game_fov, written_fov;
    uint64_t last, restore_until, since;
    uint32_t map_on, world_on;
    _Atomic uint32_t where_seq; /* odd while where is written: its readers (other threads) try again */
    float where[3];             /* the camera's place, for the minimap and the world streaming */
} FC;

typedef struct {
    double lx, ly, rx, ry;
    uint64_t held, pressed;
    float lt, rt; /* the analog triggers: 0 when none was read in the last quarter second */
} Input;

static FC *fc;

/* the camera's place, published whole (one writer: the camera's hook) */
static void where_set(const double pos[3]) {
    atomic_fetch_add_explicit(&fc->where_seq, 1, memory_order_acq_rel);
    for (int i = 0; i < 3; i++) {
        __atomic_store_n((uint32_t *)(void *)&fc->where[i], zn_f32_bits((float)pos[i]), __ATOMIC_RELAXED);
    }
    atomic_fetch_add_explicit(&fc->where_seq, 1, memory_order_release);
}

/* the camera's place as one write left it (not half of two) */
static void where_get(float out[3]) {
    for (;;) {
        const uint32_t seq = atomic_load_explicit(&fc->where_seq, memory_order_acquire);
        for (int i = 0; i < 3; i++) {
            out[i] = zn_bits_f32(__atomic_load_n((uint32_t *)(void *)&fc->where[i], __ATOMIC_RELAXED));
        }
        atomic_thread_fence(memory_order_acquire);
        if (!(seq & 1) && atomic_load_explicit(&fc->where_seq, memory_order_relaxed) == seq) {
            return;
        }
    }
}

static const _Atomic uint64_t *game_cam;
static uint32_t *on, *on_map, *on_world;
static int installed;
static const double *v_speed, *v_boost, *v_look;

/* ---- whose the controller is: the camera's only while it flies in a running world, outside the menus ---- */
enum {
    STAND_FRAMES = 4, /* frames (on_frame) without a gameplay camera update, and STAND_NS: the world stands */
};

static const uint64_t STAND_NS = ZN_MS(150); /* (a long frame alone is no stand: its update came) */

static _Atomic uint64_t frames;              /* this generation's frames (watch) */
static _Atomic uint64_t seen_frame, seen_at; /* the gameplay camera's last update: its frame, its time */
static _Atomic int menu_up;                  /* the SDK's menu_open, till its menu_close */
static _Atomic int taken;                    /* the controller taken by this generation (set under take_lock) */
static os_unfair_lock take_lock = OS_UNFAIR_LOCK_INIT;
static uint64_t quiet, quiet_at; /* the camera's (under fc->lock): a take's held buttons left out; its time till read */
static int wanted;               /* the camera's: the flight wanted at its last gameplay camera update */

/* the gameplay camera updated: the world runs */
static void seen(uint64_t now) {
    atomic_store(&seen_frame, atomic_load(&frames));
    atomic_store(&seen_at, now);
}

/* no gameplay camera update for STAND_FRAMES frames and STAND_NS: the pause menu, the map, a load */
static int stands(uint64_t now) {
    const uint64_t at = atomic_load(&seen_at);
    return atomic_load(&frames) - atomic_load(&seen_frame) >= STAND_FRAMES && now > at && now - at >= STAND_NS;
}

/* why the controller is not the camera's now ("": it is); world: the world's standing too (the camera's hook knows it
   runs) */
static const char *not_ours(int world, uint64_t now) {
    if (!zn_host->game_input()) {
        return "the input is not the game's (a settings panel)";
    }
    if (atomic_load(&menu_up)) {
        return "the pause menu is up";
    }
    return world && stands(now) ? "no gameplay camera update (a menu, the map, a load)" : "";
}

/* the controller taken from the game (want) or given back: 1 when that changed the take */
static int take(int want) {
    int changed = 0;
    ZN_LOCKED(&take_lock) {
        changed = atomic_load(&taken) != want;
        if (changed) {
            atomic_store(&taken, want);
            (void)zn_host->take_pad(ZN_LIB, want);
        }
    }
    return changed;
}

/* the SDK's events (the game's main thread): the pause menu's item pages up or gone */
static void menu_event(const char *name, const void *data, size_t n) {
    (void)data;
    (void)n;
    atomic_store(&menu_up, strcmp(name, "menu_open") == 0);
}

/* once a frame (the game's main thread): the controller given back once it is not the camera's (landed, the world
   standing, a menu, a settings panel), even with no camera update to see it; the camera's hook takes it again */
static void watch(void) {
    (void)atomic_fetch_add(&frames, 1);
    if (!atomic_load(&taken)) {
        return;
    }
    const int want = atomic_load(&fc->want);
    const char *why = want ? not_ours(1, zn_now_ns()) : "landed";
    if (why[0] && take(0) && want) {
        ZN_LOG("the controller back to the game: %s", why);
    }
}

/* ---- the surface "freecam" (version 1), for the mods whose hooks run before its own at the camera's place ---- */
typedef struct {
    int (*flying)(void); /* 1 from the moment the flight is wanted till it has landed: the field of view the camera's */
} FreecamApi;

static int airborne(void) {
    return fc && (atomic_load(&fc->want) || __atomic_load_n(&fc->active, __ATOMIC_RELAXED));
}

static const FreecamApi API = {airborne};

/* ---- switching it on and off: key 0, the touchpad's tap, the command ---- */
/* flying or not: landing gives the controller back at once; taking it is the camera's hook's (a running world) */
static void fly(int want) {
    atomic_store(&fc->want, want);
    if (!want) {
        (void)take(0);
    }
}

static void set(int want) {
    if (!want || (installed && *on)) {
        fly(want);
    }
}

/* key 0, a touchpad tap, the command "freecam" (on_toggle): landing always; no take-off while the controller is not
   the camera's to have (a menu: it stays the menu's) */
static void toggle(int input) {
    (void)input;
    const char *why = atomic_load(&fc->want) ? "" : not_ours(1, zn_now_ns());
    if (why[0]) {
        ZN_LOG("no take-off: %s", why);
        ZN_NOTE(0, "Free camera: not now, %s", why);
        return;
    }
    set(!atomic_load(&fc->want));
}

/* ---- the camera: the hook's registers (q: the vector registers, d0-d5 the eye and its target) ---- */
/* A stick axis in -1..1, its dead zone (8 %) taken out. */
static double axis(int32_t v) {
    return zn_axis(v / 32767.0, 0.08);
}

/* The field of view (radians): the game's own play views are 40..65 degrees (Pack/Actor/PlayerCamera.pack.zs's
   PlayerCameraAIParam Fovy: Normal 50, Normal_Dungeon 45, Normal_Indoor 55, LookUp 60), its zooms below (a bow's 30,
   its zoom 20, the scope's 10, a fast dive 30); follow_cam_fov.h's ordinary band is the same. */
static const float NEUTRAL_FOV = 0.872665F;                         /* 50 degrees: Normal's Fovy, the game's default */
static const float NEUTRAL_LO = 0.6981317F, NEUTRAL_HI = 1.134464F; /* 40 and 65 degrees */

/* The field of view a flight starts from and A goes back to: the game's own as found (game) while it is a play view,
   else the game's default (a zoom, the scope, no number). */
static float neutral(float game) {
    return game >= NEUTRAL_LO && game <= NEUTRAL_HI ? game : NEUTRAL_FOV;
}

/* Not flying: the moment it lets go, back to the game's camera; the game's field of view back for half a second. */
static void land(uint64_t fov_at, uint64_t now) {
    if (fc->active) {
        fc->active = 0;
        fc->restoring = 1;
        fc->restore_until = now + ZN_MS(500);
        __atomic_store_n(&fc->map_on, 0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&fc->world_on, 0, __ATOMIC_SEQ_CST);
        ZN_LOG("off at %.1f %.1f %.1f", fc->pos[0], fc->pos[1], fc->pos[2]);
    }
    if (fc->restoring && now < fc->restore_until) {
        if (GAME(float, fov_at) == fc->written_fov) {
            GAME(float, fov_at) = fc->game_fov;
        }
    } else {
        fc->restoring = 0;
    }
}

/* Taking over from the game's camera as it is this frame, at the neutral field of view: the game's own is the field's
   (a mod before it at this place handed it back as the flight was wanted), unless the field still holds this camera's
   own last one (an earlier flight's zoom, its landing's put-back not taken). 0: no direction to start from (next
   frame). */
static int take_over(const ZNContext *c, uint64_t fov_at, uint64_t now) {
    double f[3] = {zn_q_d(c, 3) - zn_q_d(c, 1), zn_q_d(c, 4) - zn_q_d(c, 2), zn_q_d(c, 5) - zn_q_d(c, 0)};
    const double l = sqrt((f[0] * f[0]) + (f[1] * f[1]) + (f[2] * f[2]));
    if (!(l > 1e-6) || !isfinite(l)) {
        return 0;
    }
    for (size_t i = 0; i < 3; i++) {
        f[i] /= l;
        fc->pos[i] = zn_q_d(c, (int)(i + 1) % 3);
        fc->vel[i] = 0;
    }
    zn_yaw_pitch(zn_v3(f[0], f[1], f[2]), &fc->yaw, &fc->pitch);
    fc->yaw_rate = fc->pitch_rate = 0;
    const float f_now = GAME(float, fov_at);
    if (!(fc->written_fov != 0 && f_now == fc->written_fov)) {
        fc->game_fov = f_now;
    }
    if (!(fc->game_fov > 0.05F && fc->game_fov < 3.0F)) {
        fc->game_fov = NEUTRAL_FOV;
    }
    fc->fov = neutral(fc->game_fov);
    fc->restoring = 0;
    fc->last = fc->since = now;
    fc->calls = fc->reported = 0;
    fc->fine_held = 0; /* presses from before the flight: left out by the take (pass_quiet) */
    fc->active = 1;
    ZN_LOG("on at %.1f %.1f %.1f", fc->pos[0], fc->pos[1], fc->pos[2]);
    return 1;
}

/* A take's read: nothing till the game's first read of the controller after the take (the loader's held buttons may
   be from before it, their presses not new), then the buttons held at that read left out till let go (a menu closed
   with Plus or B: no landing, no boost). 0: no read since the take (all at rest). */
static int pass_quiet(ZNPadNow *in) {
    if (quiet_at) {
        if (in->at <= quiet_at) {
            return 0;
        }
        quiet = in->held;
        quiet_at = 0;
        in->pressed = 0;
    }
    quiet &= in->held;
    in->held &= ~quiet;
    in->pressed &= ~quiet;
    return 1;
}

/* The taken controller; stale after a quarter second (sticks, held buttons and triggers at rest). */
static Input read_input(uint64_t now) {
    ZNPadNow in;
    (void)zn_host->pad_now(ZN_LIB, &in, sizeof in);
    if (!pass_quiet(&in)) {
        return (Input){0};
    }
    const int fresh = now - in.at < ZN_MS(250);
    const int triggers = now - in.triggers_at < ZN_MS(250);
    return (Input){
        .lx = fresh ? axis(in.lx) : 0,
        .ly = fresh ? axis(in.ly) : 0,
        .rx = fresh ? axis(in.rx) : 0,
        .ry = fresh ? axis(in.ry) : 0,
        .held = fresh ? in.held : 0,
        .pressed = in.pressed,
        .lt = triggers ? in.lt : 0,
        .rt = triggers ? in.rt : 0,
    };
}

/* a trigger's value, 0 within its dead zone */
static double pressed(float t) {
    return t > 0.05F ? (double)t : 0;
}

/* Fine speed with an analog trigger: as fast as it is pressed in (squared, all the way x4 a second). 0: none pressed
   in. */
static int analog_speed(const Input *in, double dt) {
    if (!(in->lt > 0.05F || in->rt > 0.05F)) {
        return 0;
    }
    const double v = pressed(in->rt) - pressed(in->lt);
    fc->speed = zn_clamp(fc->speed * exp((v < 0 ? -1 : 1) * v * v * 1.3863 * dt), 0.25, 600);
    fc->fine_held = 0;
    return 1;
}

/* Fine speed with digital triggers (ZR / ZL): 10 % a press, held past a quarter second x1.6 a second. */
static void digital_speed(const Input *in, double dt) {
    if (in->pressed & (ZN_BUTTON_ZR | ZN_BUTTON_ZL)) {
        fc->speed = zn_clamp(fc->speed * ((in->pressed & ZN_BUTTON_ZR) ? 1.1 : 1 / 1.1), 0.25, 600);
    }
    const int fine = ((in->held & ZN_BUTTON_ZR) ? 1 : 0) - ((in->held & ZN_BUTTON_ZL) ? 1 : 0);
    if (!fine) {
        fc->fine_held = 0;
        return;
    }
    fc->fine_held += dt;
    if (fc->fine_held > 0.25) {
        fc->speed = zn_clamp(fc->speed * exp(fine * 0.47 * dt), 0.25, 600);
    }
}

/* Speed: d-pad up / down x1.5, then the fine speed (an analog trigger, else the digital ones). */
static void adjust_speed(const Input *in, double dt) {
    if (in->pressed & ZN_BUTTON_UP) {
        fc->speed = fmin(fc->speed * 1.5, 600);
    }
    if (in->pressed & ZN_BUTTON_DOWN) {
        fc->speed = fmax(fc->speed / 1.5, 0.25);
    }
    if (!analog_speed(in, dt)) {
        digital_speed(in, dt);
    }
}

/* Zoom (d-pad left / right) and the view (right stick, eased; slower when zoomed in). Out: where it looks. */
static void steer(const Input *in, double dt, double fwd[3]) {
    const float zoom = (float)(((in->held & ZN_BUTTON_LEFT) ? 1 : 0) - ((in->held & ZN_BUTTON_RIGHT) ? 1 : 0));
    if (zoom != 0) {
        fc->fov = fminf(fmaxf(fc->fov * expf(zoom * 0.9F * (float)dt), 0.0873F), 2.0944F);
    }
    const double look = *v_look * (double)(fc->fov / neutral(fc->game_fov));
    const double ease = zn_ease(dt, 14);
    fc->yaw_rate += ((-in->rx * look) - fc->yaw_rate) * ease;
    fc->pitch_rate += ((in->ry * look) - fc->pitch_rate) * ease;
    fc->yaw = remainder(fc->yaw + (fc->yaw_rate * dt), 2 * M_PI);
    fc->pitch = zn_clamp(fc->pitch + (fc->pitch_rate * dt), -1.553, 1.553);
    const ZNVec3 d = zn_dir(fc->yaw, fc->pitch);
    fwd[0] = d.x;
    fwd[1] = d.y;
    fwd[2] = d.z;
}

/* Moving (left stick; R / X rise, L / left stick sink; B held: the boost), gliding toward the wanted velocity. */
static void move(const Input *in, double dt, const double fwd[3]) {
    const double right[3] = {-cos(fc->yaw), 0, sin(fc->yaw)};
    const double sp = fc->speed * ((in->held & ZN_BUTTON_B) ? *v_boost : 1);
    const double glide = zn_ease(dt, 8);
    const double rise =
        ((in->held & (ZN_BUTTON_R | ZN_BUTTON_X)) ? 1 : 0) - ((in->held & (ZN_BUTTON_L | ZN_BUTTON_STICK_L)) ? 1 : 0);
    for (int i = 0; i < 3; i++) {
        fc->vel[i] += ((((fwd[i] * in->ly) + (right[i] * in->lx) + (i == 1 ? rise : 0)) * sp) - fc->vel[i]) * glide;
        fc->pos[i] += fc->vel[i] * dt;
    }
}

/* The eye and a target 1 m ahead into the hook's registers and the camera; the field of view; where it is (for the
   minimap and world veneers). */
static void write_camera(uint64_t camera, ZNContext *c, uint64_t fov_at, const double fwd[3]) {
    const double dv[6] =
        {fc->pos[0], fc->pos[1], fc->pos[2], fc->pos[0] + fwd[0], fc->pos[1] + fwd[1], fc->pos[2] + fwd[2]};
    const float fv[6] = {(float)dv[0], (float)dv[1], (float)dv[2], (float)dv[3], (float)dv[4], (float)dv[5]};
    const float up[3] = {0, 1, 0};
    zn_set_q_d(c, 1, dv[0]);
    zn_set_q_d(c, 2, dv[1]);
    zn_set_q_d(c, 0, dv[2]);
    zn_set_q_d(c, 3, dv[3]);
    zn_set_q_d(c, 4, dv[4]);
    zn_set_q_d(c, 5, dv[5]);
    zn_set_q_f(c, 7, 0);
    zn_set_q_f(c, 16, 1);
    zn_set_q_f(c, 17, 0);
    memcpy((uint8_t *)(uintptr_t)camera + CAMERA_EYE_AT_D, dv, sizeof dv);
    memcpy((uint8_t *)(uintptr_t)camera + CAMERA_EYE_AT, fv, sizeof fv);
    memcpy((uint8_t *)(uintptr_t)camera + CAMERA_UP, up, sizeof up);
    GAME(float, fov_at) = fc->fov;
    fc->written_fov = fc->fov;
    where_set(fc->pos);
    __atomic_store_n(&fc->map_on, *on_map, __ATOMIC_RELEASE);
    __atomic_store_n(&fc->world_on, *on_world, __ATOMIC_RELEASE);
}

/* The camera's hook while it flies (the world runs): the controller taken while it is the camera's, else given back
   (the camera held where it is). 1: the camera's. */
static int claim(uint64_t now) {
    const char *why = not_ours(0, now);
    if (!take(!why[0])) {
        return !why[0];
    }
    if (why[0]) {
        ZN_LOG("the controller back to the game: %s", why);
        return 0;
    }
    quiet_at = now; /* a new take: its first read left out (pass_quiet) */
    if (fc->active) {
        ZN_LOG("the controller taken back");
    }
    return 1;
}

/* armed: the flight was wanted at the camera's last update too, so the hooks before this one at its place have seen it
   (follow_cam hands the field of view back): only then a take-over */
static void camera_locked(uint64_t controller, uint64_t camera, ZNContext *c, uint64_t now, int armed) {
    const uint64_t fov_at = controller + CONTROLLER_FOV;
    if (!atomic_load(&fc->want)) {
        (void)take(0);
        land(fov_at, now);
        return;
    }
    const int ours = claim(now);
    if (!fc->active && !(armed && take_over(c, fov_at, now))) {
        return;
    }
    if (++fc->calls && !fc->reported && now - fc->since > ZN_S(1)) {
        fc->reported = 1;
        ZN_LOG("driving the gameplay camera, %u updates in the first second", fc->calls);
    }
    const double dt = zn_dt(&fc->last, now, 0.1);
    const Input input = ours ? read_input(now) : (Input){0};
    if (input.pressed & ZN_BUTTON_PLUS) {
        fly(0);
    }
    adjust_speed(&input, dt);
    if (input.pressed & ZN_BUTTON_A) {
        fc->fov = neutral(fc->game_fov);
        fc->speed = *v_speed;
    }
    double fwd[3];
    steer(&input, dt, fwd);
    move(&input, dt, fwd);
    write_camera(camera, c, fov_at, fwd);
}

/* only the gameplay camera, and only while it flies or lets go */
static void camera(ZNContext *c) {
    /* switched off while it flies: back to Link */
    if (atomic_load(&fc->want) && !*on) {
        fly(0);
    }
    if (!c->x[20] || c->x[20] != atomic_load_explicit(game_cam, memory_order_relaxed)) {
        return;
    }
    const uint64_t now = zn_now_ns();
    seen(now);
    const int armed = wanted;
    wanted = atomic_load(&fc->want);
    if (!wanted && !fc->active && !fc->restoring) {
        return;
    }
    os_unfair_lock_lock(&fc->lock);
    camera_locked(c->x[19], c->x[20], c, now, armed);
    os_unfair_lock_unlock(&fc->lock);
}

/* the take as the last generation left it, while it still flies (a reload: this generation's take), else none; the
   world taken as running till the frames say otherwise */
static void take_again(const ZNHost *h) {
    ZNPadIn was;
    const int had = h->pad_read(ZN_LIB, &was) && atomic_load(&fc->want);
    atomic_store(&taken, had);
    (void)h->take_pad(ZN_LIB, had);
    atomic_store(&seen_frame, atomic_load(&frames));
    atomic_store(&seen_at, zn_now_ns());
    quiet_at = 0;
    quiet = 0;
}

static const ZNSite SITES[] = {
    ZN_HOOK("lookat_camera_update_site", camera), /* adrp x9: the camera update's first look at its kind */
};

ZN_MOD(freecam, 10, "freecam", "Free camera (key 0 / touchpad)", "Free camera", NULL) {
    uint8_t *vr = h->upstream("g_vr_cam");
    void **headlook = (void **)h->upstream("g_vr_headlook");
    int fresh = 0;
    installed = 0;
    fc = h->keep_fresh("freecam.4", sizeof(FC), &fresh);
    on = h->sw("freecam");
    on_map = h->sw("freecam_map");
    on_world = h->sw("freecam_world");
    v_speed = h->value("freecam.speed", "Start speed (m/s; A resets to it)", 1, 100, 12);
    v_boost = h->value("freecam.boost", "Boost while B is held (x)", 1, 20, 5);
    v_look = h->value("freecam.look", "Look speed", 0.5, 5, 1.92);
    /* the gameplay camera: the head-look hook's */
    if (!ZN_HAS(h, on_toggle) || !fc || !v_speed || !v_boost || !v_look || !vr || !headlook || !*headlook
        || !ZN_SITES(SITES)) {
        return 0;
    }
    if (fresh) {
        fc->speed = *v_speed;
    }
    game_cam = (const _Atomic uint64_t *)(void *)(vr + ZN_VR_CAM_GAMEPLAY);
    take_again(h);
    (void)h->provide("freecam", 1, &API, sizeof API); /* follow_cam's: the field of view the camera's while it flies */
    h->on_frame(watch);
    h->on_event("menu_open", menu_event); /* the SDK's (none without it: the frames still see a menu stand) */
    h->on_event("menu_close", menu_event);
    h->on_toggle(ZN_TOGGLE_KEY0 | ZN_TOGGLE_TOUCHPAD, "freecam", toggle);
    installed = 1;
    return 1;
}

/* before an unload: back to Link, the game's field of view back */
ZN_STOP {
    if (!fc) {
        return 1;
    }
    fly(0);
    os_unfair_lock_lock(&fc->lock);
    const int landed = !fc->active && !fc->restoring;
    os_unfair_lock_unlock(&fc->lock);
    return landed;
}

/* Where the minimap asks for the player (x0 its out: x, y, z): while it flies, the camera's place, the function not run
 */
static void map_follow(ZNContext *c) {
    if (__atomic_load_n(&fc->map_on, __ATOMIC_ACQUIRE) && c->x[0]) {
        float p[3];
        where_get(p);
        for (int i = 0; i < 3; i++) {
            GAME(float, c->x[0] + ((uint64_t)i * 4)) = p[i];
        }
        c->skip = ZN_RETURN;
    }
}

static const ZNSite MAP[] = {
    ZN_PREFIX("minimap_follow_site", map_follow), /* stp d11, d10, [sp, #-0x80]!: its start */
};

ZN_MOD(freecam_map, 11, "freecam_map", "Minimap follows the camera", "Free camera", "freecam") {
    return ZN_SITES(MAP); /* the loader leaves it out while freecam is out */
}

/* The world streaming's centre (its snapshot at sp + WORLD_STREAM_CENTRE for the call world_stream_call): while it
   flies, the camera's place for the call, the game's own back after it. */
static __thread int world_swapped;      /* this thread's call has the camera's place */
static __thread uint8_t world_save[12]; /* that call's own centre, given back after it */

static void world_before(ZNContext *c) {
    uint8_t *centre = (uint8_t *)(uintptr_t)(c->sp + WORLD_STREAM_CENTRE);
    if (!__atomic_load_n(&fc->world_on, __ATOMIC_ACQUIRE)) {
        return;
    }
    float p[3];
    memcpy(world_save, centre, sizeof world_save);
    where_get(p);
    memcpy(centre, p, sizeof p);
    world_swapped = 1;
}

static void world_after(ZNContext *c) {
    if (world_swapped) {
        memcpy((uint8_t *)(uintptr_t)(c->sp + WORLD_STREAM_CENTRE), world_save, sizeof world_save);
        world_swapped = 0;
    }
}

static const ZNSite WORLD[] = {
    ZN_HOOK("world_stream_call", world_before), /* blr x8 */
    ZN_AFTER("world_stream_call", world_after),
};

ZN_MOD(freecam_world, 12, "freecam_world", "World loads around the camera", "Free camera", "freecam") {
    return ZN_SITES(WORLD);
}
