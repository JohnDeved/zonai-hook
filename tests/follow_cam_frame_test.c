/* mods/follow_cam.c's frame against a fake game (its source included; the SDK's queries answered as scripted): normal
   play keeps the place (walking, a clamber or a dash up while walking), a climb eases to the game's framing and holds
   it through its moves, eases back after it, the place chosen kept; a throw still the game's at once, a menu still
   holding the camera, only the six nodes seen live in play asked for; each place's field of view handed back with it.
   The parts that need no frame: tests/follow_cam_test.c, tests/follow_cam_fov_test.c. */
#include "../mods/follow_cam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, tested */

const ZNHost *zn_host; /* the library's (src/lib/module.c): the fake game's host here */

static int failed;

static void expect(int ok, const char *what) {
    if (!ok) {
        (void)fprintf(stderr, "FAIL %s\n", what);
        failed++;
    }
}

/* what follow_cam logged */
static char logged[2048];

__attribute__((format(printf, 1, 2))) static void fake_log(const char *fmt, ...) {
    const size_t used = strlen(logged);
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(logged + used, sizeof logged - used, fmt, ap);
    va_end(ap);
}

/* the frame against a fake game: the SDK's queries answered as scripted (Link's action: fake_verb in the Main slot,
   fake_sub in the Sub slot; an event while event_on; nothing else special), each node asked for recorded */
static int fake_verb;
static int fake_sub = 57; /* Drawn: a weapon out, not aiming */
static int fake_slot;     /* the ActionSlot set last */
static int sub_reads;     /* Sub slot reads */
static int sub_fails;     /* the Sub slot's read failing */
static int event_on;
static char asked[16][48];
static int asks;
static int rays; /* rays cast */

static ZNNode *fake_begin(const char *name) {
    int known = 0;
    rays += strcmp(name, "QueryPhysicsRayCastEntity") == 0;
    for (int i = 0; i < asks; i++) {
        known |= strcmp(asked[i], name) == 0;
    }
    if (!known && asks < 16) {
        (void)snprintf(asked[asks++], sizeof asked[0], "%s", name);
    }
    return (ZNNode *)(uintptr_t)asked; /* not looked into */
}

static int fake_set_int(ZNNode *k, const char *param, int v) {
    fake_slot = strcmp(param, "ActionSlot") == 0 ? v : fake_slot;
    return k && v >= 0;
}

static int fake_set_vec3(ZNNode *k, const char *param, const float *v) {
    return k && param && v;
}

static int fake_set_text(ZNNode *k, const char *param, const char *v) {
    return k && param && v;
}

static int fake_run(ZNNode *k, uint64_t owner) {
    return k && owner == 0x1234 ? 1 : k != NULL; /* the player, or a ray (owner 0) */
}

static int fake_get_bool(const ZNNode *k, const char *param, int *v) {
    *v = event_on && strcmp(param, "IsPlayingMainEvent") == 0; /* no lock-on, Purah Pad, pointer; no ray hit */
    return k != NULL;
}

static int fake_get_int(const ZNNode *k, const char *param, int *v) {
    sub_reads += fake_slot == 1;
    *v = fake_slot == 1 ? fake_sub : fake_verb;
    return k && strcmp(param, "ActionVerb") == 0 && !(fake_slot == 1 && sub_fails);
}

static int fake_get_float(const ZNNode *k, const char *param, float *v) {
    *v = 0;
    return k && param;
}

static void fake_end(ZNNode *k) {
    (void)k;
}

static const char *fake_why(void) {
    return "a scripted failure";
}

static uint64_t fake_player(void) {
    return 0x1234;
}

static int fake_pos(float *xyz) {
    xyz[0] = xyz[1] = xyz[2] = 0;
    return 1;
}

