/* Linked only in the optional campfire build. The game's KillTime prompt and event own the menu; Rest is the event's
   own. For Repair Gear and Craft Arrows the event asks (PICK, CRAFT): the game's own shop screen comes up (shop.h), the
   buy list for arrows, the grid of owned gear for repairs, and the event is told BUSY. A choice there is confirmed in a
   talk (pages.h) over it, which tells what was answered; DONE leads the event back to its menu once the screen is gone.
   When nobody answers, the event says it cannot be done now. */
#include "craft.h"
#include "pages.h"
#include "sdk/repair.h"
#include "selection.h"
#include "shop.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

/* The signal: what the event asks and what it is answered (gen/campfire_ui.py). PICK and CRAFT are not an
   earlier build's numbers: that one repaired whatever was equipped. */
enum {
    ASK = -7310,
    MENU = -7309,
    PICK = -7321,
    CRAFT = -7322,
    BUSY = -7323,
    DONE = -7324
};

enum {
    LOST = 120,        /* frames BUSY without the event asking again: it is gone */
    REPAIR_MOST = 330, /* frames a repair may take */
    CLEAR = 45,        /* frames an unequipped or a stored item must read the same */
    WORN = 60,         /* frames the item must be back in hand */
    UNDO_MOST = 60,    /* frames to see a rollback */
    LINGER = 30,
    REWRITES = 15, /* tries to have a page's values stay */
    LOOK = 15      /* frames between two looks at the pouch behind the grid */
};

/* A number of the Gorons' mini games', whose events never run beside this one; the game's code knows it by no name, so
   nothing it draws can write it (re/event_signal.py). SimpleIntForMessage is written by every cell of the shop screen. */
static const char signal_path[] = "Goron_MiniGame_PayedFee";
static const uint32_t *enabled;
static _Atomic uint64_t prompt;
static _Atomic int label, stopping;
static uint64_t checked, expires, notice_until;
static float origin[3];
static uint64_t manager, offer_player;
static int bound, previous;

typedef enum {
    IDLE,
    OFFER,    /* the event's menu is up */
    SHOP,     /* the shop screen: coming up, or the player's */
    CONFIRM,  /* a talk */
    DISARM,   /* an equipped item: put away */
    STORE,    /* its place written, seen the same */
    EQUIP,    /* the same place equipped again */
    SETTLE,   /* an item that is not equipped: its place written, seen the same */
    ROLLBACK, /* the written life taken back */
    PREVIEW,  /* a talk */
    TRADE,
    CARD,    /* a talk */
    CLOSING, /* the shop screen on its way out */
    FINISHED /* the event is told DONE */
} Phase;

static Phase phase, next; /* next: the phase after the card */

static int request, quiet, locked, action, elapsed,
    stable; /* locked: after an interrupted repair, a new prompt first */
static RepairShelf shelf[GEAR_COUNT], reread;
static RepairPlan plan;
static int picked, picked_kind;
static int gear_kind, looked;
static ShopNews news;
static int left_for;                    /* frames since nothing of ours was open */
static int values_in, posted, rewrites; /* the page's values are written; its code was answered: its talk may be up */
static int shown_wood, shown_arrows, shown_most; /* most: the largest number its talk takes */

static void at_label(ZNContext *c) {
    if (*enabled && atomic_load(&label)) {
        c->x[8] = (uint64_t)(uintptr_t)"0099";
        atomic_store(&prompt, zn_now_ns());
    }
}

/* ---- the notice for when the event, and so its windows, are gone ---- */
static void notice(const char *title, const char *text, int good, uint64_t until) {
    char spec[160];
    snprintf(
        spec,
        sizeof spec,
        "{\"label\":\"%s\",\"value\":%d,\"text\":\"%s\",\"color\":\"%s\"}",
        title,
        good ? 1 : -1,
        text,
        good ? "green" : "yellow"
    );
    zn_host->hud(ZN_LIB, "campfire-repair", spec);
    notice_until = until;
}

static void clear_notice(void) {
    if (notice_until) {
        zn_host->hud(ZN_LIB, "campfire-repair", NULL);
    }
    notice_until = 0;
}

