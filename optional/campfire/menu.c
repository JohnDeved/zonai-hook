/* Linked only in the optional campfire build. The game's KillTime prompt and event own
   the menu. A repair requires a fresh prompt, an answered ASK, then the Repair choice. */
#include "sdk/repair.h"
#include "selection.h"
#include "craft.h"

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
static RepairPlan plan, offered[GEAR_COUNT];
static int eligible[GEAR_COUNT];
static const int requests[GEAR_COUNT] = {REQUEST, -7313, -7314};
static int request = REQUEST;

static int choice_kind(int signal) {
    for (int k = 0; k < GEAR_COUNT; ++k) {
        if (requests[k] == signal) return k;
    }
    return -1;
}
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

static uint64_t manager, notice_until;
static int bound, reverting, craft_reply;
static uint64_t offer_player;

static void clear_notice(void) {
    if (notice_until) {
        zn_host->hud(ZN_LIB, "campfire-repair", NULL);
    }
    notice_until = 0;
}

static void confirmed(void) {
    char spec[128];
    snprintf(
        spec,
        sizeof spec,
        "{\"label\":\"Repaired\",\"value\":1,\"text\":\"%d/%d\",\"color\":\"green\"}",
        plan.maximum,
        plan.maximum
    );
    zn_host->hud(ZN_LIB, "campfire-repair", spec);
    notice_until = zn_now_ns() + ZN_S(6);
}

/* Proximity authorizes forward progress. Leaving the fire must not prevent
   undoing our own confirmed change to the same still-detached item. */
static int same_inventory(void) {
    return !sdk_loading() && sdk_player_actor() == plan.player && manager && selection_manager() == manager;
}

static int context(void) {
    float here[3];
    if (!same_inventory() || !sdk_player_pos(here)) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        if (!isfinite(here[i]) || !isfinite(origin[i]) || fabsf(here[i] - origin[i]) > 0.6f) {
            return 0;
        }
    }
    return 1;
}

/* A native action or Life write may already be committed. Never compensate
   against an unverified slot, or resume a stale request on the next frame. */
static void interrupt_repair(void) {
    if (phase < DISARM || phase > EQUIP) {
        return;
    }
    if (phase == STORE && same_inventory() && repair_revert(&plan)) {
        reverting = 60;
        ZN_LOG("campfire rollback pending slot=%d", plan.before.index);
    }
    ZN_LOG("campfire interrupted stage=%d slot=%d submitted=%d", phase, plan.before.index, phase >= STORE);
    zn_host->hud(
        ZN_LIB,
        "campfire-repair",
        phase == DISARM
            ? "{\"label\":\"Stopped\",\"value\":-1,\"text\":\"Check equipped gear\",\"color\":\"yellow\"}"
            : "{\"label\":\"Stopped\",\"value\":-1,\"text\":\"Check life and equip\",\"color\":\"yellow\"}"
    );
    notice_until = UINT64_MAX; /* acknowledged by opening the next campfire menu */
    phase = IDLE;
    valid = 0;
}

static void respond(int success) {
    int current;
    ZN_LOG("campfire finish stage=%d frames=%d success=%d", phase, elapsed, success);
    if (!success) {
        interrupt_repair();
    }
    phase = DONE;
    if (success) {
        confirmed();
    }
    if (sdk_gd_get_int(signal_path, &current) && current == request) {
        (void)sdk_gd_set_int(signal_path, success ? 1 : REFUSED);
    }
}

static int capture(RepairPlan *out, int kind) {
    int index = sdk_pouch_equipped(gear_types[kind].category);
    return index >= 0 && repair_target(out, (enum GearKind)kind, index) && strcmp(out->before.name, "Weapon_Sword_070");
}

static void begin(void) {
    RepairPlan fresh;
    if (!valid || !context() || !capture(&fresh, choice_kind(request)) || fresh.actor != plan.actor || fresh.player != plan.player
        || fresh.maximum != plan.maximum || memcmp(&fresh.before, &plan.before, sizeof fresh.before)) {
        respond(0);
        return;
    }
    action = node_start("ExecuteEventPlayerSwitchEquipment", plan.gear->disarm, plan.player, 0);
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
        int current = sdk_pouch_equipped(plan.gear->category);
        uint64_t actor = sdk_player_equipped(plan.gear->actor_slot);
        if ((current != -1 && current != plan.before.index) || (actor && actor != plan.actor)) {
            respond(0);
            return;
        }
        if (current != -1 || actor) {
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
        if (sdk_pouch_equipped(plan.gear->category) != -1 || sdk_player_equipped(plan.gear->actor_slot)) {
            respond(0);
            return;
        }
        if (repair_check(&plan, 0) != REPAIR_STORED) {
            if (stable) {
                respond(0);
                return;
            }
            stable = 0;
            return;
        }
        if (++stable < 45) {
            return;
        }
        if (!select_detached(manager, plan.gear, plan.before.index)) {
            respond(0);
            return;
        }
        phase = EQUIP;
        stable = 0;
        ZN_LOG("campfire native equip pending");
    } else if (phase == EQUIP) {
        /* The game may reuse a shield actor address. We already required
           45 detached frames, then 45 stored frames without an actor. */
        if (repair_check(&plan, 1) != REPAIR_ACTIVE) {
            stable = 0;
            return;
        }
        if (++stable >= 60) {
            ZN_LOG("campfire active %s slot=%d life=%d", plan.gear->group, plan.before.index, plan.maximum);
            respond(1);
        }
    }
}

