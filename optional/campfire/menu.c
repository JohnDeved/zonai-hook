/* Linked only in the optional campfire build. The game's KillTime prompt and event own the menu; Rest is the event's
   own. For Repair Gear and Craft 5 Arrows the event asks (PICK, CRAFT) and asks again every few frames; as long as it
   is answered BUSY the windows here are up (the picker, the purchase preview, the result) and the controller is ours.
   DONE leads it back to its menu. When the asking stops the windows go and the controller is the game's again; when
   nobody answers, the event says it cannot be done now. */
#include "craft.h"
#include "picker.h"
#include "sdk/repair.h"
#include "selection.h"
#include "ui.h"
#include "words.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

/* SimpleIntForMessage: what the event asks and what it is answered (gen/campfire_ui.py). PICK and CRAFT are not an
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
    LOST = 120,        /* frames without the event asking again: it is gone */
    REPAIR_MOST = 330, /* frames a repair may take */
    CLEAR = 45,        /* frames an unequipped or a stored item must read the same */
    WORN = 60,         /* frames the item must be back in hand */
    UNDO_MOST = 60     /* frames to see a rollback */
};

static const char signal_path[] = "SimpleIntForMessage";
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
    PICKER,   /* the windows from here to CARD */
    DISARM,   /* an equipped item: put away */
    STORE,    /* its place written, seen the same */
    EQUIP,    /* the same place equipped again */
    SETTLE,   /* an item that is not equipped: its place written, seen the same */
    ROLLBACK, /* the written life taken back */
    PREVIEW,
    TRADE,
    CARD,
    FINISHED /* the event is told DONE */
} Phase;

static Phase phase, next; /* next: the phase after the card */

static int request, quiet, locked, action, elapsed,
    stable; /* locked: after an interrupted repair, a new prompt first */
static RepairShelf shelf[GEAR_COUNT], reread;
static RepairPlan plan;
static Picker picker;
static int picked, picked_kind;
static Pad pad;
static int taken, showing;
static UiModel model;
static int shown_wood, shown_arrows, unsettled;
static const Language *language = &languages[0];

/* A word as the look has it (look.h). The log says the built-in one. */
static const char *word(enum Word w) {
    return look_word((int)(language - languages), w);
}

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

/* ---- the windows ---- */
static int window_phase(void) {
    return phase >= PICKER && phase <= CARD;
}

static void show(void) {
    model.look = *look_ui();
    ui_show(&model);
    showing = 1;
}

/* the buttons menu.c reads, with what each does here (W_COUNT: not here) */
static void buttons(enum Word a, enum Word b, enum Word tabs) {
    const enum Word words[] = {a, b, tabs};

    static const char *const keys[] = {"A", "B", "L/R"};
    model.buttons = 0;
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (words[i] != W_COUNT) {
            UiButton *u = &model.button[model.buttons++];
            snprintf(u->key, sizeof u->key, "%s", keys[i]);
            snprintf(u->word, sizeof u->word, "%s", word(words[i]));
        }
    }
}

static void item_name(const char *actor, char *out, size_t n) {
    char key[SDK_NAME + 8];
    char name[SDK_TEXT];
    snprintf(key, sizeof key, "%s_Name", actor);
    snprintf(out, n, "%s", sdk_msg_text("ActorMsg/PouchContent", key, name) && name[0] ? name : actor);
}

static void find_language(void) {
    char here[SDK_TEXT];
    char menu[SDK_TEXT];
    if (!sdk_msg_text("LayoutMsg/DoCommand_00", "0099", here)) {
        return;
    }
    const int asked = sdk_msg_text("EventFlowMsg/DmF_SY_Camp", "Zonai_Campfire_Menu", menu);
    const Language *found = NULL;
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        if (!strcmp(languages[i].prompt, here) && (!found || (asked && !strcmp(languages[i].menu, menu)))) {
            found = &languages[i]; /* both kinds of Chinese have one prompt: the menu's text tells them apart */
        }
    }
    language = found ? found : &languages[0];
}

static enum Word reason(enum RepairBar b) {
    static const enum Word words[BAR_COUNT] = {
        [BAR_NONE] = W_DURABILITY,
        [BAR_FULL] = W_FULL,
        [BAR_MASTER] = W_MASTER,
        [BAR_EXTRA] = W_EXTRA,
        [BAR_DURABILITY] = W_DURABILITY_BONUS,
        [BAR_BONUS] = W_BONUS,
        [BAR_UNKNOWN] = W_UNKNOWN,
    };