/* ---- the place and the player the offer was made to ---- */
static int same_player(void) {
    return !sdk_loading() && offer_player && sdk_player_actor() == offer_player && manager
        && selection_manager() == manager;
}

/* Proximity authorizes forward progress. Leaving the fire must not prevent
   undoing our own confirmed change to the same item. */
static int context(void) {
    float here[3];
    if (!same_player() || !sdk_player_pos(here)) {
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        if (!isfinite(here[i]) || !isfinite(origin[i]) || fabsf(here[i] - origin[i]) > 0.6f) {
            return 0;
        }
    }
    return 1;
}

/* ---- the talks ---- */
static int talk_phase(void) {
    return phase == CONFIRM || phase == PREVIEW || phase == CARD;
}

static int open_phase(void) {
    return phase >= SHOP && phase <= CLOSING;
}

/* a page to be shown, its values still to be set */
static void page_new(int page) {
    memset(&shown, 0, sizeof shown);
    shown.page = (enum Page)page;
    values_in = posted = rewrites = 0;
    shop_hold();
}

/* what an item is fused with: its own, or the Bow Fuse mod's on a bow ("<material> <icon>" in an older one) */
static void fusion_of(int k, int i, char *out) {
    snprintf(out, SDK_NAME, "%s", shelf[k].row[i].fusion);
    if (k == BOW_GEAR && sdk_pouch_tag_get(POUCH_CATEGORY_BOW, i, "bow_fuse", out)) {
        out[strcspn(out, " ")] = 0;
    }
}

/* hits left and most as the inventory's durability shows them: a fused item's and a durability bonus's counted in */
static void hits(const RepairShelf *s, int i, int *left, int *most) {
    enum {
        FUSE_EXTRA = 25
    };

    const RepairWeapon *r = &s->row[i];
    const int bonus = !strncmp(r->effect, "DurabilityUp", 12) && r->value > 0 ? r->value : 0;
    *left = r->life + (r->extra > 0 ? r->extra : 0);
    *most = s->maximum[i] > 0 ? s->maximum[i] + bonus + (r->extra > 0 ? FUSE_EXTRA : 0) : *left;
    *most = *left > *most ? *left : *most;
}

/* one item: which it is (its name, its fusion, its number in the pouch) and two numbers */
static void page_item(int page, int from, int to) {
    page_new(page);
    snprintf(shown.name[0], SDK_NAME, "%s", shelf[picked_kind].row[picked].name);
    fusion_of(picked_kind, picked, shown.name[1]);
    shown.number[0] = picked + 1;
    shown.number[1] = from;
    shown.number[2] = to;
}

static int picked_fused(void) {
    char fusion[SDK_NAME];
    fusion_of(picked_kind, picked, fusion);
    return fusion[0] != 0;
}

/* the result, then on to `then` */
static void card(Phase then) {
    next = then;
    phase = CARD;
    ZN_LOG(
        "campfire card page=%d %d %d %d %d",
        shown.page,
        shown.number[0],
        shown.number[1],
        shown.number[2],
        shown.number[3]
    );
}

/* the event goes back to its menu once the screen is gone */
static void finish(void) {
    shop_close();
    phase = CLOSING;
}

/* ---- the grid ---- */
/* every place as the grid and its details show it */
static void look(void) {
    ShopView *v = shop_view_next();
    memset(v, 0, sizeof *v);
    looked = 0;
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (!repair_shelf(&shelf[k], (enum GearKind)k)) {
            continue;
        }
        for (int i = 0; i < shelf[k].size; i++) {
            if (shelf[k].row[i].name[0]) {
                snprintf(v->row[k][i].name, SDK_NAME, "%s", shelf[k].row[i].name);
                hits(&shelf[k], i, &v->row[k][i].left, &v->row[k][i].most);
                v->row[k][i].most = shelf[k].maximum[i] > 0 ? v->row[k][i].most : 0;
                v->row[k][i].able = shelf[k].bar[i] == BAR_NONE;
            }
        }
    }
    shop_view_publish();
}

/* the category must still be what was on the screen: 1, or the change is told and nothing done */
static int still_shown(void) {
    if (context() && repair_shelf(&reread, (enum GearKind)gear_kind)
        && repair_shelf_same(&shelf[gear_kind], &reread, -1, 0)) {
        return 1;
    }
    ZN_LOG("campfire gear changed, nothing repaired");
    page_new(P_CHANGED);
    card(SHOP);
    return 0;
}

