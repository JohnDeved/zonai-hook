/* The campfire menu offline, through Use Campfire: menu.c, craft.h, picker.h and the real src/sdk/repair.c against a
   pouch whose writes land a frame late, an event that asks as gen/campfire_ui.py's does, and a controller. Every case
   ends by comparing the whole pouch with what may have changed. No game code runs. */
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

int sdk_gd_get_int(const char *p, int *v) {
    int k = 0;
    if (!strcmp(p, signal_path)) {
        *v = signal_now;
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
    snprintf(
        o,
        SDK_TEXT,
        "%s",
        !strcmp(l, "0099")                      ? "Use Campfire"
        : !strcmp(l, "Weapon_Sword_101_Name")   ? "Zonaite Sword"
        : !strcmp(l, "Weapon_Bow_006_Name")     ? "Lizal Bow"
        : !strcmp(l, "Weapon_Sword_163_Name")   ? "Strong Zonaite Sword"
        : !strcmp(l, "Weapon_Sword_070_Name")   ? "Master Sword"
        : !strcmp(l, "Weapon_Sword_105_Name")   ? "Boomerang"
        : !strcmp(l, "Weapon_Sword_114_Name")   ? "Eightfold Blade"
        : !strcmp(l, "Weapon_Sword_127_Name")   ? "Zora Sword"
        : !strcmp(l, "Weapon_Shield_003_Name")  ? "Knight's Shield"
        : !strcmp(l, "Item_Enemy_148_Name")     ? "Lynel Saber Horn"
        : !strcmp(l, "Item_Ore_D_Name")         ? "Topaz"
        : !strcmp(l, "Obj_FireWoodBundle_Name") ? "Wood"
        : !strcmp(l, "NormalArrow_Name")        ? "Arrow"
                                                : ""
    );
    return o[0] != 0;
}

/* ---- the host: the controller, the windows, the HUD ---- */
static uint64_t held, pressed;
static int32_t stick_y;
static int have_pad, windows_shown;
static UiModel seen;
static char hud[160];

static int take(const char *key, int on) {
    (void)key;
    have_pad = on;
    pressed = 0;
    return 1;
}

static int read_pad(const char *key, ZNPadIn *out) {
    (void)key;
    assert(have_pad || !window_phase() || !taken);
    *out = (ZNPadIn){.held = held, .pressed = pressed, .ly = stick_y, .at = zn_now_ns()};
    pressed = 0;
    return have_pad;
}

static int repairs_told, trades_told;

/* Every success any case shows is checked as it comes up, against what the pouch reads in that very frame: the chosen
   place whole, every other one and the equipped one as the list had them; exactly one bundle for five arrows. */
static void honest(const UiModel *m) {
    if (!strcmp(m->title, "Repaired")) {
        const RepairShelf *was = &shelf[picked_kind];
        const RepairShelf *now = &now_.gear[picked_kind];
        assert(
            was->bar[picked] == BAR_NONE && was->equip == now->equip && now->row[picked].life > was->row[picked].life
        );
        for (int i = 0; i < SHELF; i++) {
            const RepairWeapon *a = &was->row[i];
            const RepairWeapon *b = &now->row[i];
            assert(b->life == (i == picked ? was->maximum[i] : a->life));
            assert(!strcmp(a->name, b->name) && !strcmp(a->fusion, b->fusion) && a->extra == b->extra);
            assert(a->value == b->value && a->fused_life == b->fused_life && a->icon == b->icon);
            assert(!strcmp(a->effect, b->effect) || (a->effect[0] == '?' && !strcmp(b->effect, "NotRead")));
        }
        repairs_told++;
    } else if (!strcmp(m->title, "Crafted")) {
        assert(now_.wood == trade.bundles - 1 && now_.arrows == trade.stock + 5);
        trades_told++;
    }
}

void ui_show(const UiModel *m) {
    seen = m ? *m : (UiModel){0};
    windows_shown += m != NULL;
    if (m) {
        honest(m);
    }
}

void ui_icons(const char *f) {
    (void)f;
}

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

static const ZNHost host =
    {.size = sizeof(ZNHost), .hud = hud_set, .log = say, .read = read_game, .take_pad = take, .pad_read = read_pad};
const ZNHost *zn_host = &host;

/* what is up now, kept for draw_test to draw as it is */
static FILE *scenes;

static void scene(const char *name) {
    char called[32] = "";
    if (scenes) {
        snprintf(called, sizeof called, "%s", name);
        assert(fwrite(called, sizeof called, 1, scenes) == 1 && fwrite(&seen, sizeof seen, 1, scenes) == 1);
    }
}

/* ---- the event, as the generator's flowchart runs ---- */
enum {
    AT_FIELD,
    AT_ASK,
    AT_MENU,
    AT_WAIT,
    AT_OFF
};

static int event_at, event_wait, event_tries, event_request, native_offs;

static void event_frame(void) {
    if (event_at == AT_ASK && !--event_wait) {
        event_at = signal_now == MENU ? AT_MENU : AT_FIELD;
        signal_late = signal_now == MENU ? signal_late : 0;
    } else if (event_at == AT_WAIT && !--event_wait) {
        event_wait = 8;
        if (signal_now == BUSY) {
            signal_late = event_request;
            event_tries = 0;
        } else if (signal_now == DONE) {
            signal_late = MENU;
            event_at = AT_MENU;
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
    assert(have_pad == (window_phase() && request != 0)); /* the controller is ours exactly while a window is up */
    assert((seen.kind != UI_NONE) == have_pad);
    for (int i = 0; i < seen.buttons; i++) { /* the button and what it does belong together */
        const char *const does = seen.button[i].word;
        const char *const key = seen.button[i].key;
        assert(
            !strcmp(key, "B")     ? !strcmp(does, "Back")
            : !strcmp(key, "L/R") ? !strcmp(does, "Category")
                                  : !strcmp(key, "A")
                                        && !strcmp(
                                            does,
                                            seen.kind == UI_PICKER    ? "Repair"
                                            : seen.kind == UI_PREVIEW ? "Craft"
                                                                      : "OK"
                                        )
        );
    }
    signal_now = signal_late; /* writes land after the frame */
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

/* a choice in the event's own menu, by an A that is still held as the window comes up */
static void menu_pick(int what) {
    assert(event_at == AT_MENU);
    held = ZN_BUTTON_A;
    event_at = AT_WAIT;
    event_wait = 8;
    event_tries = 0;
    event_request = signal_now = signal_late = what;
    frames(4);
    pressed |= ZN_BUTTON_A;
    frames(4);
    held = 0;
    frames(3);
}

static void press(uint64_t b) {
    held = b;
    pressed |= b;
    frames(2);
    held = 0;
    frames(2);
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
    held = pressed = 0;
    stick_y = 0;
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
    gear_writes = trades_in = trades_out = disarms = equips = raises = signal_writes = windows_shown = native_offs = 0;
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

static void open_gear(void) {
    reset();
    use_campfire();
    menu_pick(PICK);
    assert(phase == PICKER && seen.kind == UI_PICKER);
}

static const UiRow *cursor(void) {
    for (int i = 0; i < seen.rows; i++) {
        if (seen.row[i].chosen) {
            return &seen.row[i];
        }
    }
    abort();
}

static void result(const char *title, const char *value) {
    frames(400);
    if (phase != CARD || strcmp(seen.title, title) != 0 || strcmp(seen.row[0].value, value) != 0) {
        (void)printf("expected %s %s, got phase %d: %s %s\n", title, value, (int)phase, seen.title, seen.row[0].value);
        abort();
    }
}

static void prompts(void) {
    reset();
    /* asked without the fire's prompt, or long after it: nothing is answered */
    for (int i = 0; i < 2; i++) {
        atomic_store(&prompt, i ? zn_now_ns() - ZN_S(8) : 0);
        signal_now = signal_late = ASK;
        frames(3);
        signal_now = signal_late = PICK;
        frames(3);
        signal_now = signal_late = CRAFT;
        frames(3);
        assert(signal_writes == 0 && !windows_shown);
        signal_now = signal_late = 13;
        frames(3);
    }
    untouched();
    /* an offer and then Rest: the event's own path, no answer, no window, no controller, nothing changed */
    use_campfire();
    const int answers = signal_writes;
    signal_now = signal_late = 13;
    event_at = AT_FIELD;
    held = ZN_BUTTON_A;
    pressed = ZN_BUTTON_A;
    frames(300);
    assert(signal_writes == answers && answers <= 2 && !windows_shown && !have_pad);
    untouched();
    /* the player moved, loaded another save or waited past the offer */
    for (int i = 0; i < 3; i++) {
        reset();
        use_campfire();
        pos = i == 0 ? 3 : 0;
        who = i == 1 ? 10 : 9;
        expires = i == 2 ? 0 : expires;
        event_at = AT_WAIT;
        event_wait = 8;
        event_tries = 0;
        event_request = signal_now = signal_late = PICK;
        frames(60);
        assert(event_at == AT_OFF && native_offs == 1 && !windows_shown);
        untouched();
    }
}

static void choosing(void) {
    /* the equipped one is the default; the A that opened the picker is not an answer */
    open_gear();
    assert(
        cursor()->equipped && !strcmp(cursor()->name, "Zonaite Sword") && !strcmp(cursor()->fusion, "Topaz")
        && !strcmp(cursor()->value, "7 / 15")
    );
    assert(!strcmp(seen.hint, "Cost: none") && !strcmp(seen.tab[0], "Melee weapon (5)") && seen.total == 12);
    scene("picker");
    frames(1000); /* no hurry: the event keeps asking */
    assert(phase == PICKER && event_at == AT_WAIT);
    untouched();
    press(ZN_BUTTON_B);
    frames(20);
    assert(phase == OFFER && event_at == AT_MENU && !native_offs);
    untouched();

    /* the equipped one's exact twin, which is not equipped */
    open_gear();
    press(ZN_BUTTON_DOWN);
    assert(!cursor()->equipped && !strncmp(cursor()->note, "#2", 2));
    press(ZN_BUTTON_A);
    assert(phase == SETTLE);
    scene("repairing");
    result("Repaired", "7 \u2192 15");
    assert(
        !strcmp(seen.hint, "Cost: none") && !strcmp(seen.row[0].name, "Zonaite Sword")
        && !strcmp(seen.row[0].fusion, "Topaz") && raises == 1
    );
    assert(gear_writes == 1 && !disarms && !equips);
    scene("repaired");
    only(MELEE, 1, 15);

    /* on: the list again, the cursor past it, another one from the same prompt */
    press(ZN_BUTTON_A);
    assert(phase == PICKER && !strcmp(seen.tab[0], "Melee weapon (4)"));
    press(ZN_BUTTON_DOWN);
    assert(!strncmp(cursor()->note, "#3", 2));
    press(ZN_BUTTON_A);
    result("Repaired", "7 \u2192 15");
    only(MELEE, 2, 15);
    press(ZN_BUTTON_B);
    press(ZN_BUTTON_B);
    frames(20);
    assert(event_at == AT_MENU && phase == OFFER);

    /* the equipped one: put away, written, the same place equipped again */
    open_gear();
    press(ZN_BUTTON_A);
    assert(phase == DISARM);
    result("Repaired", "7 \u2192 15");
    assert(disarms == 1 && equips == 1 && gear_writes == 1 && seen.row[0].equipped);
    only(MELEE, 0, 15);

    /* an attack bonus; two bows alike, one with a Bow Fuse; a shield with none equipped */
    open_gear();
    press(ZN_BUTTON_UP);
    assert(cursor()->dim); /* around to the last */
    press(ZN_BUTTON_DOWN);
    for (int i = 0; i < 4; i++) {
        press(ZN_BUTTON_DOWN);
    }
    assert(!strncmp(cursor()->note, "#9", 2));
    press(ZN_BUTTON_A);
    result("Repaired", "1 \u2192 16");
    only(MELEE, 8, 16);
    open_gear();
    press(ZN_BUTTON_R);
    assert(
        !strcmp(cursor()->name, "Lizal Bow") && !strcmp(cursor()->fusion, "Topaz") && !strncmp(cursor()->note, "#2", 2)
    );
    press(ZN_BUTTON_DOWN);
    assert(!strcmp(cursor()->name, "Lizal Bow") && !cursor()->fusion[0] && !strncmp(cursor()->note, "#3", 2));
    press(ZN_BUTTON_A);
    result("Repaired", "4 \u2192 25");
    only(BOW_GEAR, 2, 25);
    open_gear();
    press(ZN_BUTTON_LEFT);
    press(ZN_BUTTON_A);
    result("Repaired", "20 \u2192 23");
    only(SHIELD_GEAR, 0, 23);
}

static void refusing(void) {
    static const char *const why[] = {
        "Not damaged",
        "Recovers by itself",
        "Fused item still protects it",
        "Durability bonus: not supported",
        "This bonus is not supported",
        "Maximum durability unknown",
        "Maximum durability unknown"
    };
    /* what cannot be repaired is listed last with its reason, and A changes nothing */
    open_gear();
    for (int i = 0; i < 5; i++) {
        press(ZN_BUTTON_DOWN);
    }
    for (int i = 0; i < 7; i++) {
        assert(cursor()->dim && strstr(cursor()->note, why[i]));
        /* no Repair button and no cost where there is nothing to repair */
        assert(
            !strcmp(seen.hint, why[i]) && seen.tone == TONE_DIM && seen.buttons == 2 && seen.button[0].key[0] == 'B'
        );
        if (i == 2) {
            scene("cannot");
        }
        press(ZN_BUTTON_A);
        assert(phase == PICKER && !strcmp(seen.hint, why[i]) && seen.tone == TONE_BAD);
        press(ZN_BUTTON_DOWN);
    }
    untouched();

    /* the pouch changed while the list was up: another item in the place, the twins swapped with others, another one
       equipped, the player's actor another one. Nothing is repaired, the list is read again */
    for (int n = 0; n < 4; n++) {
        open_gear();
        press(ZN_BUTTON_DOWN);
        if (n == 0) {
            put(MELEE, 1, item("Weapon_Sword_163", 3));
        } else if (n == 1) {
            const RepairWeapon a = now_.gear[MELEE].row[1];
            put(MELEE, 1, now_.gear[MELEE].row[3]);
            put(MELEE, 3, a);
        } else if (n == 2) {
            late.gear[MELEE].equip = 1;
        } else {
            late.gear[MELEE].row[3].life = 4; /* a place not chosen at all */
        }
        frame();
        before = now_;
        press(ZN_BUTTON_A);
        assert(phase == PICKER && !strcmp(seen.hint, "Your gear changed. Choose again."));
        if (!n) {
            scene("gear_changed");
        }
        untouched();
    }
    open_gear();
    who = 10;
    press(ZN_BUTTON_A);
    frames(20);
    assert(event_at == AT_MENU && !gear_writes && !disarms);

    /* the equipped item's actor does not agree with its place */
    reset();
    wrong_actor_life = 1;
    use_campfire();
    menu_pick(PICK);
    assert(!cursor()->equipped);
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
    use_campfire();
    menu_pick(PICK);
    assert(phase == PICKER && !seen.rows && !strcmp(seen.hint, "Nothing here"));
    scene("empty");
    press(ZN_BUTTON_DOWN);
    press(ZN_BUTTON_A);
    press(ZN_BUTTON_R);
    untouched();
}

static void no_success(const char *hint) {
    frames(500);
    if (phase != CARD || strcmp(seen.hint, hint) != 0) {
        (void)printf("expected %s, got phase %d: %s | %s\n", hint, (int)phase, seen.title, seen.hint);
        abort();
    }
    assert(strcmp(seen.title, "Repaired") != 0 && seen.tone == TONE_BAD);
    /* nothing claimed that is not known */
    assert(
        (hint[0] == 'C') == !seen.row[0].value[0]
        && (hint[0] != 'C' || (!seen.row[0].equipped && !seen.row[0].delta[0]))
    );
    scene(hint[0] == 'N' ? "not_repaired" : hint[0] == 'U' ? "undone" : "check_gear");
    press(ZN_BUTTON_A);
    frames(20);
    assert(event_at == AT_MENU && phase == IDLE); /* no further repair from this prompt */
    menu_pick(PICK);
    frames(30);
    assert(event_at == AT_OFF);
}

static void failing(void) {
    /* the disarm refused, or failed: nothing was written */
    for (int n = 1; n <= 2; n++) {
        open_gear();
        disarm_state = n;
        press(ZN_BUTTON_A);
        no_success("Nothing was changed.");
        assert(same_world(&before, &now_) && !gear_writes);
    }
    /* a write the game swallows, stowed and equipped */
    for (int n = 0; n < 2; n++) {
        open_gear();
        stuck_life = 1;
        if (n) {
            press(ZN_BUTTON_DOWN);
        }
        press(ZN_BUTTON_A);
        no_success("Check its durability and what is equipped.");
        assert(now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].row[1].life == 7);
    }
    /* while a stowed item settles: it is equipped, another is equipped, its place gets another item, a third place
       changes, the player leaves the fire */
    for (int n = 0; n < 5; n++) {
        open_gear();
        press(ZN_BUTTON_DOWN);
        press(ZN_BUTTON_A);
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
        no_success(
            n == 1 || n == 4 ? "Undone. The durability is as before." : "Check its durability and what is equipped."
        );
        assert(
            now_.gear[MELEE].row[0].life == 7 && (n == 2 || now_.gear[MELEE].row[1].life == (n == 1 || n == 4 ? 7 : 15))
        );
    }
    /* an equipped item written and then taken back: its life is known again, but it is put away and not said to be
     * equipped */
    open_gear();
    press(ZN_BUTTON_A);
    while (phase == DISARM) {
        frame();
    }
    frames(10);
    assert(phase == STORE && now_.gear[MELEE].row[0].life == 15);
    pos = 3;
    frames(100);
    assert(phase == CARD && now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].equip == -1 && equips == 0);
    assert(!strcmp(seen.row[0].value, "7 / 15") && !seen.row[0].equipped && !strcmp(seen.row[0].note, "#1"));
    assert(!strcmp(seen.hint, "Check its durability and what is equipped."));
    /* the event ends, the mod goes off, a save loads: no window, the controller back, a rollback seen to its end */
    for (int n = 0; n < 3; n++) {
        open_gear();
        press(ZN_BUTTON_DOWN);
        press(ZN_BUTTON_A);
        frames(10);
        if (n == 0) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        }
        on = n != 1;
        loading = n == 2;
        frame();
        assert(!have_pad && seen.kind == UI_NONE && strstr(hud, "Stopped"));
        frames(100);
        assert(
            phase == IDLE && now_.gear[MELEE].row[1].life == (n == 2 ? 15 : 7)
            && strstr(hud, n == 2 ? "Check life" : "Undone")
        );
        on = 1;
        loading = 0;
        const int writes = gear_writes;
        signal_now = signal_late = PICK;
        frames(100);
        assert(gear_writes == writes && !have_pad); /* never resumed */
    }
    /* the event just stops asking */
    for (int n = 0; n < 2; n++) {
        open_gear();
        if (n) {
            press(ZN_BUTTON_A);
        }
        event_at = AT_FIELD;
        frames(LOST + 10);
        assert(!have_pad && seen.kind == UI_NONE && (phase == IDLE || phase == ROLLBACK));
    }
    /* a new event at once after a lost one is offered again */
    open_gear();
    use_campfire();
    menu_pick(PICK);
    assert(phase == PICKER);
    untouched();
}

static void open_trade(int w, int a) {
    reset();
    late.wood = w;
    late.arrows = a;
    frame();
    before = now_;
    use_campfire();
    menu_pick(CRAFT);
}

static void preview(const char *w, const char *a, const char *hint) {
    if (phase != PREVIEW || strcmp(seen.row[0].value, w) != 0 || strcmp(seen.row[1].value, a) != 0
        || strcmp(seen.hint, hint) != 0) {
        (void)printf(
            "expected %s, %s, %s; got phase %d: %s, %s, %s\n",
            w,
            a,
            hint,
            (int)phase,
            seen.row[0].value,
            seen.row[1].value,
            seen.hint
        );
        abort();
    }
}

static void crafting(void) {
    /* the preview alone changes nothing, however long; Back leaves it so */
    open_trade(8, 69);
    preview("8 \u2192 7", "69 \u2192 74", "");
    scene("preview");
    assert(
        !strcmp(seen.row[0].delta, "\u22121") && !strcmp(seen.row[1].delta, "+5")
        && !strcmp(seen.row[0].note, "Cost: 1")
    );
    assert(!strcmp(seen.row[0].name, "Wood") && !strcmp(seen.row[1].name, "Arrow"));
    frames(1000);
    untouched();
    press(ZN_BUTTON_B);
    frames(20);
    assert(event_at == AT_MENU && phase == OFFER);
    untouched();

    /* confirmed: exactly one bundle for five arrows, the receipt from the counts read after it, then the preview anew
     */
    menu_pick(CRAFT);
    press(ZN_BUTTON_A);
    frames(10);
    assert(
        phase == CARD && !strcmp(seen.title, "Crafted") && !strcmp(seen.row[0].value, "8 \u2192 7")
        && !strcmp(seen.row[1].value, "69 \u2192 74") && !strcmp(seen.row[0].delta, "\u22121")
        && !strcmp(seen.row[1].delta, "+5")
    );
    assert(now_.wood == 7 && now_.arrows == 74 && trades_in == 1 && trades_out == 1);
    scene("crafted");
    press(ZN_BUTTON_A);
    preview("7 \u2192 6", "74 \u2192 79", "");
    assert(now_.wood == 7);
    /* one confirmation, one trade: A kept down and hammered while it is under way */
    held = ZN_BUTTON_A;
    pressed = ZN_BUTTON_A;
    frames(200);
    assert(trades_in == 2 && now_.wood == 6 && now_.arrows == 79 && phase == CARD);
    held = 0;
    frames(2);
    press(ZN_BUTTON_A);
    preview("6 \u2192 5", "79 \u2192 84", "");
    before.wood = 6;
    before.arrows = 79;
    assert(same_world(&before, &now_)); /* no gear was touched */

    /* the ends: the last bundle, none, 994, 995, no arrows yet */
    open_trade(1, 994);
    preview("1 \u2192 0", "994 \u2192 999", "");
    press(ZN_BUTTON_A);
    frames(10);
    assert(now_.wood == 0 && now_.arrows == 999);
    press(ZN_BUTTON_A);
    preview("0", "999", "You need 1 wood bundle.");
    scene("no_wood");
    press(ZN_BUTTON_A);
    frames(100);
    assert(
        trades_in == 1 && now_.arrows == 999 && phase == PREVIEW && seen.buttons == 1
        && !strcmp(seen.button[0].key, "B")
    );
    open_trade(4, 995);
    preview("4", "995", "No room for 5 more arrows.");
    scene("capped");
    press(ZN_BUTTON_A);
    frames(100);
    untouched();
    open_trade(3, 0);
    preview("3 \u2192 2", "0 \u2192 5", "");

    /* the stock changes behind the preview: shown, and the press meant for the old numbers does nothing */
    open_trade(8, 69);
    late.wood = 3;
    frame();
    held = pressed = ZN_BUTTON_A; /* the numbers on the screen are still the old ones */
    frames(5);
    preview("3 \u2192 2", "69 \u2192 74", "Your stock changed. Check the new amounts.");
    scene("stock_changed");
    assert(!trades_in && !trades_out);
    held = 0;
    frames(2);
    late.arrows = 996;
    frames(2);
    preview("3", "996", "No room for 5 more arrows.");
    late.arrows = 10;
    frames(3);
    press(ZN_BUTTON_A);
    frames(10);
    assert(now_.wood == 2 && now_.arrows == 15 && trades_in == 1);
    /* the two counts apart: nothing can be confirmed */
    open_trade(8, 69);
    disagree = 1;
    press(ZN_BUTTON_A);
    assert(phase == PREVIEW && !strcmp(seen.hint, "Checking your stock…"));
    scene("unsettled");
    disagree = 0;
    frames(3);
    preview("8 \u2192 7", "69 \u2192 74", "");
    untouched();
}

static void trades_failing(void) {
    /* only the arrows, only the wood, neither: no receipt, the counts as before */
    for (int n = 0; n < 3; n++) {
        open_trade(8, 69);
        stuck_wood = n != 1;
        stuck_arrows = n != 0;
        press(ZN_BUTTON_A);
        frames(6);
        stuck_wood = stuck_arrows = 0;
        frames(60);
        assert(phase == CARD && !strcmp(seen.title, "Not crafted") && !strcmp(seen.hint, "Nothing was changed."));
        assert(same_world(&before, &now_));
        scene("not_crafted");
        press(ZN_BUTTON_A);
        preview("8 \u2192 7", "69 \u2192 74", ""); /* and it can be tried again */
        press(ZN_BUTTON_A);
        frames(10);
        assert(!strcmp(seen.title, "Crafted") && now_.wood == 7 && now_.arrows == 74);
    }
    /* never clear: said so, and no further trade */
    open_trade(8, 69);
    press(ZN_BUTTON_A);
    disagree = 1;
    phase = TRADE;
    trade.state = SUBMITTED;
    frames(120);
    assert(phase == CARD && !strcmp(seen.hint, "Check your wood and arrows.") && strcmp(seen.title, "Crafted") != 0);
    scene("check_stock");
    disagree = 0;
    press(ZN_BUTTON_A);
    frames(20);
    const int before_ = trades_in;
    menu_pick(CRAFT);
    assert(phase == CARD && !strcmp(seen.hint, "Check your wood and arrows."));
    press(ZN_BUTTON_A);
    frames(20);
    assert(event_at == AT_MENU && trades_in == before_);
    /* another change in the very frame of the trade: the sum is not the trade's, so no receipt */
    open_trade(8, 69);
    late.wood = 3;
    held = pressed = ZN_BUTTON_A;
    frame();
    held = 0;
    frames(120);
    assert(phase == CARD && !strcmp(seen.hint, "Check your wood and arrows.") && strcmp(seen.title, "Crafted") != 0);
    /* the event ends in the middle: the trade is still seen to its end and told */
    open_trade(8, 69);
    held = pressed = ZN_BUTTON_A;
    frame();
    assert(phase == TRADE);
    signal_now = signal_late = 0;
    event_at = AT_FIELD;
    frames(10);
    assert(!have_pad && now_.wood == 7 && now_.arrows == 74 && strstr(hud, "Crafted") && trade.state == READY);
}

/* an equipped bow and shield as the equipped sword: put away, written, the same place equipped again */
static void equipped_others(void) {
    for (int k = BOW_GEAR; k < GEAR_COUNT; k++) {
        reset();
        late.gear[k].row[0].life = 5;
        late.gear[k].equip = 0;
        late.gear[MELEE].equip = -1;
        frames(2);
        before = now_;
        use_campfire();
        menu_pick(PICK);
        assert(picker.tab == k && cursor()->equipped);
        press(ZN_BUTTON_A);
        result("Repaired", k == BOW_GEAR ? "5 \u2192 25" : "5 \u2192 23");
        assert(disarms == 1 && equips == 1 && gear_writes == 1 && seen.row[0].equipped);
        only(k, 0, k == BOW_GEAR ? 25 : 23);
    }
}

static void until(Phase p) {
    for (int i = 0; phase != p; i++) {
        assert(i < 400);
        frame();
    }
}

/* Back is for the list. Once a repair is under way B neither stops it halfway nor closes its result unseen. */
static void no_cancel_halfway(void) {
    for (int n = 0; n < 2; n++) {
        open_gear();
        if (n) {
            press(ZN_BUTTON_DOWN);
        }
        press(ZN_BUTTON_A);
        for (int i = 0; i < 40; i++) {
            held = pressed = i % 2 ? ZN_BUTTON_B : 0;
            frame();
        }
        assert(phase == DISARM || phase == SETTLE);
        held = pressed = ZN_BUTTON_B;
        frames(400);
        assert(phase == CARD && !strcmp(seen.title, "Repaired") && gear_writes == 1);
        only(MELEE, n, 15);
        held = 0;
        frames(2);
        press(ZN_BUTTON_B); /* let go and pressed: the result was seen, the list again */
        assert(phase == PICKER);
        press(ZN_BUTTON_B);
        frames(20);
        assert(event_at == AT_MENU && phase == OFFER && gear_writes == 1);
        only(MELEE, n, 15);
    }
}

/* the equipped item's repair left at each of its steps, by the event or by the switch */
static void equipped_interrupted(void) {
    static const Phase at[] = {DISARM, STORE, EQUIP};
    for (int n = 0; n < 6; n++) {
        const Phase step = at[n % 3];
        open_gear();
        press(ZN_BUTTON_A);
        until(step);
        if (step == STORE) {
            frames(10);
        }
        const int writes = gear_writes;
        assert(writes == (step == DISARM ? 0 : 1));
        if (n < 3) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        } else {
            on = 0;
        }
        frame();
        assert(!have_pad && seen.kind == UI_NONE && strstr(hud, step == DISARM ? "Check equipped" : "Check life"));
        frames(100);
        assert(phase == IDLE && !strstr(hud, "Repaired"));
        /* not written: as it was; written and still put away: taken back; given to the game to equip: left alone */
        assert(now_.gear[MELEE].row[0].life == (step == EQUIP ? 15 : 7));
        assert(gear_writes == (step == DISARM ? 0 : step == STORE ? 2 : 1) && equips == (step == EQUIP));
        before.gear[MELEE].equip = now_.gear[MELEE].equip;
        only(MELEE, 0, step == EQUIP ? 15 : 7);
        on = 1;
        use_campfire(); /* a new prompt: all works, what is put away is listed as not equipped */
        menu_pick(PICK);
        assert(phase == PICKER && cursor()->equipped == (now_.gear[MELEE].equip == 0 && step != EQUIP));
    }
    /* the game never equips it again */
    open_gear();
    stuck_equip = 1;
    press(ZN_BUTTON_A);
    no_success("Check its durability and what is equipped.");
    assert(gear_writes == 1 && equips == 1 && now_.gear[MELEE].equip == -1);
    before.gear[MELEE].equip = -1;
    only(MELEE, 0, 15);
}

/* the last guards, each on its own: another item in the place while the equipped one is put away is not written; an
   item back in its place but not in hand is no success; a trade is only ever against the stock that was shown */
static void last_guards(void) {
    open_gear();
    press(ZN_BUTTON_A);
    frames(20);
    assert(phase == DISARM && now_.gear[MELEE].equip == -1);
    put(MELEE, 0, item("Weapon_Sword_163", 2));
    no_success("Check its durability and what is equipped.");
    assert(!gear_writes && !equips && now_.gear[MELEE].row[0].life == 2);

    open_gear();
    press(ZN_BUTTON_A);
    until(EQUIP);
    actor_gone = 1;
    no_success("Check its durability and what is equipped.");
    assert(now_.gear[MELEE].equip == 0 && now_.gear[MELEE].row[0].life == 15);

    open_trade(8, 69);
    assert(!trade_start(9, 69) && !trade_start(8, 68) && trade.state == READY);
    untouched();
    disagree = 1;
    assert(!trade_start(8, 69));
    untouched();
    disagree = 0;
    late.wood = 0;
    frame();
    assert(!trade_start(0, 69) && !trades_in && !trades_out);
}

/* a rollback the game swallows, and one whose place is another item by then: never called undone */
static void rollback_fails(void) {
    for (int n = 0; n < 4; n++) {
        const int alone = n % 2; /* the event gone too: the HUD says it */
        open_gear();
        press(ZN_BUTTON_DOWN);
        press(ZN_BUTTON_A);
        frames(10);
        assert(phase == SETTLE && now_.gear[MELEE].row[1].life == 15);
        stuck_life = 1;
        if (alone) {
            signal_now = signal_late = 0;
            event_at = AT_FIELD;
        } else {
            pos = 3;
        }
        frame();
        assert(phase == ROLLBACK && gear_writes == 2);
        if (n >= 2) {
            put(MELEE, 1, item("Weapon_Sword_163", 7)); /* the old life, but not the old item */
        }
        frames(UNDO_MOST + 5);
        assert(gear_writes == 2 && !strstr(hud, "Undone"));
        if (alone) {
            assert(phase == IDLE && strstr(hud, "Check life") && !have_pad);
        } else {
            assert(phase == CARD && !strcmp(seen.hint, "Check its durability and what is equipped."));
            assert(!seen.row[0].value[0]);
        }
        assert(now_.gear[MELEE].row[0].life == 7 && now_.gear[MELEE].equip == 0);
    }
}

static void trades_interrupted(void) {
    /* switched off: still seen to its end. A load or another player: not known, told so, no trade after it */
    for (int n = 0; n < 3; n++) {
        open_trade(8, 69);
        held = pressed = ZN_BUTTON_A;
        frame();
        assert(phase == TRADE);
        held = 0;
        on = n != 0;
        loading = n == 1;
        who = n == 2 ? 10 : 9;
        frame();
        frames(10);
        assert(trades_in == 1 && trades_out == 1 && now_.wood == 7 && now_.arrows == 74);
        assert(n == 2 || (!have_pad && strstr(hud, n ? "Check wood" : "Crafted")));
        assert(trade.state == (n ? UNCERTAIN : READY));
        on = 1;
        loading = 0;
        who = 9;
        use_campfire();
        menu_pick(CRAFT);
        assert(phase == (n ? CARD : PREVIEW) && trades_in == 1);
        press(ZN_BUTTON_A);
        frames(20);
        assert(trades_in == (n ? 1 : 2));
    }
    /* the arrows came, the wood was not taken, and the arrows cannot be taken back */
    open_trade(8, 69);
    stuck_wood = 1;
    press(ZN_BUTTON_A);
    stuck_arrows = 1;
    frames(150);
    assert(
        phase == CARD && !strcmp(seen.hint, "Check your wood and arrows.") && strcmp(seen.title, "Not crafted") != 0
    );
    assert(now_.wood == 8 && now_.arrows == 74 && trades_in == 1 && trades_out == 2); /* one debit, one reversal */
    stuck_wood = stuck_arrows = 0;
    press(ZN_BUTTON_A);
    frames(20);
    assert(event_at == AT_MENU && now_.wood == 8 && now_.arrows == 74);
}

/* ---- at random: buttons, menus, prompts, interruptions, and in every other round changes from outside ---- */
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
    const int kept = trade.state == READY && phase != TRADE;
    if (kept) {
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
    static const uint64_t buttons[] =
        {ZN_BUTTON_A, ZN_BUTTON_A, ZN_BUTTON_A, ZN_BUTTON_B, ZN_BUTTON_DOWN, ZN_BUTTON_UP, ZN_BUTTON_L, ZN_BUTTON_R};

    enum {
        ROUNDS = 400,
        STEPS = 60
    };

    repairs_told = trades_told = 0;
    int stops = 0;
    for (int round = 0; round < ROUNDS; round++) {
        seed_ = 2463534242U + ((uint32_t)round * 7919U);
        const int others = round % 2;
        reset();
        late.wood = 1 + dice(12);
        late.arrows = 960 + dice(40);
        frame();
        before = now_;
        for (int i = 0; i < STEPS; i++) {
            const int what = dice(20);
            if (event_at == AT_FIELD || event_at == AT_OFF) {
                on = 1;
                pos = 0;
                loading = 0;
                frames(3);
                use_campfire();
            } else if (event_at == AT_MENU && phase == OFFER) {
                menu_pick(dice(2) ? PICK : CRAFT);
            } else if (event_at == AT_MENU) {
                event_at = AT_FIELD; /* locked: a new prompt */
                signal_now = signal_late = 13;
                frames(2);
            } else if (what < 15) {
                press(buttons[dice(8)]);
                frames(dice(3) ? dice(4) : 170);
            } else if (what == 15) {
                stops++;
                signal_now = signal_late = 0;
                event_at = AT_FIELD;
            } else if (what == 16) {
                stops++;
                on = 0;
            } else if (what == 17) {
                stops++;
                pos = 3;
            } else {
                frames(dice(60));
            }
            if (others && !dice(4)) {
                outside();
            }
            frame();
            if (!on) {
                frames(LOST);
                event_at = AT_FIELD;
                signal_now = signal_late = 13;
            }
            if (!others) {
                frames(2); /* writes under way land */
                fair();
            }
        }
    }
    (void)printf("     %d repairs and %d trades told, %d interruptions\n", repairs_told, trades_told, stops);
    assert(repairs_told > 300 && trades_told > 300 && stops > 300);
}

/* the cursor alone: 20 places, the window follows; a held direction repeats; the default without anything equipped */
static void cursor_moves(void) {
    static RepairShelf s[GEAR_COUNT];
    Picker p;
    for (int i = 0; i < SHELF; i++) {
        s[SHIELD_GEAR].row[i] = item("Weapon_Shield_003", 1 + i);
        s[SHIELD_GEAR].bar[i] = i % 2 ? BAR_NONE : BAR_FULL;
    }
    s[SHIELD_GEAR].size = SHELF;
    s[SHIELD_GEAR].equip = 2; /* cannot be repaired: not the default */
    picker_fill(&p, s);
    assert(p.tab == SHIELD_GEAR && p.able[SHIELD_GEAR] == 10 && picker_slot(&p) == 1);
    for (int i = 0; i < SHELF; i++) {
        const int top = picker_top(&p, UI_ROWS);
        assert(p.at[p.tab] == i && top <= i && i < top + UI_ROWS && top <= SHELF - UI_ROWS);
        assert(picker_move(&p, 1, 0));
    }
    assert(p.at[p.tab] == 0 && picker_top(&p, UI_ROWS) == 0);
    s[SHIELD_GEAR].equip = 5;
    picker_fill(&p, s);
    assert(picker_slot(&p) == 5);
    /* a direction kept held stops at the ends, a press of its own goes around */
    p.at[p.tab] = SHELF - 1;
    assert(!picker_move(&p, 1, 1) && p.at[p.tab] == SHELF - 1 && picker_move(&p, 1, 0) && !p.at[p.tab]);
    assert(!picker_move(&p, -1, 1) && picker_move(&p, -1, 0) && p.at[p.tab] == SHELF - 1);
}

static uint64_t clock_;

static int ask_of(Pad *d, uint64_t held_, uint64_t pressed_, int x, int y) {
    const ZNPadIn in = {.held = held_, .pressed = pressed_, .lx = x, .ly = y, .at = clock_ += ZN_MS(16)};
    return pad_ask(d, &in, clock_);
}

static void controller(void) {
    clock_ = ZN_S(1);
    /* held down: at once, after 0.4 s, then nine a second */
    Pad d = {.armed = 1};
    int first = 0;
    int again = 0;
    for (int i = 0; i < 62; i++) {
        const int ask = ask_of(&d, 0, 0, 0, -20000);
        first += ask == PRESS_DOWN;
        again += ask == (PRESS_DOWN | PRESS_AGAIN);
    }
    assert(first == 1 && again == 6);

    /* a tab turns once however long L, R, left, right or the stick is held */
    static const struct {
        uint64_t button;
        int x, ask;
    } ways[] = {
        {ZN_BUTTON_L, 0, PRESS_LEFT},
        {ZN_BUTTON_R, 0, PRESS_RIGHT},
        {ZN_BUTTON_LEFT, 0, PRESS_LEFT},
        {ZN_BUTTON_RIGHT, 0, PRESS_RIGHT},
        {0, -30000, PRESS_LEFT},
        {0, 30000, PRESS_RIGHT}
    };

    for (size_t k = 0; k < sizeof ways / sizeof ways[0]; k++) {
        int turns = 0;
        d = (Pad){.armed = 1};
        for (int i = 0; i < 200; i++) {
            const int ask = ask_of(&d, ways[k].button, i ? 0 : ways[k].button, ways[k].x, 0);
            assert(!ask || ask == ways[k].ask);
            turns += ask != 0;
        }
        assert(turns == 1);
    }
    /* a tap that came and went between two frames; the stick's stronger axis; no flutter at the edge */
    d = (Pad){.armed = 1};
    assert(ask_of(&d, 0, ZN_BUTTON_DOWN, 0, 0) == PRESS_DOWN && !ask_of(&d, 0, 0, 0, 0));
    assert(ask_of(&d, 0, ZN_BUTTON_DOWN, 0, 0) == PRESS_DOWN);
    d = (Pad){.armed = 1};
    assert(ask_of(&d, 0, 0, 17000, -28000) == PRESS_DOWN);
    int moves = 0;
    d = (Pad){.armed = 1};
    for (int i = 0; i < 20; i++) {
        moves += ask_of(&d, 0, 0, 0, i % 2 ? 15000 : 17000) != 0;
    }
    assert(moves == 1);
    /* not before all is let go; A and B before a direction; both: B */
    d = (Pad){0};
    assert(!ask_of(&d, ZN_BUTTON_A, ZN_BUTTON_A, 0, 0) && !ask_of(&d, 0, 0, 0, 30000) && !ask_of(&d, 0, 0, 0, 0));
    assert(ask_of(&d, ZN_BUTTON_A | ZN_BUTTON_UP, ZN_BUTTON_A, 0, 0) == PRESS_A);
    assert(ask_of(&d, ZN_BUTTON_A | ZN_BUTTON_B, ZN_BUTTON_A | ZN_BUTTON_B, 0, 0) == PRESS_B);
    const ZNPadIn old = {.held = ZN_BUTTON_DOWN, .pressed = ZN_BUTTON_A, .at = 1};
    assert(!pad_ask(&d, &old, clock_)); /* a controller no longer read */
}

/* ---- the look: another one only when a window comes up from the menu, and only ever the look ---- */
static char look_file[128];

static void write_look(const char *body) {
    FILE *f = fopen(look_file, "w");
    assert(f && fprintf(f, "zonai-campfire-look 1\n%send\n", body) > 0 && !fclose(f));
}

static int32_t shown_width(void) {
    return seen.look.n[LN_width] / 100;
}

static void looks_change(void) {
    char out[4096];
    snprintf(look_file, sizeof look_file, "/tmp/campfire_look_test.%d", (int)getpid());
    look_init(look_file);
    open_gear();
    assert(!memcmp(&seen.look, &look_built_in, sizeof look_built_in));
    /* written while the picker is up: nothing until it was closed and opened from the menu again */
    write_look("width 500\ncolor.good #00FF00\nword.en.REPAIR Fix it\nword.de.REPAIR Flicken\n");
    for (int i = 0; i < 3; i++) {
        press(ZN_BUTTON_DOWN);
        assert(shown_width() == 440 && !strcmp(seen.title, "Repair Gear"));
    }
    press(ZN_BUTTON_A); /* a repair, its result, the list again: all one opening */
    result("Repaired", "5 \u2192 16");
    assert(shown_width() == 440);
    press(ZN_BUTTON_A);
    assert(phase == PICKER && shown_width() == 440);
    press(ZN_BUTTON_B);
    frames(20);
    only(MELEE, 3, 16);
    menu_pick(PICK);
    assert(shown_width() == 500 && !strcmp(seen.title, "Fix it") && seen.look.c[LC_good] == 0x00FF00FF);
    assert(!strcmp(seen.button[0].key, "A") && !strcmp(seen.button[0].word, "Repair"));
    only(MELEE, 3, 16);
    press(ZN_BUTTON_B);
    frames(20);
    /* wrong: the last good one stays, also through a trade; what the trade does is the same */
    write_look("width 5000\n");
    menu_pick(CRAFT);
    assert(phase == PREVIEW && shown_width() == 500 && strstr(look_trouble(), "line 2: out of its range"));
    press(ZN_BUTTON_A);
    frames(10);
    assert(now_.wood == 7 && now_.arrows == 74 && trades_in == 1 && trades_out == 1 && shown_width() == 500);
    press(ZN_BUTTON_A);
    /* asked for while a window is up, the rollback too waits */
    assert(look_answer("campfire_look rollback", out, sizeof out) && shown_width() == 500);
    frames(5);
    press(ZN_BUTTON_B);
    assert(phase == OFFER || phase == FINISHED);
    frames(20);
    menu_pick(CRAFT);
    assert(shown_width() == 440 && !look_answer("campfire_look rollback", out, sizeof out));
    press(ZN_BUTTON_B);
    frames(20);
    /* gone: the built-in look; the controller and the pouch never knew */
    assert(!unlink(look_file));
    menu_pick(PICK);
    assert(!memcmp(&seen.look, &look_built_in, sizeof look_built_in) && !look_trouble()[0]);
    press(ZN_BUTTON_B);
    frames(20);
    assert(event_at == AT_MENU && !have_pad && now_.wood == 7 && now_.arrows == 74 && gear_writes == 1);
    look_init("");
}

int main(int argc, char **argv) {
    noisy = argc > 2;
    scenes = argc > 1 ? fopen(argv[1], "w") : NULL;
    assert(repair_limits("data/game/durability.txt") > 200 && repair_limit("Weapon_Sword_101") == 15);
    enabled = &on;
    bound = 1;
    selection.at.g_pouch_mgr = 0x39601e8;
    selection.pouch_equip_selected = equip_selected;
    atomic_store(&label, 1);
    prompts();
    puts("PASS prompts: orphan and stale requests, Rest untouched, moved, reloaded, expired");
    choosing();
    puts("PASS picker: default, cancel, unequipped twin, equipped, bonus, bows alike, shield, repeat");
    refusing();
    puts("PASS refusals: every exclusion with its reason, changed pouch, no agreement, empty");
    failing();
    puts("PASS failures: disarm, swallowed write, changes while it settles, event gone, off, load, no resume");
    crafting();
    puts("PASS trade: preview, back, one for five, receipt, repeat, hammered A, 0, 1, 994, 995, changed stock");
    trades_failing();
    puts("PASS trade failures: partial and refused reversed, unclear blocked, event gone");
    equipped_others();
    no_cancel_halfway();
    equipped_interrupted();
    last_guards();
    rollback_fails();
    puts(
        "PASS interruptions: equipped bow and shield, no cancel halfway, each step left, rollback swallowed or replaced"
    );
    trades_interrupted();
    puts("PASS trade interruptions: off, load, another player, a reversal that fails");
    at_random();
    puts("PASS at random: every success true as shown, nothing else ever changed, the controller always back");
    cursor_moves();
    puts("PASS cursor: scrolling, ends, defaults");
    controller();
    puts("PASS controller: repeat, tabs once, taps, stick axis and edge, release first, A and B");
    looks_change();
    puts("PASS look: only from the menu, last good, rollback, gone; trades and repairs the same");
    assert(!scenes || !fclose(scenes));
    return 0;
}
