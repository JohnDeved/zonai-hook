/* mods/stowed_gear.c's parts that need no game, its source included: the chord's file, the chord on the controller's
   reads, the surf's grace, the fade (as they were in the mod), and the scabbards: which of the player's static slots
   holds one the gear names (any slot, none, two: none taken), and data/game/sheaths.txt's (the Eightfold Blade's three,
   a bow's quiver). Run in the repository (make test): it reads data/game/sheaths.txt. */
#include "../mods/stowed_gear.c" /* NOLINT(bugprone-suspicious-include): the mod's static parts, tested */

const ZNHost *zn_host; /* the library's (src/lib/module.c): unused here */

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
    expect(chord_parse(" Minus + plus\n", &m, why, sizeof why) && m == DEFAULT_CHORD, "minus+plus");
    expect(chord_parse("zl+down", &m, why, sizeof why) && m == (ZN_BUTTON_ZL | ZN_BUTTON_DOWN), "zl+down");
    expect(chord_parse("none", &m, why, sizeof why) && m == 0, "none");
    expect(!chord_parse("plus", &m, why, sizeof why), "one button refused");
    expect(!chord_parse("lstick+rstick", &m, why, sizeof why), "L3 + R3 refused");
    expect(!chord_parse("minus+start", &m, why, sizeof why), "an unknown button refused");
    expect(!chord_parse("minus++plus", &m, why, sizeof why), "an empty name refused");
    expect(!chord_parse("", &m, why, sizeof why), "nothing refused");
    chord_name(DEFAULT_CHORD, name, sizeof name);
    expect(strcmp(name, "plus+minus") == 0, "the default's name");
}

static void test_chord(void) {
    Chord c = {0};
    const uint64_t m = DEFAULT_CHORD;
    const uint64_t ms = ZN_MS(1);
    expect(!chord_step(&c, ZN_BUTTON_MINUS, m, 0) && c.pending == ZN_BUTTON_MINUS, "the first kept back");
    expect(chord_step(&c, m, m, 30 * ms) && c.swallow == m && !c.pending, "both: the chord");
    expect(!chord_step(&c, ZN_BUTTON_PLUS, m, 60 * ms) && c.swallow == ZN_BUTTON_PLUS, "kept till let go");
    expect(!chord_step(&c, 0, m, 90 * ms) && !c.swallow && !c.replay, "let go");
    expect(!chord_step(&c, ZN_BUTTON_PLUS, m, 200 * ms) && c.pending == ZN_BUTTON_PLUS, "a tap kept back");
    expect(!chord_step(&c, 0, m, 220 * ms) && c.replay == ZN_BUTTON_PLUS && !c.pending, "the tap replayed");
    expect(!chord_step(&c, 0, m, 300 * ms) && !c.replay, "the replay over");
}

static void test_chord_late(void) {
    Chord c = {0};
    const uint64_t m = DEFAULT_CHORD;
    const uint64_t ms = ZN_MS(1);
    (void)chord_step(&c, ZN_BUTTON_MINUS, m, 400 * ms);
    expect(!chord_step(&c, ZN_BUTTON_MINUS, m, 490 * ms) && !c.pending && !c.swallow, "held alone: the game's");
    expect(!chord_step(&c, m, m, 500 * ms) && c.pending == ZN_BUTTON_PLUS, "the second after the game had the first");
    expect(!chord_step(&c, m, m, 600 * ms) && !c.pending && !c.swallow, "no chord: both the game's");
    expect(!chord_step(&c, m, 0, 700 * ms) && !c.pending && !c.swallow, "no chord set: nothing kept");
}

static void test_surf(void) {
    uint64_t until = 0;
    const uint64_t ms = ZN_MS(1);
    expect(!surf_keeps(0, 1000 * ms, &until), "no surf: not kept");
    expect(surf_keeps(1, 2000 * ms, &until), "surfing: kept");
    expect(surf_keeps(0, 2700 * ms, &until), "the dismount's grace: kept");
    expect(!surf_keeps(0, 2750 * ms, &until), "after the grace: not kept");
    expect(surf_keeps(1, 3000 * ms, &until) && surf_keeps(0, 3500 * ms, &until), "a new surf: kept again");
}

static void test_fade(void) {
    expect(fade_step(0, 1, 0.125, 0.25) == 0.5F, "half way out");
    expect(fade_step(0.5F, 1, 1, 0.25) == 1, "at most gone");
    expect(fade_step(1, 0, 0.01, 0) == 0, "back at once");
    expect(fade_step(1, 0, 0.03, 0.06) == 0.5F, "half way in");
    expect(alpha_of(0) == 1 && alpha_of(1) == 0 && alpha_of(0.5F) == 0.5F, "the alpha's ends and middle");
}