/* A on the grid: the place under its cursor, never another one */
static void gear_chosen(void) {
    int category = -1;
    int index = -1;
    if (!context()) {
        finish();
        return;
    }
    if (!shop_ops->cursor(&category, &index) || kind_of(category) < 0 || index < 0 || index >= SHELF
        || !shelf[kind_of(category)].row[index].name[0]) {
        return; /* a free place, or an arrow beside the bows */
    }
    gear_kind = kind_of(category);
    if (!still_shown()) {
        return;
    }
    const RepairShelf *s = &shelf[gear_kind];
    picked = index;
    picked_kind = gear_kind;
    if (s->bar[picked] != BAR_NONE) {
        ZN_LOG("campfire refused slot=%d bar=%d", picked, s->bar[picked]);
        page_item(P_BARRED + (int)s->bar[picked] - 1, 0, 0);
        card(SHOP);
        return;
    }
    page_item(P_CONFIRM + picked_fused() + (picked == s->equip ? 2 : 0), s->row[picked].life, s->maximum[picked]);
    phase = CONFIRM;
    ZN_LOG(
        "campfire confirm %s slot=%d item=%s life=%d/%d equipped=%d",
        gear_types[gear_kind].group,
        picked,
        s->row[picked].name,
        s->row[picked].life,
        s->maximum[picked],
        picked == s->equip
    );
}

static void repair_failed(void);

/* The confirmed place, read again: the whole category must still be what was on the screen. */
static void confirmed(void) {
    const RepairShelf *s = &shelf[gear_kind];
    if (!still_shown()) {
        return;
    }
    if (!repair_choose(&plan, (enum GearKind)gear_kind, picked) || plan.player != offer_player
        || plan.maximum != s->maximum[picked] || plan.stowed != (picked != s->equip)
        || plan.before.life != s->row[picked].life) {
        page_new(P_CHANGED);
        card(SHOP);
        return;
    }
    elapsed = stable = 0;
    ZN_LOG(
        "campfire chosen %s slot=%d item=%s life=%d/%d stowed=%d",
        plan.gear->group,
        picked,
        plan.before.name,
        plan.before.life,
        plan.maximum,
        plan.stowed
    );
    if (plan.stowed) {
        phase = SETTLE;
        if (repair_store(&plan) != REPAIR_PENDING) {
            repair_failed();
        }
    } else {
        phase = DISARM;
        action = node_start("ExecuteEventPlayerSwitchEquipment", plan.gear->disarm, plan.player, 0);
        if (!action) {
            repair_failed();
        }
    }
}

/* ---- a repair ---- */
/* Not verified as done. Our own write is taken back while its place still is what we wrote; a result that cannot be
   read back is never called undone. No further repair before a new prompt. */
static void repair_failed(void) {
    const int put_away = phase == DISARM && !(sdk_pouch_equipped(plan.gear->category) == plan.before.index);
    const int written = phase == STORE || phase == SETTLE;
    const Phase was = phase;
    locked = 1;
    ZN_LOG("campfire interrupted stage=%d slot=%d frames=%d", was, plan.before.index, elapsed);
    if (written && same_player() && repair_revert(&plan)) {
        phase = ROLLBACK;
        elapsed = 0;
        ZN_LOG("campfire rollback pending slot=%d", plan.before.index);
        return;
    }
    page_item(was == DISARM && !put_away ? P_NOTHING : P_CHECK_GEAR, 0, 0);
    card(FINISHED);
}

/* The result: every place of the category read again. Only the chosen one's life may be another one. */
static void repaired(void) {
    if (!repair_shelf(&reread, (enum GearKind)picked_kind)
        || !repair_shelf_same(&shelf[picked_kind], &reread, picked, plan.maximum)) {
        ZN_LOG("campfire result not as chosen");
        plan.state = PLAN_EMPTY;
        phase = EQUIP;
        repair_failed();
        return;
    }
    ZN_LOG(
        "campfire repaired %s slot=%d item=%s life=%d->%d stowed=%d frames=%d",
        plan.gear->group,
        picked,
        plan.before.name,
        plan.before.life,
        reread.row[picked].life,
        plan.stowed,
        elapsed
    );
    page_item(P_REPAIRED + picked_fused(), shelf[picked_kind].row[picked].life, reread.row[picked].life);
    card(SHOP);
}

