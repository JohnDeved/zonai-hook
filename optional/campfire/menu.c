/* Linked only in the optional campfire build. The game's KillTime prompt and event own
   the menu. A repair requires a fresh prompt, an answered ASK, then the Repair choice. */
#include "sdk/repair.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

enum {
    ASK = -7310,
    MENU = -7309,
    REQUEST = -7311,
    REFUSED = -7312
};

static const char signal_path[] = "SimpleIntForMessage";
static const uint32_t *enabled;
static _Atomic uint64_t prompt;
static _Atomic int label;
static uint64_t checked, expires;
static float origin[3];
static RepairPlan plan;
static int previous, valid, action, elapsed, stable;

static enum {
    IDLE,
    OFFER,
    DISARM,
    STORE,
    EQUIP,
    DONE
} phase;

static void at_label(ZNContext *c) {
    if (*enabled && atomic_load(&label)) {
        c->x[8] = (uint64_t)(uintptr_t)"0099";
        atomic_store(&prompt, zn_now_ns());
    }
}

static int same_cursor(int slot) {
    char expected[SDK_NAME], cur[SDK_NAME];
    snprintf(expected, sizeof expected, "Weapon %d", slot);
    return slot >= 0 && sdk_pouch_cursor(cur) && !strcmp(expected, cur);
}

static int context(void) {
    float here[3];
    if (sdk_loading() || sdk_player_actor() != plan.player || !sdk_player_pos(here)
        || !same_cursor(plan.before.index)) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        if (!isfinite(here[i]) || !isfinite(origin[i]) || fabsf(here[i] - origin[i]) > 0.6f) {
            return 0;
        }
    }
    return 1;
}

static void respond(int success) {
    int current;
    ZN_LOG("campfire finish stage=%d frames=%d success=%d", phase, elapsed, success);
    phase = DONE;
    if (sdk_gd_get_int(signal_path, &current) && current == REQUEST) {
        (void)sdk_gd_set_int(signal_path, success ? 1 : REFUSED);
    }
}

static int capture(RepairPlan *out) {
    int index = sdk_pouch_equipped(POUCH_CATEGORY_WEAPON);
    return same_cursor(index) && repair_capture(out, index) && strcmp(out->before.name, "Weapon_Sword_070")
        && !strcmp(out->before.effect, "None") && !out->before.value;
}

static void begin(void) {
    RepairPlan fresh;
    if (!valid || !context() || !capture(&fresh) || fresh.actor != plan.actor || fresh.player != plan.player
        || fresh.maximum != plan.maximum || memcmp(&fresh.before, &plan.before, sizeof fresh.before)) {
        respond(0);
        return;
    }
    action = node_start("ExecuteEventPlayerSwitchEquipment", "DisarmWeapon=true", plan.player, 0);
    if (!action) {
        respond(0);
        return;
    }
    phase = DISARM;
    elapsed = stable = 0;
    ZN_LOG("campfire disarm slot=%d life=%d/%d", plan.before.index, plan.before.life, plan.maximum);
}

static void step(void) {
    char message[512] = {0};
    if (!context() || ++elapsed > 330) {
        respond(0);
        return;
    }
    if (phase == DISARM) {
        if (!node_state(action, message, sizeof message)) {
            respond(0);
            return;
        }
        if (strstr(message, ": busy")) {
            return;
        }
        if (!strstr(message, ": success")) {
            respond(0);
            return;
        }
        if (sdk_pouch_equipped(POUCH_CATEGORY_WEAPON) != -1 || sdk_player_equipped(DYNAMIC_EQUIPMENT_SLOT_WEAPON)) {
            stable = 0;
            return;
        }
        if (++stable < 45) {
            return;
        }
        if (repair_store(&plan) != REPAIR_PENDING) {
            respond(0);
            return;
        }
        phase = STORE;
        stable = 0;
        ZN_LOG("campfire storage pending");
    } else if (phase == STORE) {
        if (repair_check(&plan, 0) != REPAIR_STORED) {
            stable = 0;
            return;
        }
        if (++stable < 45) {
            return;
        }
        if (!same_cursor(plan.before.index)
            || node_run_text("OneShotEquipActiveEquipmentFromPouch", "", plan.player, message, sizeof message, 0)
                   != 1) {
            respond(0);
            return;
        }
        phase = EQUIP;
        stable = 0;
        ZN_LOG("campfire native equip pending");
    } else if (phase == EQUIP) {
        if (repair_check(&plan, 1) != REPAIR_ACTIVE
            || sdk_player_equipped(DYNAMIC_EQUIPMENT_SLOT_WEAPON) == plan.actor) {
            stable = 0;
            return;
        }
        if (++stable >= 60) {
            respond(1);
        }
    }
}

static void menu_frame_tick(void) {
    uint64_t now = zn_now_ns();
    if (!*enabled || sdk_loading()) {
        phase = IDLE;
        previous = 0;
        atomic_store(&prompt, 0);
        return;
    }
    if (!atomic_load(&label)) {
        if (now - checked < ZN_S(1)) {
            return;
        }
        checked = now;
        char text[SDK_TEXT];
        if (!sdk_msg_text("LayoutMsg/DoCommand_00", "0099", text)) {
            return;
        }
        atomic_store(&label, 1);
        ZN_LOG("campfire prompt ready");
    }
    int v = 0;
    if (!sdk_gd_get_int(signal_path, &v)) {
        phase = IDLE;
        previous = 0;
        return;
    }
    if (v != previous && (v == ASK || v == MENU || v == REQUEST || phase != IDLE)) {
        ZN_LOG("campfire signal %d -> %d stage=%d", previous, v, phase);
    }
    if (v == ASK && previous != ASK) {
        uint64_t seen = atomic_exchange(&prompt, 0);
        phase = IDLE;
        if (seen && now >= seen && now - seen < ZN_S(4) && sdk_gd_set_int(signal_path, MENU)) {
            phase = OFFER;
            elapsed = 0;
            expires = now + ZN_S(90);
            valid = sdk_player_pos(origin) && capture(&plan);
            ZN_LOG("campfire offer eligible=%d", valid);
        }
    } else if (v == REQUEST) {
        if (phase == OFFER && previous == MENU && now < expires) {
            begin();
        } else if (phase >= DISARM && phase <= EQUIP) {
            step();
        } else if (phase == OFFER && previous == MENU) {
            respond(0);
        } else if (phase != DONE) {
            phase = IDLE; /* No handshake: leave even the shared signal untouched. */
        }
    } else if ((v != ASK && v != MENU) || (phase >= DISARM && phase <= EQUIP)) {
        phase = IDLE;
    }
    previous = v;
}

static const ZNSite sites[] = {ZN_AFTER("docommand_killtime_label", at_label, ZN_OPTIONAL)};

ZN_MOD(campfire, 80, "campfire", "Campfire menu: Rest and Repair Gear", "Campfire", NULL) {
    enabled = h->sw("campfire");
    h->on_frame(menu_frame_tick);
    return ZN_SITES(sites);
}
