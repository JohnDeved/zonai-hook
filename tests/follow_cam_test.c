/* mods/follow_cam.c's parts that need no game, its source included: the binding's file (hold, chords, refusals), a
   chord's reads, holding Select (a tap given to the game late, a quick second press its own, one cycle a hold and none
   while held, Plus or a menu cancelling, a press from before left alone), the ease (a new one from where the camera
   is), placing the camera (closer on the line, farther and sideways only as far as clear, the game's when out of
   range), bow aiming framed (the reticle's line kept, the field of view held, a zoom the game's, eased out). */
#include "../mods/follow_cam.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, tested */

const ZNHost *zn_host; /* the library's (src/lib/module.c): a fake log's in the tests that log */

static int failures;

static void expect(int ok, const char *what) {
    if (!ok) {
        (void)fprintf(stderr, "FAIL %s\n", what);
        failures++;
    }
}

static void test_parse(void) {
    uint64_t m = 0;
    char why[LINE];
    char name[LINE];
    const uint64_t chord = ZN_BUTTON_STICK_R | ZN_BUTTON_DOWN;
    expect(bind_parse(" RStick + Down\n", &m, why, sizeof why) && m == chord, "rstick+down");
    expect(bind_parse("Hold", &m, why, sizeof why) && m == HOLD_BIT, "hold");
    expect(bind_parse("zl+up", &m, why, sizeof why) && m == (ZN_BUTTON_ZL | ZN_BUTTON_UP), "zl+up");
    expect(bind_parse("none", &m, why, sizeof why) && m == 0, "none");
    expect(!bind_parse("hold+down", &m, why, sizeof why), "hold goes alone");
    expect(!bind_parse("minus+down", &m, why, sizeof why), "minus refused in a chord");
    expect(!bind_parse("plus+minus", &m, why, sizeof why), "stowed_gear's refused");
    expect(!bind_parse("lstick+rstick", &m, why, sizeof why), "upstream's refused");
    expect(!bind_parse("down", &m, why, sizeof why), "one button refused");
    expect(!bind_parse("rstick+start", &m, why, sizeof why), "an unknown name refused");
    expect(!bind_parse("rstick++down", &m, why, sizeof why), "an empty name refused");
    bind_name(chord, name, sizeof name);
    expect(strcmp(name, "rstick+down") == 0, "a chord's name");
    bind_name(HOLD_BIT, name, sizeof name);
    expect(strncmp(name, "hold Select", 11) == 0, "the default: hold Select");
}

static void test_chord(void) {
    Bind b = {0};
    const uint64_t m = ZN_BUTTON_STICK_R | ZN_BUTTON_DOWN;
    const uint64_t ms = ZN_MS(1);
    expect(!bind_read(&b, ZN_BUTTON_STICK_R, m, 0) && b.waiting == ZN_BUTTON_STICK_R, "the first waits");
    expect(bind_read(&b, m, m, 40 * ms) && b.held == m && !b.waiting, "both: pressed");
    expect(!bind_read(&b, ZN_BUTTON_DOWN, m, 60 * ms) && b.held == ZN_BUTTON_DOWN, "held back till let go");
    expect(!bind_read(&b, 0, m, 90 * ms) && !b.held && !b.owed, "let go");
    expect(!bind_read(&b, ZN_BUTTON_DOWN, m, 200 * ms) && b.waiting == ZN_BUTTON_DOWN, "a tap waits");
    expect(!bind_read(&b, 0, m, 230 * ms) && b.owed == ZN_BUTTON_DOWN, "the tap owed to the game");
    expect(!bind_read(&b, 0, m, 320 * ms) && !b.owed, "paid");
    (void)bind_read(&b, ZN_BUTTON_STICK_R, m, 400 * ms);
    expect(!bind_read(&b, ZN_BUTTON_STICK_R, m, 490 * ms) && !b.waiting, "held alone: the game's after the wait");
    expect(!bind_read(&b, m, m, 500 * ms) && b.waiting == ZN_BUTTON_DOWN, "the second after the game had the first");
    expect(!bind_read(&b, m, m, 600 * ms) && !b.waiting && !b.held, "no press: both the game's");
}

/* holding Select: reads in order, each with what follow_cam_select answers and what the game then gets */
typedef struct {
    int ms;      /* when */
    int buttons; /* 1 Minus, 2 Plus */
    int active;  /* the game has the input, no menu or map up */
    int cycles;  /* the read's answer */
    int game;    /* Minus as the game gets it */
} HoldStep;

static void hold_steps(const char *what, const HoldStep *s, size_t n) {
    Hold h = {0};
    for (size_t i = 0; i < n; i++) {
        const uint64_t raw = ((s[i].buttons & 1) ? ZN_BUTTON_MINUS : 0) | ((s[i].buttons & 2) ? ZN_BUTTON_PLUS : 0);
        uint64_t hide = 0;
        uint64_t give = 0;
        const int cycles = hold_step(&h, raw, s[i].active, ZN_MS(s[i].ms), &hide, &give);
        const int game = (((raw & ~hide) | give) & ZN_BUTTON_MINUS) != 0;
        if (cycles != s[i].cycles || game != s[i].game) {
            (void)fprintf(stderr, "FAIL %s, at %d ms: cycles %d, the game's Minus %d\n", what, s[i].ms, cycles, game);
            failures++;
        }
    }
}

static const HoldStep TAPS[] = {
    {1000, 1, 1, 0, 0}, /* a press: kept from the game, maybe a hold */
    {1150, 1, 1, 0, 0},
    {1200, 0, 1, 0, 1}, /* let go early: the game gets its press now */
    {1260, 0, 1, 0, 1}, /* for 70 ms */
    {1280, 0, 1, 0, 0},
    {1300, 1, 1, 0, 0}, /* a second press */
    {1350, 0, 1, 0, 1}, /* its own press */
    {1380, 1, 1, 0, 0}, /* a third before that one's end: ends it, the game sees Minus up between */
    {1420, 0, 1, 0, 1}, /* its own press too */
};

static const HoldStep HOLDS[] = {
    {0, 1, 1, 0, 0},   /* a press */
    {200, 1, 1, 0, 0}, /* not yet a hold */
    {400, 1, 1, 1, 0}, /* a hold: one cycle, Minus not the game's */
    {800, 1, 1, 0, 0}, /* held on: no more */
    {3000, 1, 1, 0, 0},
    {3100, 0, 1, 0, 0}, /* let go: no press for the game */
    {3200, 1, 1, 0, 0}, /* held again */
    {3600, 1, 1, 1, 0}, /* the next cycle */
    {3700, 0, 1, 0, 0},
};

