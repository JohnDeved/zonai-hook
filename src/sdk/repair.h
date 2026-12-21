#pragma once
#include "sdk_int.h"

/* Internal to the SDK and the optional campfire module. */
typedef struct {
    int index, life, extra, value, fused_life, icon;
    char name[SDK_NAME], fusion[SDK_NAME], effect[SDK_NAME];
} RepairWeapon;

typedef struct {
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

int repair_capture(RepairPlan *plan, int selected);
enum RepairResult repair_store(RepairPlan *plan);
enum RepairResult repair_check(const RepairPlan *plan, int active);
int repair_revert(RepairPlan *plan);
int repair_reverted(const RepairPlan *plan);
