/* The campfire menu offline, through Use Campfire: menu.c, pages.h, craft.h and the real src/sdk/repair.c against a
   pouch whose writes land a frame late and an event that asks, shows pages and tells answers as gen/campfire_ui.py's
   does. Every case ends by comparing the whole pouch with what may have changed. No game code runs. */
#include "menu.c"
#include "sdk/repair.c"

#include <assert.h>
#include <stdlib.h>
#include <unistd.h>

/* ---- the pouch ---- */
typedef struct {
    RepairShelf gear[GEAR_COUNT]; /* the rows and the equipped places */
    int wood, arrows;
} World;

static World now_, late; /* what reads give, what writes made of it: now_ is late a frame later */
static int gear_writes, trades_in, trades_out, disarms, equips, dirties, raises;
static int stuck_life, stuck_wood, stuck_arrows, stuck_equip; /* writes the game swallows */
static int disagree;                                          /* the two count views apart */
static int loading, actor_gone, wrong_actor_life;
static uint64_t who = 9;
static float pos;

static const RepairWeapon *row_of(const char *path, int *kind) {
    for (int k = 0; k < GEAR_COUNT; k++) {
        const size_t n = strlen(gear_types[k].content);
        if (!strncmp(path, gear_types[k].content, n) && path[n] == '[') {
            const int i = atoi(path + n + 1);
            assert(i >= 0 && i < SHELF);
            *kind = k;
            return &now_.gear[k].row[i];
        }
    }
    abort();
}

int sdk_gd_size(const char *p) {
    return !strcmp(p, gear_types[BOW_GEAR].content) ? 14 : SHELF;
}

static int signal_now, signal_late, signal_writes;

/* the shops' scratch the talks read */
typedef struct {
    int number[NUMBERS];
    char name[NAMES][SDK_NAME];
} Values;

static const Values values_of_the_game = {{0, 0, -1, 0, -1, 0, 0, 0, 0, 0, 0}, {"", "", "", ""}};
static Values values_now, values_late;

/* the game's own values are where they were */
static int values_back(void) {
    int same = !memcmp(values_now.number, values_of_the_game.number, sizeof values_now.number);
    for (int i = 0; i < NAMES; i++) {
        same &= !strcmp(values_now.name[i], values_of_the_game.name[i]);
    }
    return same;
}

static int number_at(const char *p) {
    for (int i = 0; i < NUMBERS; i++) {
        if (!strcmp(p, number_paths[i])) {
            return i;
        }
    }
    return -1;
}

static int name_at(const char *p) {
    for (int i = 0; i < NAMES; i++) {
        if (!strcmp(p, name_paths[i])) {
            return i;
        }
    }
    return -1;
}

int sdk_gd_set_string(const char *p, const char *v) {
    assert(name_at(p) >= 0 && !loading); /* no other string is ever written */
    snprintf(values_late.name[name_at(p)], SDK_NAME, "%s", v);
    return 1;
}

int sdk_gd_get_int(const char *p, int *v) {
    int k = 0;
    if (!strcmp(p, signal_path)) {
        *v = signal_now;
        return 1;
    }
    if (number_at(p) >= 0) {
        *v = values_now.number[number_at(p)];
        return 1;
    }
    for (k = 0; k < GEAR_COUNT; k++) {
        if (!strcmp(p, gear_types[k].index)) {
            *v = now_.gear[k].equip;
            return 1;
        }
    }
    const RepairWeapon *r = row_of(p, &k);
    assert(k != BOW_GEAR || (!strstr(p, "Combined") && !strstr(p, "ExtraLife")));
    *v = strstr(p, "ExtraLife")     ? r->extra
       : strstr(p, "Combined.Life") ? r->fused_life
       : strstr(p, "Serial")        ? r->icon
       : strstr(p, "Value")         ? r->value
                                    : r->life;
    return 1;
}

int sdk_gd_get_bool(const char *p, int *v) {
    int k = 0;
    *v = row_of(p, &k)->fusion[0] != 0;
    return 1;
}

int sdk_gd_get_string(const char *p, char *v) {
    int k = 0;
    if (name_at(p) >= 0) {
        snprintf(v, SDK_NAME, "%s", values_now.name[name_at(p)]);
        return 1;
    }
    const RepairWeapon *r = row_of(p, &k);
    snprintf(v, SDK_NAME, "%s", strstr(p, "Combined") ? r->fusion : r->name);
    return 1;
}

int sdk_gd_get_enum(const char *p, char *v) {
    int k = 0;
    const RepairWeapon *r = row_of(p, &k);
    if (!strcmp(r->effect, "NotRead")) {
        return 0;
    }
    snprintf(v, SDK_NAME, "%s", r->effect);
    return 1;
}

int sdk_gd_set_int(const char *p, int v) {
    int k = 0;
    if (!strcmp(p, signal_path)) {
        signal_late = v;
        signal_writes++;
        return 1;
    }
    if (number_at(p) >= 0) {
        assert(!loading);
        values_late.number[number_at(p)] = v;
        return 1;
    }
    const RepairWeapon *r = row_of(p, &k);
    assert(strstr(p, "].Life") && !strstr(p, "Combined")); /* nothing but a life is ever written */
    gear_writes++;
    if (!stuck_life) {
        late.gear[k].row[r->index].life = v;
    }
    return 1;
}

void pouch_dirty(int c) {
    (void)c;
    dirties++;
}

void pouch_raised(int c, int i, int life) {
    (void)c;
    (void)i;
    (void)life;
    raises++;
}

