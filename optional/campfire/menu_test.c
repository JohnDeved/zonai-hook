/* Offline guard tests. No native node is allowed to run. */
#include "menu.c"

#include <assert.h>
#include <stdlib.h>
static uint32_t on = 1;
static int value, writes, loading;
static int equipped_slot = 7;
static float pos;

static void quiet(const char *fmt, ...) {
    (void)fmt;
}

static int mock_read(uint64_t at, void *out, size_t n);
static int warnings, undo_checks;
static void notice(const char *owner, const char *key, const char *spec) {
    (void)owner;
    assert(!strcmp(key, "campfire-repair"));
    if (spec) {
        assert(strstr(spec, "Stopped") && !strstr(spec, "Repaired"));
        assert(strstr(spec, phase == DISARM ? "Check equipped" : "Check life"));
        ++warnings;
    }
}
static const ZNHost host = {.hud = notice, .log = quiet, .read = mock_read};
const ZNHost *zn_host = &host;

int sdk_loading(void) {
    return loading;
}

uint64_t sdk_player_actor(void) {
    return 1;
}

uint64_t sdk_player_equipped(int s) {
    (void)s;
    return 2;
}

int sdk_player_pos(float *v) {
    v[0] = pos;
    v[1] = v[2] = 0;
    return 1;
}

int sdk_gd_size(const char *path) {
    (void)path;
    return 20;
}

static int mock_read(uint64_t at, void *out, size_t n) {
    (void)at;
    uint64_t manager_value = 27;
    assert(n == 8);
    memcpy(out, &manager_value, n);
    return 1;
}

int sdk_pouch_equipped(int c) {
    if (c != POUCH_CATEGORY_WEAPON) return -1;
    return equipped_slot;
}

int sdk_msg_text(const char *f, const char *l, char *o) {
    (void)f;
    (void)l;
    (void)o;
    return 1;
}

int sdk_gd_get_int(const char *p, int *v) {
    assert(!strcmp(p, signal_path));
    *v = value;
    return 1;
}

int sdk_gd_set_int(const char *p, int v) {
    assert(!strcmp(p, signal_path));
    value = v;
    writes++;
    return 1;
}

int repair_target(RepairPlan *p, enum GearKind kind, int index) {
    *p = (RepairPlan){
        .gear = &gear_types[kind], .player = 1,
        .actor = 2,
        .maximum = 15,
        .before = {.index = index, .effect = "None", .name = "Weapon_Sword_101", .fusion = "Item_Ore_D", .life = 7}
    };
    return 1;
}

int node_start(const char *n, const char *a, uint64_t owner, int force) {
    (void)n;
    (void)a;
    (void)owner;
    (void)force;
    abort();
}

int node_state(int id, char *o, size_t n) {
    (void)id;
    (void)o;
    (void)n;
    abort();
}

int node_run_text(const char *s, const char *a, uint64_t owner, char *out, size_t n, int force) {
    (void)s;
    (void)a;
    (void)owner;
    (void)out;
    (void)n;
    (void)force;
    abort();
}

enum RepairResult repair_store(RepairPlan *p) {
    (void)p;
    abort();
}

enum RepairResult repair_check(const RepairPlan *p, int active) {
    (void)p;
    (void)active;
    abort();
}

int repair_revert(RepairPlan *p) {
    assert(p == &plan && !loading && phase == STORE);
    ++undo_checks;
    return 0;
}

int repair_reverted(const RepairPlan *p) {
    (void)p;
    abort();
}

static void tick(int signal) {
    value = signal;
    menu_frame_tick();
}

static void offer(void) {
    tick(0);
    atomic_store(&prompt, zn_now_ns());
    tick(ASK);
    assert(value == MENU);
    tick(MENU);
}

