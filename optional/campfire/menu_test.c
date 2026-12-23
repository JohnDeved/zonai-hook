/* The campfire menu offline, through Use Campfire: menu.c, shop.h, pages.h, craft.h and the real src/sdk/repair.c
   against a pouch whose writes land a frame late and an event that asks, shows pages and tells answers as
   gen/campfire_ui.py's does. Every case ends by comparing the whole pouch with what may have changed. No game code
   runs. */
#include "menu.c"
#include "sdk/repair.c"

#include <assert.h>
#include <stdlib.h>
#include <sys/mman.h>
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

static char menu_type[SDK_NAME] = "Sell";
static int started; /* the screen's nodes over frames */
static int signal_now, signal_late, signal_writes;

/* the shops' scratch the talks read */
typedef struct {
    int number[NUMBERS];
    char name[NAMES][SDK_NAME];
} Values;

static const Values values_of_the_game = {{0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0}, {"", "", "", ""}};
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
    if (!strcmp(p, "UI_ShopMenuType")) {
        snprintf(v, SDK_NAME, "%s", menu_type);
        return 1;
    }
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
    if (strstr(a, "ScreenName=ShopMenu_00")) {
        started++;
        return 78;
    }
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

static uint8_t *image; /* the native screen's test: a main of our own */

static int write_game(uint64_t at, const void *bytes, size_t n) {
    assert(image && at > 0x1000);
    memcpy((void *)(uintptr_t)at, bytes, n);
    return 1;
}