int sdk_pouch_equipped(int c) {
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (gear_types[k].category == c) {
            return now_.gear[k].equip;
        }
    }
    abort();
}

int sdk_pouch_tag_get(int c, int i, const char *mod, char *out) {
    assert(c == POUCH_CATEGORY_BOW && !strcmp(mod, "bow_fuse"));
    snprintf(out, SDK_NAME, "%s", i == 1 ? "Item_Ore_D 12" : "");
    return i == 1;
}

int sdk_pouch_count_now(const char *item) {
    return !strcmp(item, wood) ? now_.wood : now_.arrows;
}

int sdk_pouch_count(const char *item) {
    return sdk_pouch_count_now(item) + disagree;
}

static void count_change(const char *item, int n) {
    if (!strcmp(item, wood)) {
        late.wood += stuck_wood ? 0 : n;
    } else {
        assert(!strcmp(item, arrows));
        late.arrows += stuck_arrows ? 0 : n;
    }
}

int sdk_pouch_add(const char *item, int n) {
    trades_in++;
    count_change(item, n);
    return 1;
}

int sdk_pouch_remove(const char *item, int n, int why) {
    assert(why == POUCH_REASON_MAKE || why == POUCH_REASON_SCRIPT);
    trades_out++;
    count_change(item, -n);
    return 1;
}

/* ---- the player ---- */
int sdk_loading(void) {
    return loading;
}

uint64_t sdk_player_actor(void) {
    return who;
}

uint64_t sdk_player_equipped(int slot) {
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (gear_types[k].actor_slot == slot) {
            return now_.gear[k].equip >= 0 && !actor_gone ? (uint64_t)(100 + k) : 0;
        }
    }
    abort();
}

int sdk_player_pos(float *v) {
    v[0] = pos;
    v[1] = v[2] = 0;
    return 1;
}

struct ZNNode {
    int kind;
};

static Call query;

Call *call_begin(const char *name) {
    assert(!strcmp(name, "QueryActorLife"));
    return &query;
}

void call_end(Call *k) {
    (void)k;
}

int call_run(Call *k, uint64_t owner) {
    k->kind = (int)owner - 100;
    return owner >= 100 && owner < 100 + GEAR_COUNT;
}

int call_get_int(const Call *k, const char *name, int *out) {
    const RepairWeapon *r = &now_.gear[k->kind].row[now_.gear[k->kind].equip];
    *out = !strcmp(name, "Max") ? repair_limit(r->name) : r->life + wrong_actor_life;
    return 1;
}

static int disarm_state; /* 0 busy then success, 1 fails, 2 refused */
static int disarm_left, disarm_kind;

int node_start(const char *n, const char *a, uint64_t owner, int force) {
    (void)force;
    assert(!strcmp(n, "ExecuteEventPlayerSwitchEquipment") && owner == who);
    for (disarm_kind = 0; strcmp(gear_types[disarm_kind].disarm, a) != 0; disarm_kind++) {
    }
    disarms++;
    disarm_left = 5;
    return disarm_state == 2 ? 0 : 77;
}

int node_state(int id, char *o, size_t n) {
    assert(id == 77);
    if (disarm_left && !--disarm_left && !disarm_state) {
        late.gear[disarm_kind].equip = -1;
    }
    snprintf(o, n, "Execute: %s", disarm_left ? "busy" : disarm_state ? "failure" : "success");
    return 1;
}

static void equip_selected(void *m, int category, int index, int cell) {
    assert((uintptr_t)m == 27 && cell == -1);
    equips++;
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (gear_types[k].category == category && !stuck_equip) {
            late.gear[k].equip = index;
        }
    }
}

int sdk_msg_text(const char *f, const char *l, char *o) {
    (void)f;
    snprintf(o, SDK_TEXT, "%s", !strcmp(l, "0099") ? "Use Campfire" : "");
    return o[0] != 0;
}

/* ---- the host ---- */
static char hud[160];
static int repairs_told, trades_told, talks;

static void hud_set(const char *owner, const char *key, const char *spec) {
    (void)owner;
    assert(!strcmp(key, "campfire-repair"));
    snprintf(hud, sizeof hud, "%s", spec ? spec : "");
}

static int read_game(uint64_t at, void *out, size_t n) {
    const uint64_t m = 27;
    (void)at;
    assert(n == 8);
    memcpy(out, &m, n);
    return 1;
}

static int noisy;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    va_list ap;
    if (noisy) {
        va_start(ap, fmt);
        (void)vprintf(fmt, ap);
        va_end(ap);
        (void)puts("");
    }
}

static const ZNHost host = {.size = sizeof(ZNHost), .hud = hud_set, .log = say, .read = read_game};
const ZNHost *zn_host = &host;

/* ---- the event, as the generator's flowchart runs ---- */
enum {
    AT_FIELD,
    AT_ASK,
    AT_MENU,
    AT_WAIT,
    AT_TALK,
    AT_TOLD,
    AT_OFF
};

static int event_at, event_wait, event_tries, event_request, native_offs;
static int talk;     /* the page whose talk is up */
static Values read_; /* what the game read as it drew it */

/* Every success any talk tells is checked as it comes up, against what the pouch reads then: the chosen place whole,
   every other one and the equipped one as the list had them; exactly one bundle for five arrows. */