/* the player's static slots as names ("" empty), a sheaths.txt of three lines */
static void test_sheath_pick(void) {
    const char *const text = "Weapon_Bow_105 Weapon_Quiver_001\n"
                             "Weapon_Sword_11 Weapon_Sheath_001\n"
                             "Weapon_Sword_114 Weapon_Sheath_115 Weapon_Sheath_111 Weapon_Sheath_041\n";
    char names[EQUIP_USER_STATIC_COUNT][NAME];
    memset(names, 0, sizeof names);
    (void)snprintf(names[0], NAME, "Armor_001_Head");
    (void)snprintf(names[6], NAME, "Weapon_Quiver_001");
    expect(sheath_pick(text, "Weapon_Sword_114", names, EQUIP_USER_STATIC_COUNT) == PICK_NONE, "none of its: none");
    expect(sheath_pick(text, "Weapon_Bow_105", names, EQUIP_USER_STATIC_COUNT) == 6, "the bow's quiver where it is");
    (void)snprintf(names[3], NAME, "Weapon_Sheath_041");
    expect(sheath_pick(text, "Weapon_Sword_114", names, EQUIP_USER_STATIC_COUNT) == 3, "the Eightfold Blade's own");
    memset(names[3], 0, NAME);
    (void)snprintf(names[9], NAME, "Weapon_Sheath_111");
    expect(sheath_pick(text, "Weapon_Sword_114", names, EQUIP_USER_STATIC_COUNT) == 9, "its replacement, any slot");
    (void)snprintf(names[3], NAME, "Weapon_Sheath_041");
    expect(sheath_pick(text, "Weapon_Sword_114", names, EQUIP_USER_STATIC_COUNT) == PICK_MANY, "two: none taken");
    memset(names[9], 0, NAME);
    (void)snprintf(names[3], NAME, "Weapon_Sheath_001");
    expect(sheath_pick(text, "Weapon_Sword_114", names, EQUIP_USER_STATIC_COUNT) == PICK_NONE, "another's: none");
    expect(sheath_pick(text, "Weapon_Sword_11", names, EQUIP_USER_STATIC_COUNT) == 3, "a name the start of another");
    expect(sheath_pick(text, "Weapon_Sword_1", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "a prefix: no line");
    expect(sheath_pick(text, "Weapon_Shield_102", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "no line: none");
    expect(sheath_pick(text, "", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "no gear name: none");
    expect(sheath_pick("", "Weapon_Bow_105", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "no sheaths.txt: none");
    expect(
        sheath_pick("Weapon_Sheath_001 x\n", "Weapon_Sheath_001", names, EQUIP_USER_STATIC_COUNT) == PICK_NONE,
        "an item is no scabbard of its own"
    );
}

/* data/game/sheaths.txt (tools/gen/catalogs.py) as the mod reads it */
static void test_sheaths_file(void) {
    static char text[SHEATH_TEXT];
    char names[EQUIP_USER_STATIC_COUNT][NAME];
    FILE *f = fopen("data/game/sheaths.txt", "r");
    const size_t n = f ? fread(text, 1, sizeof text, f) : 0;
    if (f) {
        (void)fclose(f);
    }
    expect(n > 0 && n < sizeof text, "data/game/sheaths.txt read whole (run in the repository)");
    const char *const blades[] = {"Weapon_Sword_041", "Weapon_Sword_114"};
    const char *const own[] = {"Weapon_Sheath_041", "Weapon_Sheath_111", "Weapon_Sheath_115"};
    for (size_t b = 0; b < sizeof blades / sizeof blades[0]; b++) {
        for (size_t s = 0; s < sizeof own / sizeof own[0]; s++) {
            memset(names, 0, sizeof names);
            (void)snprintf(names[3], NAME, "%s", own[s]);
            expect(sheath_pick(text, blades[b], names, EQUIP_USER_STATIC_COUNT) == 3, "an Eightfold Blade's scabbard");
        }
    }
    memset(names, 0, sizeof names);
    (void)snprintf(names[3], NAME, "Weapon_Sheath_111");
    expect(
        sheath_pick(text, "Weapon_Lsword_114", names, EQUIP_USER_STATIC_COUNT) == PICK_NONE,
        "the Longblade's replacement is another (114)"
    );
    (void)snprintf(names[3], NAME, "Weapon_Quiver_001");
    expect(sheath_pick(text, "Weapon_Bow_105", names, EQUIP_USER_STATIC_COUNT) == 3, "a bow's quiver");
    expect(sheath_pick(text, "Weapon_Goron_Knuckle", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "none named");
    expect(sheath_pick(text, "Weapon_Shield_102", names, EQUIP_USER_STATIC_COUNT) == PICK_UNNAMED, "a shield: none");
}

int main(void) {
    test_parse();
    test_chord();
    test_chord_late();
    test_surf();
    test_fade();
    test_sheath_pick();
    test_sheaths_file();
    (void)printf("stowed_gear: %s\n", failures ? "failed" : "all passed");
    return failures != 0;
}