/* the ActionVerb values: VERB_WORDS' i-th 1000 + i (the game's own differ; only equality matters) */
static int fake_enum(const char *type, const char *member, int *value) {
    char w[32];
    for (int i = 0; strcmp(type, "ActionVerb") == 0 && word_at(VERB_WORDS, i, w, sizeof w); i++) {
        if (strcmp(w, member) == 0) {
            *value = 1000 + i;
            return 1;
        }
    }
    return 0;
}

static void fake_data_path(const char *file, char *out, size_t n) {
    (void)snprintf(out, n, "/nonexistent/%s", file); /* no follow_cam.txt: the default binding */
}

static int fake_input(void) {
    return 1;
}

static int verb_value(const char *name) {
    int v = 1; /* not one of VERB_WORDS: Walk */
    (void)fake_enum("ActionVerb", name, &v);
    return v;
}

/* one frame of the game with Link's action named (not one of VERB_WORDS: walking), his hands' (the Sub slot) Drawn */
static void play(const char *action) {
    fake_verb = verb_value(action);
    fake_sub = 57;
    frame();
}

/* one frame walking with his hands' action named (the Sub slot: UseBow, Scope; not one of VERB_WORDS: Drawn) */
static void aim(const char *hands) {
    fake_verb = 1;
    fake_sub = strcmp(hands, "Drawn") == 0 ? 57 : verb_value(hands);
    frame();
}

/* the fake game: its host, SDK and nodes; Link walking, the camera on the shoulder (the panel's defaults) */
static ZNHost game_host;
static SDK game_sdk;
static ZNNodes game_nodes;
static Kept game_kept;
static uint32_t game_on = 1;
static const double PANEL[5] = {0.38, 0.55, 0.45, 0.6, 1.5}; /* shoulder, right, ease, close, far */

static void fake_game(void) {
    game_host =
        (ZNHost){.size = sizeof game_host, .log = fake_log, .data_path = fake_data_path, .game_input = fake_input};
    game_sdk = (SDK){.player_actor = fake_player, .player_pos = fake_pos, .enums_value = fake_enum};
    game_nodes = (ZNNodes){
        .begin = fake_begin,
        .set_int = fake_set_int,
        .set_vec3 = fake_set_vec3,
        .set_text = fake_set_text,
        .run = fake_run,
        .get_bool = fake_get_bool,
        .get_int = fake_get_int,
        .get_float = fake_get_float,
        .end = fake_end,
        .why = fake_why,
    };
    zn_host = &game_host;
    sdk = &game_sdk;
    nodes = &game_nodes;
    kept = &game_kept;
    on = &game_on;
    v_near = &PANEL[0];
    v_shoulder = &PANEL[1];
    v_ease = &PANEL[2];
    v_close = &PANEL[3];
    v_far = &PANEL[4];
    game_kept = (Kept){.from = preset(MODE_SHOULDER), .to = preset(MODE_SHOULDER)};
    atomic_store(&game_kept.mode, MODE_SHOULDER);
    const double eye[3] = {0, 2, -4};
    const double at[3] = {0, 1.6, 0};
    memcpy(game_kept.eye, eye, sizeof eye);
    memcpy(game_kept.at, at, sizeof at);
    game_kept.clear_out = game_kept.clear_side = 1;
    yield_until = 0;
    guard_why = guard_logged = "";
    logged[0] = 0;
    bow_native = NULL;
    atomic_store(&bow_want, 0);
    event_on = sub_fails = 0;
}

/* normal play: the shoulder kept walking and on a clamber or a dash up while walking; a throw the game's camera at once
   and a menu holding it, as before */
static void test_play_frames(void) {
    fake_game();
    play("Walk");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && !atomic_load(&cam_special), "walking: the shoulder");
    play("Clamber");
    play("DashUp");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && guard_why[0] == 0, "a clamber, a dash up: kept");
    expect(logged[0] == 0 || strstr(logged, "camera:") == NULL, "nothing handed over");
    game_kept.seen_at = zn_now_ns();
    rays = 0;
    play("Throw");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == GUARD_SECS, "a throw: the game's camera at once");
    expect(rays == 0, "and no ray then");
    play("Walk");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)), "then the place again");
    atomic_store(&menu_open, 1);
    const Look before = game_kept.to;
    play("Climb");
    expect(same_look(game_kept.to, before), "a menu up: held as it is, climbing or not");
    atomic_store(&menu_open, 0);
}