static const HoldStep CANCELS[] = {
    {0, 1, 1, 0, 0},    /* a press */
    {150, 3, 1, 0, 1},  /* Plus too (the chord, further apart than stowed_gear takes): no hold, Minus the game's */
    {900, 3, 1, 0, 1},  /* no cycle however long */
    {1000, 0, 1, 0, 0}, /* let go: nothing owed */
    {1100, 3, 1, 0, 1}, /* pressed with Plus held: the game's */
    {1200, 0, 1, 0, 0},
    {1300, 1, 0, 0, 1}, /* a menu or the map up: the game's at once */
    {2000, 1, 0, 0, 1}, /* and no cycle */
    {2100, 0, 1, 0, 0},
    {2200, 1, 1, 0, 0}, /* a press, then a menu opening: the game's from then */
    {2300, 1, 0, 0, 1},
    {2900, 1, 1, 0, 1}, /* the menu gone, still the same press: no cycle */
    {3000, 0, 1, 0, 0},
    {3100, 1, 0, 0, 1}, /* down while follow_cam was not active (a load, a reload) ... */
    {3200, 1, 1, 0, 1}, /* ... stays the game's */
    {3700, 1, 1, 0, 1},
};

static void test_hold(void) {
    hold_steps("taps", TAPS, sizeof TAPS / sizeof TAPS[0]);
    hold_steps("holds", HOLDS, sizeof HOLDS / sizeof HOLDS[0]);
    hold_steps("cancels", CANCELS, sizeof CANCELS / sizeof CANCELS[0]);
    Hold h = {0};
    int cycles = 0;
    for (uint64_t t = 0; t <= 5000; t += 16) { /* a 5 s hold at 60 reads a second */
        uint64_t hide = 0;
        uint64_t give = 0;
        cycles += hold_step(&h, ZN_BUTTON_MINUS, 1, ZN_MS(t), &hide, &give);
        expect(hide == ZN_BUTTON_MINUS && !give, "a hold: Minus never the game's");
    }
    expect(cycles == 1, "a 5 s hold: one cycle");
}

static void test_select_idle(void) {
    const uint64_t ms = ZN_MS(1);
    expect(select_idle(1, 1, 0, 10 * ms)[0] == 0, "playing: live");
    expect(select_idle(0, 1, 0, 10 * ms)[0] != 0, "the switch off: the game's");
    expect(select_idle(1, 0, 0, 10 * ms)[0] != 0, "upstream's settings: the game's");
    expect(select_idle(1, 1, 1, 10 * ms)[0] != 0, "the pause menu: the game's");
    expect(select_idle(1, 1, 0, 250 * ms)[0] != 0, "no camera update for 0.25 s (the map, a load): the game's");
    expect(select_idle(1, 1, 0, UINT64_MAX)[0] != 0, "never a camera update: the game's");
}

/* the presets with the panel's defaults: the shoulder nearer than centred, the same sideways as before */
static void test_presets(void) {
    const double near_x = 0.38;
    const double close_x = 0.6;
    const double far_x = 1.5;
    const double right = 0.55;
    v_near = &near_x;
    v_close = &close_x;
    v_far = &far_x;
    v_shoulder = &right;
    const Look shoulder = preset(MODE_SHOULDER);
    const Look center = preset(MODE_CENTER);
    expect(shoulder.scale < center.scale - 0.15 && fabs(shoulder.scale - 0.38) < 1e-9, "the shoulder nearer: 0.38x");
    expect(fabs(shoulder.shift - 0.55) < 1e-9 && center.shift == 0, "the shoulder's shift as it was, centred none");
    expect(fabs(center.scale - 0.6) < 1e-9 && fabs(preset(MODE_FAR).scale - 1.5) < 1e-9, "the others as they were");
    expect(same_look(preset(MODE_STOCK), STOCK), "stock untouched");
    const Sight g = {zn_v3(0, 2, -6.5), zn_v3(0, 2, 0), zn_v3(0, 2, 0)};
    double e[3];
    double a[3];
    expect(place(&g, shoulder, 1, 1, e, a) && fabs(e[2] + 2.47) < 1e-9, "6.5 m: the shoulder 2.47 m back");
    v_near = v_close = v_far = v_shoulder = NULL;
}

/* Link's actions that give the camera back: aiming, throwing, scoping, abilities; not his ZL stance (a raised shield)
 */
static void test_verbs(void) {
    int lock_on = 0;
    int bow = 0;
    int ability = 0;
    char w[24];
    int words = 0;
    for (int i = 0; word_at(VERB_WORDS, i, w, sizeof w); i++, words++) {
        lock_on += strstr(w, "LockOn") != NULL;
        bow += strcmp(w, "UseBow") == 0 || strcmp(w, "DrawnBow") == 0;
        ability += strcmp(w, "UseSpecialPower") == 0 || strcmp(w, "Scope") == 0;
    }
    expect(words == VERBS, "every special action named");
    expect(lock_on == 0, "Link's lock-on stance (ZL, a raised shield) not special: the camera's lock-on flag decides");
    expect(bow == 2 && ability == 2, "the bow, abilities and the scope still special");
    expect(strcmp(SPECIAL_QUERIES[1][0], "QueryGenericIsGameCameraLockOn") == 0, "lock-on: the camera's own flag");
    char sub[4][24];
    for (int i = 0; i < 4; i++) {
        (void)word_at(VERB_WORDS, i, sub[i], sizeof sub[i]);
    }
    expect(SUB_TO == 4 && strcmp(sub[0], "Scope") == 0 && strcmp(sub[1], "UseBow") == 0, "the Sub slot's: scope, bow");
    expect(strcmp(sub[2], "DrawnBow") == 0 && SUB_SLOT == 1, "and the Sub slot is 1 (Main 0, Sub 1, SP...)");
    expect(
        ABILITY == 3 && strcmp(sub[ABILITY], "UseSpecialPower") == 0,
        "his abilities: the Sub slot's UseSpecialPower"
    );
}