static int menu_choice(void) {
    return previous == MENU || (craft_reply && previous == craft_reply);
}

static void menu_frame_tick(void) {
    uint64_t now = zn_now_ns();
    int result = 0;
    if (trade.state == SUBMITTED || trade.state == UNDO) {
        result = trade_poll(!sdk_loading() && offer_player && offer_player == sdk_player_actor()
                            && manager && selection_manager() == manager);
    }
    if (reverting) {
        /* Observe only. Do not retry or process a new offer during rollback. */
        if (!same_inventory()) {
            reverting = 0;
        } else if (repair_reverted(&plan)) {
            ZN_LOG("campfire rollback verified slot=%d life=%d", plan.before.index, plan.before.life);
            zn_host->hud(
                ZN_LIB, "campfire-repair",
                "{\"label\":\"Stopped\",\"value\":-1,\"text\":\"Undone. Check gear\",\"color\":\"yellow\"}"
            );
            reverting = 0;
        } else {
            --reverting;
        }
        atomic_store(&prompt, 0);
        previous = 0;
        phase = IDLE;
        return;
    }
    if (notice_until && now >= notice_until) {
        clear_notice();
    }
    if (!*enabled || sdk_loading()) {
        interrupt_repair();
        if (notice_until != UINT64_MAX) {
            clear_notice();
        }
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
        interrupt_repair();
        phase = IDLE;
        previous = 0;
        return;
    }
    if (v != previous && (v == ASK || v == MENU || v == REQUEST || phase != IDLE)) {
        ZN_LOG("campfire signal %d -> %d stage=%d", previous, v, phase);
    }
    if (v != request && phase >= DISARM && phase <= EQUIP) {
        interrupt_repair();
        previous = v;
        atomic_store(&prompt, 0);
        return;
    }
    if (v == ASK && previous != ASK) {
        uint64_t seen = atomic_exchange(&prompt, 0);
        phase = IDLE;
        if (seen && now >= seen && now - seen < ZN_S(4) && sdk_gd_set_int(signal_path, MENU)) {
            phase = OFFER;
            elapsed = 0;
            expires = now + ZN_S(90);
            clear_notice();
            offer_player = sdk_player_actor();
            craft_reply = 0;
            manager = bound ? selection_manager() : 0;
            if (!manager || !offer_player || !sdk_player_pos(origin)) {
                offer_player = 0;
            }
            for (int k = 0; k < GEAR_COUNT; ++k) {
                eligible[k] = offer_player && capture(&offered[k], k);
            }
            valid = eligible[MELEE];
            plan = offered[MELEE];
            ZN_LOG("campfire eligible melee=%d bow=%d shield=%d", valid, eligible[BOW_GEAR], eligible[SHIELD_GEAR]);
        }
    } else if (v == CRAFT && phase == OFFER) {
        if (menu_choice() && now < expires && offer_player && offer_player == sdk_player_actor()
            && selection_manager() == manager) {
            float pos[3];
            int near = sdk_player_pos(pos);
            for (int i = 0; near && i < 3; i++) {
                near = isfinite(pos[i]) && isfinite(origin[i]) && fabsf(pos[i] - origin[i]) <= 0.6f;
            }
            craft_reply = 0;
            if (near) {
                result = trade_start();
            }
        }
        if (result && sdk_gd_set_int(signal_path, result)) {
            craft_reply = result;
            ZN_LOG("craft answer=%d", result);
        }
    } else if (phase == OFFER && craft_reply && v == craft_reply) {
        /* The game's answer returns to the same menu, including repeated Craft. */
    } else if (choice_kind(v) >= 0) {
        if (phase == OFFER && menu_choice() && now < expires) {
            int kind = choice_kind(v);
            request = v;
            if (kind != MELEE) {
                plan = offered[kind];
                valid = eligible[kind];
            }
            ZN_LOG("campfire target %s eligible=%d", gear_types[kind].group, valid);
            begin();
        } else if (phase >= DISARM && phase <= EQUIP) {
            step();
        } else if (phase == OFFER && menu_choice()) {
            respond(0);
        } else if (phase != DONE) {
            phase = IDLE; /* No handshake: leave even the shared signal untouched. */
        }
    } else if (v != ASK && v != MENU) {
        phase = IDLE;
    }
    previous = v;
}

static const ZNSite sites[] = {ZN_AFTER("docommand_killtime_label", at_label, ZN_OPTIONAL)};

ZN_MOD(campfire, 80, "campfire", "Campfire menu: Rest, Repair Gear and Craft Arrows", "Campfire", NULL) {
    enabled = h->sw("campfire");
    bound = selection_init() && h->hud;
    ZN_LOG("campfire exact selection ready=%d", bound);
    h->on_frame(menu_frame_tick);
    return ZN_SITES(sites);
}
