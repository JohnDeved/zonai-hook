#pragma once
#include "sdk_int.h"

/* Internal to the SDK and the optional campfire module. */
typedef struct {
    int index, life, extra, value, fused_life, icon;
    char name[SDK_NAME], fusion[SDK_NAME], effect[SDK_NAME];
    int fused; /* Combined.IsValid */
} RepairWeapon;

/* why a place cannot be repaired (BAR_NONE: it can) */
enum RepairBar {
    BAR_NONE,
    BAR_FULL,       /* nothing worn */
    BAR_MASTER,     /* the Master Sword: it recovers by itself */
    BAR_EXTRA,      /* the fused material's own hits (ExtraLife) are not used up */
    BAR_DURABILITY, /* a durability bonus: its maximum is not known here */
    BAR_BONUS,      /* another bonus, or a bonus and a fusion together */
    BAR_UNKNOWN,    /* no maximum known, or the equipped item does not agree with its place */
    BAR_COUNT
};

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
    int stowed; /* chosen while another item, or none, was equipped: only its place changes */
    int equip;  /* the equipped place then */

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

enum { SHELF = 20 }; /* a gear category's places at most (the weapons' and shields') */

/* One category as read at once: every place, the equipped one, and what each could be repaired to. Its places are the
   items' identity: the game has no serial of its own for an item, but a place is the same item while the whole
   category reads the same. */
typedef struct {
    int size, equip;
    int maximum[SHELF]; /* 0: not known */
    enum RepairBar bar[SHELF];
    RepairWeapon row[SHELF]; /* name "": a free place */
} RepairShelf;

int repair_limits(const char *path);      /* <data>/zonai/durability.txt, an item's life when new: how many, or -1 */
int repair_limit(const char *name);       /* 0: not known */
int repair_shelf(RepairShelf *s, enum GearKind kind);
/* the same items in the same places, the same one equipped; at place index (-1: none) the life is now life */
int repair_shelf_same(const RepairShelf *was, const RepairShelf *now, int index, int life);
/* the item at this place, equipped or not: never another one */
int repair_choose(RepairPlan *plan, enum GearKind kind, int index);
int repair_target(RepairPlan *plan, enum GearKind kind, int selected);
int repair_capture(RepairPlan *plan, int selected);
enum RepairResult repair_store(RepairPlan *plan);
enum RepairResult repair_check(const RepairPlan *plan, int active);
int repair_revert(RepairPlan *plan);
int repair_reverted(const RepairPlan *plan);