/* an ActionVerb value's name among the first n of VERB_WORDS: the Sub slot's only its bow and scope */
static void test_verb_in(void) {
    for (int i = 0; i < VERBS; i++) {
        (void)word_at(VERB_WORDS, i, verb_names[i], sizeof verb_names[i]);
        verbs[i] = 1000 + i;
    }
    expect(strcmp(verb_in(1001, VERBS), "UseBow") == 0 && strcmp(verb_in(1001, SUB_TO), "UseBow") == 0, "the bow");
    expect(strcmp(verb_in(1000, SUB_TO), "Scope") == 0, "the scope");
    expect(strcmp(verb_in(1004, VERBS), "Throw") == 0 && verb_in(1004, SUB_TO)[0] == 0, "a throw: Main's, not Sub's");
    expect(strcmp(verb_in(1003, SUB_TO), "UseSpecialPower") == 0, "an ability in the Sub slot: named (a yield)");
    expect(verb_in(1006, SUB_TO)[0] == 0, "a material thrown (ThrowMaterial, Sub): not one of the Sub slot's taken");
    expect(verb_in(57, VERBS)[0] == 0 && verb_in(-1, VERBS)[0] == 0 && verb_in(0, SUB_TO)[0] == 0, "Drawn, none: ''");
    for (int i = 0; i < VERBS; i++) {
        verbs[i] = -1;
    }
    expect(verb_in(-1, VERBS)[0] == 0, "values not known: nothing matches -1");
}

/* the game's ActionVerb members (docs/reference/enums.md, made from its data) into line (n bytes): 1, or 0 not read */
static int action_verbs(char *line, size_t n) {
    char path[512];
    (void)snprintf(
        path,
        sizeof path,
        "%.*s../docs/reference/enums.md",
        (int)(strrchr(__FILE__, '/') + 1 - __FILE__),
        __FILE__
    );
    FILE *f = fopen(path, "r");
    int in = 0;
    int got = 0;
    while (!got && f && fgets(line, (int)n, f)) {
        got = in && line[0] == '`'; /* the section's values */
        in = in || strcmp(line, "## ActionVerb\n") == 0;
    }
    if (f) {
        (void)fclose(f);
    }
    return got;
}

/* every action named is one of the game's (docs/reference/enums.md, made from its data): a name not there would leave
   all of Link's actions unknown in play (the camera then the game's) */
static void test_verbs_documented(void) {
    char line[8192] = "";
    char word[32];
    char want[40];
    const int got = action_verbs(line, sizeof line);
    int found = 0;
    for (int i = 0; got && word_at(VERB_WORDS, i, word, sizeof word); i++) {
        (void)snprintf(want, sizeof want, "`%s` =", word);
        found += strstr(line, want) != NULL;
    }
    expect(found == VERBS, "each of Link's actions named is in the game's ActionVerb");
}

/* VERB_WORDS' own name (its pointer, as action_why answers), or "" for an ordinary action (Walk, Fall, Glide...) */
static const char *verb_named(const char *name) {
    for (int i = 0; i < VERBS; i++) {
        (void)word_at(VERB_WORDS, i, verb_names[i], sizeof verb_names[i]);
    }
    for (int i = 0; i < VERBS; i++) {
        if (strcmp(verb_names[i], name) == 0) {
            return verb_names[i];
        }
    }
    return "";
}

/* climbing: Climb, ClimbLadder, WaterfallClimbing start a yield (the game's camera); WallJump, WallSlip, Clamber,
   DashUp only keep it (alone, as a clamber onto a ledge while walking: not special); YIELD_NS after the last it ends */
static void test_climb_hold(void) {
    const uint64_t s = ZN_S(1);
    const uint64_t ms = ZN_MS(1);
    const char *climb = verb_named("Climb");
    yield_until = 0;
    expect(yield_hold("", 10 * s)[0] == 0 && yield_hold(verb_named("Walk"), 10 * s)[0] == 0, "walking: nothing");
    expect(yield_hold(verb_named("Clamber"), 10 * s)[0] == 0, "a clamber onto a ledge while walking: not special");
    expect(yield_hold(verb_named("DashUp"), 10 * s)[0] == 0, "a dash up a slope: not special");
    expect(yield_hold(verb_named("WallSlip"), 10 * s)[0] == 0 && yield_until == 0, "a slip down a wall: nothing kept");
    expect(yield_hold(climb, 11 * s) == climb, "climbing a wall: the game's camera");
    for (int i = 1; i <= 30; i++) {
        expect(
            yield_hold(climb, (11 * s) + ((uint64_t)i * 33 * ms)) == climb,
            "each frame of the climb: the same reason"
        );
    }
    const uint64_t t = (11 * s) + (990 * ms); /* 30 frames */
    expect(yield_hold(verb_named("WallJump"), t + (100 * ms)) == climb, "a jump off the wall: still the climb's");
    expect(yield_hold(verb_named("Clamber"), t + (200 * ms)) == climb, "a clamber in the climb: still the climb's");
    expect(yield_hold("", t + (600 * ms)) == climb, "mantled, standing: held 0.5 s after the last climbing move");
    expect(yield_hold("", t + (701 * ms))[0] == 0, "then the place again");
    expect(yield_hold(verb_named("Clamber"), t + (800 * ms))[0] == 0, "a clamber after: not a climb again");
    const char *ladder = verb_named("ClimbLadder");
    const char *falls = verb_named("WaterfallClimbing");
    expect(yield_hold(ladder, 20 * s) == ladder && yield_hold(falls, 30 * s) == falls, "a ladder, a waterfall: yields");
    expect(strcmp(yield_hold("an event", (30 * s) + ms), "an event") == 0, "an event while climbing: the event's");
    expect(strcmp(yield_hold("Link's action unknown", (30 * s) + ms), "Link's action unknown") == 0, "unknown: as is");
    const char *thrown = verb_named("Throw");
    expect(yield_hold(thrown, 40 * s) == thrown && yield_hold(verb_named("UseBow"), 40 * s)[0] == 'U', "others as is");
    yield_until = 0;
}

/* the paraglider open (ParasailGlide) and an ability (UseSpecialPower: Ultrahand, Fuse...) yield as a climb does: held
   while they last and YIELD_NS after; ordinary falling, skydiving and diving (Fall, Glide, AirDive: not VERB_WORDS,
   answered "") never start one; a glide into a climb and back one yield */