static void honest(void) {
    if (talk == P_REPAIRED || talk == P_REPAIRED + 1) {
        const RepairShelf *was = &shelf[picked_kind];
        const RepairShelf *now = &now_.gear[picked_kind];
        assert(was->bar[picked] == BAR_NONE && was->equip == now->equip);
        for (int i = 0; i < SHELF; i++) {
            const RepairWeapon *a = &was->row[i];
            const RepairWeapon *b = &now->row[i];
            assert(b->life == (i == picked ? was->maximum[i] : a->life));
            assert(!strcmp(a->name, b->name) && !strcmp(a->fusion, b->fusion) && a->extra == b->extra);
            assert(a->value == b->value && a->fused_life == b->fused_life && a->icon == b->icon);
            assert(!strcmp(a->effect, b->effect) || (a->effect[0] == '?' && !strcmp(b->effect, "NotRead")));
        }
        assert(read_.number[0] == picked + 1 && read_.number[1] == was->row[picked].life);
        assert(read_.number[2] == now->row[picked].life && !strcmp(read_.name[0], now->row[picked].name));
        repairs_told++;
    } else if (talk == P_CRAFTED) {
        assert(now_.wood == trade.bundles - 1 && now_.arrows == trade.stock + 5);
        assert(read_.number[0] == now_.wood + 1 && read_.number[1] == now_.wood);
        assert(read_.number[2] == now_.arrows - 5 && read_.number[3] == now_.arrows);
        trades_told++;
    }
}

static int strict = 1; /* nothing but the campfire touches the pouch */

static void event_frame(void) {
    if (event_at == AT_ASK && !--event_wait) {
        event_at = signal_now == MENU ? AT_MENU : AT_FIELD;
        signal_late = signal_now == MENU ? signal_late : 0;
    } else if (event_at == AT_TOLD && !--event_wait) {
        event_at = AT_WAIT;
        event_wait = 8;
        event_tries = 0;
        signal_late = event_request;
    } else if (event_at == AT_WAIT && !--event_wait) {
        event_wait = 8;
        if (signal_now == BUSY) {
            signal_late = event_request;
            event_tries = 0;
        } else if (signal_now == DONE) {
            signal_late = MENU;
            event_at = AT_MENU;
        } else if (signal_now <= PAGE_CODE && signal_now > PAGE_CODE - P_COUNT) {
            event_at = AT_TALK;
            talk = PAGE_CODE - signal_now;
            read_ = values_now;
            talks++;
            /* never another page's values */
            assert(talk == (int)shown.page && !memcmp(read_.number, shown.number, sizeof read_.number));
            for (int i = 0; i < NAMES; i++) {
                assert(!strcmp(read_.name[i], shown.name[i]));
            }
            if (strict) {
                honest();
            }
        } else if (++event_tries == 3) {
            signal_late = 0;
            event_at = AT_OFF;
            native_offs++;
        }
    }
}

static uint32_t on = 1;

static void frame(void) {
    event_frame();
    menu_frame_tick();
    signal_now = signal_late; /* writes land after the frame */
    values_now = values_late;
    now_ = late;
}

static void frames(int n) {
    while (n-- > 0) {
        frame();
    }
}

static void use_campfire(void) {
    event_at = AT_ASK;
    event_wait = 6;
    signal_now = signal_late = ASK;
    ZNContext c = {0};
    at_label(&c);
    frames(10);
    assert(event_at == AT_MENU && signal_now == MENU);
}

/* a choice in the event's own menu */
static void menu_pick(int what) {
    assert(event_at == AT_MENU);
    frames(2); /* its talk is up for longer than that */
    event_at = AT_WAIT;
    event_wait = 8;
    event_tries = 0;
    event_request = signal_now = signal_late = what;
    frames(1);
}

/* on until a talk is up or the event is back in its menu, or said it cannot */
static void until_talk(void) {
    for (int i = 0; event_at == AT_WAIT || event_at == AT_TOLD; i++) {
        assert(i < 900);
        frame();
    }
}

/* the choice made in the talk that is up (0: Back, or read) */
static void tell(int answer) {
    assert(event_at == AT_TALK);
    event_at = AT_TOLD;
    event_wait = 8;
    signal_now = signal_late = ANSWER_CODE - answer;
    frame();
}

static void choose_and_wait(int answer) {
    tell(answer);
    until_talk();
}

static void expect(int page) {
    if (event_at != AT_TALK || talk != page) {
        (void)printf("expected page %d, got page %d, event at %d, phase %d\n", page, talk, event_at, (int)phase);
        abort();
    }
}

static void expect_menu(void) {
    frames(LINGER + 10);
    assert(event_at == AT_MENU && !native_offs && values_back());
}

/* ---- the cases ---- */
static World before;

static RepairWeapon item(const char *name, int life) {
    RepairWeapon r = {.life = life, .effect = "None"};
    snprintf(r.name, sizeof r.name, "%s", name);
    return r;
}

static void put(int kind, int i, RepairWeapon r) {
    r.index = i;
    late.gear[kind].row[i] = r;
}

static void with(RepairWeapon *r, const char *effect, int value, int extra, const char *fusion, int serial) {
    snprintf(r->effect, sizeof r->effect, "%s", effect);
    snprintf(r->fusion, sizeof r->fusion, "%s", fusion);
    r->value = value;
    r->extra = extra;
    r->icon = serial;
    r->fused_life = fusion[0] ? 100 : 0;
}

/* a pouch with twins: 0 equipped, 1 its exact twin, 2 the same but another fusion's number, 3 worn plain, 4 whole ...
 */
