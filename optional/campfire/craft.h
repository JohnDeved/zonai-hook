#pragma once
#include "sdk/sdk_int.h"

/* Only a confirmed preview may start a trade. Pouch calls enqueue changes. Both count views can still show their old
   values in this frame. */
enum {
    YIELD_ARROWS = 5,
    COST_WOOD = 1,
    MOST_ARROWS = 999
};

static const char wood[] = "Obj_FireWoodBundle", arrows[] = "NormalArrow";

/* what a frame's look at the trade found */
typedef enum {
    TRADE_NONE,
    TRADE_DONE,
    TRADE_UNCHANGED,
    TRADE_UNCLEAR
} TradeEnd;

typedef struct {
    int cost, yield; /* this trade's */
    int bundles, stock, ticks, stable, last_wood, last_arrows;

    enum {
        READY,
        SUBMITTED,
        UNDO_TRADE,
        UNCERTAIN
    } state;
} Craft;

static Craft trade;

static int stock_pair(int *w, int *a) {
    *w = sdk_pouch_count_now(wood);
    *a = sdk_pouch_count_now(arrows);
    return *w >= 0 && *w <= 999 && *a >= 0 && *a <= 999 && *w == sdk_pouch_count(wood) && *a == sdk_pouch_count(arrows);
}

/* how often the trade can be made at once with this stock */
static int trades_most(int w, int a) {
    const int room = (MOST_ARROWS - a) / YIELD_ARROWS;
    const int paid = w / COST_WOOD;
    return paid < room ? paid : room;
}

static int tradable(int w, int a) {
    return trades_most(w, a) > 0;
}

/* The trade made times at once, against exactly the stock the player was shown: 1 when it was submitted, charged once.
   Anything else changes nothing. */
static int trade_start(int shown_wood, int shown_arrows, int times) {
    int w, a;
    if (trade.state != READY || !stock_pair(&w, &a) || w != shown_wood || a != shown_arrows || times < 1
        || times > trades_most(w, a)) {
        return 0;
    }
    trade = (Craft){
        .cost = COST_WOOD * times,
        .yield = YIELD_ARROWS * times,
        .bundles = w,
        .stock = a,
        .last_wood = w,
        .last_arrows = a,
        .state = SUBMITTED
    };
    int credited = sdk_pouch_add(arrows, trade.yield);
    int spent = credited && sdk_pouch_remove(wood, trade.cost, POUCH_REASON_MAKE);
    ZN_LOG("craft submitted wood=%d arrows=%d credit=%d debit=%d", w, a, credited, spent);
    return 1;
}

static TradeEnd trade_poll(int same_player) {
    int w, a;
    if (trade.state == READY || trade.state == UNCERTAIN) {
        return TRADE_NONE;
    }
    if (!same_player || ++trade.ticks > 90) {
        trade.state = UNCERTAIN;
        ZN_LOG("craft unresolved, further trades blocked");
        return TRADE_UNCLEAR;
    }
    if (!stock_pair(&w, &a)) {
        trade.stable = 0;
        return TRADE_NONE;
    }
    if (w != trade.last_wood || a != trade.last_arrows) {
        trade.stable = 0;
        trade.last_wood = w;
        trade.last_arrows = a;
    }
    ++trade.stable;
    int dw = w - trade.bundles, da = a - trade.stock;
    if (trade.state == SUBMITTED && dw == -trade.cost && da == trade.yield && trade.stable >= 2) {
        ZN_LOG("craft verified wood=%d arrows=%d ticks=%d", w, a, trade.ticks);
        trade.state = READY;
        return TRADE_DONE;
    }
    if (!dw && !da && trade.stable >= (trade.state == UNDO_TRADE ? 2 : 12)) {
        ZN_LOG("craft unchanged wood=%d arrows=%d", w, a);
        trade.state = READY;
        return TRADE_UNCHANGED;
    }
    if (trade.state == SUBMITTED && trade.stable >= 5 && (dw == -trade.cost || !dw) && da >= 0 && da <= trade.yield
        && (dw || da)) {
        trade.state = UNDO_TRADE;
        ZN_LOG("craft reversing partial result wood=%d arrows=%d", dw, da);
        if (da) {
            (void)sdk_pouch_remove(arrows, da, POUCH_REASON_SCRIPT);
        }
        if (dw) {
            (void)sdk_pouch_add(wood, trade.cost);
        }
    }
    return TRADE_NONE;
}