static void test_glide_ability_hold(void) {
    const uint64_t s = ZN_S(1);
    const uint64_t ms = ZN_MS(1);
    const char *glide = verb_named("ParasailGlide");
    const char *power = verb_named("UseSpecialPower");
    yield_until = 0;
    expect(glide[0] && power[0] && verb_named("Fall")[0] == 0 && verb_named("AirDive")[0] == 0, "named; falls not");
    expect(yield_hold("", 10 * s)[0] == 0, "falling, skydiving, diving (ordinary): the place");
    expect(yield_hold(glide, 11 * s) == glide, "the paraglider open: the game's camera");
    expect(yield_hold(glide, (11 * s) + (500 * ms)) == glide, "held while it is open");
    expect(yield_hold("", (11 * s) + (800 * ms)) == glide, "closed (falling): held 0.5 s");
    expect(yield_hold(glide, (11 * s) + (900 * ms)) == glide, "opened again: no hand-back between");
    expect(yield_hold(verb_named("Climb"), 12 * s) == verb_named("Climb"), "onto a wall: the climb's, one yield");
    expect(yield_hold("", (12 * s) + (400 * ms))[0] != 0, "landed: still held");
    expect(yield_hold("", (12 * s) + (501 * ms))[0] == 0, "then the place");
    expect(yield_hold(power, 20 * s) == power, "Ultrahand or Fuse in use: the game's camera");
    for (int i = 1; i <= 60; i++) {
        expect(yield_hold(power, (20 * s) + ((uint64_t)i * 33 * ms)) == power, "each frame of it: the same reason");
    }
    const uint64_t t = (20 * s) + (1980 * ms); /* 60 frames */
    expect(yield_hold("", t + (499 * ms)) == power && yield_hold("", t + (501 * ms))[0] == 0, "let go: 0.5 s, back");
    yield_until = 0;
}

/* a raised shield's actions (Player.pack: the ZL stance's AI/Player.scheduler.lockonwait and lockonmove, a blow
   guarded, a perfect guard, a guard broken, a parry): none sets Surf */
static const char *const BLOCKING[] = {
    "LockOnWait",
    "LockOnMove",
    "LockOnFrontMove",
    "LockOnBackMove",
    "Strafe",
    "Strafe2",
    "GuardKeep",
    "InterruptGuard",
    "InterruptGuardJustRepelled",
    "InterruptGuardBreak",
    "Parry",
};

/* shield surfing (Surf, AI/Player.scheduler.shieldsurf's Main verb) yields as a climb does: from its first frame, the
   same reason each frame, held through a jump or a fall on the shield (ordinary: "") and YIELD_NS after the last, then
   the place; a raised shield's actions are the game's (docs/reference/enums.md) but not VERB_WORDS: they start none,
   and after a surf keep it no longer than walking would */
static void test_surf_hold(void) {
    const uint64_t s = ZN_S(1);
    const uint64_t ms = ZN_MS(1);
    const char *surf = verb_named("Surf");
    char line[8192] = "";
    char want[40];
    const int got = action_verbs(line, sizeof line);
    yield_until = 0;
    expect(surf[0] != 0 && verb_named("Wakeboarding")[0] == 0, "Surf named (not Wakeboarding)");
    expect(yield_hold(surf, 10 * s) == surf, "on the shield: the game's camera");
    for (int i = 1; i <= 60; i++) {
        expect(yield_hold(surf, (10 * s) + ((uint64_t)i * 33 * ms)) == surf, "each frame of the surf: the same reason");
    }
    const uint64_t t = (10 * s) + (1980 * ms); /* 60 frames */
    expect(yield_hold("", t + (300 * ms)) == surf, "a jump or a fall off the slope (ordinary): still the surf's");
    expect(yield_hold(surf, t + (400 * ms)) == surf, "back on the shield: no hand-back between");
    expect(yield_hold("", t + (899 * ms)) == surf, "off the shield: held 0.5 s after the last");
    expect(yield_hold("", t + (901 * ms))[0] == 0, "then the place again");
    for (size_t i = 0; i < sizeof BLOCKING / sizeof BLOCKING[0]; i++) {
        (void)snprintf(want, sizeof want, "`%s` =", BLOCKING[i]);
        expect(got && strstr(line, want) != NULL, "a raised shield's action: one of the game's ActionVerb");
        expect(verb_named(BLOCKING[i])[0] == 0, "and not one with a camera of its own");
        expect(yield_hold(verb_named(BLOCKING[i]), (20 * s) + (i * ms))[0] == 0, "blocking: the place");
    }
    expect(yield_until == t + (900 * ms), "blocking moved no yield on");
    expect(yield_hold(surf, 30 * s) == surf, "a surf");
    const char *raised = verb_named(BLOCKING[7]);
    expect(yield_hold(raised, (30 * s) + (100 * ms)) == surf, "then a blow guarded: the surf's 0.5 s");
    expect(yield_hold(raised, (30 * s) + (501 * ms))[0] == 0, "and no longer");
    yield_until = 0;
}

/* the camera on a climb: eased to the game's (the place's ease, not the 0.15 s guard), held (one ease, not one a
   frame), eased back from where it is when the climb ends (no snap), the place itself kept */
static void test_climb_ease(void) {
    Kept k = {0};
    const double near_x = 0.38;
    const double right = 0.55;
    const double ease = 0.45;
    const double other = 1;
    v_near = &near_x;
    v_shoulder = &right;
    v_ease = &ease;
    v_close = v_far = &other;
    kept = &k;
    k.from = k.to = preset(MODE_SHOULDER);
    atomic_store(&k.mode, MODE_SHOULDER);
    const uint64_t s = ZN_S(1);
    const uint64_t ms = ZN_MS(1);
    Look to = STOCK;
    double secs = 0;
    expect(frame_plan(0, 2, 0, MODE_SHOULDER, &to, &secs) && same_look(to, STOCK) && secs == 0.45, "climbing: eased");
    ease_to(to, secs, 10 * s);
    const Look mid = look_now((10 * s) + (225 * ms));
    expect(mid.scale > 0.38 && mid.scale < 1 && mid.shift > 0 && mid.shift < 0.55, "half way: no snap");
    for (int i = 1; i < 20; i++) {
        (void)frame_plan(0, 2, 0, MODE_SHOULDER, &to, &secs);
        ease_to(to, secs, (10 * s) + ((uint64_t)i * 33 * ms));
    }
    expect(k.t0 == 10 * s, "held: the one ease, not a new one each frame");
    expect(at_stock(11 * s), "the game's own framing and distance");
    expect(atomic_load(&k.mode) == MODE_SHOULDER, "the place chosen kept");
    expect(frame_plan(0, 0, 0, MODE_SHOULDER, &to, &secs) && fabs(to.scale - 0.38) < 1e-9 && secs == 0.45, "back");
    ease_to(to, secs, 12 * s);
    expect(same_look(look_now(12 * s), STOCK), "from where it is (no snap)");
    expect(same_look(look_now((12 * s) + (450 * ms)), preset(MODE_SHOULDER)), "the shoulder again, eased");
    ease_to(STOCK, 0.45, 13 * s);
    ease_to(preset(MODE_SHOULDER), 0.45, (13 * s) + (200 * ms));
    const Look turned = look_now((13 * s) + (200 * ms));
    expect(turned.scale > 0.38 && turned.scale < 1, "a climb let go half way: eased back from half way");
    expect(frame_plan(0, 1, 0, MODE_SHOULDER, &to, &secs) && secs == GUARD_SECS, "an event: still at once");
    kept = NULL;
    v_near = v_shoulder = v_ease = v_close = v_far = NULL;
}