static void reset(void) {
    event_at = AT_FIELD;
    signal_now = signal_late = 13;
    values_now = values_late = values_of_the_game;
    scratch.kept = 0;
    loading = actor_gone = wrong_actor_life = disagree = stuck_life = stuck_equip = stuck_wood = stuck_arrows =
        disarm_state = 0;
    on = 1;
    who = 9;
    pos = 0;
    trade = (Craft){0};
    phase = IDLE;
    frames(3);
    late = (World){.wood = 8, .arrows = 69};
    for (int k = 0; k < GEAR_COUNT; k++) {
        for (int i = 0; i < SHELF; i++) {
            late.gear[k].row[i].index = i;
        }
    }
    RepairWeapon rod = item("Weapon_Sword_101", 7);
    with(&rod, "None", 0, 0, "Item_Ore_D", 12);
    put(MELEE, 0, rod);
    put(MELEE, 1, rod);
    rod.icon = 13;
    put(MELEE, 2, rod);
    put(MELEE, 3, item("Weapon_Sword_163", 5));
    put(MELEE, 4, item("Weapon_Sword_163", 16));
    put(MELEE, 5, item("Weapon_Sword_070", 9));
    RepairWeapon r = item("Weapon_Sword_105", 3);
    with(&r, "None", 0, 6, "Item_Enemy_148", 6);
    put(MELEE, 6, r);
    r = item("Weapon_Sword_127", 9);
    with(&r, "DurabilityUp", 3, 0, "", 0);
    put(MELEE, 7, r);
    r = item("Weapon_Sword_114", 1);
    with(&r, "AttackUpPlus", 7, 0, "", 0);
    put(MELEE, 8, r);
    r = item("Weapon_Sword_114", 1);
    with(&r, "FinishBlow", 1, 0, "", 0);
    put(MELEE, 9, r);
    put(MELEE, 10, item("Weapon_Sword_NoSuch", 1));
    put(MELEE, 11, item("Weapon_Sword_163", 1));
    snprintf(late.gear[MELEE].row[11].effect, SDK_NAME, "NotRead");
    late.gear[MELEE].equip = 0;
    put(BOW_GEAR, 0, item("Weapon_Bow_006", 25));
    put(BOW_GEAR, 1, item("Weapon_Bow_006", 4));
    put(BOW_GEAR, 2, item("Weapon_Bow_006", 4));
    late.gear[BOW_GEAR].equip = 0;
    put(SHIELD_GEAR, 0, item("Weapon_Shield_003", 20));
    late.gear[SHIELD_GEAR].equip = -1;
    frames(3);
    gear_writes = trades_in = trades_out = disarms = equips = raises = signal_writes = talks = native_offs = 0;
    hud[0] = 0;
    before = now_;
}

static int same_world(const World *a, const World *b) {
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (a->gear[k].equip != b->gear[k].equip) {
            return 0;
        }
        for (int i = 0; i < SHELF; i++) {
            if (!same_row(&a->gear[k].row[i], &b->gear[k].row[i], a->gear[k].row[i].life)) {
                return 0;
            }
        }
    }
    return a->wood == b->wood && a->arrows == b->arrows;
}

/* the pouch is as before but for this place's life */
static void only(int kind, int i, int life) {
    before.gear[kind].row[i].life = life;
    assert(same_world(&before, &now_));
}

static void untouched(void) {
    assert(same_world(&before, &now_) && !gear_writes && !trades_in && !trades_out && !disarms && !equips);
}

static void begin_with(int what) {
    use_campfire();
    menu_pick(what);
    until_talk();
}

static void open_gear(int k) {
    reset();
    begin_with(PICK);
    expect(P_KIND);
    choose_and_wait(k + 1);
}

static int is_list(int bad, int items, int more) {
    return event_at == AT_TALK && talk == P_LIST + (bad * 8) + ((items - 1) * 2) + more;
}

static void item_is(int choice, const char *name, int life, int most) {
    const int i = choice - 1;
    if (strcmp(read_.name[i], name) != 0 || read_.number[2 * i] != life || read_.number[(2 * i) + 1] != most) {
        (void)printf("choice %d: %s %d/%d\n", choice, read_.name[i], read_.number[2 * i], read_.number[(2 * i) + 1]);
        abort();
    }
}

static void prompts(void) {
    reset();
    for (int i = 0; i < 2; i++) { /* asked without the fire's prompt, or long after it: nothing is answered */
        atomic_store(&prompt, i ? zn_now_ns() - ZN_S(8) : 0);
        signal_now = signal_late = ASK;
        frames(3);
        signal_now = signal_late = PICK;
        frames(3);
        signal_now = signal_late = CRAFT;
        frames(3);
        assert(signal_writes == 0);
        signal_now = signal_late = 13;
        frames(3);
    }
    untouched();
    use_campfire(); /* an offer and then Rest: the event's own path */
    const int answers = signal_writes;
    signal_now = signal_late = 13;
    event_at = AT_FIELD;
    frames(300);
    assert(signal_writes == answers && answers <= 2 && !talks);
    assert(values_back());
    untouched();
    for (int i = 0; i < 3; i++) { /* moved, another save, past the offer */
        reset();
        use_campfire();
        pos = i == 0 ? 3 : 0;
        who = i == 1 ? 10 : 9;
        expires = i == 2 ? 0 : expires;
        menu_pick(PICK);
        until_talk();
        assert(event_at == AT_OFF && native_offs == 1 && !talks);
        untouched();
    }
}