/* a climb: the game's framing eased in at the place's pace, held through its moves (one ease), eased back after its
   0.5 s with the place chosen kept; rays while it eases; only the six nodes asked for all along */
static void test_climb_frames(void) {
    fake_game();
    play("Walk");
    game_kept.seen_at = zn_now_ns();
    rays = 0;
    play("Climb");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "a climb: the game's framing, eased");
    expect(rays > 0, "rays while it eases (the shoulder's sideways place still in use)");
    expect(atomic_load(&cam_special) && strstr(logged, "camera: the game's for Climb") != NULL, "the stick the game's");
    const uint64_t t0 = game_kept.t0;
    play("Climb");
    play("WallJump");
    play("Clamber");
    play("Walk"); /* mantled: held a moment */
    expect(game_kept.t0 == t0 && same_look(game_kept.to, STOCK), "held: one ease, the moves after it the climb's");
    expect(strstr(logged, "back to") == NULL, "no hand-back while held");
    yield_until = 1; /* its 0.5 s gone */
    play("Walk");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.secs == PANEL[2], "eased back to the shoulder");
    expect(strstr(logged, "camera: back to shoulder") != NULL && !atomic_load(&cam_special), "logged, the stick back");
    expect(atomic_load(&game_kept.mode) == MODE_SHOULDER, "the place chosen never changed");
    int allowed = 0;
    for (int i = 0; i < asks; i++) {
        int ok = strcmp(asked[i], "QueryBSAGetActionVerb") == 0 || strcmp(asked[i], "QueryPhysicsRayCastEntity") == 0;
        for (size_t j = 0; j < sizeof SPECIAL_QUERIES / sizeof SPECIAL_QUERIES[0]; j++) {
            ok |= strcmp(asked[i], SPECIAL_QUERIES[j][0]) == 0;
        }
        allowed += ok;
    }
    expect(asks == 6 && allowed == 6, "the four special queries, Link's action and a ray: no other node");
}

/* the bow and the scope from the Sub slot: aiming the game's camera at once (follow_cam_bow on, or no such switch),
   eased back on letting go; follow_cam_bow off in the shoulder place: framed (not special), and back; the scope and the
   other places the game's */
static void test_bow_frames(void) {
    uint32_t bow_on = 1;
    fake_game();
    aim("Drawn");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && sub_reads > 0, "a bow out, walking: the shoulder");
    aim("UseBow");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == GUARD_SECS, "aiming: the game's camera at once");
    expect(atomic_load(&cam_special) && strstr(logged, "camera: the game's for UseBow") != NULL, "handed over, logged");
    aim("Drawn");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.secs == PANEL[2], "let go: eased back");
    expect(strstr(logged, "camera: back to shoulder") != NULL, "logged");
    bow_native = &bow_on;
    aim("UseBow");
    expect(same_look(game_kept.to, STOCK) && !atomic_load(&bow_want), "follow_cam_bow on: the game's");
    aim("Drawn");
    bow_on = 0;
    logged[0] = 0;
    aim("UseBow");
    expect(atomic_load(&bow_want) && guard_why[0] == 0, "follow_cam_bow off, the shoulder: framed (not special)");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)), "the place kept under the framing");
    expect(strstr(logged, "camera: aiming in the shoulder framing") != NULL, "logged");
    aim("Drawn");
    expect(!atomic_load(&bow_want) && strstr(logged, "camera: back to shoulder") != NULL, "let go: back");
    aim("Scope");
    expect(same_look(game_kept.to, STOCK) && !atomic_load(&bow_want), "the scope: the game's, framing or not");
    aim("Drawn");
    aim("ThrowMaterial");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)), "a material thrown (Sub): the place, as before");
    atomic_store(&game_kept.mode, MODE_CENTER);
    aim("UseBow");
    expect(same_look(game_kept.to, STOCK) && !atomic_load(&bow_want), "another place: aiming the game's");
    aim("Drawn");
}