static int bundles = 16, stock = 69, credits, debits, refunds, reversals, stale;
int sdk_pouch_count_now(const char *item) {
    return !strcmp(item, wood) ? bundles : stock;
}
int sdk_pouch_count(const char *item) {
    return sdk_pouch_count_now(item) + stale;
}
int sdk_pouch_add(const char *item, int n) {
    if (!strcmp(item, arrows) && n == 5) {
        ++credits;
    } else {
        assert(!strcmp(item, wood) && n == 1);
        ++refunds;
    }
    return 1;
}
int sdk_pouch_remove(const char *item, int n, int reason) {
    if (!strcmp(item, wood)) {
        assert(n == 1 && reason == POUCH_REASON_MAKE);
        ++debits;
    } else {
        assert(!strcmp(item, arrows) && n == 5 && reason == POUCH_REASON_SCRIPT);
        ++reversals;
    }
    return 1;
}

int main(void) {
    enabled = &on;
    bound = 1;
    selection.at.g_pouch_mgr = 0x39601e8;
    atomic_store(&label, 1);
    tick(REQUEST);
    tick(ASK);
    tick(MENU);
    tick(REQUEST);
    assert(writes == 0);
    atomic_store(&prompt, zn_now_ns() - ZN_S(8));
    tick(ASK);
    tick(MENU);
    tick(REQUEST);
    assert(writes == 0);
    for (int i = 0; i < 7; i++) {
        equipped_slot = 7;
        pos = 0;
        offer();
        assert(valid);
        switch (i) {
            case 0:
                equipped_slot = -1;
                break;
            case 1:
                equipped_slot = 4;
                break;
            case 2:
                pos = 3;
                break;
            case 3:
                expires = 0;
                break;
            case 4:
                plan.before.fusion[0] = 'Z';
                break;
            case 5:
                plan.actor++;
                break;
            case 6:
                plan.before.value++;
                break;
        }
        tick(REQUEST);
        assert(value == REFUSED);
    }
    offer();
    loading = 1;
    tick(REQUEST);
    loading = 0;
    int before = writes;
    tick(REQUEST);
    assert(value == REQUEST && writes == before);
    offer();
    tick(CRAFT);
    tick(CRAFT);
    tick(CRAFT);
    assert(credits == 1 && debits == 1 && value == CRAFT);
    --bundles;
    stock += 5;
    tick(CRAFT);
    tick(CRAFT);
    assert(value == MADE);
    tick(MADE);
    tick(CRAFT);
    assert(credits == 2 && debits == 2);
    stock += 5;
    for (int i = 0; i < 7; ++i) tick(CRAFT);
    assert(reversals == 1 && value == CRAFT);
    stock -= 5;
    tick(CRAFT);
    tick(CRAFT);
    assert(trade.state == READY);
    offer();
    tick(CRAFT);
    --bundles;
    for (int i = 0; i < 7; ++i) tick(CRAFT);
    assert(refunds == 1 && value == CRAFT);
    ++bundles;
    tick(CRAFT);
    tick(CRAFT);
    assert(trade.state == READY);
    offer();
    stock = 995;
    tick(CRAFT);
    assert(value == FULL_ARROWS);
    tick(FULL_ARROWS);
    bundles = 0;
    tick(CRAFT);
    assert(value == EMPTY_WOOD && credits == 3 && debits == 3);
    offer();
    stale = 1;
    tick(CRAFT);
    assert(credits == 3 && debits == 3);
    stale = 0;
    before = writes;
    tick(REQUEST);
    assert(writes == before);
    for (int i = 0; i < 7; ++i) {
        equipped_slot = 7;
        offer();
        phase = i == 0 ? DISARM : i == 1 ? EQUIP : STORE;
        before = writes;
        on = i != 2;
        loading = i == 3;
        if (i == 5) {
            equipped_slot = 4;
        }
        int checks = undo_checks;
        if (i == 6) {
            pos = 4;
        }
        tick(i == 0 ? MENU : i == 1 ? ASK : i == 4 ? 0 : REQUEST);
        assert(warnings == i + 1 && !valid);
        assert(writes == before + (i >= 5));
        if (i == 6) {
            assert(undo_checks == checks + 1);
        }
        on = 1;
        loading = 0;
        tick(REQUEST);
        assert(warnings == i + 1 && notice_until == UINT64_MAX);
    }
    puts("PASS cancel, new event, disable, load, signal loss and target change without resume");
    puts(
        "PASS orphan request, stale/missing prompt, empty slot, replaced slot, location, timeout, fusion, actor, "
        "bonus, load and "
        "Craft"
    );
}