static void choosing(void) {
    /* the list: the equipped one first, its exact twin after it; as long as the player likes; Back all the way */
    open_gear(MELEE);
    assert(is_list(0, 4, 1) && read_.number[8] == 1 && read_.number[9] == 4);
    item_is(1, "Weapon_Sword_101", 7, 15);
    item_is(2, "Weapon_Sword_101", 7, 15);
    item_is(4, "Weapon_Sword_163", 5, 16);
    frames(3000);
    assert(is_list(0, 4, 1) && phase == LIST);
    choose_and_wait(ANSWER_MORE);
    assert(is_list(0, 1, 1) && read_.number[8] == 2);
    item_is(1, "Weapon_Sword_114", 1, 16);
    choose_and_wait(ANSWER_MORE);
    assert(is_list(1, 4, 1));
    choose_and_wait(ANSWER_MORE);
    assert(is_list(1, 3, 1));
    choose_and_wait(ANSWER_MORE); /* around */
    assert(is_list(0, 4, 1) && read_.number[8] == 1);
    choose_and_wait(2);
    expect(P_CONFIRM + 1); /* fused, not equipped */
    assert(
        read_.number[0] == 2 && read_.number[1] == 7 && read_.number[2] == 15 && !strcmp(read_.name[1], "Item_Ore_D")
    );
    choose_and_wait(0); /* Back from the confirmation: the list */
    assert(is_list(0, 4, 1));
    choose_and_wait(0);
    expect(P_KIND);
    choose_and_wait(0);
    expect_menu();
    untouched();

    /* the equipped one's exact twin, not equipped */
    open_gear(MELEE);
    choose_and_wait(2);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    assert(gear_writes == 1 && !disarms && !equips && raises == 1);
    only(MELEE, 1, 15);
    choose_and_wait(0); /* read: the list anew, another one from the same prompt */
    assert(is_list(0, 4, 1));
    item_is(2, "Weapon_Sword_101", 7, 15);
    choose_and_wait(2);
    assert(read_.number[0] == 3);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    only(MELEE, 2, 15);
    choose_and_wait(0);
    choose_and_wait(0);
    choose_and_wait(0);
    expect_menu();

    /* the equipped one: put away, written, the same place equipped again */
    open_gear(MELEE);
    choose_and_wait(1);
    expect(P_CONFIRM + 3);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    assert(disarms == 1 && equips == 1 && gear_writes == 1);
    only(MELEE, 0, 15);

    /* an attack bonus; bows alike, one with a Bow Fuse; a shield with none equipped */
    open_gear(MELEE);
    choose_and_wait(ANSWER_MORE);
    choose_and_wait(1);
    expect(P_CONFIRM);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(MELEE, 8, 16);
    open_gear(BOW_GEAR);
    assert(is_list(0, 2, 1));
    choose_and_wait(1);
    expect(P_CONFIRM + 1);
    assert(read_.number[0] == 2 && !strcmp(read_.name[1], "Item_Ore_D")); /* told apart by its fuse and its number */
    choose_and_wait(0);
    choose_and_wait(2);
    expect(P_CONFIRM);
    assert(read_.number[0] == 3);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(BOW_GEAR, 2, 25);
    open_gear(SHIELD_GEAR);
    assert(is_list(0, 1, 0));
    choose_and_wait(1);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(SHIELD_GEAR, 0, 23);
    choose_and_wait(0); /* nothing left there: the kinds */
    expect(P_KIND);

    /* an equipped bow and shield as the sword */
    for (int k = BOW_GEAR; k < GEAR_COUNT; k++) {
        reset();
        late.gear[k].row[0].life = 5;
        late.gear[k].equip = 0;
        frames(2);
        before = now_;
        begin_with(PICK);
        choose_and_wait(k + 1);
        choose_and_wait(1);
        expect(P_CONFIRM + 2);
        choose_and_wait(1);
        expect(P_REPAIRED);
        assert(disarms == 1 && equips == 1 && gear_writes == 1);
        only(k, 0, k == BOW_GEAR ? 25 : 23);
    }
}

static void refusing(void) {
    /* what cannot be repaired: its reason, then the same page again */
    static const int slot[] = {4, 5, 6, 7, 9, 10, 11};
    static const int why[] = {BAR_FULL, BAR_MASTER, BAR_EXTRA, BAR_DURABILITY, BAR_BONUS, BAR_UNKNOWN, BAR_UNKNOWN};
    open_gear(MELEE);
    choose_and_wait(ANSWER_MORE);
    choose_and_wait(ANSWER_MORE);
    for (int i = 0; i < 7; i++) {
        if (i == 4) {
            choose_and_wait(ANSWER_MORE);
        }
        assert(is_list(1, i < 4 ? 4 : 3, 1));
        choose_and_wait(1 + (i % 4));
        expect(P_BARRED + why[i] - 1);
        assert(read_.number[0] == slot[i] + 1);
        choose_and_wait(0);
    }
    untouched();
    /* the pouch changed behind the list, or behind the confirmation: told, nothing repaired, the list anew */
    for (int n = 0; n < 8; n++) {
        open_gear(MELEE);
        if (n >= 4) {
            choose_and_wait(2);
            expect(P_CONFIRM + 1);
        }
        if (n % 4 == 0) {
            put(MELEE, 1, item("Weapon_Sword_163", 3));
        } else if (n % 4 == 1) {
            const RepairWeapon a = now_.gear[MELEE].row[1];
            put(MELEE, 1, now_.gear[MELEE].row[3]);
            put(MELEE, 3, a);
        } else if (n % 4 == 2) {
            late.gear[MELEE].equip = 1;
        } else {
            late.gear[MELEE].row[3].life = 4; /* a place not chosen at all */
        }
        frame();
        before = now_;
        choose_and_wait(n >= 4 ? 1 : 2);
        expect(P_CHANGED);
        choose_and_wait(0);
        assert(event_at == AT_TALK && talk >= P_LIST);
        untouched();
    }
    /* another actor of the player's: out, nothing done */
    open_gear(MELEE);
    who = 10;
    tell(2);
    until_talk();
    assert(!gear_writes && !disarms);
    /* the equipped item's actor does not agree with its place: not offered */
    reset();
    wrong_actor_life = 1;
    begin_with(PICK);
    choose_and_wait(1);
    item_is(1, "Weapon_Sword_101", 7, 15);
    choose_and_wait(1);
    assert(talk == P_CONFIRM + 1 && read_.number[0] == 2); /* the first is its twin, said to be #2 */
    untouched();
    /* nothing at all */
    reset();
    for (int k = 0; k < GEAR_COUNT; k++) {
        late.gear[k].equip = -1;
        for (int i = 0; i < SHELF; i++) {
            put(k, i, (RepairWeapon){0});
        }
    }
    frame();
    before = now_;
    begin_with(PICK);
    choose_and_wait(1);
    expect(P_EMPTY);
    choose_and_wait(0);
    expect(P_KIND);
    untouched();
}

