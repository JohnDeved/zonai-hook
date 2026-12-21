/* Main-thread equipment repair. No name lookup or fallback to another item. */
#include "repair.h"

#include <string.h>

static int equipped(const GearType *g, int index) {
    int current = -1;
    return sdk_gd_get_int(g->index, &current) && current == index;
}

static int read_item(const GearType *g, int index, RepairWeapon *item) {
    char path[SDK_PATH];
    int valid = 0;
    *item = (RepairWeapon){.index = index};
    if (index < 0 || index >= sdk_gd_size(g->content)) {
        return 0;
    }
#define FIELD(get, suffix, dst)                                                 \
    do {                                                                        \
        snprintf(path, sizeof path, "%s[%d]." suffix, g->content, index); \
        if (!get(path, dst))                                                    \
            return 0;                                                           \
    } while (0)
    FIELD(sdk_gd_get_string, "Name", item->name);
    FIELD(sdk_gd_get_int, "Life", &item->life);

    FIELD(sdk_gd_get_enum, "Effect.Type", item->effect);
    FIELD(sdk_gd_get_int, "Effect.Value", &item->value);
    if (g->category != POUCH_CATEGORY_BOW) {
        FIELD(sdk_gd_get_int, "ExtraLife", &item->extra);
        FIELD(sdk_gd_get_bool, "Combined.IsValid", &valid);
    }
    if (valid == 1) {
        FIELD(sdk_gd_get_string, "Combined.Name", item->fusion);
        FIELD(sdk_gd_get_int, "Combined.Life", &item->fused_life);
        FIELD(sdk_gd_get_int, "Combined.SerialNumber", &item->icon);
    }
#undef FIELD
    /* Do not guess how an outstanding fusion life pool or a durability bonus is spent. */
    int plain = (valid == 0 || (valid == 1 && item->fusion[0])) && !strcmp(item->effect, "None") && item->value == 0;
    int attack = g->category == POUCH_CATEGORY_WEAPON && valid == 0 && !strcmp(item->effect, "AttackUpPlus") && item->value > 0;
    return item->name[0] && item->life > 0 && item->extra == 0 && strcmp(item->name, "Weapon_Sword_070")
        && (plain || attack);
}

static int life_is(uint64_t actor, int expected, int *maximum) {
    int now = 0;
    Call *call = actor ? call_begin("QueryActorLife") : NULL;
    int ok = call && call_run(call, actor) && call_get_int(call, "Now", &now) && now == expected
          && call_get_int(call, "Max", maximum);
    call_end(call);
    return ok;
}

static int unchanged(const RepairPlan *p, int expected) {
    RepairWeapon row;
    const RepairWeapon *a = &p->before;
    return !sdk_loading() && p->player && sdk_player_actor() == p->player && read_item(p->gear, a->index, &row)
        && row.life == expected && row.extra == a->extra && row.value == a->value && row.fused_life == a->fused_life
        && row.icon == a->icon && !strcmp(row.name, a->name) && !strcmp(row.effect, a->effect)
        && !strcmp(row.fusion, a->fusion);
}

int repair_capture(RepairPlan *p, int selected) {
    return repair_target(p, MELEE, selected);
}

int repair_target(RepairPlan *p, enum GearKind kind, int selected) {
    *p = (RepairPlan){0};
    if ((unsigned)kind >= GEAR_COUNT) return 0;
    p->gear = &gear_types[kind];
    if (sdk_loading() || !equipped(p->gear, selected) || !read_item(p->gear, selected, &p->before)) {
        return 0;
    }
    p->player = sdk_player_actor();
    p->actor = sdk_player_equipped(p->gear->actor_slot);
    int matched = life_is(p->actor, p->before.life, &p->maximum) && p->maximum > p->before.life
               && unchanged(p, p->before.life) && equipped(p->gear, selected)
               && sdk_player_equipped(p->gear->actor_slot) == p->actor;
    p->state = matched ? PLAN_CAPTURED : PLAN_EMPTY;
    return matched;
}

static int detached(const RepairPlan *p) {
    return equipped(p->gear, -1) && !sdk_player_equipped(p->gear->actor_slot);
}

enum RepairResult repair_store(RepairPlan *p) {
    char path[SDK_PATH];
    if (p->state != PLAN_CAPTURED) {
        return REPAIR_REFUSED;
    }
    p->state = PLAN_EMPTY;
    if (!unchanged(p, p->before.life) || !detached(p)) {
        return REPAIR_REFUSED;
    }
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, p->before.index);
    if (!sdk_gd_set_int(path, p->maximum)) {
        return REPAIR_REFUSED;
    }
    pouch_dirty(p->gear->category);
    p->state = PLAN_SUBMITTED;
    return REPAIR_PENDING;
}

enum RepairResult repair_check(const RepairPlan *p, int active) {
    int maximum = 0;
    if (p->state != PLAN_SUBMITTED || !unchanged(p, p->maximum)) {
        return REPAIR_REFUSED;
    }
    if (!active) {
        return detached(p) ? REPAIR_STORED : REPAIR_REFUSED;
    }
    uint64_t actor = sdk_player_equipped(p->gear->actor_slot);
    return equipped(p->gear, p->before.index) && life_is(actor, p->maximum, &maximum) && maximum == p->maximum
                && sdk_player_equipped(p->gear->actor_slot) == actor
             ? REPAIR_ACTIVE
             : REPAIR_REFUSED;
}

/* The request has already observed both an empty index and no actor before
   storing. A subsequent native selection can publish its index before its
   actor appears. Only undo our old, inactive row. Never select anything on
   cancellation or infer the target from a name or the new active actor. */
static int inactive_target(const RepairPlan *p, int life) {
    int index = -1;
    if (!unchanged(p, life) || !sdk_gd_get_int(p->gear->index, &index)) {
        return 0;
    }
    if (index == -1) {
        return detached(p);
    }
    if (index < 0 || index == p->before.index || index >= sdk_gd_size(p->gear->content)) {
        return 0;
    }
    char path[SDK_PATH];
    int other_life = 0;
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, index);
    return sdk_gd_get_int(path, &other_life) && other_life > 0 && equipped(p->gear, index);
}

/* Cancellation before native equip only. Never write to a changed row, to an
   active weapon or after loading. A submitted change still needs readback. */
int repair_revert(RepairPlan *p) {
    char path[SDK_PATH];
    if (p->state != PLAN_SUBMITTED || p->before.life <= 0 || p->before.life >= p->maximum
        || !inactive_target(p, p->maximum)) {
        return 0;
    }
    p->state = PLAN_EMPTY;
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, p->before.index);
    if (!sdk_gd_set_int(path, p->before.life)) {
        return 0;
    }
    pouch_dirty(p->gear->category);
    p->state = PLAN_REVERTING;
    return 1;
}

int repair_reverted(const RepairPlan *p) {
    return p->state == PLAN_REVERTING && inactive_target(p, p->before.life);
}