/* the Sub slot asked only when it can matter: not at the game's own place, in a menu, in an event, nor while his main
   action is special (a throw, a climb); a Sub slot that does not answer: the game's camera (fails closed) */
static void test_sub_guarded(void) {
    fake_game();
    play("Walk");
    int before = sub_reads;
    play("Throw");
    play("Climb");
    play("WallJump");
    expect(sub_reads == before, "a throw, a climb and its moves: no Sub read");
    yield_until = 0;
    play("Walk");
    event_on = 1;
    before = sub_reads;
    play("Walk");
    expect(sub_reads == before && same_look(game_kept.to, STOCK), "an event: the game's, no Sub read");
    event_on = 0;
    atomic_store(&menu_open, 1);
    play("Walk");
    atomic_store(&menu_open, 0);
    atomic_store(&game_kept.mode, MODE_STOCK);
    play("Walk");
    expect(sub_reads == before, "a menu, the game's own place: no Sub read");
    atomic_store(&game_kept.mode, MODE_SHOULDER);
    play("Walk");
    expect(sub_reads == before + 1 && same_look(game_kept.to, preset(MODE_SHOULDER)), "walking again: one a frame");
    sub_fails = 1;
    logged[0] = 0;
    play("Walk");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == GUARD_SECS, "no answer: the game's camera at once");
    expect(strstr(logged, "Link's action unknown") != NULL, "and why logged");
    sub_fails = 0;
    play("Walk");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)), "answering again: the place");
}

/* the paraglider and an ability through the frame: each yields as a climb does (the game's framing at the place's ease,
   held one ease, the stick the game's, eased back after YIELD_NS with the place kept); falling, skydiving, diving
   keep the place; a yield ends a bow framing (its field of view the game's again) */
static void test_glide_ability_frames(void) {
    uint32_t bow_off = 0;
    fake_game();
    play("Fall");
    play("Glide");
    play("AirDive");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && guard_why[0] == 0, "falling, skydiving: the place");
    play("ParasailGlide");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "the paraglider: the game's, eased");
    expect(atomic_load(&cam_special) && strstr(logged, "camera: the game's for ParasailGlide") != NULL, "logged");
    const uint64_t t0 = game_kept.t0;
    play("ParasailGlide");
    play("Fall"); /* closed a moment */
    play("ParasailGlide");
    expect(game_kept.t0 == t0 && same_look(game_kept.to, STOCK), "held: one ease");
    yield_until = 1;
    play("Walk"); /* landed, its 0.5 s gone */
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.secs == PANEL[2], "eased back to the shoulder");
    expect(
        atomic_load(&game_kept.mode) == MODE_SHOULDER && !atomic_load(&cam_special),
        "the place kept, the stick back"
    );
    bow_native = &bow_off;
    aim("UseBow");
    expect(atomic_load(&bow_want), "aiming framed (follow_cam_bow off)");
    aim("UseSpecialPower");
    expect(
        !atomic_load(&bow_want) && same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2],
        "an ability: yields"
    );
    expect(strstr(logged, "camera: the game's for UseSpecialPower") != NULL, "logged");
    aim("UseSpecialPower");
    aim("Drawn"); /* let go of what Ultrahand held */
    expect(same_look(game_kept.to, STOCK), "held 0.5 s after");
    yield_until = 1;
    aim("Drawn");
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.secs == PANEL[2], "then eased back");
}

/* the hook with the look at the game's own (a yield done): the game's eye, look-at point, camera and field of view left
   exactly as the game wrote them */