/* a repair begun: of the twin (stowed) or the equipped one */
static void start_repair(int stowed) {
    open_gear(MELEE);
    choose_and_wait(stowed ? 2 : 1);
    tell(1);
}

static void until(Phase p) {
    for (int i = 0; phase != p; i++) {
        assert(i < 400);
        frame();
    }
}

static void no_success(int page) {
    until_talk();
    expect(page);
    choose_and_wait(0);
    frames(2);
    assert(event_at == AT_MENU && phase == IDLE); /* no further repair from this prompt */
    menu_pick(PICK);
    until_talk();
    assert(event_at == AT_OFF);
}

static void failing(void) {
    for (int n = 1; n <= 2; n++) { /* the disarm refused, or failed: nothing was written */
        reset();
        disarm_state = n;
        begin_with(PICK);
        choose_and_wait(1);
        choose_and_wait(1);
        tell(1);
        no_success(P_NOTHING);
        assert(same_world(&before, &now_) && !gear_writes);
    }
    for (int n = 0; n < 2; n++) { /* a write the game swallows */
        open_gear(MELEE);
        choose_and_wait(1 + n);
        stuck_life = 1;
        tell(1);
        no_success(P_CHECK_GEAR);
        assert(now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].row[1].life == 7);
    }
    for (int n = 0; n < 5; n++) { /* while a stowed item settles */
        start_repair(1);
        assert(phase == SETTLE);
        frames(10);
        assert(now_.gear[MELEE].row[1].life == 15);
        if (n < 2) {
            late.gear[MELEE].equip = n ? 3 : 1;
        } else if (n == 2) {
            put(MELEE, 1, item("Weapon_Sword_163", 15));
        } else if (n == 3) {
            late.gear[MELEE].row[4].life = 15;
        } else {
            pos = 3;
        }
        no_success(n == 1 || n == 4 ? P_UNDONE : P_CHECK_GEAR);
        assert(now_.gear[MELEE].row[0].life == 7);
        assert(n == 2 || now_.gear[MELEE].row[1].life == (n == 1 || n == 4 ? 7 : 15));
    }
    start_repair(0); /* the equipped one written, then taken back: known, but still put away */
    until(STORE);
    frames(10);
    pos = 3;
    no_success(P_CHECK_GEAR);
    assert(now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].equip == -1 && !equips);
    /* another item in the place meanwhile; back in the place but not in hand; never equipped again */
    start_repair(0);
    frames(20);
    assert(phase == DISARM && now_.gear[MELEE].equip == -1);
    put(MELEE, 0, item("Weapon_Sword_163", 2));
    no_success(P_CHECK_GEAR);
    assert(!gear_writes && !equips && now_.gear[MELEE].row[0].life == 2);
    start_repair(0);
    until(EQUIP);
    actor_gone = 1;
    no_success(P_CHECK_GEAR);
    start_repair(0);
    stuck_equip = 1;
    no_success(P_CHECK_GEAR);
    before.gear[MELEE].equip = -1;
    only(MELEE, 0, 15);
}