static void test_ease(void) {
    Kept k = {0};
    kept = &k;
    k.from = k.to = STOCK;
    const uint64_t s = ZN_S(1);
    ease_to((Look){0.6, 0.55, 0}, 1, 10 * s);
    const Look mid = look_now((10 * s) + (s / 2));
    expect(fabs(mid.scale - 0.8) < 1e-9 && fabs(mid.shift - 0.275) < 1e-9, "half way: the middle");
    ease_to((Look){1.5, 0, 0}, 1, (10 * s) + (s / 2));
    expect(same_look(look_now((10 * s) + (s / 2)), mid), "a new ease starts where the camera is");
    expect(same_look(look_now(12 * s), (Look){1.5, 0, 0}), "and ends at its look");
    expect(!at_stock(12 * s), "not stock");
    ease_to(STOCK, 0.15, 12 * s);
    expect(at_stock(13 * s), "back to stock");
    kept = NULL;
}

static void test_place(void) {
    const Sight g = {zn_v3(0, 2, -4), zn_v3(0, 2, 0), zn_v3(0, 2, 0)};
    const Sight near_eye = {zn_v3(0, 2, -0.1), zn_v3(0, 2, 0), zn_v3(0, 2, 0)};
    double e[3];
    double a[3];
    expect(
        place(&g, (Look){0.5, 0, 0}, 1, 1, e, a) && fabs(e[2] + 2) < 1e-9 && fabs(a[2]) < 1e-9,
        "closer, on the line"
    );
    expect(place(&g, (Look){1.5, 0, 0}, 0.5, 1, e, a) && fabs(e[2] + 5) < 1e-9, "farther, half of it clear");
    expect(place(&g, (Look){1, 1, 0}, 1, 1, e, a) && fabs(e[0] + 1) < 1e-9 && fabs(a[0] + 1) < 1e-9, "shifted");
    expect(place(&g, (Look){1, 1, 0}, 1, 0, e, a) && fabs(e[0]) < 1e-9, "a wall at the side: not shifted");
    expect(!place(&near_eye, (Look){0.5, 0, 0}, 1, 1, e, a), "too near: the game's");
    expect(follow(1, 0, 0.01) == 0 && fabs(follow(0, 1, 0.1) - 0.2) < 1e-9, "a wall at once, clear slowly");
}

/* locked on with the distance kept: the eye nearer Link (the pivot), the game's look-at point (the enemy's side) kept
 */
static void test_lock_on(void) {
    const Sight g = {zn_v3(0, 3.3, -6), zn_v3(0, 2, 10), zn_v3(0, 3.3, 0)}; /* behind Link, aiming 10 m past him */
    double e[3] = {0, 0, 0};
    double a[3] = {0, 0, 0};
    expect(place(&g, (Look){0.6, 0, 0}, 1, 1, e, a) && fabs(e[2] + 3.6) < 1e-9, "the eye 0.6x of its way from Link");
    expect(fabs(a[2] - 10) < 1e-9 && fabs(a[1] - 2) < 1e-9, "still aiming where the game aims");
    expect(e[2] < 0, "the camera stays behind Link, not toward the enemy");
    const Sight old = {zn_v3(0, 3.3, -6), zn_v3(0, 2, 10), zn_v3(0, 2, 10)}; /* scaled from the look-at point instead */
    expect(place(&old, (Look){0.6, 0, 0}, 1, 1, e, a) && e[2] > 0, "scaled from the look-at point: in front of Link");
}

/* a menu (inventory, quick-select) holds the camera as it is; closed, nothing eases again (the regression: the game's
   camera for the menu, then the place eased back in) */
static void test_menu_hold(void) {
    Kept k = {0};
    const double near_x = 0.38;
    const double close_x = 0.6;
    const double far_x = 1.5;
    const double right = 0.55;
    const double ease = 0.45;
    v_near = &near_x;
    v_close = &close_x;
    v_far = &far_x;
    v_shoulder = &right;
    v_ease = &ease;
    kept = &k;
    k.from = k.to = STOCK;
    const uint64_t s = ZN_S(1);
    Look to = STOCK;
    double secs = 0;
    expect(frame_plan(0, 0, 0, MODE_SHOULDER, &to, &secs), "playing: the place");
    ease_to(to, secs, 0);
    const Look settled = look_now(1 * s);
    expect(fabs(settled.scale - 0.38) < 1e-9 && fabs(settled.shift - 0.55) < 1e-9, "settled on the shoulder");
    expect(!frame_plan(1, 0, 0, MODE_SHOULDER, &to, &secs), "a menu: nothing eased");
    expect(same_look(look_now(3 * s), settled), "the camera as it was while the menu is up");
    expect(frame_plan(0, 0, 0, MODE_SHOULDER, &to, &secs), "the menu closed: the place again");
    ease_to(to, secs, 4 * s);
    expect(same_look(look_now(4 * s), settled) && k.t0 == 0, "no ease replayed: the pose at once");
    expect(
        frame_plan(0, 1, 0, MODE_SHOULDER, &to, &secs) && same_look(to, STOCK) && secs == GUARD_SECS,
        "an event: stock"
    );
    expect(
        frame_plan(0, 0, 1, MODE_SHOULDER, &to, &secs) && to.shift == 0 && fabs(to.scale - 0.38) < 1e-9,
        "lock-on with the distance kept: no shoulder"
    );
    kept = NULL;
    v_near = v_close = v_far = v_shoulder = v_ease = NULL;
}

static void test_words(void) {
    char w[16];
    uint64_t m = 0;
    char why[LINE];
    expect(word_at(BUTTON_WORDS, 0, w, sizeof w) && strcmp(w, "a") == 0, "the first button");
    expect(word_at(BUTTON_WORDS, 15, w, sizeof w) && strcmp(w, "down") == 0, "the last button");
    expect(!word_at(BUTTON_WORDS, 16, w, sizeof w), "none past the last");
    expect(bind_parse("minus+plus", &m, why, sizeof why) == 0, "minus and plus still refused");
    expect(button_named("down") == ZN_BUTTON_DOWN && button_named("lstick") == ZN_BUTTON_STICK_L, "bits by name");
}

/* the right stick in a finished Select hold: up nearer, down farther, one step a push (free again only near the
   middle), the ends stopping, the stick the game's at once outside the finished hold or with the camera the game's */
