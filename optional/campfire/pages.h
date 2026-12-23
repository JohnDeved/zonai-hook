/* The dialogs of the campfire's event, as menu.c asks for them and gen/campfire_ui.py makes them. All are the game's
   own talks. What changes in them (a name, a number) is read by the game from its shops' scratch values, which it never
   saves; they are put back as they were. */
#pragma once
#include "sdk/sdk_int.h"

/* a page asked for: PAGE_CODE - page; what was chosen in it: ANSWER_CODE - answer (0: Back, or a page without choices)
 */
enum {
    PAGE_CODE = -7400,
    ANSWER_CODE = -7500,
    ANSWERS = 2
};

enum Page {
    P_CONFIRM,    /* 1 repair; + 1 fused, + 2 equipped */
    P_BARRED = 4, /* why not: + enum RepairBar - 1 */
    P_CHANGED = 10,
    P_REPAIRED, /* + 1 fused */
    P_NOTHING = 13,
    P_UNDONE,
    P_CHECK_GEAR,
    P_TRADE,         /* 1 craft, as often as its number says */
    P_TRADE_CHANGED, /* the same */
    P_NO_WOOD,
    P_NO_ROOM,
    P_STOCK_BUSY,
    P_CRAFTED,
    P_NOT_CRAFTED,
    P_CHECK_STOCK,
    P_COUNT
};

enum {
    NUMBERS = 11,
    NAMES = 4
};

static const char *const number_paths[NUMBERS] = {
    "SimpleIntForMessage2",
    "SimpleIntForMessage3",
    "WellCollectionReward",
    "Shop_PlacedItemStockNum",
    "Shop_SelectItemIndex",
    "Shop_SelectItemPrice",
    "Shop_SelectItemStockNum",
    "Shop_TradeItemNum",
    "Shop_TradeItemPaymentMaterialNum",
    "Shop_TradeItemPaymentMaterialTotalNum",
    "Shop_TradeItemPrice"
};
static const char *const name_paths[NAMES] = {
    "Shop_SelectItemName",
    "Shop_ScrapResultMain",
    "Shop_TradeItemPaymentMaterial",
    "MyHomeBuilder_Shop_SelectItemName"
};

static struct {
    enum Page page;
    int number[NUMBERS];
    char name[NAMES][SDK_NAME];
} shown;

static struct {
    int kept, number[NUMBERS];
    char name[NAMES][SDK_NAME];
} scratch; /* the game's own values before ours */

/* 1 when they are all there (and known, so they can be put back) */
static int scratch_keep(void) {
    if (scratch.kept) {
        return 1;
    }
    for (int i = 0; i < NUMBERS; i++) {
        if (!sdk_gd_get_int(number_paths[i], &scratch.number[i])) {
            return 0;
        }
    }
    for (int i = 0; i < NAMES; i++) {
        if (!sdk_gd_get_string(name_paths[i], scratch.name[i])) {
            return 0;
        }
    }
    return scratch.kept = 1;
}

static void scratch_restore(void) {
    if (!scratch.kept) {
        return;
    }
    for (int i = 0; i < NUMBERS; i++) {
        (void)sdk_gd_set_int(number_paths[i], scratch.number[i]);
    }
    for (int i = 0; i < NAMES; i++) {
        (void)sdk_gd_set_string(name_paths[i], scratch.name[i]);
    }
    scratch.kept = 0;
}

/* the page's values where its talk reads them, before its code is answered */
static void page_write(void) {
    for (int i = 0; i < NUMBERS; i++) {
        (void)sdk_gd_set_int(number_paths[i], shown.number[i]);
    }
    for (int i = 0; i < NAMES; i++) {
        (void)sdk_gd_set_string(name_paths[i], shown.name[i]);
    }
}

/* they are still what the page says */
static int page_stands(void) {
    for (int i = 0; i < NUMBERS; i++) {
        int v = 0;
        if (!sdk_gd_get_int(number_paths[i], &v) || v != shown.number[i]) {
            return 0;
        }
    }
    for (int i = 0; i < NAMES; i++) {
        char v[SDK_NAME];
        if (!sdk_gd_get_string(name_paths[i], v) || strcmp(v, shown.name[i]) != 0) {
            return 0;
        }
    }
    return 1;
}