static void disarm_step(void) {
    char message[512] = {0};
    if (!node_state(action, message, sizeof message)) {
        repair_failed();
        return;
    }
    if (strstr(message, ": busy")) {
        return;
    }
    const int current = sdk_pouch_equipped(plan.gear->category);
    const uint64_t actor = sdk_player_equipped(plan.gear->actor_slot);
    if (!strstr(message, ": success") || (current != -1 && current != plan.before.index)
        || (actor && actor != plan.actor)) {
        repair_failed();
        return;
    }
    if (current != -1 || actor) {
        stable = 0;
        return;
    }
    if (++stable < CLEAR) {
        return;
    }
    if (repair_store(&plan) != REPAIR_PENDING) {
        repair_failed();
        return;
    }
    phase = STORE;
    stable = 0;
    ZN_LOG("campfire storage pending");
}

/* the written place: seen, then the same for CLEAR frames */
static int stored(void) {
    if (repair_check(&plan, 0) != REPAIR_STORED) {
        if (stable) {
            repair_failed();
        }
        return 0;
    }
    return ++stable >= CLEAR;
}

static void repair_step(void) {
    if (!context() || ++elapsed > REPAIR_MOST) {
        repair_failed();
    } else if (phase == DISARM) {
        disarm_step();
    } else if (phase == SETTLE) {
        if (stored()) {
            repaired();
        }
    } else if (phase == STORE) {
        if (sdk_pouch_equipped(plan.gear->category) != -1 || sdk_player_equipped(plan.gear->actor_slot)) {
            repair_failed();
        } else if (stored()) {
            if (!select_detached(manager, plan.gear, plan.before.index)) {
                repair_failed();
                return;
            }
            phase = EQUIP;
            stable = 0;
            ZN_LOG("campfire native equip pending");
        }
    } else {
        /* The game may reuse a shield actor address. We already required
           45 detached frames, then 45 stored frames without an actor. */
        stable = repair_check(&plan, 1) == REPAIR_ACTIVE ? stable + 1 : 0;
        if (stable >= WORN) {
            repaired();
        }
    }
}

/* Observe only: 1 once it is known how the rollback went (verified: 1 when the old life reads back). */
static int rollback_seen(int *verified) {
    *verified = same_player() && repair_reverted(&plan);
    if (*verified) {
        ZN_LOG("campfire rollback verified slot=%d life=%d", plan.before.index, plan.before.life);
    }
    return *verified || !same_player() || ++elapsed > UNDO_MOST;
}

static void rollback_step(void) {
    int verified = 0;
    if (!rollback_seen(&verified)) {
        return;
    }
    /* an equipped one has its old life back, but is still put away: told to check */
    page_item(verified && plan.stowed ? P_UNDONE : P_CHECK_GEAR, 0, 0);
    card(FINISHED);
}

/* ---- the trade ---- */
static void page_trade(int page, int w, int w_after, int a, int a_after) {
    page_new(page);
    shown.number[0] = w;
    shown.number[1] = w_after;
    shown.number[2] = a;
    shown.number[3] = a_after;
    shown.number[4] = w - w_after;
    shown.number[5] = a_after - a;
}

/* A on the list: how often, against the stock as it is now (changed: it is another one than was shown) */
static void open_preview(int changed) {
    if (trade.state == UNCERTAIN) {
        page_new(P_CHECK_STOCK);
        card(FINISHED);
        return;
    }
    if (trade.state != READY) { /* one whose event was left is still being verified */
        phase = TRADE;
        return;
    }
    if (!context() || !stock_pair(&shown_wood, &shown_arrows)) {
        page_new(P_STOCK_BUSY);
        card(SHOP);
        return;
    }
    const int w = shown_wood;
    const int a = shown_arrows;
    if (tradable(w, a)) {
        page_trade(changed ? P_TRADE_CHANGED : P_TRADE, w, w - COST_WOOD, a, a + YIELD_ARROWS);
        shown_most = trades_most(w, a);
        phase = PREVIEW;
    } else {
        page_trade(w < COST_WOOD ? P_NO_WOOD : P_NO_ROOM, w, w, a, a);
        card(SHOP);
    }
    ZN_LOG("campfire preview wood=%d arrows=%d able=%d changed=%d", w, a, tradable(w, a), changed);
}

