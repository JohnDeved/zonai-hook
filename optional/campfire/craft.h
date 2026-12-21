#pragma once
#include "sdk/sdk_int.h"

/* Only the native campfire dialog may initiate a trade. Pouch calls enqueue
   changes. Both count views can still show their old values in this frame. */
enum { YIELD_ARROWS = 5, CRAFT = -7302, MADE = -7303, EMPTY_WOOD = -7304, FULL_ARROWS = -7305 };
static const char wood[] = "Obj_FireWoodBundle", arrows[] = "NormalArrow";

typedef struct {
    int bundles, stock, ticks, stable, last_wood, last_arrows;
    enum { READY, SUBMITTED, UNDO, UNCERTAIN } state;
} Craft;

static Craft trade;

static int stock_pair(int *w, int *a) {
    *w = sdk_pouch_count_now(wood);
    *a = sdk_pouch_count_now(arrows);
    return *w >= 0 && *w <= 999 && *a >= 0 && *a <= 999
        && *w == sdk_pouch_count(wood) && *a == sdk_pouch_count(arrows);
}

static int trade_start(void) {
    int w, a;
    if (trade.state != READY || !stock_pair(&w, &a)) {
        return 0;
    }
    if (!w) {
        return EMPTY_WOOD;
    }
    if (a > 999 - YIELD_ARROWS) {
        return FULL_ARROWS;
    }
    trade = (Craft){.bundles = w, .stock = a, .state = SUBMITTED};
    int credited = sdk_pouch_add(arrows, YIELD_ARROWS);
    int spent = credited && sdk_pouch_remove(wood, 1, POUCH_REASON_MAKE);
    ZN_LOG("craft submitted wood=%d arrows=%d credit=%d debit=%d", w, a, credited, spent);
    return 0;
}

static int trade_poll(int same_player) {
    int w, a;
    if (trade.state == READY || trade.state == UNCERTAIN) {
        return 0;
    }
    if (!same_player || ++trade.ticks > 90) {
        trade.state = UNCERTAIN;
        ZN_LOG("craft unresolved, further trades blocked");
        return 0;
    }
    if (!stock_pair(&w, &a)) {
        trade.stable = 0;
        return 0;
    }
    if (w != trade.last_wood || a != trade.last_arrows) {
        trade.stable = 0;
        trade.last_wood = w;
        trade.last_arrows = a;
    }
    ++trade.stable;
    int dw = w - trade.bundles, da = a - trade.stock;
    if (trade.state == SUBMITTED && dw == -1 && da == YIELD_ARROWS && trade.stable >= 2) {
        ZN_LOG("craft verified wood=%d arrows=%d ticks=%d", w, a, trade.ticks);
        trade.state = READY;
        return MADE;
    }
    if (!dw && !da && trade.stable >= (trade.state == UNDO ? 2 : 12)) {
        ZN_LOG("craft unchanged wood=%d arrows=%d", w, a);
        trade.state = READY;
    } else if (trade.state == SUBMITTED && trade.stable >= 5 && (dw == -1 || !dw) && da >= 0 && da <= YIELD_ARROWS
               && (dw || da)) {
        trade.state = UNDO;
        ZN_LOG("craft reversing partial result wood=%d arrows=%d", dw, da);
        if (da) {
            (void)sdk_pouch_remove(arrows, da, POUCH_REASON_SCRIPT);
        }
        if (dw) {
            (void)sdk_pouch_add(wood, 1);
        }
    }
    return 0;
}