/* each step of a repair left by the event, the switch or a load; a talk left the same way */
static void interrupted(void) {
    static const Phase at[] = {DISARM, STORE, EQUIP, SETTLE};
    for (int n = 0; n < 12; n++) {
        const Phase step = at[n % 4];
        start_repair(step == SETTLE);
        until(step);
        frames(step == STORE || step == SETTLE ? 10 : 0);
        const int i = step == SETTLE;
        const int undone = step == STORE || step == SETTLE;
        if (n < 4) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        } else if (n < 8) {
            on = 0;
        } else {
            loading = 1;
        }
        frame();
        assert(strstr(hud, step == DISARM ? "Check equipped" : "Check life"));
        frames(100);
        const int back = undone && n < 8; /* nothing is written while a save loads */
        assert(phase == IDLE && now_.gear[MELEE].row[i].life == (step == DISARM || back ? 7 : 15));
        assert(!undone || strstr(hud, back ? "Undone" : "Check life"));
        assert(equips == (step == EQUIP) && gear_writes == (step == DISARM ? 0 : 1 + back));
        on = 1;
        loading = 0;
        const int writes = gear_writes;
        event_at = AT_FIELD;
        signal_now = signal_late = PICK;
        frames(100);
        assert(gear_writes == writes); /* never resumed */
        use_campfire();
        menu_pick(PICK);
        until_talk();
        expect(P_KIND);
    }
    for (int n = 0; n < 6; n++) { /* in a talk: nothing changed, the game's own values back */
        reset();
        begin_with(n % 2 ? CRAFT : PICK);
        if (n < 2) {
            signal_now = signal_late = 13;
            event_at = AT_FIELD;
        } else {
            on = n >= 4;
            loading = n >= 4;
        }
        frames(LINGER + 5);
        assert(phase == IDLE && (n >= 4 || values_back()));
        on = 1;
        loading = 0;
        if (n >= 2) {
            tell(1); /* the player answers a talk nobody follows any more: the event ends it */
            until_talk();
            assert(event_at == AT_OFF);
        }
        untouched();
    }
    for (int n = 0; n < 4; n++) { /* a rollback swallowed, or with another item in the place: never called undone */
        start_repair(1);
        frames(10);
        stuck_life = 1;
        if (n % 2) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        } else {
            pos = 3;
        }
        frame();
        assert(phase == ROLLBACK && gear_writes == 2);
        if (n >= 2) {
            put(MELEE, 1, item("Weapon_Sword_163", 7));
        }
        if (n % 2) {
            frames(UNDO_MOST + 5);
            assert(phase == IDLE && strstr(hud, "Check life") && !strstr(hud, "Undone"));
        } else {
            no_success(P_CHECK_GEAR);
        }
        assert(gear_writes == 2 && now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].equip == 0);
    }
}

static void open_trade(int w, int a) {
    reset();
    late.wood = w;
    late.arrows = a;
    frame();
    before = now_;
    begin_with(CRAFT);
}

static void counts(int page, int w, int w1, int a, int a1) {
    expect(page);
    assert(read_.number[0] == w && read_.number[1] == w1 && read_.number[2] == a && read_.number[3] == a1);
}

static void crafting(void) {
    open_trade(8, 69); /* the preview alone changes nothing, however long; Back leaves it so */
    counts(P_TRADE, 8, 7, 69, 74);
    frames(3000);
    untouched();
    choose_and_wait(0);
    expect_menu();
    untouched();
    menu_pick(CRAFT);
    until_talk();
    choose_and_wait(1); /* one bundle, five arrows; the receipt; the preview anew */
    counts(P_CRAFTED, 8, 7, 69, 74);
    assert(now_.wood == 7 && now_.arrows == 74 && trades_in == 1 && trades_out == 1);
    choose_and_wait(0);
    counts(P_TRADE, 7, 6, 74, 79);
    choose_and_wait(1);
    counts(P_CRAFTED, 7, 6, 74, 79);
    before.wood = 6;
    before.arrows = 79;
    assert(same_world(&before, &now_) && trades_in == 2);
    open_trade(1, 994); /* the ends */
    choose_and_wait(1);
    counts(P_CRAFTED, 1, 0, 994, 999);
    choose_and_wait(0);
    counts(P_NO_WOOD, 0, 0, 999, 999);
    choose_and_wait(0);
    expect_menu();
    assert(trades_in == 1);
    open_trade(4, 995);
    counts(P_NO_ROOM, 4, 4, 995, 995);
    choose_and_wait(0);
    expect_menu();
    untouched();
    open_trade(3, 0);
    counts(P_TRADE, 3, 2, 0, 5);
    /* the stock changed behind the talk: the choice made for the old numbers does nothing, the new ones are shown */
    open_trade(8, 69);
    late.wood = 3;
    frame();
    choose_and_wait(1);
    counts(P_TRADE_CHANGED, 3, 2, 69, 74);
    assert(!trades_in && !trades_out);
    choose_and_wait(1);
    counts(P_CRAFTED, 3, 2, 69, 74);
    open_trade(8, 69);
    late.arrows = 996;
    frame();
    choose_and_wait(1);
    counts(P_NO_ROOM, 8, 8, 996, 996);
    assert(!trades_in);
    open_trade(8, 69); /* the two counts apart */
    disagree = 1;
    choose_and_wait(1);
    expect(P_STOCK_BUSY);
    assert(!trades_in);
    assert(!trade_start(8, 69));
    disagree = 0;
    assert(!trade_start(9, 69) && !trade_start(8, 68) && !trades_in); /* only ever against what was shown */
}

static void trades_failing(void) {
    for (int n = 0; n < 3; n++) { /* only the arrows, only the wood, neither */
        open_trade(8, 69);
        stuck_wood = n != 1;
        stuck_arrows = n != 0;
        tell(1);
        frames(6);
        stuck_wood = stuck_arrows = 0;
        until_talk();
        counts(P_NOT_CRAFTED, 8, 8, 69, 69);
        assert(same_world(&before, &now_));
        choose_and_wait(0); /* and it can be tried again */
        choose_and_wait(1);
        counts(P_CRAFTED, 8, 7, 69, 74);
    }
    open_trade(8, 69); /* the arrows came, the wood was not taken, and they cannot be taken back */
    stuck_wood = 1;
    tell(1);
    stuck_arrows = 1;
    until_talk();
    expect(P_CHECK_STOCK);
    assert(now_.wood == 8 && now_.arrows == 74 && trades_in == 1 && trades_out == 2);
    choose_and_wait(0);
    menu_pick(CRAFT);
    until_talk();
    expect(P_CHECK_STOCK); /* no further trade */
    assert(trades_in == 1);
    open_trade(8, 69); /* another change in the frame of the trade: no receipt */
    late.wood = 3;
    signal_late = signal_now; /* the wood lands with the answer */
    tell(1);
    until_talk();
    assert(talk == P_TRADE_CHANGED || talk == P_CHECK_STOCK);
    for (int n = 0; n < 4; n++) { /* the event ends, off, a load, another player: seen to its end or not known */
        open_trade(8, 69);
        tell(1);
        for (int i = 0; phase != TRADE; i++) {
            assert(i < 5);
            frame();
        }
        if (n == 0) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        }
        on = n != 1;
        loading = n == 2;
        who = n == 3 ? 10 : 9;
        frames(12);
        assert(trades_in == 1 && trades_out == 1 && now_.wood == 7 && now_.arrows == 74);
        assert(trade.state == (n < 2 ? READY : UNCERTAIN) && (n == 3 || strstr(hud, n < 2 ? "Crafted" : "Check wood")));
        on = 1;
        loading = 0;
        who = 9;
    }
}