/* confirmed: only against the very stock the talk showed */
static void trade_confirmed(void) {
    int times = 0;
    if (!shop_ops->dialled(&times) || times < 1 || times > shown_most) {
        ZN_LOG("campfire number %d of %d not taken, nothing changed", times, shown_most);
        page_new(P_STOCK_BUSY);
        card(SHOP);
    } else if (context() && trade_start(shown_wood, shown_arrows, times)) {
        ZN_LOG("campfire number %d of %d", times, shown_most);
        phase = TRADE;
    } else {
        open_preview(1);
    }
}

/* the receipt: the counts read after the trade, not the ones hoped for */
static void trade_ended(TradeEnd end) {
    if (end == TRADE_DONE) {
        page_trade(P_CRAFTED, trade.bundles, trade.last_wood, trade.stock, trade.last_arrows);
        card(SHOP);
    } else if (end == TRADE_UNCHANGED) {
        page_trade(P_NOT_CRAFTED, trade.last_wood, trade.last_wood, trade.last_arrows, trade.last_arrows);
        card(SHOP);
    } else {
        page_new(P_CHECK_STOCK);
        card(FINISHED);
    }
}

/* the same with the event gone */
static void trade_notice(TradeEnd end) {
    if (end == TRADE_DONE) {
        notice("Crafted", "Arrows from wood", 1, zn_now_ns() + ZN_S(6));
    } else if (end == TRADE_UNCLEAR) {
        notice("Stopped", "Check wood and arrows", 0, UINT64_MAX);
    }
}

/* back to the screen, as it is now */
static void to_shop(void) {
    if (request == PICK) {
        look();
    }
    shop_resume();
    phase = SHOP;
    if (shop.step == SHOP_SHUT && !shop_open(request == PICK ? SHOP_GEAR : SHOP_BUY)) {
        phase = IDLE;
    }
}

static void answered(int answer) {
    ZN_LOG("campfire answer=%d page=%d", answer, shown.page);
    if (phase == CARD && next != SHOP) {
        finish();
    } else if (phase == CARD || answer != 1) {
        to_shop();
    } else if (phase == CONFIRM) {
        confirmed();
    } else {
        trade_confirmed();
    }
}

/* what the player did on the screen */
static void shop_news(void) {
    if (news == SHOP_FAILED || !context()) {
        ZN_LOG("campfire shop left: failed=%d", news == SHOP_FAILED);
        shop_close();
        phase = IDLE; /* unanswered: the event says it cannot be done now */
    } else if (news == SHOP_BACK) {
        ZN_LOG("campfire shop left, nothing changed");
        finish();
    } else if (news == SHOP_CHOSEN && request == PICK) {
        gear_chosen();
    } else if (news == SHOP_CHOSEN) {
        open_preview(0);
    } else if (request == PICK && ++looked >= LOOK) {
        look();
    }
}

/* ---- the event ---- */
/* The event is gone, a save loads or the mod is off. A native action or Life write may already be committed. Never
   compensate against an unverified slot, or resume a stale request on the next frame. */
static void abandon(void) {
    shop_close();
    if (phase == ROLLBACK) {
        notice("Stopped", "Check life and equip", 0, UINT64_MAX);
        request = 0; /* seen to its end without it (rollback_alone) */
        return;
    }
    if (phase >= DISARM && phase <= SETTLE) {
        const int undo = (phase == STORE || phase == SETTLE) && same_player() && repair_revert(&plan);
        ZN_LOG("campfire interrupted stage=%d slot=%d event gone, rollback=%d", phase, plan.before.index, undo);
        notice("Stopped", phase == DISARM ? "Check equipped gear" : "Check life and equip", 0, UINT64_MAX);
        phase = undo ? ROLLBACK : IDLE;
        elapsed = 0;
        request = 0;
        return;
    }
    phase = IDLE; /* a trade under way is watched to its end whatever the phase */
}