    return words[b];
}

/* hits left and most as the inventory's durability shows them: a fused item's and a durability bonus's counted in */
static void hits(const RepairShelf *s, int i, int *left, int *most) {
    enum {
        FUSE_EXTRA = 25
    };

    const RepairWeapon *r = &s->row[i];
    const int bonus = !strncmp(r->effect, "DurabilityUp", 12) && r->value > 0 ? r->value : 0;
    *left = r->life + (r->extra > 0 ? r->extra : 0);
    *most = s->maximum[i] > 0 ? s->maximum[i] + bonus + (r->extra > 0 ? FUSE_EXTRA : 0) : 0;
    *most = *most && *left > *most ? *left : *most;
}

/* a place as a row: what it is, which one of several alike (its number in the pouch), equipped or not */
static void gear_row(UiRow *out, int kind, int i) {
    const RepairShelf *s = &shelf[kind];
    const RepairWeapon *r = &s->row[i];
    char material[SDK_NAME] = "";
    int left = 0;
    int most = 0;
    *out = (UiRow){.dim = s->bar[i] != BAR_NONE, .equipped = i == s->equip};
    snprintf(material, sizeof material, "%s", r->fusion);
    if (kind == BOW_GEAR && sdk_pouch_tag_get(POUCH_CATEGORY_BOW, i, "bow_fuse", material)) {
        material[strcspn(material, " ")] = 0; /* the Bow Fuse mod's, "<material> <icon>" in an older one */
    }
    item_name(r->name, out->name, sizeof out->name);
    if (material[0]) {
        item_name(material, out->fusion, sizeof out->fusion);
    }
    snprintf(out->icon, sizeof out->icon, "%s", r->name);
    snprintf(out->badge, sizeof out->badge, "%s", material);
    snprintf(
        out->note,
        sizeof out->note,
        "#%d%s%s%s%s",
        i + 1,
        out->equipped ? " · " : "",
        out->equipped ? word(W_EQUIPPED) : "",
        s->bar[i] == BAR_NONE ? "" : " · ",
        s->bar[i] == BAR_NONE ? "" : word(reason(s->bar[i]))
    );
    hits(s, i, &left, &most);
    if (most) {
        snprintf(out->value, sizeof out->value, "%d / %d", left, most);
    } else {
        snprintf(out->value, sizeof out->value, "%d", left);
    }
}

static void show_picker(const char *hint, UiTone tone) {
    const int k = picker.tab;
    const int first = picker_top(&picker, UI_ROWS);
    model = (UiModel){.kind = UI_PICKER, .tabs = GEAR_COUNT, .on = k, .first = first, .total = picker.n[k]};
    snprintf(model.title, sizeof model.title, "%s", word(W_REPAIR));
    for (int t = 0; t < GEAR_COUNT; t++) {
        snprintf(model.tab[t], sizeof model.tab[t], "%s (%d)", word((enum Word)(W_MELEE + t)), picker.able[t]);
    }
    for (int i = first; i < picker.n[k] && model.rows < UI_ROWS; i++) {
        gear_row(&model.row[model.rows], k, picker.slot[k][i]);
        model.row[model.rows++].chosen = i == picker.at[k];
    }
    const int slot = picker_slot(&picker);
    const enum RepairBar bar = slot >= 0 ? shelf[k].bar[slot] : BAR_NONE;
    const int able = slot >= 0 && bar == BAR_NONE;
    model.tone = !hint && !able ? TONE_DIM : tone;
    snprintf(
        model.hint,
        sizeof model.hint,
        "%s",
        hint        ? hint
        : able      ? word(W_FREE)
        : slot >= 0 ? word(reason(bar))
                    : word(W_EMPTY)
    );
    buttons(able ? W_DO_REPAIR : W_COUNT, W_BACK, W_CATEGORY); /* A on another only says why not */
    show();
    if (slot >= 0) {
        const RepairWeapon *r = &shelf[k].row[slot];
        ZN_LOG(
            "campfire picker %s row=%d/%d slot=%d item=%s fusion=%s life=%d/%d equipped=%d bar=%d",
            gear_types[k].group,
            picker.at[k],
            picker.n[k],
            slot,
            r->name,
            r->fusion[0] ? r->fusion : "-",
            r->life,
            shelf[k].maximum[slot],
            slot == shelf[k].equip,
            shelf[k].bar[slot]
        );
    } else {
        ZN_LOG("campfire picker %s empty", gear_types[k].group);
    }
}