static void test_yield_hook(void) {
    static uint8_t cam_mem[0x100] __attribute__((aligned(8)));
    static uint8_t ctl_mem[0x200] __attribute__((aligned(8)));
    static _Atomic uint64_t vr_cam;
    fake_game();
    game_kept.from = game_kept.to = STOCK;
    atomic_store(&vr_cam, (uint64_t)(uintptr_t)cam_mem);
    game_cam = &vr_cam;
    ZNContext c = {0};
    c.x[19] = (uint64_t)(uintptr_t)ctl_mem;
    c.x[20] = (uint64_t)(uintptr_t)cam_mem;
    const double game_pose[6] = {1, 2.5, -4, 1, 1.6, 0};
    const float fov = 0.9F;
    memcpy(ctl_mem + CONTROLLER_FOV, &fov, sizeof fov);
    memset(cam_mem, 0x5a, sizeof cam_mem);
    for (int i = 0; i < 6; i++) {
        zn_set_q_d(&c, EYE_AT_REGS[i], game_pose[i]);
    }
    const ZNContext before = c;
    uint8_t cam_before[sizeof cam_mem];
    memcpy(cam_before, cam_mem, sizeof cam_mem);
    for (int i = 0; i < 5; i++) {
        camera(&c);
    }
    float fov_after = 0;
    memcpy(&fov_after, ctl_mem + CONTROLLER_FOV, sizeof fov_after);
    expect(memcmp(&c, &before, sizeof c) == 0, "the game's registers untouched");
    expect(memcmp(cam_mem, cam_before, sizeof cam_mem) == 0 && fov_after == fov, "its camera and field of view too");
    expect(game_kept.seen_at != 0, "the update seen (kept for the rays), nothing written");
    game_cam = NULL;
}

/* Each place's field of view: the game's camera (a climb, a throw, switched off) takes it back with the place, never
   the place's (the game's own place's either), eased as the place is; back after it, the place's again. The game's own
   place with degrees of its own asks for the game's camera as the others do; with none, nothing asked (as before). */
static void test_fov_frames(void) {
    double fovs[MODES] = {5, 0, 10, 0}; /* the game's own place +5, the shoulder +10 */
    fake_game();
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = &fovs[i];
    }
    play("Walk");
    expect(game_kept.to.fov == 10, "walking: the shoulder's +10");
    play("Climb");
    expect(
        same_look(game_kept.to, STOCK) && game_kept.to.fov == 0 && game_kept.secs == PANEL[2],
        "a climb: the game's"
    );
    yield_until = 1;
    play("Walk");
    expect(game_kept.to.fov == 10 && game_kept.secs == PANEL[2], "after it: eased back to the shoulder's +10");
    play("Throw");
    expect(game_kept.to.fov == 0 && game_kept.secs == GUARD_SECS, "a throw: the game's at once");
    atomic_store(&game_kept.mode, MODE_STOCK);
    asks = 0;
    play("Walk");
    expect(same_look(game_kept.to, (Look){1, 0, 5}) && asks > 0, "the game's own place +5: asked as the others");
    play("ClimbLadder");
    expect(
        same_look(game_kept.to, STOCK) && strstr(logged, "the game's for ClimbLadder") != NULL,
        "a ladder: the game's"
    );
    yield_until = 1;
    play("Walk");
    expect(same_look(game_kept.to, (Look){1, 0, 5}), "and its +5 back");
    game_on = 0;
    play("Walk");
    expect(same_look(game_kept.to, STOCK), "switched off: the game's");
    game_on = 1;
    fovs[MODE_STOCK] = 0;
    asks = 0;
    play("Climb");
    expect(same_look(game_kept.to, STOCK) && asks == 0, "the game's own place with none: nothing asked, as before");
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = NULL;
    }
}

