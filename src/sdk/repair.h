#pragma once
#include "sdk_int.h"

/* Internal only. No native, script or campfire entry until an exact equipment dispatcher
   and a frame/load boundary for this transaction have been verified. */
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
        PLAN_SUBMITTED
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