static void test_stick_step(void) {
    int armed = 0;
    expect(stick_step(&armed, 0, 25000) == 0 && !armed, "a new hold with the stick up: no step");
    expect(stick_step(&armed, 0, 0) == 0 && armed, "the stick free: armed");
    expect(stick_step(&armed, 0, 15000) == 0 && armed, "inside the dead zone: nothing");
    expect(stick_step(&armed, 0, 25000) == -1 && !armed, "up: a step nearer");
    expect(stick_step(&armed, 0, 32767) == 0, "held up: no repeat");
    expect(stick_step(&armed, 0, 12000) == 0 && !armed, "eased off but not free (hysteresis): not armed");
    expect(stick_step(&armed, 0, 5000) == 0 && armed, "near the middle: armed again");
    expect(stick_step(&armed, 0, -25000) == 1, "down: a step farther");
    (void)stick_step(&armed, 0, 0);
    expect(stick_step(&armed, 30000, 25000) == 0 && armed, "a diagonal: no step (sideways: follow_cam_fov_test.c)");
    expect(step_mode(MODE_STOCK, -1) == MODE_CENTER && step_mode(MODE_CENTER, -1) == MODE_SHOULDER, "nearer in order");
    expect(step_mode(MODE_SHOULDER, -1) == MODE_SHOULDER, "the nearest end stops");
    expect(step_mode(MODE_STOCK, 1) == MODE_FAR && step_mode(MODE_FAR, 1) == MODE_FAR, "farther, the far end stops");
}

/* stick_take on the reads the game gets */
static int take_once(int state, int special_now, int32_t ry, ZNNpad *o) {
    holds[0].state = state;
    atomic_store(&cam_special, special_now);
    o[0] = (ZNNpad){.buttons = ZN_BUTTON_A | RIGHT_STICK_BITS, .rx = 100, .ry = ry};
    return stick_take(0, 1, o);
}

static void test_stick_take(void) {
    ZNNpad o[1];
    atomic_store(&bind_mask, HOLD_BIT);
    holds[0] = (Hold){0};
    expect(take_once(HOLD_DONE, 0, 25000, o) == 0 && o[0].ry == 0, "a new hold with the stick up: kept, no step yet");
    expect(take_once(HOLD_DONE, 0, 0, o) == 0, "back to the middle");
    expect(take_once(HOLD_DONE, 0, 25000, o) == -1, "pushed up: a step nearer");
    expect(o[0].rx == 0 && o[0].ry == 0 && o[0].buttons == ZN_BUTTON_A, "the stick kept from the game, A left alone");
    expect(take_once(HOLD_IDLE, 0, 25000, o) == 0 && o[0].ry == 25000 && o[0].rx == 100, "Select let go: the game's");
    expect((o[0].buttons & RIGHT_STICK_BITS) == RIGHT_STICK_BITS, "its directions too");
    expect(take_once(HOLD_WAIT, 0, 25000, o) == 0 && o[0].ry == 25000, "before the hold is done: the game's");
    expect(take_once(HOLD_PASS, 0, 25000, o) == 0 && o[0].ry == 25000, "a passed press: the game's");
    expect(take_once(HOLD_DONE, 1, 25000, o) == 0 && o[0].ry == 25000, "the camera the game's (aiming...): the game's");
    atomic_store(&bind_mask, 0);
    atomic_store(&cam_special, 0);
    holds[0] = (Hold){0};
}

/* rays to the game's physics only with finite ends and 30 m at most (an event's camera 91 m out was seen live) */
static void test_ray_ok(void) {
    const double bad = nan("");
    expect(ray_ok(zn_v3(0, 2, -4), zn_v3(0, 2, -6)), "a short ray");
    expect(ray_ok(zn_v3(0, 0, 0), zn_v3(0, 0, 30)) && !ray_ok(zn_v3(0, 0, 0), zn_v3(0, 0, 31)), "30 m at most");
    expect(!ray_ok(zn_v3(bad, 0, 0), zn_v3(0, 0, 1)) && !ray_ok(zn_v3(0, 0, 0), zn_v3(0, bad, 1)), "no NaN");
    expect(!ray_ok(zn_v3(0, 0, 0), zn_v3(HUGE_VAL, 0, 0)), "no infinity");
}

/* collision(): no ray at all (nodes is NULL here: one would crash the test) while the camera is the game's or held,
   with old numbers, with numbers out of range (a wall then), or when the look needs none */
static void test_collision_gate(void) {
    Kept k = {0};
    const double far_x = 1.5;
    kept = &k;
    v_far = &far_x;
    const uint64_t now = ZN_S(100);
    k.from = k.to = (Look){1.5, 0, 0};
    const double eye[3] = {0, 2, -6};
    memcpy(k.eye, eye, sizeof eye);
    k.seen_at = now;
    k.clear_out = 0.25;
    k.clear_side = 0.5;
    collision(now, 0);
    expect(k.clear_out == 0.25 && k.clear_side == 0.5, "the game's camera or a menu: no ray, the clearances kept");
    k.seen_at = now - ZN_S(1);
    collision(now, 1);
    expect(k.clear_out == 0.25, "the camera's numbers old: no ray, kept");
    k.seen_at = now;
    k.eye[0] = nan("");
    collision(now, 1);
    expect(k.clear_out == 0 && k.clear_side == 0, "a NaN from the camera: no ray, a wall (no offset)");
    k.eye[0] = 0;
    k.from = k.to = (Look){0.6, 0, 0};
    collision(now, 1);
    expect(k.clear_out == 1 && k.clear_side == 1, "close, centred: no ray needed, clear");
    kept = NULL;
    v_far = NULL;
}

/* the log for the throw test: what follow_cam logged */
static char logged[512];

__attribute__((format(printf, 1, 2))) static void fake_log(const char *fmt, ...) {
    const size_t used = strlen(logged);
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(logged + used, sizeof logged - used, fmt, ap);
    va_end(ap);
}

/* The throw crash (Dec 19, twice, main+0xb5815c NULL+8): Link threw a held stone, his action became Throw, the
   hand-over logged it and ran QueryCameraGetCameraParamater with no owner. The hand-over now runs no game query:
   nodes is NULL here, so any would crash this test. */
static void test_throw_hand_over(void) {
    ZNHost host = {0};
    Kept k = {0};
    host.size = sizeof host;
    host.log = fake_log;
    zn_host = &host;
    kept = &k;
    const char *thrown = verb_named("Throw");
    expect(strcmp(thrown, "Throw") == 0, "Throw");
    guard_logged = "";
    logged[0] = 0;
    hand_over(thrown, 1, MODE_SHOULDER);
    expect(strstr(logged, "camera: the game's for Throw") != NULL, "handed over and logged, no game query");
    zn_host = NULL;
    kept = NULL;
}