/* each place's degrees through the paraglider, an ability and the scope: the game's own field of view with the game's
   framing (a yield at the place's ease, the scope at once), the place's degrees back after; the game's own place with
   degrees of its own yields as the others do, and a menu holds it */
static void test_fov_yields(void) {
    double fovs[MODES] = {5, 0, 10, 0}; /* the game's own place +5, the shoulder +10 */
    fake_game();
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = &fovs[i];
    }
    play("Walk");
    play("ParasailGlide");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "the paraglider: the game's own view, eased");
    yield_until = 1;
    play("Walk");
    expect(game_kept.to.fov == 10 && game_kept.secs == PANEL[2], "landed: the shoulder's +10 eased back");
    aim("UseSpecialPower");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "an ability: the game's own view, eased");
    yield_until = 1;
    aim("Drawn");
    expect(game_kept.to.fov == 10, "done: the +10 back");
    aim("Scope");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == GUARD_SECS, "the scope: the game's own at once");
    aim("Drawn");
    atomic_store(&game_kept.mode, MODE_STOCK);
    play("Walk");
    play("ParasailGlide");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "the game's own place +5: yields too");
    yield_until = 1;
    play("Walk");
    expect(same_look(game_kept.to, (Look){1, 0, 5}), "its +5 back");
    atomic_store(&menu_open, 1);
    play("ParasailGlide");
    expect(same_look(game_kept.to, (Look){1, 0, 5}) && atomic_load(&cam_special), "a menu: held as it is");
    atomic_store(&menu_open, 0);
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = NULL;
    }
}

/* the frame and the hook together: the game's camera memory, its controller, Link's eye as the game placed it */
static uint8_t hook_cam[0x100] __attribute__((aligned(8)));
static uint8_t hook_ctl[0x200] __attribute__((aligned(8)));
static _Atomic uint64_t hook_word;
static const double GAME_POSE[6] = {1, 2.5, -4, 1, 1.6, 0}; /* eye, look-at point */

static float ctl_fov(void) {
    float f = 0;
    memcpy(&f, hook_ctl + CONTROLLER_FOV, sizeof f);
    return f;
}

/* n camera updates at 20 Hz, the ease done this far (0..1); 1 when the hook left the game's eye as it placed it */
static int hook_run(ZNContext *c, double done, int n) {
    int untouched = 1;
    for (int i = 0; i < n; i++) {
        for (int r = 0; r < 6; r++) {
            zn_set_q_d(c, EYE_AT_REGS[r], GAME_POSE[r]);
        }
        const uint64_t now = zn_now_ns();
        game_kept.t0 = now - (uint64_t)(done * game_kept.secs * 1e9);
        game_kept.used_at = now - ZN_MS(50);
        camera(c);
        for (int r = 0; r < 6; r++) {
            untouched &= zn_q_d(c, EYE_AT_REGS[r]) == GAME_POSE[r];
        }
    }
    return untouched;
}

/* The shoulder's +10 on the game's 50, written once (the field keeps ours): the paraglider eases the degrees out with
   the distance, the field exactly the game's own at the end, the game's eye untouched, nothing written after; landed,
   the +10 eased back in */
static void test_fov_yield_hook(void) {
    double fovs[MODES] = {0, 0, 10, 0};
    const float own = (float)(50 * DEG);
    fake_game();
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = &fovs[i];
    }
    atomic_store(&hook_word, (uint64_t)(uintptr_t)hook_cam);
    game_cam = &hook_word;
    ZNContext c = {0};
    c.x[19] = (uint64_t)(uintptr_t)hook_ctl;
    c.x[20] = (uint64_t)(uintptr_t)hook_cam;
    memcpy(hook_ctl + CONTROLLER_FOV, &own, sizeof own);
    play("Walk");
    (void)hook_run(&c, 1, 5);
    expect(fabs((double)ctl_fov() - (60 * DEG)) < 5e-5, "walking: the shoulder's +10 shown");
    play("ParasailGlide");
    (void)hook_run(&c, 0.5, 1);
    expect(ctl_fov() > (float)(51 * DEG) && ctl_fov() < (float)(59 * DEG), "the paraglider: half way, half of it");
    expect(hook_run(&c, 1, 2) && fov_is(ctl_fov(), own), "eased: the game's eye and its own 50 exactly");
    expect(game_kept.view.wrote == 0 && hook_run(&c, 1, 3) && fov_is(ctl_fov(), own), "nothing written after");
    yield_until = 1;
    play("Walk");
    (void)hook_run(&c, 1, 5);
    expect(fabs((double)ctl_fov() - (60 * DEG)) < 5e-5, "landed: the +10 again");
    game_cam = NULL;
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = NULL;
    }
}