/* the result, then on to `then` (IDLE: no buttons, it is under way): one row for a repair, two for a trade */
static void card(enum Word title, enum Word hint, UiTone tone, Phase then) {
    model.kind = UI_RESULT;
    model.tone = tone;
    snprintf(model.title, sizeof model.title, "%s", word(title));
    model.hint[0] = 0;
    if (hint != W_COUNT) {
        snprintf(model.hint, sizeof model.hint, "%s", word(hint));
    }
    model.buttons = 0;
    if (then != IDLE) {
        buttons(W_CLOSE, W_COUNT, W_COUNT);
        next = then;
        phase = CARD;
        pad.armed = 0;
        ZN_LOG("campfire card %s | %s | %s", language->word[title], model.hint, model.rows ? model.row[0].value : "-");
    }
    show();
}

static void gear_card(const char *value) {
    UiRow r = {0};
    gear_row(&r, picked_kind, picked);
    model = (UiModel){.rows = 1};
    model.row[0] = r;
    model.row[0].dim = 0;
    snprintf(
        model.row[0].note,
        sizeof r.note,
        "#%d%s%s",
        picked + 1,
        r.equipped ? " · " : "",
        r.equipped ? word(W_EQUIPPED) : ""
    );
    snprintf(model.row[0].delta, sizeof r.delta, "%s", word(W_DURABILITY));
    if (value) {
        snprintf(model.row[0].value, sizeof r.value, "%s", value);
        model.row[0].tone = TONE_GOOD;
    }
}

/* what the item is now is not known: only which one it was */
static void gear_unknown(void) {
    UiRow *r = &model.row[0];
    r->value[0] = r->delta[0] = 0;
    r->equipped = 0;
    snprintf(r->note, sizeof r->note, "#%d", picked + 1);
}

static void finish(void) {
    phase = FINISHED;
}

/* ---- the picker ---- */
static int read_shelves(void) {
    int any = 0;
    for (int k = 0; k < GEAR_COUNT; k++) {
        any |= repair_shelf(&shelf[k], (enum GearKind)k);
    }
    return any;
}

static void open_picker(int again) {
    if (!context() || !read_shelves()) {
        ZN_LOG("campfire gear cannot be read");
        finish();
        return;
    }
    picker_fill(&picker, shelf);
    if (again) {
        picker_keep(&picker, picked_kind, picked);
    }
    pad.armed = 0;
    phase = PICKER;
    show_picker(NULL, TONE_PLAIN);
}

static void repair_failed(void);

/* The chosen place, read again: the whole category must still be what was on the screen. */
static void choose(void) {
    const int k = picker.tab;
    const int slot = picker_slot(&picker);
    if (slot < 0) {
        return;
    }
    const RepairShelf *s = &shelf[k];
    const int same = repair_shelf(&reread, (enum GearKind)k) && repair_shelf_same(s, &reread, -1, 0);
    if (same && s->bar[slot] != BAR_NONE) {
        ZN_LOG("campfire refused slot=%d bar=%d", slot, s->bar[slot]);
        show_picker(word(reason(s->bar[slot])), TONE_BAD);
        return;
    }
    if (!same || !repair_choose(&plan, (enum GearKind)k, slot) || plan.player != offer_player
        || plan.maximum != s->maximum[slot] || plan.stowed != (slot != s->equip)
        || plan.before.life != s->row[slot].life || !context()) {
        ZN_LOG("campfire gear changed, nothing repaired");
        open_picker(0);
        if (phase == PICKER) {
            show_picker(word(W_ITEMS_CHANGED), TONE_BAD);
        }
        return;
    }
    picked = slot;
    picked_kind = k;
    elapsed = stable = 0;
    ZN_LOG(
        "campfire chosen %s slot=%d item=%s life=%d/%d stowed=%d",
        plan.gear->group,
        slot,
        plan.before.name,
        plan.before.life,
        plan.maximum,
        plan.stowed
    );
    if (plan.stowed) {
        phase = SETTLE;
        if (repair_store(&plan) != REPAIR_PENDING) {
            repair_failed();
            return;
        }
    } else {
        phase = DISARM;
        action = node_start("ExecuteEventPlayerSwitchEquipment", plan.gear->disarm, plan.player, 0);
        if (!action) {
            repair_failed();
            return;
        }
    }
    gear_card(NULL);
    card(W_REPAIRING, W_COUNT, TONE_PLAIN, IDLE);
}