/* the fire's prompt was chosen and its event asks whether the menu is on */
static void offer(uint64_t now) {
    const uint64_t seen = atomic_exchange(&prompt, 0);
    phase = IDLE;
    if (!seen || now < seen || now - seen >= ZN_S(4) || !sdk_gd_set_int(signal_path, MENU)) {
        return;
    }
    phase = OFFER;
    locked = 0;
    expires = now + ZN_S(600);
    clear_notice();
    offer_player = sdk_player_actor();
    manager = bound ? selection_manager() : 0;
    if (!manager || !offer_player || !sdk_player_pos(origin)) {
        offer_player = 0;
    }
    ZN_LOG("campfire offer player=%d", offer_player != 0);
}

/* the event asks for the picker or the preview */
static void begin(int v, uint64_t now) {
    if (now >= expires || !context() || !scratch_keep()) {
        ZN_LOG("campfire request %d refused", v);
        phase = IDLE;
        return;
    }
    request = v;
    quiet = 0;
    if (v == PICK) {
        look();
    } else if (trade.state != READY) { /* one whose event was left is still being verified, or never was */
        open_preview(0);
        return;
    }
    phase = SHOP;
    if (!shop_open(v == PICK ? SHOP_GEAR : SHOP_BUY)) {
        ZN_LOG("campfire shop not available");
        phase = IDLE;
    }
}

/* what the event says while something of ours is open: 1 when it was an answer */
static int read_open(int v) {
    const int page = PAGE_CODE - (int)shown.page;
    const int answer = ANSWER_CODE - v;
    if (v == request) {
        quiet = 0;
        return 0;
    }
    if (talk_phase() && posted && v == page) {
        quiet = 0; /* its talk is up, for as long as the player likes */
        return 0;
    }
    if (answer >= 0 && answer < ANSWERS) {
        if (v != previous && talk_phase() && posted) {
            quiet = 0;
            answered(answer);
            return 1;
        }
        if (++quiet <= LOST) {
            return 0; /* the same one again: the event asks next */
        }
    } else if (v == BUSY && ++quiet <= LOST) {
        return 0;
    }
    abandon();
    return 0;
}

static void read_event(int v, uint64_t now) {
    if (v != previous && (v == ASK || v == MENU || v == PICK || v == CRAFT || v == DONE)) {
        ZN_LOG("campfire signal %d -> %d stage=%d", previous, v, phase);
    }
    if (open_phase()) {
        (void)read_open(v);
        if (phase != IDLE || v != ASK) {
            return;
        }
    }
    if (v == ASK && previous != ASK) {
        offer(now);
    } else if (v == PICK || v == CRAFT) {
        if (phase == OFFER) {
            begin(v, now);
        } else if (phase != FINISHED) {
            phase = IDLE; /* No handshake: leave even the shared signal untouched. */
        }
    } else if (v == MENU) {
        if (phase == FINISHED) {
            phase = locked ? IDLE : OFFER;
            expires = now + ZN_S(600);
        }
    } else if (
        v != ASK && !(phase == FINISHED && (v == BUSY || v == DONE || (v <= ANSWER_CODE && v > ANSWER_CODE - ANSWERS)))
    ) {
        /* (the answer that finished it stands till the event asks again) */
        phase = IDLE;
    }
}

static int prompt_ready(uint64_t now) {
    if (atomic_load(&label)) {
        return 1;
    }
    if (now - checked < ZN_S(1)) {
        return 0;
    }
    checked = now;
    char text[SDK_TEXT];
    if (!sdk_msg_text("LayoutMsg/DoCommand_00", "0099", text)) {
        return 0;
    }
    atomic_store(&label, 1);
    ZN_LOG("campfire prompt ready");
    return 1;
}

/* a rollback whose event is gone */
static void rollback_alone(void) {
    int verified = 0;
    if (rollback_seen(&verified)) {
        if (verified) {
            notice("Stopped", "Undone. Check gear", 0, UINT64_MAX);
        }
        phase = IDLE;
    }
    atomic_store(&prompt, 0);
    previous = 0;
}