/* lines posted to the loader (a "value" command would change a saved field of view) */
static int posted;

static void fake_post(const char *line) {
    (void)line;
    posted++;
}

/* a raised shield's actions as the game's own ActionVerb values (docs/reference/enums.md; the fake's VERB_WORDS are
   1000 + i): LockOnWait 65, LockOnMove 66, Strafe 3, Strafe2 275 (the ZL stance), GuardKeep 248, InterruptGuard 160,
   InterruptGuardJustRepelled 164, InterruptGuardBreak 162, Parry 120 */
static const int RAISED[] = {65, 66, 3, 275, 248, 160, 164, 162, 120};

/* one frame with these values in the Main and Sub slots */
static void act(int main_verb, int sub_verb) {
    fake_verb = main_verb;
    fake_sub = sub_verb;
    frame();
}

/* shield surfing through the frame, as a climb: a raised shield in either slot keeps the place (no ease, nothing handed
   over); a surf eases to the game's distance and field of view at the place's ease, the stick the game's, held
   through a jump on the shield (one ease), eased back after its 0.5 s to the place chosen with its saved degrees
   (nothing posted); a raised shield after a surf holds the game's camera only that 0.5 s; only the six nodes asked */
static void test_surf_frames(void) {
    double fovs[MODES] = {0, 0, 10, 0}; /* the shoulder +10 */
    fake_game();
    game_host.post = fake_post;
    posted = asks = 0;
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = &fovs[i];
    }
    play("Walk");
    const uint64_t walking = game_kept.t0;
    for (size_t i = 0; i < sizeof RAISED / sizeof RAISED[0]; i++) {
        act(RAISED[i], 57);
        act(1, RAISED[i]);
    }
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.t0 == walking, "blocking: the place, no ease");
    expect(guard_why[0] == 0 && !atomic_load(&cam_special) && strstr(logged, "camera:") == NULL, "nothing handed over");
    play("Surf");
    expect(same_look(game_kept.to, STOCK) && game_kept.secs == PANEL[2], "a surf: the game's framing, at the ease");
    expect(game_kept.to.fov == 0, "its field of view the game's");
    expect(atomic_load(&cam_special) && strstr(logged, "camera: the game's for Surf") != NULL, "logged, the stick");
    const uint64_t t0 = game_kept.t0;
    play("Surf");
    play("Jump"); /* off a bump: ordinary a moment */
    play("Fall");
    play("Surf");
    act(RAISED[5], 57); /* landed off it with a blow guarded */
    expect(game_kept.t0 == t0 && same_look(game_kept.to, STOCK), "held: one ease, a jump the surf's");
    expect(strstr(logged, "back to") == NULL, "no hand-back while held");
    yield_until = 1; /* its 0.5 s gone */
    act(RAISED[5], 57);
    expect(same_look(game_kept.to, preset(MODE_SHOULDER)) && game_kept.secs == PANEL[2], "eased back to the shoulder");
    expect(game_kept.to.fov == 10 && fovs[MODE_SHOULDER] == 10 && posted == 0, "with its +10, the saved value kept");
    expect(strstr(logged, "camera: back to shoulder") != NULL && !atomic_load(&cam_special), "logged, the stick back");
    expect(atomic_load(&game_kept.mode) == MODE_SHOULDER, "the place chosen never changed");
    int allowed = 0;
    for (int i = 0; i < asks; i++) {
        int ok = strcmp(asked[i], "QueryBSAGetActionVerb") == 0 || strcmp(asked[i], "QueryPhysicsRayCastEntity") == 0;
        for (size_t j = 0; j < sizeof SPECIAL_QUERIES / sizeof SPECIAL_QUERIES[0]; j++) {
            ok |= strcmp(asked[i], SPECIAL_QUERIES[j][0]) == 0;
        }
        allowed += ok;
    }
    expect(asks > 0 && allowed == asks, "no node but the six (the surf: Link's action, read already)");
    game_host.post = NULL;
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = NULL;
    }
}