/* ordinary bow aiming framed: the eye forward on the game's own line of sight to the shoulder's distance from Link's
   chest, the look-at point the game's (the reticle's ray unchanged); a zoom, first person, a line never that near, a
   line away from Link or numbers not sane: the game's own */
static void test_bow_place(void) {
    const ZNVec3 chest = zn_v3(0, 1.3, 0);
    const Sight aim = {zn_v3(0.4, 1.8, -4), zn_v3(0.4, 1.8, 20), chest}; /* the look-at point far ahead, as a throw's */
    double e[3] = {0, 0, 0};
    expect(bow_place(&aim, 2, e), "ordinary aiming: framed");
    const ZNVec3 eye = zn_v3(e[0], e[1], e[2]);
    expect(
        fabs(zn_v3_len(zn_v3_sub(eye, chest)) - 2) < 1e-9,
        "the eye 2 m from Link's chest (the shoulder's distance)"
    );
    const ZNVec3 ray = zn_v3_norm(zn_v3_sub(aim.at, eye));
    const ZNVec3 game_ray = zn_v3_norm(zn_v3_sub(aim.at, aim.eye));
    expect(zn_v3_len(zn_v3_sub(ray, game_ray)) < 1e-12, "the reticle's ray the game's: same look-at point, same line");
    expect(e[2] > aim.eye.z && e[2] < chest.z, "forward from the game's eye, still behind Link (not past him)");
    expect(
        bow_place(&aim, 5, e) && e[2] == aim.eye.z && e[0] == aim.eye.x,
        "the game's eye nearer: kept (no pull back)"
    );
    const Sight zoom = {zn_v3(0.1, 1.6, 0.1), zn_v3(0.1, 1.6, 20), chest}; /* Bow_Zoom: 0.1 m, first person */
    expect(!bow_place(&zoom, 2, e), "a zoom or first person (the eye within 1 m of Link): the game's");
    const Sight wide = {zn_v3(3, 1.3, -4), zn_v3(3, 1.3, 20), chest};
    expect(!bow_place(&wide, 2, e), "a line never 2 m near Link: the game's");
    const Sight away = {zn_v3(0, 1.3, -4), zn_v3(0, 1.3, -20), chest};
    expect(!bow_place(&away, 2, e), "a line away from Link: the game's (forward only)");
    const Sight bad = {zn_v3(nan(""), 1.8, -4), zn_v3(0.4, 1.8, 20), chest};
    expect(!bow_place(&bad, 2, e), "a NaN: the game's");
    expect(!bow_place(&aim, 0, e) && !bow_place(&aim, 0.5, e), "no shoulder distance before aiming: the game's");
}

/* framed only in the shoulder place, follow_cam_bow off, Link's action UseBow or DrawnBow */
static void test_bow_frame(void) {
    uint32_t off = 0;
    bow_native = NULL;
    expect(!bow_frame(MODE_SHOULDER, "UseBow"), "no switch (an older loader): the game's");
    bow_native = &off;
    expect(bow_frame(MODE_SHOULDER, "UseBow") && bow_frame(MODE_SHOULDER, "DrawnBow"), "the shoulder, off: framed");
    expect(!bow_frame(MODE_CENTER, "UseBow") && !bow_frame(MODE_FAR, "UseBow"), "the other places: the game's");
    expect(!bow_frame(MODE_STOCK, "DrawnBow"), "stock: the game's");
    expect(!bow_frame(MODE_SHOULDER, "Scope") && !bow_frame(MODE_SHOULDER, "Throw"), "scope, throw: the game's");
    expect(!bow_frame(MODE_SHOULDER, "") && !bow_frame(MODE_SHOULDER, "lock-on"), "nothing special, lock-on: not bow");
    off = 1;
    expect(!bow_frame(MODE_SHOULDER, "UseBow"), "follow_cam_bow on (the default): the game's");
    bow_native = NULL;
}

/* the bow tests' game: the camera controller (its field of view at CONTROLLER_FOV), the game's cameras behind Link
   (his chest at 0 1.3 0): following, aiming (its look-at point far ahead, as a throw's), a zoom (first person) */
static uint8_t bow_ctl[0x200] __attribute__((aligned(8)));
static const Sight CHASE = {{0, 2.4, -5}, {0, 1.6, 0}, {0, 1.6, 0}};
static const Sight AIM = {{0.4, 1.8, -4}, {0.4, 1.8, 20}, {0.4, 1.8, 20}};
static const Sight ZOOM = {{0.1, 1.6, 0.1}, {0.1, 1.6, 20}, {0.1, 1.6, 20}};
static const float FOV50 = 0.872665F;
static const float FOV30 = 0.523599F;
static const double SHOULDER_POSE[6] = {0.55, 2.0, -2.0, 0.55, 1.6, 0}; /* 2.04 m from its look-at point */

static void bow_game(ZNHost *host, ZNContext *c) {
    host->size = sizeof *host;
    host->log = fake_log;
    zn_host = host;
    c->x[19] = (uint64_t)(uintptr_t)bow_ctl;
    link_chest = zn_v3(0, 1.3, 0);
    logged[0] = 0;
}

/* one camera update of bow_blend (p2: the shoulder place on g, dx right; NULL: p2 as is): the game's field of view
   written first, then read back */
static float bow_step(ZNContext *c, const Sight *g, float game_fov, double dx, double *p2) {
    float fov = game_fov;
    const double p[6] = {g->eye.x + dx, g->eye.y, g->eye.z, g->at.x + dx, g->at.y, g->at.z};
    if (dx >= 0) {
        memcpy(p2, p, sizeof p);
    }
    memcpy(bow_ctl + CONTROLLER_FOV, &fov, sizeof fov);
    (void)bow_blend(c, g, 1, 0.05, p2);
    memcpy(&fov, bow_ctl + CONTROLLER_FOV, sizeof fov);
    return fov;
}

/* the bow pose eased in over the shoulder placement: the shoulder's distance and field of view kept, on the game's own
   line; a zoom the game's at once, its field of view eased in */