static void run(void) {
    const uint64_t now = zn_now_ns();
    const TradeEnd end = trade_poll(same_player());
    const int watched = phase == TRADE; /* its window is up: told there */
    if (!watched) {
        trade_notice(end);
    }
    if (phase == ROLLBACK && !request) {
        rollback_alone();
        return;
    }
    if (notice_until && now >= notice_until) {
        clear_notice();
    }
    int v = 0;
    if (!*enabled || atomic_load(&stopping) || sdk_loading() || !prompt_ready(now)
        || !sdk_gd_get_int(signal_path, &v)) {
        abandon();
        if (watched) {
            trade_notice(end);
        }
        previous = 0;
        atomic_store(&prompt, 0);
        return;
    }
    const int working = phase >= DISARM && phase <= ROLLBACK; /* one that starts now goes on with the next frame */
    read_event(v, now);
    if (watched && phase != TRADE) {
        trade_notice(end);
    } else if (watched && end != TRADE_NONE) {
        trade_ended(end);
    } else if (working && phase >= DISARM && phase <= SETTLE) {
        repair_step();
    } else if (working && phase == ROLLBACK && request) {
        rollback_step();
    } else if (phase == SHOP) {
        shop_news();
    } else if (phase == CLOSING && shop.step == SHOP_SHUT) {
        phase = FINISHED;
    }
    if (v == request && open_phase() && talk_phase()) {
        /* the values a frame before the code, so the talk never reads another page's */
        if (shop.step != SHOP_SHUT && !shop_held()) {
            (void)sdk_gd_set_int(signal_path, BUSY); /* its buttons go off first */
        } else if (!values_in) {
            page_write();
            values_in = 1;
        } else if (!posted && !page_stands()) { /* the screen wrote over them: again, before anything is shown */
            values_in = 0;
            (void)sdk_gd_set_int(signal_path, BUSY); /* the event waits on */
            if (++rewrites > REWRITES) {
                ZN_LOG("campfire page=%d: its values do not stay", shown.page);
                finish();
            }
        } else if (phase == PREVIEW && !posted && !shop_ops->dial(shown_most)) {
            ZN_LOG("campfire number refused");
            finish();
        } else {
            if (!posted) {
                ZN_LOG("campfire page=%d offered", shown.page);
            }
            (void)sdk_gd_set_int(signal_path, PAGE_CODE - (int)shown.page);
            posted = 1;
        }
    } else if (v == request && (open_phase() || phase == FINISHED)) {
        (void)sdk_gd_set_int(signal_path, phase == FINISHED ? DONE : BUSY);
    }
    previous = v;
}

/* The game's own values back once nothing of ours is open. A page offered but no longer ours is taken back at once; one
   whose talk is just coming up still reads its values for LINGER frames. */
static void tidy(void) {
    int v = 0;
    if (sdk_loading()) {
        scratch.kept = left_for = 0; /* the load sets them anew */
        return;
    }
    if (open_phase() || !scratch.kept) {
        left_for = 0;
        return;
    }
    if (!left_for && posted && phase == IDLE && sdk_gd_get_int(signal_path, &v) && v == PAGE_CODE - (int)shown.page) {
        (void)sdk_gd_set_int(signal_path, 0);
    }
    if (++left_for > LINGER) {
        scratch_restore();
        left_for = 0;
    }
}

static void menu_frame_tick(void) {
    if (sdk_loading()) { /* the screen goes with the scene; nothing of the game's is called meanwhile */
        shop_close();
        shop_ops->undress();
        news = SHOP_NOTHING;
    } else {
        news = shop_frame();
    }
    run();
    tidy();
}

static const ZNSite sites[] = {ZN_AFTER("docommand_killtime_label", at_label, ZN_OPTIONAL)};

/* unloaded: nothing more is answered, and the game's own values are back */
ZN_STOP {
    atomic_store(&stopping, 1);
    shop_ops->undress();
    return shop.step == SHOP_SHUT;
}

ZN_MOD(campfire, 80, "campfire", "Campfire menu: Rest, Repair Gear and Craft Arrows", "Campfire", NULL) {
    char path[1200];
    enabled = h->sw("campfire");
    bound = selection_init() && h->hud && shop_bind();
    h->data_path("durability.txt", path, sizeof path);
    const int known = repair_limits(path);
    ZN_LOG("campfire exact selection ready=%d, %d maximum lives", bound, known);
    h->on_frame(menu_frame_tick);
    return ZN_SITES(sites);
}
