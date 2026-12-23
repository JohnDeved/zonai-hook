#include "sdk/repair.h"

#include <assert.h>
#include <string.h>

static int slot = 7, now = 7, maximum = 15, loading, writes, dirty, missing;
static enum GearKind kind;
static uint64_t actor = 33, player = 9;
static RepairWeapon row = {7, 7, 0, 0, 100, 12, "Weapon_Sword_101", "Item_Ore_D", "None", 1};
static RepairWeapon twin = {4, 15, 9, 0, 100, 9, "Weapon_Sword_101", "Item_Ore_B", "None", 1};

struct ZNNode {
    int x;
};

static Call query;

int sdk_loading(void) {
    return loading;
}

uint64_t sdk_player_actor(void) {
    return player;
}

uint64_t sdk_player_equipped(int s) {
    assert(s == gear_types[kind].actor_slot);
    return actor;
}

Call *call_begin(const char *name) {
    assert(!strcmp(name, "QueryActorLife"));
    return &query;
}

void call_end(Call *k) {
    (void)k;
}

int call_run(Call *k, uint64_t owner) {
    return k == &query && owner == actor;
}

int call_get_int(const Call *k, const char *name, int *out) {
    assert(k == &query);
    *out = !strcmp(name, "Max") ? maximum : now;
    return 1;
}

int sdk_gd_size(const char *p) {
    assert(!strcmp(p, gear_types[kind].content));
    return 20;
}

static RepairWeapon *at(const char *path) {
    int i = -1;
    size_t n = strlen(gear_types[kind].content);
    assert(!strncmp(path, gear_types[kind].content, n));
    if (kind == BOW_GEAR) assert(!strstr(path, "Combined") && !strstr(path, "ExtraLife"));
    assert(sscanf(path + n, "[%d]", &i) == 1);
    assert(i == 7 || i == 4);
    return i == 7 ? &row : &twin;
}

int sdk_gd_get_int(const char *p, int *v) {
    if (!strcmp(p, gear_types[kind].index)) {
        *v = slot;
        return !missing;
    }
    RepairWeapon *r = at(p);
    if (strstr(p, "ExtraLife")) {
        *v = r->extra;
    } else if (strstr(p, "Combined.Life")) {
        *v = r->fused_life;
    } else if (strstr(p, "SerialNumber")) {
        *v = r->icon;
    } else if (strstr(p, "Effect.Value")) {
        *v = r->value;
    } else if (strstr(p, "].Life")) {
        *v = r->life;
    } else {
        return 0;
    }
    return 1;
}

int sdk_gd_get_bool(const char *p, int *v) {
    *v = at(p)->fusion[0] != 0;
    return 1;
}

int sdk_gd_get_string(const char *p, char *v) {
    strcpy(v, strstr(p, "Combined.Name") ? at(p)->fusion : at(p)->name);
    return 1;
}

int sdk_gd_get_enum(const char *p, char *v) {
    strcpy(v, at(p)->effect);
    return 1;
}

int sdk_gd_set_int(const char *p, int v) {
    assert(at(p) == &row && !strcmp(p + strlen(gear_types[kind].content), "[7].Life") && v == (writes ? 7 : 15));
    writes++;
    return 1;
}

void pouch_dirty(int c) {
    assert(c == gear_types[kind].category);
    dirty++;
}

void pouch_raised(int c, int i, int life) {
    assert(c == gear_types[kind].category && i == 7 && life == 15);
}

/* an item that is not equipped: its own place only, its maximum the table's, never the equipped one instead */
static void stowed(void) {
    RepairPlan plan;
    const RepairWeapon original = row, other = twin;
    assert(repair_limits("/nonexistent") == -1 && !repair_limit("Weapon_Sword_101"));
    slot = 4; /* the twin, whole, in hand */
    actor = 33;
    now = maximum = 15;
    assert(!repair_choose(&plan, kind, 7)); /* no maximum known */
    assert(repair_limits("data/game/durability.txt") > 200 && repair_limit("Weapon_Sword_101") == 15);
    assert(!repair_target(&plan, kind, 7) && !repair_choose(&plan, kind, 4) && !repair_choose(&plan, kind, -1));
    row.extra = kind == BOW_GEAR ? 0 : 2;
    strcpy(row.effect, kind == BOW_GEAR ? "RapidFire" : "None");
    assert(!repair_choose(&plan, kind, 7));
    row = original;
    assert(repair_choose(&plan, kind, 7) && plan.stowed && plan.maximum == 15 && plan.before.index == 7);
    assert(!memcmp(&row, &original, sizeof row) && !writes);
    slot = 7; /* taken in hand meanwhile */
    assert(repair_store(&plan) == REPAIR_REFUSED && !writes);
    slot = 4;
    assert(repair_choose(&plan, kind, 7));
    row.life = 6;
    assert(repair_store(&plan) == REPAIR_REFUSED && !writes);
    row.life = 7;
    assert(repair_choose(&plan, kind, 7) && repair_store(&plan) == REPAIR_PENDING && writes == 1);
    assert(repair_check(&plan, 0) == REPAIR_REFUSED); /* not to be read yet */
    row.life = 15;
    assert(repair_check(&plan, 0) == REPAIR_STORED);
    assert(repair_store(&plan) == REPAIR_REFUSED && writes == 1); /* once */
    assert(repair_revert(&plan) && writes == 2);
    row.life = 7;
    assert(repair_reverted(&plan));
    assert(!memcmp(&twin, &other, sizeof twin) && slot == 4);
    row = original;
    slot = 7;
    now = 7;
    writes = 0;
}

