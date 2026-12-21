#pragma once
#include "sdk_int.h"

/* Internal to the SDK and the optional campfire module. */
typedef struct {
    int index, life, extra, value, fused_life, icon;
    char name[SDK_NAME], fusion[SDK_NAME], effect[SDK_NAME];
} RepairWeapon;

enum GearKind { MELEE, BOW_GEAR, SHIELD_GEAR, GEAR_COUNT };

typedef struct {
    const char *group, *index, *content, *disarm;
    int category, actor_slot;
} GearType;

static const GearType gear_types[GEAR_COUNT] = {
    {"Weapon", "Pouch.Weapon.EquipIndex", "Pouch.Weapon.Content", "DisarmWeapon=true", POUCH_CATEGORY_WEAPON, DYNAMIC_EQUIPMENT_SLOT_WEAPON},
    {"Bow", "Pouch.Bow.EquipIndex", "Pouch.Bow.Content", "DisarmBow=true", POUCH_CATEGORY_BOW, DYNAMIC_EQUIPMENT_SLOT_BOW},
    {"Shield", "Pouch.Shield.EquipIndex", "Pouch.Shield.Content", "DisarmShield=true", POUCH_CATEGORY_SHIELD, DYNAMIC_EQUIPMENT_SLOT_SHIELD}
};

typedef struct {
    const GearType *gear;
    RepairWeapon before;
    uint64_t player, actor;
    int maximum;

    enum {
        PLAN_EMPTY,
        PLAN_CAPTURED,
        PLAN_SUBMITTED,
        PLAN_REVERTING
    } state;
} RepairPlan;

enum RepairResult {
    REPAIR_REFUSED,
    REPAIR_PENDING,
    REPAIR_STORED,
    REPAIR_ACTIVE
};

int repair_target(RepairPlan *plan, enum GearKind kind, int selected);
int repair_capture(RepairPlan *plan, int selected);
enum RepairResult repair_store(RepairPlan *plan);
enum RepairResult repair_check(const RepairPlan *plan, int active);
int repair_revert(RepairPlan *plan);
int repair_reverted(const RepairPlan *plan);