static void picker_step(void) {
    ZNPadIn in;
    (void)zn_host->pad_read(ZN_LIB, &in);
    const int ask = pad_ask(&pad, &in, zn_now_ns());
    if (!context() || ask & PRESS_B) {
        ZN_LOG("campfire picker left, nothing changed");
        finish();
    } else if (ask & PRESS_A) {
        pad.armed = 0;
        choose();
    } else if (ask & (PRESS_UP | PRESS_DOWN)) {
        if (picker_move(&picker, ask & PRESS_UP ? -1 : 1, ask & PRESS_AGAIN)) {
            show_picker(NULL, TONE_PLAIN);
        }
    } else if (ask & (PRESS_LEFT | PRESS_RIGHT)) {
        picker_turn(&picker, ask & PRESS_LEFT ? -1 : 1);
        show_picker(NULL, TONE_PLAIN);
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
    gear_card(NULL);
    if (was == DISARM && !put_away) {
        card(W_NOT_REPAIRED, W_NOTHING, TONE_BAD, FINISHED);
    } else {
        gear_unknown();
        card(W_REPAIR, W_CHECK_GEAR, TONE_BAD, FINISHED);
    }
}

/* The result: every place of the category read again. Only the chosen one's life may be another one. */
static void repaired(void) {
    char value[48];
    if (!repair_shelf(&reread, (enum GearKind)picked_kind)
        || !repair_shelf_same(&shelf[picked_kind], &reread, picked, plan.maximum)) {
        ZN_LOG("campfire result not as chosen");
        plan.state = PLAN_EMPTY;
        phase = EQUIP;
        repair_failed();
        return;
    }
    snprintf(value, sizeof value, "%d \u2192 %d", shelf[picked_kind].row[picked].life, reread.row[picked].life);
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
    gear_card(value);
    card(W_REPAIRED, W_FREE, TONE_GOOD, PICKER);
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
    gear_card(NULL);
    if (verified) {
        if (!plan.stowed) { /* its old life is back, but it is still put away */
            model.row[0].equipped = 0;
            snprintf(model.row[0].note, sizeof model.row[0].note, "#%d", picked + 1);
        }
        card(plan.stowed ? W_NOT_REPAIRED : W_REPAIR, plan.stowed ? W_UNDONE : W_CHECK_GEAR, TONE_BAD, FINISHED);
    } else {
        gear_unknown();
        card(W_REPAIR, W_CHECK_GEAR, TONE_BAD, FINISHED);
    }
}

/* ---- the trade ---- */
static void trade_row(UiRow *r, const char *actor, int from, int to, int changes) {
    *r = (UiRow){0};
    snprintf(r->icon, sizeof r->icon, "%s", actor);
    item_name(actor, r->name, sizeof r->name);
    if (changes) {
        snprintf(r->value, sizeof r->value, "%d \u2192 %d", from, to);
        snprintf(r->delta, sizeof r->delta, "%s%d", to < from ? "\u2212" : "+", abs(to - from));
    } else {
        snprintf(r->value, sizeof r->value, "%d", from);
    }
}

/* what one trade would do to the stock as it is now */
static void show_preview(enum Word hint, UiTone tone) {
    const int w = shown_wood;
    const int a = shown_arrows;
    const int able = !unsettled && tradable(w, a);
    model = (UiModel){.kind = UI_PREVIEW, .rows = 2};
    snprintf(model.title, sizeof model.title, "%s", word(W_CRAFT));
    trade_row(&model.row[0], wood, w, w - COST_WOOD, able);
    trade_row(&model.row[1], arrows, a, a + YIELD_ARROWS, able);
    snprintf(model.row[0].note, sizeof model.row[0].note, "%s: %d", word(W_COST), COST_WOOD);
    snprintf(model.row[1].note, sizeof model.row[1].note, "%s: %d", word(W_GAIN), YIELD_ARROWS);
    if (!unsettled && w < COST_WOOD) {
        hint = W_NO_WOOD;
        model.row[0].tone = TONE_BAD;
    } else if (!unsettled && !able) {
        hint = W_NO_ROOM;
        model.row[1].tone = TONE_BAD;
    }
    model.tone = able ? tone : TONE_BAD;
    if (hint != W_COUNT) {
        snprintf(model.hint, sizeof model.hint, "%s", word(hint));
    }
    buttons(able ? W_DO_CRAFT : W_COUNT, W_BACK, W_COUNT);
    show();
    ZN_LOG("campfire preview wood=%d arrows=%d able=%d hint=%s", w, a, able, model.hint);
}

static void open_preview(void) {
    if (trade.state == UNCERTAIN) {
        model = (UiModel){0};
        card(W_CRAFT, W_CHECK_STOCK, TONE_BAD, FINISHED);
        return;
    }
    if (trade.state != READY) { /* one whose event was left is still being verified */
        model = (UiModel){0};
        phase = TRADE;
        card(W_CRAFTING, W_COUNT, TONE_PLAIN, IDLE);
        return;
    }
    phase = PREVIEW;
    pad.armed = 0;
    unsettled = !stock_pair(&shown_wood, &shown_arrows);
    show_preview(unsettled ? W_STOCK_BUSY : W_COUNT, TONE_PLAIN);
}

/* The stock is read again every frame: a change is shown before anything can be confirmed, and needs a new press. */
static void preview_step(void) {
    ZNPadIn in;
    int w = 0;
    int a = 0;
    (void)zn_host->pad_read(ZN_LIB, &in);
    const int ask = pad_ask(&pad, &in, zn_now_ns());
    if (!context() || ask & PRESS_B) {
        ZN_LOG("campfire preview left, nothing changed");
        finish();
        return;
    }
    if (!stock_pair(&w, &a)) {
        if (!unsettled) {
            unsettled = 1;
            show_preview(W_STOCK_BUSY, TONE_BAD);
        }
        pad.armed = 0;
        return;
    }
    if (unsettled || w != shown_wood || a != shown_arrows) {
        const int other = w != shown_wood || a != shown_arrows;
        unsettled = 0;
        shown_wood = w;
        shown_arrows = a;
        pad.armed = 0;
        show_preview(other ? W_STOCK_CHANGED : W_COUNT, other ? TONE_BAD : TONE_PLAIN);
        return;
    }
    if (ask & PRESS_A && tradable(w, a)) {
        pad.armed = 0;
        if (!trade_start(w, a)) {
            return; /* looked at again next frame */
        }
        phase = TRADE;
        for (int i = 0; i < 2; i++) {
            model.row[i].value[0] = model.row[i].delta[0] = 0;
        }
        card(W_CRAFTING, W_COUNT, TONE_PLAIN, IDLE);
    }
}

/* the receipt: the counts read after the trade, not the ones hoped for */
static void trade_ended(TradeEnd end) {
    model = (UiModel){.rows = 2};
    if (end == TRADE_DONE) {
        trade_row(&model.row[0], wood, trade.bundles, trade.last_wood, 1);
        trade_row(&model.row[1], arrows, trade.stock, trade.last_arrows, 1);
        model.row[1].tone = TONE_GOOD;
        card(W_CRAFTED, W_COUNT, TONE_GOOD, PREVIEW);
        return;
    }
    if (end == TRADE_UNCHANGED) {
        trade_row(&model.row[0], wood, trade.last_wood, 0, 0);
        trade_row(&model.row[1], arrows, trade.last_arrows, 0, 0);
        card(W_NOT_CRAFTED, W_NOTHING, TONE_BAD, PREVIEW);
        return;
    }
    model.rows = 0;
    card(W_CRAFT, W_CHECK_STOCK, TONE_BAD, FINISHED);
}

/* the same with the event gone */
static void trade_notice(TradeEnd end) {
    if (end == TRADE_DONE) {
        notice("Crafted", "1 wood: 5 arrows", 1, zn_now_ns() + ZN_S(6));
    } else if (end == TRADE_UNCLEAR) {
        notice("Stopped", "Check wood and arrows", 0, UINT64_MAX);
    }
}

static void card_step(void) {
    ZNPadIn in;
    (void)zn_host->pad_read(ZN_LIB, &in);
    const int ask = pad_ask(&pad, &in, zn_now_ns());
    if (!(ask & (PRESS_A | PRESS_B))) {
        return;
    }
    if (next == PICKER && !locked) {
        open_picker(1);
        if (phase == PICKER && !(picker.able[0] + picker.able[1] + picker.able[2])) {
            finish(); /* nothing left to repair */
        }
    } else if (next == PREVIEW) {
        open_preview();
    } else {
        finish();
    }
}

/* ---- the event ---- */
/* The event is gone, a save loads or the mod is off. A native action or Life write may already be committed. Never
   compensate against an unverified slot, or resume a stale request on the next frame. */
static void abandon(void) {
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

static void window_step(void) {
    switch (phase) {
        case PICKER:
            picker_step();
            break;
        case DISARM:
        case STORE:
        case EQUIP:
        case SETTLE:
            repair_step();
            break;
        case ROLLBACK:
            rollback_step();
            break;
        case PREVIEW:
            preview_step();
            break;
        case CARD:
            card_step();
            break;
        case TRADE:
        case IDLE:
        case OFFER:
        case FINISHED:
            break;
    }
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
    find_language();
    ZN_LOG("campfire offer player=%d language=%s", offer_player != 0, language->prompt);
}

/* the event asks for the picker or the preview */
static void begin(int v, uint64_t now) {
    if (now >= expires || !context()) {
        ZN_LOG("campfire request %d refused", v);
        phase = IDLE;
        return;
    }
    request = v;
    quiet = 0;
    pad = (Pad){0};
    /* no window is up: the only place the look may become another one */
    if (look_opening()) {
        ZN_LOG("campfire look read");
    }
    if (look_trouble()[0]) {
        ZN_LOG("campfire look not used: %s", look_trouble());
    }
    if (v == PICK) {
        open_picker(0);
    } else {
        open_preview();
    }
}

static void read_event(int v, uint64_t now) {
    if (v != previous && (v == ASK || v == MENU || v == PICK || v == CRAFT || v == DONE)) {
        ZN_LOG("campfire signal %d -> %d stage=%d", previous, v, phase);
    }
    if (window_phase()) {
        quiet = v == request ? 0 : quiet + 1;
        if ((v != request && v != BUSY) || quiet > LOST) {
            abandon();
        }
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
    } else if (v != ASK && !(phase == FINISHED && (v == BUSY || v == DONE))) {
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
    const int up = window_phase(); /* one that comes up now starts with the next frame */
    read_event(v, now);
    if (watched && phase != TRADE) {
        trade_notice(end);
    } else if (watched && end != TRADE_NONE) {
        trade_ended(end);
    } else if (up && window_phase()) {
        window_step();
    }
    if (v == request && (window_phase() || phase == FINISHED)) {
        (void)sdk_gd_set_int(signal_path, phase == FINISHED ? DONE : BUSY);
    }
    previous = v;
}

/* the controller is ours exactly while a window is up */
static void menu_frame_tick(void) {
    run();
    const int want = window_phase() && request;
    if (want != taken) {
        taken = want;
        if (!zn_host->take_pad(ZN_LIB, want) && want) {
            ZN_LOG("campfire: no controller to take");
            taken = 0;
            abandon();
        }
    }
    if (!(window_phase() && request) && showing) {
        ui_show(NULL);
        showing = 0;
    }
}

static const ZNSite sites[] = {ZN_AFTER("docommand_killtime_label", at_label, ZN_OPTIONAL)};

/* unloaded: no window left behind (the loader gives the controller back) */
ZN_STOP {
    atomic_store(&stopping, 1);
    ui_show(NULL);
    return 1;
}

ZN_MOD(campfire, 80, "campfire", "Campfire menu: Rest, Repair Gear and Craft Arrows", "Campfire", NULL) {
    char path[1200];
    enabled = h->sw("campfire");
    bound = selection_init() && h->hud && ZN_HAS(h, take_pad) && ZN_HAS(h, pad_read) && ZN_HAS(h, path);
    h->data_path("durability.txt", path, sizeof path);
    const int known = repair_limits(path);
    if (ZN_HAS(h, path) && h->path(ZN_DIR_ZONAI, "icons", path, sizeof path)) {
        ui_icons(path);
    }
    h->data_path("campfire_look.txt", path, sizeof path);
    look_init(path);
    h->on_request("campfire_look", look_answer);
    ui_show(NULL); /* an earlier build's */
    ZN_LOG("campfire exact selection ready=%d, %d maximum lives", bound, known);
    h->on_frame(menu_frame_tick);
    return ZN_SITES(sites);
}