static int read_game(uint64_t at, void *out, size_t n) {
    if (image) {
        if (at < 0x1000) {
            return 0;
        }
        memcpy(out, (const void *)(uintptr_t)at, n);
        return 1;
    }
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

static ZNHost host = {.size = sizeof(ZNHost), .hud = hud_set, .log = say, .read = read_game, .write = write_game};
const ZNHost *zn_host = &host;

/* ---- the shop screen: comes and goes over some frames, its buttons go on and off a frame after they were asked to
 * ---- */
static struct {
    int loaded, moving, open, input, input_late, kind, opens, closes, dressed, camera, dial, dialled, typed;
    int category, index, back, refreshes, slow;
    int no_fire, no_load, never_up, never_gone, bad_dress, lost, refused, laying, never_filled, scribbles;
} fs;

static int fs_ready(enum ShopKind kind) {
    return !fs.loaded && !(kind == SHOP_BUY && fs.no_fire);
}

static int fs_load(enum ShopKind kind) {
    assert(!fs.loaded && !loading);
    fs.kind = (int)kind;
    fs.typed = fs.loaded = 1;
    fs.moving = 6;
    return !fs.no_load;
}

static int fs_dress(enum ShopKind kind) {
    assert((int)kind == fs.kind && fs.typed);
    if (fs.moving) {
        return 0;
    }
    fs.dressed = !fs.bad_dress;
    return fs.bad_dress ? -1 : 1;
}

static int fs_open(void) {
    assert(fs.dressed && !fs.open);
    fs.opens++;
    fs.camera = 1;
    fs.moving = 12;
    fs.laying = 20;
    fs.open = 1;
    return 1;
}

static int fs_up(void) {
    return fs.open && !fs.moving && !fs.never_up && !fs.lost;
}

static void fs_input(int o) {
    fs.input_late = o;
}

static int fs_input_done(void) {
    return fs.input == fs.input_late;
}

static int fs_back(void) {
    const int b = fs.back && fs.input;
    fs.back = 0;
    return b;
}

static int fs_cursor(int *c, int *i) {
    *c = fs.category;
    *i = fs.index;
    return 1;
}

static int fs_filled(void) {
    assert(fs.open);
    return !fs.never_filled && !fs.laying;
}

static int fs_fine(void) {
    assert(fs.open);
    return !fs.refused;
}

static int fs_dial(int most) {
    assert(most >= 1 && !fs.input); /* never while the screen takes buttons */
    fs.dial = most;
    return 1;
}

static int fs_dialled(int *n) {
    *n = fs.dialled;
    return 1;
}

static void fs_refresh(void) {
    fs.refreshes++;
    fs.laying = 5; /* its rows are laid out anew */
}

static int fs_close(void) {
    fs.closes++;
    fs.dressed = fs.input = fs.input_late = 0;
    fs.moving = 10;
    return 1;
}

static void fs_let_go(void) {
    fs.camera = fs.typed = fs.dressed = 0;
}

static int fs_gone(void) {
    if (fs.moving || fs.never_gone) {
        return 0;
    }
    fs.loaded = fs.open = fs.input = fs.input_late = 0;
    fs_let_go();
    return 1;
}

static void fs_undress(void) {
    fs.dressed = 0;
}

static const ShopOps fake_shop = {
    fs_ready,
    fs_load,
    fs_dress,
    fs_open,
    fs_up,
    fs_input,
    fs_input_done,
    fs_back,
    fs_cursor,
    fs_filled,
    fs_fine,
    fs_dial,
    fs_dialled,
    fs_refresh,
    fs_close,
    fs_gone,
    fs_let_go,
    fs_undress,
};

/* nothing of the screen is left behind */
static void shop_left(void) {
    assert(shop.step == SHOP_SHUT && !fs.loaded && !fs.camera && !fs.typed && !fs.dressed && !shop_listening);
}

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
        const int n = trade.cost;
        assert(n == fs.dialled && now_.wood == trade.bundles - n && now_.arrows == trade.stock + (5 * n));
        assert(read_.number[4] == n && read_.number[5] == 5 * n);
        assert(read_.number[0] == now_.wood + n && read_.number[1] == now_.wood);
        assert(read_.number[2] == now_.arrows - (5 * n) && read_.number[3] == now_.arrows);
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
            assert(!fs.input && !shop_listening); /* one press never answers both */
            assert(
                (talk != P_TRADE && talk != P_TRADE_CHANGED) || fs.dial == trades_most(read_.number[0], read_.number[2])
            );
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

/* the native screen's own calls */
static char nodes_run[1024];
static uint64_t fire_actor;

int node_run_text(const char *name, const char *args, uint64_t owner, char *out, size_t n, int force) {
    assert(!force);
    (void)owner;
    snprintf(out, n, "ran");
    const size_t at = strlen(nodes_run);
    snprintf(nodes_run + at, sizeof nodes_run - at, "%s(%s) ", name, args);
    return 1;
}

int sdk_gd_set_enum(const char *p, const char *v) {
    assert(!strcmp(p, "UI_ShopMenuType"));
    snprintf(menu_type, sizeof menu_type, "%s", v);
    return 1;
}

uint64_t sdk_actor_find(const char *name) {
    return !strcmp(name, "FireWood") ? fire_actor : 0;
}

static uint32_t on = 1;

static void frame(void) {
    event_frame();
    menu_frame_tick();
    fs.laying -= fs.laying > 0;
    if (fs.open) { /* the screen's cells: their counts, over whatever anybody else keeps there */
        const char *volatile signal = signal_path;
        if (!strcmp(signal, "SimpleIntForMessage")) {
            signal_late = 6 + (fs.moving % 2 * 7);
        }
        if (fs.scribbles && values_in && !posted) {
            fs.scribbles--;
            values_late.number[0] = 99; /* SimpleIntForMessage2 is the cells' too */
        }
    }
    fs.slow -= fs.slow > 0;
    fs.input = fs.slow ? fs.input : fs.input_late;
    fs.moving -= fs.moving > 0;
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

static int shopping(void) {
    return shop.step == SHOP_INPUT && atomic_load(&shop_listening) && phase == SHOP;
}

/* on until a talk is up, the screen is the player's, or the event is back in its menu, or said it cannot */
static void until_talk(void) {
    for (int i = 0; (event_at == AT_WAIT || event_at == AT_TOLD) && !shopping(); i++) {
        assert(i < 1500);
        frame();
    }
}

/* A on the grid's place, or on the list */
static void press(void) {
    assert(shopping());
    atomic_store(&shop_pressed, 1);
    frame();
    until_talk();
}

static void pick_gear(int k, int i) {
    fs.category = gear_types[k].category;
    fs.index = i;
    press();
}

static void back_out(void) {
    assert(shopping());
    fs.back = 1;
    frame();
    until_talk();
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
    shop_left();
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
    fs = (__typeof__(fs)){.category = POUCH_CATEGORY_WEAPON, .dialled = 1};
    memset(&shop, 0, sizeof shop);
    atomic_store(&shop_listening, 0);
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

static void open_gear(void) {
    reset();
    begin_with(PICK);
    assert(shopping() && fs.kind == SHOP_GEAR && !talks);
}

static void shows(int k, int i, int left, int most, int able) {
    const ShopView *v = shop_view();
    assert(v->row[k][i].left == left && v->row[k][i].most == most && v->row[k][i].able == able);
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
    /* every item is in the grid with what its details show, as long as the player likes; B leads out */
    open_gear();
    shows(MELEE, 0, 7, 15, 1);
    shows(MELEE, 1, 7, 15, 1);
    shows(MELEE, 3, 5, 16, 1);
    shows(MELEE, 4, 16, 16, 0);
    shows(MELEE, 10, 1, 0, 0); /* its most not known */
    shows(BOW_GEAR, 1, 4, 25, 1);
    shows(SHIELD_GEAR, 0, 20, 23, 1);
    assert(!shop_view()->row[MELEE][12].name[0]);
    frames(3000);
    assert(shopping());
    fs.category = POUCH_CATEGORY_WEAPON; /* a free place, an arrow beside the bows: nothing */
    fs.index = 15;
    press();
    fs.category = POUCH_CATEGORY_ARROW;
    fs.index = 0;
    press();
    assert(shopping() && !talks);
    pick_gear(MELEE, 1);
    expect(P_CONFIRM + 1); /* fused, not equipped */
    assert(
        read_.number[0] == 2 && read_.number[1] == 7 && read_.number[2] == 15 && !strcmp(read_.name[1], "Item_Ore_D")
    );
    frames(3000);
    expect(P_CONFIRM + 1);
    choose_and_wait(0); /* Back from the confirmation: the grid, where it was */
    assert(shopping() && fs.opens == 1 && fs.refreshes == 1);
    back_out();
    expect_menu();
    untouched();
    assert(fs.opens == 1 && fs.closes == 1);

    /* the equipped one's exact twin, not equipped */
    open_gear();
    pick_gear(MELEE, 1);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    assert(gear_writes == 1 && !disarms && !equips && raises == 1);
    only(MELEE, 1, 15);
    choose_and_wait(0); /* read: the grid as it is now, another one from the same prompt */
    assert(shopping() && fs.opens == 1);
    shows(MELEE, 1, 15, 15, 0);
    pick_gear(MELEE, 2);
    assert(read_.number[0] == 3);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    only(MELEE, 2, 15);
    choose_and_wait(0);
    back_out();
    expect_menu();

    /* the equipped one: put away, written, the same place equipped again */
    open_gear();
    pick_gear(MELEE, 0);
    expect(P_CONFIRM + 3);
    choose_and_wait(1);
    expect(P_REPAIRED + 1);
    assert(disarms == 1 && equips == 1 && gear_writes == 1);
    only(MELEE, 0, 15);

    /* an attack bonus; bows alike, one with a Bow Fuse; a shield with none equipped */
    open_gear();
    pick_gear(MELEE, 8);
    expect(P_CONFIRM);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(MELEE, 8, 16);
    open_gear();
    pick_gear(BOW_GEAR, 1);
    expect(P_CONFIRM + 1);
    assert(read_.number[0] == 2 && !strcmp(read_.name[1], "Item_Ore_D")); /* told apart by its fuse and its number */
    choose_and_wait(0);
    pick_gear(BOW_GEAR, 2);
    expect(P_CONFIRM);
    assert(read_.number[0] == 3);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(BOW_GEAR, 2, 25);
    open_gear();
    pick_gear(SHIELD_GEAR, 0);
    choose_and_wait(1);
    expect(P_REPAIRED);
    only(SHIELD_GEAR, 0, 23);

    /* an equipped bow and shield as the sword */
    for (int k = BOW_GEAR; k < GEAR_COUNT; k++) {
        reset();
        late.gear[k].row[0].life = 5;
        late.gear[k].equip = 0;
        frames(2);
        before = now_;
        begin_with(PICK);
        pick_gear(k, 0);
        expect(P_CONFIRM + 2);
        choose_and_wait(1);
        expect(P_REPAIRED);
        assert(disarms == 1 && equips == 1 && gear_writes == 1);
        only(k, 0, k == BOW_GEAR ? 25 : 23);
    }
}

static void refusing(void) {
    /* what cannot be repaired: grey, its reason on A, then the grid again */
    static const int slot[] = {4, 5, 6, 7, 9, 10, 11};
    static const int why[] = {BAR_FULL, BAR_MASTER, BAR_EXTRA, BAR_DURABILITY, BAR_BONUS, BAR_UNKNOWN, BAR_UNKNOWN};
    open_gear();
    for (int i = 0; i < 7; i++) {
        assert(!shop_view()->row[MELEE][slot[i]].able);
        pick_gear(MELEE, slot[i]);
        expect(P_BARRED + why[i] - 1);
        assert(read_.number[0] == slot[i] + 1);
        choose_and_wait(0);
        assert(shopping());
    }
    untouched();
    /* the pouch changed behind the grid (before it looked again), or behind the confirmation: told, nothing repaired */
    for (int n = 0; n < 8; n++) {
        open_gear();
        if (n >= 4) {
            pick_gear(MELEE, 1);
            expect(P_CONFIRM + 1);
        }
        looked = 0;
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
        if (n >= 4) {
            choose_and_wait(1);
        } else {
            pick_gear(MELEE, 1);
        }
        expect(P_CHANGED);
        choose_and_wait(0);
        assert(shopping());
        untouched();
    }
    open_gear(); /* changed longer ago: the grid's own numbers follow */
    late.gear[MELEE].row[1].life = 3;
    frames(LOOK + 3);
    shows(MELEE, 1, 3, 15, 1);
    before = now_;
    pick_gear(MELEE, 1);
    assert(talk == P_CONFIRM + 1 && read_.number[1] == 3);
    /* another actor of the player's: out, nothing done */
    for (int n = 0; n < 2; n++) {
        open_gear();
        if (n) {
            pick_gear(MELEE, 1);
        }
        who = 10;
        if (n) {
            choose_and_wait(1);
            expect(P_CHANGED);
            tell(0);
        }
        frames(400);
        shop_left();
        assert(!gear_writes && !disarms);
    }
    /* the equipped item's actor does not agree with its place: grey, its twin is not */
    reset();
    wrong_actor_life = 1;
    begin_with(PICK);
    assert(!shop_view()->row[MELEE][0].able && shop_view()->row[MELEE][1].able);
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
    pick_gear(MELEE, 0);
    assert(shopping());
    back_out();
    expect_menu();
    untouched();
}

/* the screen itself failing: the event says it cannot, or goes on; nothing is left behind or changed */
static void written_over(void) {
    /* each screen by itself, for a minute, its cells writing all the time: it stays, nothing is written by us */
    for (int n = 0; n < 2; n++) {
        reset();
        begin_with(n ? CRAFT : PICK);
        assert(shopping());
        const int ours = signal_writes;
        frames(1800);
        assert(shopping() && !talks && fs.opens == 1 && !fs.closes && signal_writes > ours);
        back_out();
        expect_menu();
        untouched();
    }
    /* a page's numbers written over before it is up: written again, and never shown wrong */
    for (int n = 1; n <= 14; n += 13) {
        reset();
        begin_with(PICK);
        fs.scribbles = n;
        pick_gear(MELEE, 1);
        expect(P_CONFIRM + 1);
        assert(read_.number[0] == 2 && read_.number[1] == 7);
    }
    reset(); /* they never stay: no talk, no change, back to the event's menu */
    begin_with(PICK);
    fs.scribbles = 100000;
    pick_gear(MELEE, 1);
    assert(!talks);
    fs.scribbles = 0;
    expect_menu();
    untouched();
    /* a list whose row never comes: never the player's, nothing charged, and the event says it cannot */
    reset();
    fs.never_filled = 1;
    begin_with(CRAFT);
    frames(400);
    assert(event_at == AT_OFF && !talks && fs.opens == 1);
    shop_left();
    untouched();
}

static void screens(void) {
    for (int n = 0; n < 12; n++) {
        reset();
        fs.no_load = n < 2;
        fs.bad_dress = n / 2 == 1;
        fs.never_up = n / 2 == 2;
        fs.no_fire = n / 2 == 3;
        begin_with(n % 2 ? CRAFT : PICK);
        if (n / 2 == 4) {
            assert(shopping());
            fs.lost = 1; /* closed by something else */
            until_talk();
            frames(400);
        } else if (n / 2 == 5) { /* never goes: the event is not kept waiting, and it is not opened again */
            fs.never_gone = 1;
            back_out();
            for (int i = 0; event_at != AT_MENU; i++) {
                assert(i < 700);
                frame();
            }
            assert(!fs.camera && !fs.typed);
            menu_pick(n % 2 ? CRAFT : PICK);
            until_talk();
        }
        if (n == 6) { /* repairs need no fire of ours */
            assert(shopping());
            continue;
        }
        frames(400);
        assert(event_at == AT_OFF && native_offs == 1 && !talks && phase == IDLE);
        assert(fs.opens <= 1);
        if (n > 1 && n < 10) {
            shop_left();
        }
        untouched();
    }
    shop.broken = 0;
}

/* a repair begun: of the twin (stowed) or the equipped one */
static void start_repair(int stowed) {
    open_gear();
    pick_gear(MELEE, stowed ? 1 : 0);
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
    shop_left();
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
        pick_gear(MELEE, 0);
        tell(1);
        no_success(P_NOTHING);
        assert(same_world(&before, &now_) && !gear_writes);
    }
    for (int n = 0; n < 2; n++) { /* a write the game swallows */
        open_gear();
        pick_gear(MELEE, n);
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
        frames(60);
        shop_left();
        use_campfire();
        menu_pick(PICK);
        until_talk();
        assert(shopping());
    }
    for (int n = 0; n < 12; n++) { /* on the screen or in a talk: nothing changed, the game's own values back */
        reset();
        begin_with(n % 2 ? CRAFT : PICK);
        const int in_talk = n >= 6;
        if (in_talk) {
            pick_gear(MELEE, 1);
            assert(event_at == AT_TALK);
        }
        if (n % 6 < 2) {
            signal_now = signal_late = 13;
            event_at = AT_FIELD;
        } else {
            on = n % 6 >= 4;
            loading = n % 6 >= 4;
        }
        frames(LINGER + 30);
        on = 1;
        loading = 0;
        frames(30);
        assert(phase == IDLE && (n % 6 >= 4 || values_back()));
        shop_left();
        if (in_talk && n % 6 >= 2) {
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
    assert(shopping() && fs.kind == SHOP_BUY && !talks);
}

static void ask_trade(int w, int a) {
    open_trade(w, a);
    press();
}

static void counts(int page, int w, int w1, int a, int a1) {
    expect(page);
    assert(read_.number[0] == w && read_.number[1] == w1 && read_.number[2] == a && read_.number[3] == a1);
}

/* the number set on the dial, then the choice made */
static void make(int n) {
    fs.dialled = n;
    choose_and_wait(1);
}

static void crafting(void) {
    ask_trade(8, 69); /* the list and the talk alone change nothing, however long; Back leads to the list, then out */
    counts(P_TRADE, 8, 7, 69, 74);
    assert(fs.dial == 8);
    frames(3000);
    untouched();
    choose_and_wait(0);
    assert(shopping());
    back_out();
    expect_menu();
    untouched();
    menu_pick(CRAFT);
    until_talk();
    press();
    make(1); /* one bundle, five arrows; the receipt; the list again */
    counts(P_CRAFTED, 8, 7, 69, 74);
    assert(now_.wood == 7 && now_.arrows == 74 && trades_in == 1 && trades_out == 1);
    choose_and_wait(0);
    assert(shopping());
    press();
    counts(P_TRADE, 7, 6, 74, 79);
    make(4); /* several at once: charged once */
    counts(P_CRAFTED, 7, 3, 74, 94);
    before.wood = 3;
    before.arrows = 94;
    assert(same_world(&before, &now_) && trades_in == 2 && trades_out == 2);
    ask_trade(1, 994); /* the ends */
    assert(fs.dial == 1);
    make(1);
    counts(P_CRAFTED, 1, 0, 994, 999);
    choose_and_wait(0);
    press();
    counts(P_NO_WOOD, 0, 0, 999, 999);
    choose_and_wait(0);
    back_out();
    expect_menu();
    assert(trades_in == 1);
    ask_trade(300, 960); /* room for seven only */
    assert(fs.dial == 7);
    make(7);
    counts(P_CRAFTED, 300, 293, 960, 995);
    ask_trade(4, 995);
    counts(P_NO_ROOM, 4, 4, 995, 995);
    choose_and_wait(0);
    assert(shopping());
    untouched();
    open_trade(8, 69); /* its buttons go off late: no talk before they have */
    fs.slow = 60;
    press();
    assert(!fs.slow);
    counts(P_TRADE, 8, 7, 69, 74);
    for (int n = 0; n < 4; n++) { /* a number the talk could not have offered */
        ask_trade(3, 0);
        make(n == 0 ? 0 : n == 1 ? 4 : n == 2 ? -1 : 100000);
        expect(P_STOCK_BUSY);
        untouched();
    }
    /* the stock changed behind the talk: the choice made for the old numbers does nothing, the new ones are shown */
    ask_trade(8, 69);
    late.wood = 3;
    frame();
    make(2);
    counts(P_TRADE_CHANGED, 3, 2, 69, 74);
    assert(!trades_in && !trades_out && fs.dial == 3);
    make(2);
    counts(P_CRAFTED, 3, 1, 69, 79);
    ask_trade(8, 69);
    late.arrows = 996;
    frame();
    make(1);
    counts(P_NO_ROOM, 8, 8, 996, 996);
    assert(!trades_in);
    ask_trade(8, 69); /* the two counts apart */
    disagree = 1;
    make(1);
    expect(P_STOCK_BUSY);
    assert(!trades_in);
    assert(!trade_start(8, 69, 1));
    disagree = 0;
    assert(!trade_start(9, 69, 1) && !trade_start(8, 68, 1) && !trades_in); /* only ever against what was shown */
    assert(!trade_start(8, 69, 0) && !trade_start(8, 69, 9) && !trades_in);
}

static void trades_failing(void) {
    for (int n = 0; n < 6; n++) { /* only the arrows, only the wood, neither */
        const int times = n < 3 ? 1 : 6;
        ask_trade(8, 69);
        stuck_wood = n % 3 != 1;
        stuck_arrows = n % 3 != 0;
        fs.dialled = times;
        tell(1);
        frames(6);
        stuck_wood = stuck_arrows = 0;
        until_talk();
        counts(P_NOT_CRAFTED, 8, 8, 69, 69);
        assert(same_world(&before, &now_));
        choose_and_wait(0); /* and it can be tried again */
        press();
        make(times);
        counts(P_CRAFTED, 8, 8 - times, 69, 69 + (5 * times));
    }
    ask_trade(8, 69); /* the arrows came, the wood was not taken, and they cannot be taken back */
    stuck_wood = 1;
    fs.dialled = 2;
    tell(1);
    stuck_arrows = 1;
    until_talk();
    expect(P_CHECK_STOCK);
    assert(now_.wood == 8 && now_.arrows == 79 && trades_in == 1 && trades_out == 2);
    choose_and_wait(0);
    frames(5);
    menu_pick(CRAFT);
    until_talk();
    expect(P_CHECK_STOCK); /* no further trade, no list */
    assert(trades_in == 1 && fs.opens == 1);
    ask_trade(8, 69); /* another change in the frame of the trade: no receipt */
    late.wood = 3;
    signal_late = signal_now; /* the wood lands with the answer */
    tell(1);
    until_talk();
    assert(talk == P_TRADE_CHANGED || talk == P_CHECK_STOCK);
    for (int n = 0; n < 4; n++) { /* the event ends, off, a load, another player: seen to its end or not known */
        ask_trade(8, 69);
        fs.dialled = 3;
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
        assert(trades_in == 1 && trades_out == 1 && now_.wood == 5 && now_.arrows == 84);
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
            shop.broken = 0;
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
                fs.dialled = 1 + dice(fs.dial > 0 ? fs.dial : 1);
                tell(dice(3) ? 1 : 0);
            } else if (shopping() && what < 16) {
                if (dice(8)) {
                    pick_gear(dice(GEAR_COUNT), dice(12));
                } else {
                    back_out();
                }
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

/* ---- the native screen against objects laid out as 1.4.3's: no game code runs ---- */
typedef struct {
    uint8_t b[0x600];
} Object;

static Object o_ui, o_screen, o_panel, o_price, o_have, o_icon, o_layout[3], o_pane[3], o_grid, o_grid2, o_rows,
    o_row[2], o_cell[10], o_list, o_pouch, o_fire, o_parts, o_goods, o_pad;
static uint64_t o_row_list[2], o_cell_list[2][5], pointer_ui, pointer_pouch, pointer_data;
static int native_loaded, native_tab, native_index, greys[10], setups, moves, decides, shows_, flag_sets, put_n;
static char put_label[8][40];
static const char *got_label;

static void word(Object *o, size_t at, uint64_t v, size_t n) {
    memcpy(o->b + at, &v, n);
}

static void link_to(Object *o, size_t at, const void *to) {
    word(o, at, (uint64_t)(uintptr_t)to, 8);
}

static uint64_t n_find(uint64_t ui, uint32_t hash) {
    assert(ui == (uint64_t)(uintptr_t)&o_ui && hash == SHOP_HASH);
    return native_loaded ? (uint64_t)(uintptr_t)&o_screen : 0;
}

static int in_turn; /* the screen's own calls run */
static Object o_rows2, o_lrow, o_ware, o_pay;
static uint64_t o_lrows[1], o_buttons[1] = {5};
static char ware[SDK_NAME] = "Obj_ArrowBundle_A_01", paid[SDK_NAME] = "Obj_FireWoodBundle";
static int list_hidden, selected_;

/* as the game's: only a row laid out has goods, and a hidden list's never is */
static uint64_t n_goods(uint64_t list, uint64_t button) {
    uint32_t number = 0;
    assert(list == (uint64_t)(uintptr_t)&o_list && in_turn);
    memcpy(&number, o_lrow.b + 0x38, 4);
    return button == 5 && number == 0 && !list_hidden ? (uint64_t)(uintptr_t)&o_ware : 0;
}

static void n_select(uint64_t s, uint64_t button) {
    assert(s == (uint64_t)(uintptr_t)&o_screen && button == 5 && in_turn);
    selected_++;
}

static void n_show(uint64_t part, int how) {
    assert(part == (uint64_t)(uintptr_t)&o_grid && !how);
    shows_++;
}

static void n_clear(void *t) {
    memset(t, 0, 24);
}

static int n_get(void *t, const char **file, const char **what, int one) {
    (void)t;
    assert(!strcmp(*file, "LayoutMsg/ShopMenu_00") && one == 1);
    got_label = *what;
    return 1;
}

static int n_put(uint64_t layout, const char *pane, void *t, int one, void *more) {
    (void)t;
    assert(layout && pane && one == 1 && !more);
    snprintf(put_label[put_n++ % 8], sizeof put_label[0], "%s", got_label);
    return 1;
}

static void n_mode(uint64_t part, int m) {
    (void)part;
    (void)m;
}

static void n_grey(uint64_t cell, int g) {
    for (int i = 0; i < 10; i++) {
        if (cell == (uint64_t)(uintptr_t)&o_cell[i]) {
            greys[i] = g;
            return;
        }
    }
    abort();
}

static void n_link(uint64_t head, void *l) {
    const ShopLink *k = l;
    assert(head == (uint64_t)(uintptr_t)&o_screen + 0xb0 && k->at == 0 && k->id == -1 && k->next == 1 && k->vtable);
    ((ShopLink *)l)->at = head;
}

static void n_tabs(uint64_t grid, int a, int b) {
    assert(grid == (uint64_t)(uintptr_t)&o_grid && a == 1 && b == 3); /* bows, shields, weapons */
}

static void n_index(uint64_t p, int i, int tab) {
    assert(p == (uint64_t)(uintptr_t)&o_pouch);
    native_index = i;
    native_tab = tab;
}

static void n_tab(uint64_t p, int tab) {
    assert(p == (uint64_t)(uintptr_t)&o_pouch && tab == native_tab);
}

static int links_made, links_cut, opened, closed_to_us, unlocks, refreshes_, turns;
static int total_on; /* "Total Price", in Rupees: the game shows it as A is pressed on goods (seen: from the second
                        trade on) */

static void n_total(uint64_t part, int show, int at_once) {
    assert(part == (uint64_t)(uintptr_t)&o_panel && !show && at_once && in_turn);
    total_on = 0;
}

static int n_link_set(uint64_t link, uint64_t whom, int how) {
    assert(!how && (link == (uint64_t)(uintptr_t)&o_screen + 0x1e8 || link == (uint64_t)(uintptr_t)&o_list + 0x50));
    assert(!whom || whom == fire_actor);
    links_made += whom != 0;
    links_cut += whom == 0;
    return whom != 0;
}

/* the game's rule: only in the screen's turn */
static ShopOpened n_link_open(uint64_t link, uint64_t whom, int one) {
    assert(link && !whom && one == 1 && in_turn);
    opened++;
    return closed_to_us ? (ShopOpened){0} : (ShopOpened){.object = 0x7000, .actor = fire_actor, .locked = 1};
}

static void n_unlock(uint64_t lock) {
    assert(lock == 0x7020);
    unlocks++;
}

static void n_refresh(uint64_t s) {
    assert(s == (uint64_t)(uintptr_t)&o_screen && in_turn);
    refreshes_++;
}

static void n_turn(uint64_t s) {
    (void)s;
    assert(in_turn);
    turns++;
}

static void n_flag(uint64_t data, int v, uint32_t hash) {
    assert(data == 0x5000 && v == 1 && hash == 0xe4f12c84U);
    flag_sets++;
}

static void n_cursor(uint64_t p, int *c, int *i) {
    static const int category[] = {0, POUCH_CATEGORY_BOW, POUCH_CATEGORY_SHIELD, POUCH_CATEGORY_WEAPON};
    assert(p == (uint64_t)(uintptr_t)&o_pouch);
    *c = category[native_tab];
    *i = native_index;
}

static void n_setup(uint64_t s) {
    (void)s;
    setups++;
}

static int native_next = -1, grey_seen; /* where the game puts the cursor; whether it found that cell grey */

static void n_moved(uint64_t s, uint64_t b) {
    (void)s;
    (void)b;
    if (native_next >= 0) {
        grey_seen = greys[native_next];
        native_index = native_next;
        native_next = -1;
    }
    moves++;
}

static void n_decided(uint64_t s, uint64_t b) {
    (void)s;
    (void)b;
    decides++;
}

static uint64_t n_pad(uint64_t s) {
    (void)s;
    return (uint64_t)(uintptr_t)&o_pad;
}

static void image_word(uint32_t at, uint64_t v, size_t n) {
    memcpy(image + at, &v, n);
}

static int pane_on(int i) {
    return (o_pane[i].b[PANE_FLAGS] & PANE_VISIBLE) != 0;
}

/* the table's slot called as the game would */
static void slot2(int slot, uint64_t button) {
    uint64_t table = 0;
    uint64_t fn = 0;
    memcpy(&table, o_screen.b, 8);
    memcpy(&fn, (const void *)(uintptr_t)(table + (8ULL * (unsigned)slot)), 8);
    in_turn = 1;
    ((void (*)(uint64_t, uint64_t))(uintptr_t)fn)((uint64_t)(uintptr_t)&o_screen, button);
    in_turn = 0;
}

static void native_world(void) {
    const uint64_t at = (uint64_t)(uintptr_t)image;
    for (size_t i = 0; i < sizeof shop_places / sizeof shop_places[0]; i++) {
        image_word(shop_places[i].at, shop_places[i].word, 4);
    }
    image_word(SHOP_VTABLE + (8 * SLOT_CURSOR), at + 0x217da44, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_DECIDE), at + 0x217f9dc, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_SETUP), at + 0x217c028, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_FRAME), at + 0x217c7b0, 8);
    pointer_ui = (uint64_t)(uintptr_t)&o_ui;
    pointer_pouch = (uint64_t)(uintptr_t)&o_pouch;
    pointer_data = 0x5000;
    image_word(SHOP_UI, (uint64_t)(uintptr_t)&pointer_ui, 8);
    image_word(SHOP_POUCH, (uint64_t)(uintptr_t)&pointer_pouch, 8);
    image_word(SHOP_GAME_DATA, (uint64_t)(uintptr_t)&pointer_data, 8);
    image_word(SHOP_LINK_CLASS, at + 0x391cbe0, 8);
    link_to(&o_screen, 0, image + SHOP_VTABLE);
    link_to(&o_screen, SHOP_PANEL, &o_panel);
    link_to(&o_screen, SHOP_GRID, &o_grid);
    link_to(&o_screen, SHOP_LIST, &o_list);
    link_to(&o_list, LIST_ROWS, &o_rows2);
    word(&o_rows2, 0x58, 1, 4);
    link_to(&o_rows2, 0x60, o_lrows);
    o_lrows[0] = (uint64_t)(uintptr_t)&o_lrow;
    word(&o_lrow, 0x20, 1, 4);
    word(&o_lrow, 0x38, 0x7fffffff, 4);
    link_to(&o_lrow, 0x28, o_buttons);
    link_to(&o_ware, 0, ware);
    word(&o_ware, 0x90, 1, 4);
    link_to(&o_ware, 0x98, &o_pay);
    link_to(&o_pay, 0, paid);
    word(&o_pay, 0x50, 1, 4);
    link_to(&o_panel, PANEL_PRICE, &o_price);
    link_to(&o_panel, PANEL_HAVE, &o_have);
    link_to(&o_price, PRICE_ICON, &o_icon);
    Object *parts[] = {&o_price, &o_have, &o_icon};
    for (int i = 0; i < 3; i++) {
        link_to(parts[i], PART_LAYOUT, &o_layout[i]);
        link_to(&o_layout[i], 0x18, &o_pane[i]);
        o_pane[i].b[PANE_FLAGS] = PANE_VISIBLE;
    }
    link_to(&o_grid, 0x50, &o_grid2);
    link_to(&o_grid2, 0x38, &o_rows);
    word(&o_rows, 0x58, 2, 4);
    link_to(&o_rows, 0x60, o_row_list);
    for (int r = 0; r < 2; r++) {
        o_row_list[r] = (uint64_t)(uintptr_t)&o_row[r];
        word(&o_row[r], 0x38, (uint64_t)r, 4);
        word(&o_row[r], 0x40, 5, 4);
        link_to(&o_row[r], 0x48, o_cell_list[r]);
        for (int c = 0; c < 5; c++) {
            o_cell_list[r][c] = (uint64_t)(uintptr_t)&o_cell[(r * 5) + c];
            word(&o_cell[(r * 5) + c], 0xa8, 0x9000U + (unsigned)((r * 5) + c), 8);
        }
    }
    link_to(&o_fire, ACTOR_COMPONENTS, &o_parts);
}

static void natively(void) {
    reset();
    look(); /* the view the details read */
    shop_ops = &shop_native;
    image = mmap(NULL, 0x3a00000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    assert(image != MAP_FAILED);
    host.main = image;
    assert(!shop_bind()); /* another build's words: never used */
    native_world();
    image_word(SHOP_VTABLE + (8 * SLOT_CURSOR), 1, 8);
    assert(!shop_bind());
    native_world();
    assert(shop_bind());
    sg = (__typeof__(sg)){
        .find = n_find,
        .goods_of = n_goods,
        .show = n_show,
        .text_clear = n_clear,
        .text_get = n_get,
        .text_put = n_put,
        .have_mode = n_mode,
        .panel_mode = n_mode,
        .cell_grey = n_grey,
        .link_add = n_link,
        .tabs = n_tabs,
        .tab_index = n_index,
        .tab_set = n_tab,
        .flag_set = n_flag,
        .select = n_select,
        .link_set = n_link_set,
        .link_open = n_link_open,
        .unlock = n_unlock,
        .refresh = n_refresh,
        .total = n_total,
        .cursor = n_cursor,
    };
    image_word(SHOP_VTABLE + (8 * SLOT_CURSOR), (uint64_t)(uintptr_t)n_moved, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_DECIDE), (uint64_t)(uintptr_t)n_decided, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_SETUP), (uint64_t)(uintptr_t)n_setup, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_FRAME), (uint64_t)(uintptr_t)n_turn, 8);
    image_word(SHOP_VTABLE + (8 * SLOT_PAD), (uint64_t)(uintptr_t)n_pad, 8);

    fire_actor =
        (uint64_t)(uintptr_t)&o_fire; /* a fire without goods, or with another shop's: no list, never an empty one */
    assert(!shop_open(SHOP_BUY));
    link_to(&o_parts, COMPONENTS_SHOP, &o_goods);
    word(&o_goods, GOODS_COUNT, 7, 4);
    assert(!shop_open(SHOP_BUY) && !strcmp(menu_type, "Sell") && !nodes_run[0]);
    word(&o_goods, GOODS_COUNT, 1, 4);

    for (int kind = SHOP_BUY; kind <= SHOP_GEAR; kind++) {
        nodes_run[0] = 0;
        started = put_n = setups = moves = decides = flag_sets = 0;
        links_made = links_cut = opened = unlocks = refreshes_ = turns = 0;
        word(&o_screen, SHOP_TYPE, kind == SHOP_BUY ? 0 : 3, 4);
        word(&o_screen, SHOP_STATE, 0, 1);
        for (int i = 0; i < 3; i++) {
            o_pane[i].b[PANE_FLAGS] = PANE_VISIBLE;
        }
        native_loaded = 0;
        assert(shop_open((enum ShopKind)kind) && !strcmp(menu_type, kind == SHOP_BUY ? "Buy" : "Scrap"));
        assert(shop_frame() == SHOP_NOTHING && shop.step == SHOP_LOAD);
        native_loaded = 1;
        (void)shop_frame();
        assert(shop.step == SHOP_OPEN && shop_own.dressed && started == 1);
        assert(!strstr(nodes_run, "SetShopMaster") && !strstr(nodes_run, "RefreshShopMenu"));
        assert(links_made == (kind == SHOP_BUY ? 2 : 0) && !opened);
        slot2(SLOT_SETUP, 0);
        assert(setups == (kind == SHOP_BUY) && flag_sets == (kind == SHOP_GEAR));
        if (kind == SHOP_GEAR) { /* it opens on the first weapon that can be repaired */
            assert(native_tab == 3 && native_index == 0);
        }
        assert(strstr(nodes_run, kind == SHOP_BUY ? "ShopType=Sell" : "ShopType=Scrap"));
        word(&o_screen, SHOP_STATE, 2, 1);
        if (kind
            == SHOP_BUY) { /* open, but its row is not laid out: not the player's yet, and nothing under the cursor */
            selected_ = 0;
            word(&o_lrow, 0x38, 0x7fffffff, 4);
            for (int i = 0; i < 20; i++) {
                (void)shop_frame();
                slot2(SLOT_FRAME, 0);
                slot2(SLOT_CURSOR, 5);
                slot2(SLOT_CURSOR, 0x9009); /* a tab's button, as in the crash */
            }
            assert(shop.step == SHOP_OPEN && !moves && !selected_ && !pane_on(0) && !shop_own.link.at);
            snprintf(ware, sizeof ware, "Obj_ArrowBundle_A_02"); /* other goods, another price: never ours */
            word(&o_lrow, 0x38, 0, 4);
            slot2(SLOT_FRAME, 0);
            assert(!selected_);
            snprintf(ware, sizeof ware, "Obj_ArrowBundle_A_01");
            word(&o_pay, 0x50, 2, 4);
            slot2(SLOT_FRAME, 0);
            snprintf(paid, sizeof paid, "Item_Ore_A");
            word(&o_pay, 0x50, 1, 4);
            slot2(SLOT_FRAME, 0);
            assert(!selected_ && shop_frame() == SHOP_NOTHING && shop.step == SHOP_OPEN);
            snprintf(paid, sizeof paid, "Obj_FireWoodBundle");
            slot2(SLOT_FRAME, 0);
            slot2(SLOT_FRAME, 0);
            assert(selected_ == 1); /* the cursor put on it once */
            turns = moves = opened = unlocks = 0;
        }
        (void)shop_frame();
        assert(shop.step == SHOP_INPUT && shop_own.link.on == 1 && shop_own.link.at);
        slot2(SLOT_DECIDE, kind == SHOP_BUY ? 5 : 0x9000);
        assert(!shop_pressed && decides == 1); /* its buttons are not on yet */
        shop_own.link.at = 0;
        (void)shop_frame();
        slot2(SLOT_CURSOR, kind == SHOP_BUY ? 5 : 0);
        assert(moves == 1);
        if (kind == SHOP_BUY) { /* the Rupee box is gone, what is owned stays */
            assert(!pane_on(0) && pane_on(1) && !put_n);
            slot2(SLOT_CURSOR, 0x9009); /* on nothing while it is the player's: no crash, and A there is nothing */
            slot2(SLOT_DECIDE, 0x9009);
            assert(moves == 1 && !shop_pressed && shop_frame() == SHOP_NOTHING);
        } else { /* the durability in its place, no icon, the cost beside it */
            assert(pane_on(0) && pane_on(1) && !pane_on(2) && put_n >= 4);
            assert(!strcmp(put_label[0], "Zonai_Campfire_Durability") && !strcmp(put_label[1], "Zonai_Campfire_Hits"));
            assert(!strcmp(put_label[2], "Zonai_Campfire_Cost") && !strcmp(put_label[3], "Zonai_Campfire_CostNone"));
            assert(values_late.number[0] == 7 && values_late.number[1] == 15);
            for (int i = 0; i < 10; i++) {
                assert(greys[i] == (i != native_index && !shop_view()->row[MELEE][i].able));
            }
            put_n = 0; /* onto one that cannot be repaired: not grey as the game looks, its details there, A taken */
            grey_seen = -1;
            native_next = 4;
            slot2(SLOT_CURSOR, 0x9004);
            assert(grey_seen == 0 && greys[4] == 0 && put_n == 4 && pane_on(0) && pane_on(1));
            slot2(SLOT_DECIDE, 0x9004);
            assert(shop_pressed);
            atomic_store(&shop_pressed, 0);
            native_next = 3; /* and away: grey again */
            slot2(SLOT_CURSOR, 0x9003);
            assert(greys[4] == 1 && greys[3] == 0);
            native_index = 15; /* a free place: neither box */
            slot2(SLOT_CURSOR, 0);
            assert(!pane_on(0) && !pane_on(1));
            native_index = 10; /* its most not known: only what is left */
            put_n = 0;
            slot2(SLOT_CURSOR, 0);
            assert(!strcmp(put_label[1], "Zonai_Campfire_HitsLeft"));
            native_index = 1;
            slot2(SLOT_DECIDE, 0x9007); /* another button than the cursor's (a tab's, the sort's) */
            assert(!shop_pressed);
        }
        slot2(SLOT_DECIDE, kind == SHOP_BUY ? 5 : 0x9001);
        assert(shop_frame() == SHOP_CHOSEN && shop_frame() == SHOP_NOTHING);
        total_on = 1;
        slot2(SLOT_FRAME, 0); /* no picture with it: gone in the same turn */
        assert(total_on == (kind == SHOP_GEAR));
        turns--;
        o_pad.b[8] = 2;
        assert(shop_frame() == SHOP_BACK);
        o_pad.b[8] = 0;
        shop_hold();
        assert(shop.step == SHOP_HELD && !shop_held() && shop_own.link.on == 0);
        shop_own.link.at = 0;
        assert(shop_held() && shop_ops->dial(7) && strstr(nodes_run, "MaxNum=7 MaxSelectBtnIndex=1"));
        shop_resume(); /* a talk read: asked for in our frame, done in the screen's */
        assert(!refreshes_ && shop.step == SHOP_READY);
        slot2(SLOT_FRAME, 0);
        slot2(SLOT_FRAME, 0);
        assert(refreshes_ == 1 && turns == 2 && unlocks == opened && !links_cut);
        assert(shop_ops->filled() && selected_ == (kind == SHOP_BUY ? 2 : selected_));
        shop_close();
        (void)shop_frame();
        uint64_t table = 0;
        memcpy(&table, o_screen.b, 8);
        assert(table == (uint64_t)(uintptr_t)(image + SHOP_VTABLE) && started == 2 && shop.step == SHOP_UNLOAD);
        frames(0);
        (void)shop_frame();
        assert(started == 2); /* not shut yet */
        word(&o_screen, SHOP_STATE, 0, 1);
        (void)shop_frame();
        (void)shop_frame();
        assert(started == 3); /* unloaded once */
        native_loaded = 0;
        (void)shop_frame();
        assert(shop.step == SHOP_SHUT && !strcmp(menu_type, "Sell") && strstr(nodes_run, "IsPause=false"));
    }
    /* the goods cannot be read, as it opens or later: no owner, none of the game's shop code runs on them, closed */
    for (int n = 0; n < 4; n++) {
        static const int late_slot[] = {SLOT_SETUP, SLOT_FRAME, SLOT_CURSOR, SLOT_DECIDE};
        word(&o_screen, SHOP_TYPE, 0, 4);
        word(&o_screen, SHOP_STATE, 0, 1);
        links_cut = turns = moves = decides = setups = 0;
        assert(shop_open(SHOP_BUY));
        native_loaded = 1;
        (void)shop_frame();
        closed_to_us = 1;
        slot2(late_slot[n], 5);
        assert(links_cut == 2 && !turns && !moves && !decides && setups == (n == 0) && !shop_pressed);
        (void)shop_frame();
        assert(shop.failed && !shop_own.dressed);
        closed_to_us = 0;
        native_loaded = 0;
        assert(shop_frame() == SHOP_FAILED && shop.step == SHOP_SHUT);
    }
    word(&o_screen, 0, 0x4242, 8); /* another object where the screen should be: left alone, taken off again */
    assert(shop_open(SHOP_GEAR));
    native_loaded = 1;
    (void)shop_frame();
    assert(shop.failed && !shop_own.dressed);
    image = NULL;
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
    shop_ops = &fake_shop;
    prompts();
    puts("PASS prompts: orphan and stale requests, Rest untouched, moved, reloaded, expired");
    shop_ops = &fake_shop;
    written_over();
    puts(
        "PASS written over: each screen a minute with its cells writing, a talk's numbers again, a list without its row"
    );
    screens();
    puts("PASS screen: no load, no owner, wrong object, never up, closed by something else, never gone");
    choosing();
    puts("PASS gear: the grid, Back, twins, equipped sword, bow and shield, bonus, bows alike, repeat");
    refusing();
    puts(
        "PASS refusals: every exclusion with its reason, changed pouch behind the grid and each talk, no agreement, "
        "empty"
    );
    failing();
    puts("PASS failures: disarm, swallowed write, changes while it settles, replaced, not in hand, no resume");
    interrupted();
    puts("PASS interruptions: each step and each talk left by the event, the switch, a load; rollback that fails");
    crafting();
    puts(
        "PASS trade: the list, Back, one for five, seven for 35, one charge, receipt, 0, 1, 994, 995, bad numbers, "
        "changed stock"
    );
    trades_failing();
    puts("PASS trade failures: partial and refused reversed, unclear blocked, event gone, off, load");
    at_random();
    puts("PASS at random: every success true as told, nothing else ever changed");
    natively();
    puts(
        "PASS native screen: bound to 1.4.3, no fire no list, table lent and given back, grey cells, durability for "
        "Rupees"
    );
    return 0;
}