int main(void) {
    RepairPlan plan;
    RepairWeapon original = row, other = twin;
    assert(!repair_capture(&plan, 4));
    row.fusion[0] = 0;
    strcpy(row.effect, "AttackUpPlus");
    row.value = 7;
    assert(repair_capture(&plan, 7));
    slot = -1;
    actor = 0;
    row.value = 6;
    assert(repair_store(&plan) == REPAIR_REFUSED && writes == 0);
    slot = 7;
    actor = 33;
    strcpy(row.effect, "DurabilityUp");
    assert(!repair_capture(&plan, 7));
    row = original;
    strcpy(row.effect, "AttackUpPlus");
    row.value = 7;
    assert(!repair_capture(&plan, 7));
    row = original;
    row.extra = 3;
    assert(!repair_capture(&plan, 7));
    row = original;
    now = 6;
    assert(!repair_capture(&plan, 7));
    now = 7;
    maximum = 7;
    assert(!repair_capture(&plan, 7));
    maximum = 15;
    for (int n = 0; n < 13; n++) {
        assert(repair_capture(&plan, 7));
        slot = -1;
        actor = 0;
        switch (n) {
            case 0:
                row.fusion[9] = 'B';
                break;
            case 1:
                row.value++;
                break;
            case 2:
                row.effect[0] = 'A';
                break;
            case 3:
                row.fused_life--;
                break;
            case 4:
                row.icon++;
                break;
            case 5:
                row.extra++;
                break;
            case 6:
                row.life++;
                break;
            case 7:
                slot = 4;
                break;
            case 8:
                actor = 33;
                break;
            case 9:
                player++;
                break;
            case 10:
                loading = 1;
                break;
            case 11:
                missing = 1;
                break;
            case 12:
                row.name[0] = 'X';
                break;
        }
        assert(repair_store(&plan) == REPAIR_REFUSED);
        row = original;
        player = 9;
        loading = missing = 0;
        assert(repair_store(&plan) == REPAIR_REFUSED);
        slot = 7;
        actor = 33;
    }
    assert(!writes && !dirty);
    assert(repair_capture(&plan, 7));
    slot = -1;
    actor = 0;
    assert(repair_store(&plan) == REPAIR_PENDING);
    assert(repair_store(&plan) == REPAIR_REFUSED);
    assert(repair_check(&plan, 0) == REPAIR_REFUSED);
    row.life = 15;
    assert(repair_check(&plan, 0) == REPAIR_STORED);
    actor = 44;
    slot = 4;
    now = 15;
    assert(repair_check(&plan, 1) == REPAIR_REFUSED);
    slot = 7;
    now = 7;
    assert(repair_check(&plan, 1) == REPAIR_REFUSED);
    now = 15;
    assert(repair_check(&plan, 1) == REPAIR_ACTIVE);
    assert(writes == 1 && dirty == 1 && !memcmp(&other, &twin, sizeof twin));
    assert(!repair_revert(&plan));
    slot = -1;
    actor = 0;
    row.icon++;
    assert(!repair_revert(&plan));
    row.icon--;
    row.value++;
    assert(!repair_revert(&plan));
    row.value--;
    loading = 1;
    assert(!repair_revert(&plan));
    loading = 0;
    RepairPlan switched = plan;
    slot = 4;
    actor = 44;
    row.fusion[0] = 'X';
    assert(!repair_revert(&switched));
    row.fusion[0] = 'I';
    assert(repair_revert(&switched));
    row.life = 7;
    assert(repair_reverted(&switched) && !memcmp(&other, &twin, sizeof twin));
    row.life = 15;
    slot = -1;
    actor = 0;
    assert(repair_revert(&plan));
    assert(!repair_revert(&plan) && !repair_reverted(&plan));
    row.life = 7;
    assert(repair_reverted(&plan) && writes == 3 && dirty == 3 && !memcmp(&other, &twin, sizeof twin));
    slot = 7;
    actor = 33;
    now = 7;
    maximum = 15;
    row = original;
    strcpy(row.name, "Weapon_Sword_070");
    assert(!repair_capture(&plan, 7));
    row = original;
    row.value = -1;
    assert(!repair_capture(&plan, 7));
    assert(!repair_target(&plan, GEAR_COUNT, 7));
    for (kind = MELEE; kind < GEAR_COUNT; ++kind) {
        slot = 7;
        actor = 33;
        now = 7;
        maximum = 15;
        writes = dirty = 0;
        row = original;
        if (kind != SHIELD_GEAR) row.fusion[0] = 0;
        strcpy(row.name, kind == MELEE ? "Weapon_Sword_163" : kind == BOW_GEAR ? "Weapon_Bow_105" : "Weapon_Shield_102");
        assert(repair_target(&plan, kind, 7));
        slot = -1;
        actor = 0;
        assert(repair_store(&plan) == REPAIR_PENDING);
        row.life = 15;
        assert(repair_check(&plan, 0) == REPAIR_STORED);
        assert(repair_revert(&plan));
        row.life = 7;
        assert(repair_reverted(&plan) && writes == 2 && dirty == 2);
        assert(!memcmp(&other, &twin, sizeof twin));
    }
    for (kind = MELEE; kind < GEAR_COUNT; ++kind) {
        row = original;
        writes = dirty = 0;
        stowed();
    }
    puts("repair guards passed (offline)");
    return 0;
}