/* ---- at random ---- */
static uint32_t seed_;

static int dice(int n) {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return (int)(seed_ % (uint32_t)n);
}

static void outside(void) {
    const int k = dice(GEAR_COUNT);
    const int i = dice(4);
    switch (dice(4)) {
        case 0:
            late.gear[k].equip = late.gear[k].row[i].name[0] ? i : -1;
            break;
        case 1:
            late.gear[k].row[i].life += late.gear[k].row[i].life > 1 ? -1 : 0;
            break;
        case 2:
            late.wood += dice(3);
            break;
        default:
            late.arrows += late.arrows > 9 ? -dice(3) : 1;
            break;
    }
}

/* what may have become of the pouch when nothing else touched it */
static void fair(void) {
    if (trade.state == READY && phase != TRADE) {
        assert(now_.arrows - before.arrows == 5 * (before.wood - now_.wood) && now_.wood <= before.wood);
    }
    for (int k = 0; k < GEAR_COUNT; k++) {
        const int equip = now_.gear[k].equip;
        assert(equip == before.gear[k].equip || (equip == -1 && disarms));
        for (int i = 0; i < SHELF; i++) {
            const RepairWeapon *a = &before.gear[k].row[i];
            const RepairWeapon *b = &now_.gear[k].row[i];
            assert(same_row(a, b, b->life));
            assert(b->life == a->life || (excluded(&gear_types[k], a) == BAR_NONE && b->life == repair_limit(a->name)));
        }
    }
}

static void at_random(void) {
    enum {
        ROUNDS = 1000,
        STEPS = 60
    };

    repairs_told = trades_told = 0;
    int stops = 0;
    for (int round = 0; round < ROUNDS; round++) {
        seed_ = 2463534242U + ((uint32_t)round * 7919U);
        const int others = round % 2;
        strict = 1;
        reset();
        strict = !others; /* a change from outside may land between a result and its talk */
        late.wood = 1 + dice(12);
        late.arrows = 960 + dice(40);
        frame();
        before = now_;
        for (int i = 0; i < STEPS; i++) {
            const int what = dice(24);
            if (event_at == AT_FIELD || event_at == AT_OFF || (event_at == AT_MENU && phase != OFFER)) {
                on = 1;
                pos = 0;
                event_at = AT_FIELD;
                signal_now = signal_late = 13;
                frames(3);
                use_campfire();
            } else if (event_at == AT_MENU) {
                menu_pick(dice(2) ? PICK : CRAFT);
            } else if (event_at == AT_TALK) {
                tell(dice(3) ? 1 + dice(2) : dice(ANSWERS));
            } else if (what < 18) {
                until_talk();
            } else if (what == 18) {
                stops++;
                signal_now = signal_late = 0;
                event_at = AT_FIELD;
            } else if (what == 19) {
                stops++;
                on = 0;
                frames(LOST);
                event_at = AT_FIELD;
                signal_now = signal_late = 13;
            } else if (what == 20) {
                stops++;
                pos = 3;
            } else {
                frames(dice(60));
            }
            if (others && !dice(4)) {
                outside();
            }
            frames(1);
            if (!others) {
                frames(2); /* writes under way land */
                fair();
            }
        }
    }
    strict = 1;
    (void)printf("     %d repairs and %d trades told, %d interruptions\n", repairs_told, trades_told, stops);
    assert(repairs_told > 200 && trades_told > 200 && stops > 200);
}

int main(int argc, char **argv) {
    (void)argv;
    noisy = argc > 1;
    assert(repair_limits("data/game/durability.txt") > 200 && repair_limit("Weapon_Sword_101") == 15);
    enabled = &on;
    bound = 1;
    selection.at.g_pouch_mgr = 0x39601e8;
    selection.pouch_equip_selected = equip_selected;
    atomic_store(&label, 1);
    prompts();
    puts("PASS prompts: orphan and stale requests, Rest untouched, moved, reloaded, expired");
    choosing();
    puts("PASS gear: pages, Back, twins, equipped sword, bow and shield, bonus, bows alike, repeat");
    refusing();
    puts("PASS refusals: every exclusion with its reason, changed pouch behind each talk, no agreement, empty");
    failing();
    puts("PASS failures: disarm, swallowed write, changes while it settles, replaced, not in hand, no resume");
    interrupted();
    puts("PASS interruptions: each step and each talk left by the event, the switch, a load; rollback that fails");
    crafting();
    puts("PASS trade: preview, Back, one for five, receipt, repeat, 0, 1, 994, 995, changed stock");
    trades_failing();
    puts("PASS trade failures: partial and refused reversed, unclear blocked, event gone, off, load");
    at_random();
    puts("PASS at random: every success true as told, nothing else ever changed");
    return 0;
}