/* The hook through a shield surf, the shoulder's +10 on the game's 50: half way in half of each; then the game's eye
   and its own 50 exactly, nothing written, its own view while surfing (58) left as it wrote it; off the shield the
   shoulder's distance and +10 on the game's own eased back in, the saved +10 unchanged */
static void test_surf_hook(void) {
    double fovs[MODES] = {0, 0, 10, 0};
    const float own = (float)(50 * DEG);
    const float surfing = (float)(58 * DEG);
    fake_game();
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = &fovs[i];
    }
    atomic_store(&hook_word, (uint64_t)(uintptr_t)hook_cam);
    game_cam = &hook_word;
    ZNContext c = {0};
    c.x[19] = (uint64_t)(uintptr_t)hook_ctl;
    c.x[20] = (uint64_t)(uintptr_t)hook_cam;
    memcpy(hook_ctl + CONTROLLER_FOV, &own, sizeof own);
    play("Walk");
    const int placed_eye = !hook_run(&c, 1, 5);
    expect(placed_eye && fabs((double)ctl_fov() - (60 * DEG)) < 5e-5, "walking: the shoulder's eye and +10");
    play("Surf");
    expect(!hook_run(&c, 0.5, 1), "on the shield, half way: the eye still partly the shoulder's");
    expect(ctl_fov() > (float)(51 * DEG) && ctl_fov() < (float)(59 * DEG), "and half of the +10");
    expect(hook_run(&c, 1, 2) && fov_is(ctl_fov(), own), "eased: the game's eye and its own 50 exactly");
    memcpy(hook_ctl + CONTROLLER_FOV, &surfing, sizeof surfing); /* the game's own view while it surfs */
    play("Surf");
    expect(hook_run(&c, 1, 3) && fov_is(ctl_fov(), surfing), "the game's eye, its own 58 as it wrote it");
    expect(game_kept.view.wrote == 0, "nothing of ours written");
    memcpy(hook_ctl + CONTROLLER_FOV, &own, sizeof own); /* its 50 again */
    yield_until = 1;
    play("Walk");
    expect(!hook_run(&c, 0.5, 1), "off it, half way: the eye going back to the shoulder");
    expect(ctl_fov() > (float)(51 * DEG) && ctl_fov() < (float)(59 * DEG), "and half of the +10 again");
    (void)hook_run(&c, 1, 5);
    expect(fabs((double)ctl_fov() - (60 * DEG)) < 5e-5 && fovs[MODE_SHOULDER] == 10, "back: +10 on 50, saved kept");
    game_cam = NULL;
    for (int i = 0; i < MODES; i++) {
        v_fov[i] = NULL;
    }
}

int main(void) {
    test_play_frames();
    test_climb_frames();
    test_bow_frames();
    test_sub_guarded();
    test_glide_ability_frames();
    test_yield_hook();
    test_fov_frames();
    test_fov_yields();
    test_fov_yield_hook();
    test_surf_frames();
    test_surf_hook();
    zn_host = NULL;
    (void)printf("%s\n", failed ? "failed" : "all passed");
    return failed != 0;
}
