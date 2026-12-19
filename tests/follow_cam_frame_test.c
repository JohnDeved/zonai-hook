/* mods/follow_cam.c's frame against a fake game (its source included; the SDK's queries answered as scripted): normal
   play keeps the place (walking, a clamber or a dash up while walking), a climb eases to the game's framing and holds
   it through its moves, eases back after it, the place chosen kept; a throw still the game's at once, a menu still
   holding the camera, only the six nodes seen live in play asked for. The parts that need no frame:
   tests/follow_cam_test.c. */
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

/* the frame against a fake game: the SDK's queries answered as scripted (Link's action fake_verb, nothing else
   special), each node asked for recorded */
static int fake_verb;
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
    return k && param && v >= 0;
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
    *v = 0; /* no event, lock-on, Purah Pad, pointer; a ray hits nothing */
    return k && param;
}

static int fake_get_int(const ZNNode *k, const char *param, int *v) {
    *v = fake_verb;
    return k && strcmp(param, "ActionVerb") == 0;
}

static int fake_get_float(const ZNNode *k, const char *param, float *v) {
    *v = 0;
    return k && param;
}

static void fake_end(ZNNode *k) {
    (void)k;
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

/* one frame of the game with Link's action named (not one of VERB_WORDS: walking) */
static void play(const char *action) {
    fake_verb = verb_value(action);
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
    climb_until = 0;
    guard_why = guard_logged = "";
    logged[0] = 0;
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
    climb_until = 1; /* its 0.5 s gone */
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

int main(void) {
    test_play_frames();
    test_climb_frames();
    zn_host = NULL;
    (void)printf("%s\n", failed ? "failed" : "all passed");
    return failed != 0;
}