static void test_bow_aim(void) {
    ZNHost host = {0};
    ZNContext c = {0};
    bow_game(&host, &c);
    double p2[6];
    memcpy(p2, SHOULDER_POSE, sizeof p2);
    atomic_store(&bow_want, 0);
    float fov = bow_step(&c, &CHASE, FOV50, -1, p2);
    expect(fov == FOV50 && p2[0] == 0.55 && p2[2] == -2.0 && p2[5] == 0, "not aiming: as it is");
    expect(fabs(bow_dist - sqrt(4.16)) < 1e-9 && bow_fov == FOV50, "the shoulder's distance and view kept");
    atomic_store(&bow_want, 1);
    for (int i = 0; i < 4; i++) {
        fov = bow_step(&c, &AIM, FOV30, 0.55, p2); /* the shoulder place on the game's aiming camera (stacked) */
    }
    const ZNVec3 eye = zn_v3(p2[0], p2[1], p2[2]);
    expect(fabs(zn_v3_len(zn_v3_sub(eye, link_chest)) - sqrt(4.16)) < 1e-6, "aiming: the shoulder's distance kept");
    expect(eye.z < link_chest.z, "behind Link");
    expect(
        fabs(p2[0] - 0.4) < 1e-9 && fabs(p2[3] - 0.4) < 1e-9 && p2[5] == 20,
        "on the game's line, its look-at point"
    );
    expect(fabsf(fov - FOV50) < 1e-6F, "the field of view before aiming held (no zoom)");
    expect(strstr(logged, "bow: framed (eye 4.05 m from Link)") != NULL, "logged");
    fov = bow_step(&c, &ZOOM, 0.35F, 0, p2);
    expect(p2[0] == 0.1 && p2[2] == 0.1 && strstr(logged, "bow: the game's") != NULL, "a zoom: the game's eye at once");
    expect(fov > 0.35F && fov < FOV50, "and its field of view eased in");
    for (int i = 0; i < 3; i++) {
        fov = bow_step(&c, &ZOOM, 0.35F, 0, p2);
    }
    expect(fov == 0.35F && fov_w == 0, "then the game's own");
    zn_host = NULL;
}

/* let go: eased from the bow's pose back to the shoulder's (the draft jumped to the game's aiming camera first); no
   field of view known: not framed */
static void test_bow_let_go(void) {
    ZNHost host = {0};
    ZNContext c = {0};
    bow_game(&host, &c);
    double p2[6] = {0, 0, 0, 0, 0, 0};
    bow_w = fov_w = 0;
    bow_dist = sqrt(4.16);
    bow_fov = FOV50;
    atomic_store(&bow_want, 1);
    for (int i = 0; i < 4; i++) {
        (void)bow_step(&c, &AIM, FOV30, 0.55, p2);
    }
    atomic_store(&bow_want, 0);
    (void)bow_step(&c, &AIM, FOV30, 0.55, p2); /* let go: the shoulder place comes back */
    expect(zn_v3_len(zn_v3_sub(zn_v3(p2[0], p2[1], p2[2]), AIM.eye)) > 1, "let go: no jump to the game's eye");
    expect(p2[0] > 0.4 && p2[0] < 0.95 && p2[2] > -4, "but eased from the bow's pose to the shoulder's");
    for (int i = 0; i < 3; i++) {
        (void)bow_step(&c, &CHASE, FOV50, 0.55, p2);
    }
    expect(bow_w == 0 && fov_w == 0 && strstr(logged, "bow: the game's") != NULL, "eased out, logged");
    memcpy(p2, SHOULDER_POSE, sizeof p2);
    bow_fov = 0;
    atomic_store(&bow_want, 1);
    c.x[19] = 0; /* no field of view known */
    (void)bow_blend(&c, &AIM, 1, 0.05, p2);
    const double native_z = SHOULDER_POSE[2] + ((AIM.eye.z - SHOULDER_POSE[2]) * bow_w);
    expect(fabs(p2[2] - native_z) < 1e-9 && bow_ok == 0, "no field of view known: toward the game's own, not framed");
    atomic_store(&bow_want, 0);
    bow_w = fov_w = bow_dist = 0;
    bow_fov = 0;
    bow_ok = 0;
    link_chest = zn_v3(0, 0, 0);
    zn_host = NULL;
}

/* the game's nodes seen answering live, every frame, in play */
static const char *const ALLOWED_NODES[] = {
    "QueryIsPlayingMainEvent",
    "QueryGenericIsGameCameraLockOn",
    "SeqQueryIsUsingSheikahCamera",
    "SeqQueryIsUsingCameraPointer",
    "QueryBSAGetActionVerb",
    "QueryPhysicsRayCastEntity",
};

/* the game's nodes follow_cam names: only those seen answering live, every frame, in play (and never the one that
   crashed) */
static void test_nodes_allowed(void) {
    char path[512];
    char text[65536];
    (void)
        snprintf(path, sizeof path, "%.*s../mods/follow_cam.c", (int)(strrchr(__FILE__, '/') + 1 - __FILE__), __FILE__);
    FILE *f = fopen(path, "r");
    const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) {
        (void)fclose(f);
    }
    text[n] = 0;
    expect(n > 1000, "follow_cam.c read");
    expect(strstr(text, "QueryCameraGetCameraParamater") == NULL, "never the query that crashed on a throw");
    int named = 0;
    for (const char *q = strchr(text, '"'); q; q = strchr(q + 1, '"')) {
        const char *name = q + 1;
        const size_t len = strcspn(name, "\"\n");
        const int node = strncmp(name, "Query", 5) == 0 || strncmp(name, "SeqQuery", 8) == 0
                      || strncmp(name, "OneShot", 7) == 0 || strncmp(name, "Execute", 7) == 0;
        int ok = !node || len < 6;
        for (size_t i = 0; node && i < sizeof ALLOWED_NODES / sizeof ALLOWED_NODES[0]; i++) {
            const int is = strlen(ALLOWED_NODES[i]) == len && strncmp(name, ALLOWED_NODES[i], len) == 0;
            ok |= is;
            named |= is << i;
        }
        expect(ok, "a game node not seen live in play");
        q = name + len;
    }
    expect(named == 0x3f, "the six nodes, each named");
}

int main(void) {
    test_parse();
    test_chord();
    test_hold();
    test_select_idle();
    test_presets();
    test_verbs();
    test_verb_in();
    test_verbs_documented();
    test_climb_hold();
    test_glide_ability_hold();
    test_surf_hold();
    test_climb_ease();
    test_ease();
    test_place();
    test_lock_on();
    test_words();
    test_menu_hold();
    test_stick_step();
    test_stick_take();
    test_ray_ok();
    test_collision_gate();
    test_throw_hand_over();
    test_bow_place();
    test_bow_frame();
    test_bow_aim();
    test_bow_let_go();
    test_nodes_allowed();
    (void)printf("%s\n", failures ? "failed" : "all passed");
    return failures != 0;
}
