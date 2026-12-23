/* The game's own shop screen (ShopMenu_00) for the campfire: its buy list for arrows, its grid of owned gear for
   repairs. Opened, read and closed with the game's own nodes; none of its shop events run, so nothing is ever bought,
   sold or paid by the game. What a choice does is menu.c's. Nothing is hooked: while it is ours the screen object uses
   a copy of its own function table with four entries replaced.
   The game opens a link to an actor only in that actor's turn while actors are worked on, and its shop does not check
   (re/shop_turns.py): what reads the fire's goods runs in the screen's own turn, never from our frame. */
#pragma once
#include "sdk/repair.h"

#include <stdatomic.h>

enum ShopKind {
    SHOP_BUY,
    SHOP_GEAR
};

typedef enum {
    SHOP_SHUT,
    SHOP_LOAD,
    SHOP_OPEN,
    SHOP_READY,
    SHOP_INPUT,
    SHOP_HELD,
    SHOP_CLOSE,
    SHOP_UNLOAD
} ShopStep;

typedef enum {
    SHOP_NOTHING,
    SHOP_CHOSEN,
    SHOP_BACK,
    SHOP_FAILED
} ShopNews;

/* The screen as the driver needs it (the game's below; the tests' own in menu_test.c). Each int: 1 done, 0 not (yet).
 */
typedef struct {
    int (*ready)(enum ShopKind kind);         /* the places are known, and a fire here owns the campfire's goods */
    int (*load)(enum ShopKind kind);          /* its type written, the screen asked for */
    int (*dress)(enum ShopKind kind);         /* loaded: its type, its owner and our entries set */
    int (*open)(void);                        /* asked to open */
    int (*up)(void);                          /* open and still */
    void (*input)(int on);                    /* its buttons on or off, asked for */
    int (*input_done)(void);                  /* that took effect */
    int (*back)(void);                        /* B, this frame */
    int (*cursor)(int *category, int *index); /* the grid's cursor: a place in the pouch */
    int (*filled)(void);    /* what can be chosen is laid out: the list's own goods; the grid at once */
    int (*fine)(void);      /* 0: the game may not read the goods, the screen must go */
    int (*dial)(int most);  /* the next talk asks for a number, 1 to most */
    int (*dialled)(int *n); /* the number the last talk was left with */
    void (*refresh)(void);  /* the list or grid read again */
    int (*close)(void);     /* our entries taken out, asked to close */
    int (*gone)(void);      /* closed and unloaded, the game's own values back */
    void (*let_go)(void);   /* it never went: the camera and the game's own values back */
    void (*undress)(void);  /* our entries taken out at once */
} ShopOps;

/* what the details show of the gear under the cursor: as menu.c read it (published whole) */
typedef struct {
    struct {
        char name[SDK_NAME];
        int left, most, able;
    } row[GEAR_COUNT][SHELF];
} ShopView;

static ShopView shop_views[2];
static _Atomic int shop_view_at;
static _Atomic int shop_pressed, shop_listening, shop_refused, shop_due, shop_stale,
    shop_filled; /* stale: the details show older numbers */

/* the view to fill; then published whole */
static ShopView *shop_view_next(void) {
    return &shop_views[!atomic_load(&shop_view_at)];
}

static void shop_view_publish(void) {
    if (memcmp(&shop_views[0], &shop_views[1], sizeof shop_views[0]) != 0) {
        atomic_store(&shop_stale, 1);
    }
    atomic_store(&shop_view_at, !atomic_load(&shop_view_at));
}

static const ShopView *shop_view(void) {
    return &shop_views[atomic_load(&shop_view_at)];
}

/* ---- the game's ---- */
enum {
    SHOP_UI = 0x3960158,
    SHOP_POUCH = 0x39601e8,
    SHOP_GAME_DATA = 0x395dff0,
    SHOP_LINK_CLASS = 0x3971670,
    SHOP_VTABLE = 0x37304f0,
    SHOP_SLOTS = 95,
    SLOT_PAD = 0x38 / 8,
    SLOT_CURSOR = 0x170 / 8,
    SLOT_DECIDE = 0x188 / 8,
    SLOT_FRAME = 0x2b0 / 8,
    SLOT_SETUP = 0x2c0 / 8,
    SHOP_LINKS = 0xb0, /* requests for its buttons */
    SHOP_SUBSTATE = 0x16d,
    SHOP_STATE = 0x16e, /* 0 shut, 2 open */
    SHOP_GRID = 0x1c8,
    SHOP_LIST = 0x1d0,
    SHOP_PANEL = 0x1d8,
    SHOP_OWNER = 0x1e8, /* the link to who sells; the list's own at +0x50 */
    LIST_OWNER = 0x50,
    LIST_ROWS = 0x48,
    SHOP_CURRENCY = 0x204,
    SHOP_TYPE = 0x200, /* 0 Buy, 3 Scrap */
    SHOP_MOVED = 0x300,
    SHOP_ONCE = 0x318,
    PART_LAYOUT = 0x20, /* a part's layout; its root pane at +0x18 */
    PANEL_PRICE = 0x78,
    PANEL_HAVE = 0xa8,
    PRICE_ICON = 0x40,
    COMPONENTS_SHOP = 0x450,
    GOODS_COUNT = 0x20,
    TAB_BOW = 1,
    TAB_WEAPON = 3
};

#define SHOP_HASH 0x373b7112U

/* a link opened, as the game answers it: its actor, 0 when it may not be now */
typedef struct {
    uint64_t object, actor;
    uint8_t locked;
} ShopOpened;

/* each function used, with its first word in 1.4.3 */
#define SHOP_FUNCTIONS(F)                                                                 \
    F(find, 0x20968fc, 0xa9be7bfd, uint64_t, (uint64_t, uint32_t))                        \
    F(goods_of, 0x2124280, 0xd10283ff, uint64_t, (uint64_t, uint64_t))                    \
    F(show, 0xd3b420, 0xa9be7bfd, void, (uint64_t, int))                                  \
    F(text_clear, 0xba4270, 0x92800008, void, (void *))                                   \
    F(text_get, 0xba42c0, 0xd10103ff, int, (void *, const char **, const char **, int))   \
    F(text_put, 0xba1730, 0xa9bd7bfd, int, (uint64_t, const char *, void *, int, void *)) \
    F(have_mode, 0x21224b4, 0xf9401800, void, (uint64_t, int))                            \
    F(panel_mode, 0x212155c, 0xf9401800, void, (uint64_t, int))                           \
    F(cell_grey, 0x20f3b60, 0xf9402400, void, (uint64_t, int))                            \
    F(link_add, 0x4f0eb0, 0xf9400828, void, (uint64_t, void *))                           \
    F(tabs, 0x21188f0, 0xfc1e0fe8, void, (uint64_t, int, int))                            \
    F(tab_index, 0x20c0580, 0x529f9868, void, (uint64_t, int, int))                       \
    F(tab_set, 0x20c0464, 0x529f9868, void, (uint64_t, int))                              \
    F(link_set, 0x155ec, 0x39405008, int, (uint64_t, uint64_t, int))                      \
    F(link_open, 0x45efd4, 0xd10203ff, ShopOpened, (uint64_t, uint64_t, int))             \
    F(unlock, 0x2bb7a70, 0x90006eb0, void, (uint64_t))                                    \
    F(refresh, 0x21807cc, 0xa9bb7bfd, void, (uint64_t))                                   \
    F(total, 0x2121f78, 0xfc1e0fe8, void, (uint64_t, int, int))                           \
    F(select, 0xba3924, 0xf940440c, void, (uint64_t, uint64_t))                           \
    F(flag_set, 0x66de24, 0xd10103ff, void, (uint64_t, int, uint32_t))                    \
    F(cursor, 0x20c0750, 0xa9bc7bfd, void, (uint64_t, int *, int *))
#define SHOP_FIELD(name, at, word, ret, args) ret(*name) args;
#define SHOP_ROW(name, at, word, ret, args)   {at, word},

static struct {
    SHOP_FUNCTIONS(SHOP_FIELD)
} sg;

static const struct {
    uint32_t at, word;
} shop_places[] = {SHOP_FUNCTIONS(SHOP_ROW)};

#undef SHOP_FIELD
#undef SHOP_ROW

/* a request for the screen's buttons, as ExecuteSetEnableButtonHitTest's constructor makes the one inside it */
typedef struct {
    uint64_t vtable, next, at;
    int id;
    uint16_t told;
    uint8_t on, pad;
} ShopLink;

_Static_assert(offsetof(ShopLink, on) == 0x1e && sizeof(ShopLink) == 0x20, "the game's own layout");

static struct {
    int bound, node, dressed, typed, unloading;
    uint64_t table[2 + SHOP_SLOTS];
    void (*was_setup)(uint64_t);
    void (*was_frame)(uint64_t);
    void (*was_cursor)(uint64_t, uint64_t);
    void (*was_decide)(uint64_t, uint64_t);
    uint64_t (*pad)(uint64_t);
    char type[SDK_NAME];
    ShopLink link;
} shop_own;

static int shop_bind(void) {
    uint64_t *out = (uint64_t *)(void *)&sg;
    for (size_t i = 0; i < sizeof shop_places / sizeof shop_places[0]; i++) {
        if (game_u32(AT(zn_host, shop_places[i].at)) != shop_places[i].word) {
            ZN_LOG("campfire shop: main+0x%x is not 1.4.3's", shop_places[i].at);
            return 0;
        }
        out[i] = AT(zn_host, shop_places[i].at);
    }
    shop_own.bound = game_u64(AT(zn_host, SHOP_VTABLE) + (8ULL * SLOT_CURSOR)) == AT(zn_host, 0x217da44)
                  && game_u64(AT(zn_host, SHOP_VTABLE) + (8ULL * SLOT_DECIDE)) == AT(zn_host, 0x217f9dc)
                  && game_u64(AT(zn_host, SHOP_VTABLE) + (8ULL * SLOT_FRAME)) == AT(zn_host, 0x217c7b0)
                  && game_u64(AT(zn_host, SHOP_VTABLE) + (8ULL * SLOT_SETUP)) == AT(zn_host, 0x217c028);
    return shop_own.bound;
}

static uint64_t shop_screen(void) {
    const uint64_t ui = game_u64(game_global(SHOP_UI));
    return ui && shop_own.bound ? sg.find(ui, SHOP_HASH) : 0;
}

static uint64_t pouch_now(void) {
    return game_u64(game_global(SHOP_POUCH));
}

/* a loaded fire that owns the campfire's goods (exactly ours: one row) */
static uint64_t shop_fire(void) {
    static const char *const fires[] = {"FireWoodFromBundle", "FireWood", "FireWoodFromBundleBurnedByBoostedFire"};
    for (size_t i = 0; i < sizeof fires / sizeof fires[0]; i++) {
        const uint64_t fire = sdk_actor_find(fires[i]);
        const uint64_t shop = fire ? game_u64(game_u64(fire + ACTOR_COMPONENTS) + COMPONENTS_SHOP) : 0;
        if (fire) {
            ZN_LOG(
                "campfire fire %s shop=%d goods=%d",
                fires[i],
                shop != 0,
                shop ? (int)game_u32(shop + GOODS_COUNT) : 0
            );
        }
        if (shop && game_u32(shop + GOODS_COUNT) == 1) {
            return fire;
        }
    }
    return 0;
}

static int shop_node(const char *name, const char *args, uint64_t owner) {
    char out[256];
    const int ok = node_run_text(name, args, owner, out, sizeof out, 0);
    if (!ok) {
        ZN_LOG("campfire shop: %s", out);
    }
    return ok;
}

/* a text of ShopMenu_00's into one of a part's text panes */
static void shop_text(uint64_t part, const char *pane, const char *label) {
    static const char file[] = "LayoutMsg/ShopMenu_00";
    uint64_t text[3];
    const char *f = file;
    const uint64_t layout = game_u64(part + PART_LAYOUT);
    sg.text_clear(text);
    if (layout && sg.text_get(text, &f, &label, 1)) {
        (void)sg.text_put(layout, pane, text, 1, NULL);
    }
}

static void part_show(uint64_t part, int on) {
    const uint64_t pane = part ? game_u64(game_u64(part + PART_LAYOUT) + 0x18) : 0;
    if (pane) {
        game_pane_show(pane, on);
    }
}

static int kind_of(int category) {
    for (int k = 0; k < GEAR_COUNT; k++) {
        if (gear_types[k].category == category) {
            return k;
        }
    }
    return -1;
}

/* The details: the game draws the item's picture, name and values. Its price box would show Rupees: for arrows it is
   hidden (their materials are listed above it); for gear it holds the durability, and the box beside it the cost. */
static void shop_details(uint64_t screen) {
    const uint64_t panel = game_u64(screen + SHOP_PANEL);
    const uint64_t price = panel ? game_u64(panel + PANEL_PRICE) : 0;
    const uint64_t have = panel ? game_u64(panel + PANEL_HAVE) : 0;
    if (!price || !have) {
        return;
    }
    int category = -1;
    int index = -1;
    part_show(price, 0);
    if (game_u32(screen + SHOP_TYPE) == 0) {
        return;
    }
    sg.cursor(pouch_now(), &category, &index);
    const int k = kind_of(category);
    const int there = k >= 0 && index >= 0 && index < SHELF && shop_view()->row[k][index].name[0];
    part_show(have, there);
    if (!there) {
        return;
    }
    const int left = shop_view()->row[k][index].left;
    const int most = shop_view()->row[k][index].most;
    ZN_LOG(
        "campfire shows %s slot=%d item=%s hits=%d/%d able=%d",
        gear_types[k].group,
        index,
        shop_view()->row[k][index].name,
        left,
        most,
        shop_view()->row[k][index].able
    );
    part_show(game_u64(price + PRICE_ICON), 0);
    part_show(price, 1);
    (void)sdk_gd_set_int("SimpleIntForMessage2", left);
    (void)sdk_gd_set_int("SimpleIntForMessage3", most);
    shop_text(price, "T_Text_00", "Zonai_Campfire_Durability");
    shop_text(price, "T_Num_00", most > 0 ? "Zonai_Campfire_Hits" : "Zonai_Campfire_HitsLeft");
    sg.have_mode(have, 0);
    shop_text(have, "T_Text_00", "Zonai_Campfire_Cost");
    shop_text(have, "T_PorchNum_00", "Zonai_Campfire_CostNone");
}

/* Every cell on the screen: grey when its item cannot be repaired. Not the one under the cursor (at: its button, 0:
   where the pouch's cursor is): the game shows no details of a grey one and takes no A there, so its reason could not
   be told. The button of the cell under the pouch's cursor. */
static uint64_t shop_cells(uint64_t screen, uint64_t at_button) {
    int category = -1;
    int index = -1;
    uint64_t button = 0;
    const uint64_t rows = game_u64(game_u64(game_u64(screen + SHOP_GRID) + 0x50) + 0x38);
    const uint32_t n = rows ? game_u32(rows + 0x58) : 0;
    sg.cursor(pouch_now(), &category, &index);
    const int k = kind_of(category);
    for (uint32_t r = 0; k >= 0 && r < n && r < 16; r++) {
        const uint64_t row = game_u64(game_u64(rows + 0x60) + (8ULL * r));
        const uint32_t at = game_u32(row + 0x38);
        const uint32_t cells = game_u32(row + 0x40);
        for (uint32_t c = 0; row && at < SHELF && c < cells && c < 16; c++) {
            const uint32_t i = (at * cells) + c;
            const uint64_t cell = game_u64(game_u64(row + 0x48) + (8ULL * c));
            if (!cell || i >= SHELF) {
                continue;
            }
            if (shop_view()->row[k][i].name[0]) {
                const int on = at_button ? game_u64(cell + 0xa8) == at_button : (int)i == index;
                sg.cell_grey(cell, !on && !shop_view()->row[k][i].able);
            }
            button = (int)i == index ? game_u64(cell + 0xa8) : button;
        }
    }
    return button;
}

/* In the screen's turn: 1 while the game may read the fire's goods. Else the links are taken out, so that its shop
   finds no owner instead of nothing behind one, and the driver closes the screen. */
static int shop_owned(uint64_t screen) {
    if (game_u32(screen + SHOP_TYPE) != 0) {
        return 1; /* the grid has no owner */
    }
    const uint64_t list = game_u64(screen + SHOP_LIST);
    const uint64_t links[] = {screen + SHOP_OWNER, list ? list + LIST_OWNER : 0};
    int ok = list != 0;
    for (int i = 0; i < 2 && ok; i++) {
        const ShopOpened o = sg.link_open(links[i], 0, 1);
        ok = o.actor != 0;
        if (o.locked && o.object) {
            sg.unlock(o.object + 0x20);
        }
    }
    if (!ok) {
        for (int i = 0; i < 2; i++) {
            if (links[i]) {
                (void)sg.link_set(links[i], 0, 0);
            }
        }
        atomic_store(&shop_refused, 1);
    }
    return ok;
}

/* the screen's own entries, ours around them */
static void shop_setup(uint64_t screen) {
    if (game_u32(screen + SHOP_TYPE) == 0) {
        (void)shop_owned(screen);
        shop_own.was_setup(screen);
        return;
    }
    /* as the game sets its Scrap grid up, but every item, not only fused ones, and the bows' tab with the others */
    const uint64_t grid = game_u64(screen + SHOP_GRID);
    int tab = TAB_WEAPON;
    int first = 0;
    for (int t = TAB_WEAPON; t >= TAB_BOW; t--) { /* tabs: 1 bows, 2 shields, 3 weapons */
        static const int kinds[] = {-1, BOW_GEAR, SHIELD_GEAR, MELEE};
        for (int i = SHELF - 1; i >= 0; i--) {
            if (shop_view()->row[kinds[t]][i].able) {
                tab = t;
                first = i;
            }
        }
        if (tab == t && shop_view()->row[kinds[t]][first].able) {
            break;
        }
    }
    (void)game_set_u8(screen + SHOP_ONCE, 0);
    (void)game_set_u8(screen + SHOP_MOVED, 0);
    sg.tab_index(pouch_now(), first, tab);
    sg.tab_set(pouch_now(), tab);
    sg.tabs(grid, TAB_BOW, TAB_WEAPON);
    sg.show(grid, 0);
    sg.flag_set(
        game_u64(game_global(SHOP_GAME_DATA)),
        1,
        0xe4f12c84U
    ); /* "a shop's grid is open": its close clears it */
    sg.panel_mode(game_u64(screen + SHOP_PANEL), 2);
}

/* a goods' or a payment's name is this */
static int goods_named(uint64_t at, const char *name) {
    char have[SDK_NAME];
    return at && game_cstr(at, have, sizeof have) && !strcmp(have, name);
}

/* The list's first row, laid out and holding exactly what craft.h trades: its button, else 0. A list still being laid
   out, hidden or with other goods has none, and is never the player's. */
static uint64_t shop_row(uint64_t screen) {
    const uint64_t list = game_u64(screen + SHOP_LIST);
    const uint64_t rows = list ? game_u64(list + LIST_ROWS) : 0;
    const uint64_t row = rows && game_u32(rows + 0x58) ? game_u64(game_u64(rows + 0x60)) : 0;
    const uint64_t button =
        row && game_u32(row + 0x20) && game_u32(row + 0x38) == 0 ? game_u64(game_u64(row + 0x28)) : 0;
    const uint64_t goods = button ? sg.goods_of(list, button) : 0;
    const uint64_t pay = goods && game_u32(goods + 0x90) == 1 ? game_u64(goods + 0x98) : 0;
    const int ours = pay && goods_named(goods, "Obj_ArrowBundle_A_01") && goods_named(pay, wood)
                  && game_u32(pay + 0x50) == COST_WOOD;
    return ours ? button : 0;
}

/* its frame: what our own frame asked for, now that the goods may be read */
static void shop_turn(uint64_t screen) {
    if (!shop_owned(screen)) {
        return;
    }
    shop_own.was_frame(screen);
    if (game_u32(screen + SHOP_TYPE) == 0) {
        /* "Total Price", in Rupees: the game shows it as A is pressed on goods. Off at once, as it sets its screen up
           (OneShotHideShopMenuTotalNum is the same, fading) */
        sg.total(game_u64(screen + SHOP_PANEL), 0, 1);
    }
    if (atomic_exchange(&shop_due, 0)) {
        sg.refresh(screen);
        atomic_store(&shop_stale, 1);
        return; /* its rows are laid out anew first */
    }
    if (game_u32(screen + SHOP_TYPE) == 0 && game_u8(screen + SHOP_STATE) == 2 && !atomic_load(&shop_filled)) {
        const uint64_t button = shop_row(screen);
        if (button) {
            sg.select(screen, button);
            atomic_store(&shop_filled, 1);
        }
    }
    if (game_u32(screen + SHOP_TYPE) != 0 && game_u8(screen + SHOP_STATE) == 2) {
        (void)shop_cells(screen, 0);
        if (atomic_exchange(&shop_stale, 0)) {
            shop_details(screen);
        }
    }
}

static void shop_moved(uint64_t screen, uint64_t button) {
    if (!shop_owned(screen)) {
        return;
    }
    if (game_u32(screen + SHOP_TYPE) == 0 && !sg.goods_of(game_u64(screen + SHOP_LIST), button)) {
        /* a button that sells nothing (a tab's, the sort's, a row gone): the game would read what is not there */
        ZN_LOG("campfire shop: the cursor is on nothing");
        part_show(game_u64(game_u64(screen + SHOP_PANEL) + PANEL_PRICE), 0);
        return;
    }
    if (game_u32(screen + SHOP_TYPE) != 0) {
        (void)shop_cells(screen, button); /* before the game looks whether it is grey */
    }
    shop_own.was_cursor(screen, button);
    shop_details(screen);
    if (game_u32(screen + SHOP_TYPE) != 0) {
        (void)shop_cells(screen, 0);
    }
}

static void shop_decided(uint64_t screen, uint64_t button) {
    const int buy = game_u32(screen + SHOP_TYPE) == 0;
    if (!shop_owned(screen)) {
        return;
    }
    shop_own.was_decide(screen, button);
    const uint64_t on = buy ? sg.goods_of(game_u64(screen + SHOP_LIST), button) : shop_cells(screen, 0);
    if (atomic_load(&shop_listening) && (buy ? on != 0 : on == button && button)) {
        atomic_store(&shop_pressed, 1);
    }
}

static int own_ready(enum ShopKind kind) {
    return shop_own.bound && !shop_screen() && (kind == SHOP_GEAR || shop_fire());
}

static int own_load(enum ShopKind kind) {
    if (!sdk_gd_get_enum("UI_ShopMenuType", shop_own.type)) {
        return 0;
    }
    shop_own.typed = sdk_gd_set_enum("UI_ShopMenuType", kind == SHOP_BUY ? "Buy" : "Scrap");
    return shop_own.typed && shop_node("OneShotLoadScreen", "ScreenName=ShopMenu_00", 0);
}

static int own_dress(enum ShopKind kind) {
    const uint64_t screen = shop_screen();
    const uint64_t table = AT(zn_host, SHOP_VTABLE);
    if (!screen) {
        return 0;
    }
    if (game_u64(screen) != table || !zn_host->read(table - 16, shop_own.table, sizeof shop_own.table)) {
        return -1;
    }
    uint64_t *slot = &shop_own.table[2];
    shop_own.was_setup = (void (*)(uint64_t))(uintptr_t)slot[SLOT_SETUP];
    shop_own.was_frame = (void (*)(uint64_t))(uintptr_t)slot[SLOT_FRAME];
    shop_own.was_cursor = (void (*)(uint64_t, uint64_t))(uintptr_t)slot[SLOT_CURSOR];
    shop_own.was_decide = (void (*)(uint64_t, uint64_t))(uintptr_t)slot[SLOT_DECIDE];
    shop_own.pad = (uint64_t (*)(uint64_t))(uintptr_t)slot[SLOT_PAD];
    if (kind == SHOP_BUY) { /* as OneShotSetShopMaster links them, without opening the link to read a currency */
        const uint64_t list = game_u64(screen + SHOP_LIST);
        const uint64_t fire = shop_fire();
        if (!list || !fire || !sg.link_set(screen + SHOP_OWNER, fire, 0) || !sg.link_set(list + LIST_OWNER, fire, 0)
            || !game_set_u32(screen + SHOP_CURRENCY, 0)) {
            return -1;
        }
    }
    /* the layout by who sells: "Sell" shows the list a player buys from, "Buy" the pouch (re/shop_layout.py) */
    if (!shop_node("OneShotSetShopType", kind == SHOP_BUY ? "ShopType=Sell" : "ShopType=Scrap", 0)) {
        return -1;
    }
    slot[SLOT_SETUP] = (uint64_t)(uintptr_t)shop_setup;
    slot[SLOT_FRAME] = (uint64_t)(uintptr_t)shop_turn;
    slot[SLOT_CURSOR] = (uint64_t)(uintptr_t)shop_moved;
    slot[SLOT_DECIDE] = (uint64_t)(uintptr_t)shop_decided;
    atomic_thread_fence(memory_order_release);
    shop_own.dressed = game_set_u64(screen, (uint64_t)(uintptr_t)slot);
    return shop_own.dressed ? 1 : -1;
}

static void own_undress(void) {
    const uint64_t screen = shop_own.dressed ? shop_screen() : 0;
    if (screen && game_u64(screen) == (uint64_t)(uintptr_t)&shop_own.table[2]) {
        (void)game_set_u64(screen, AT(zn_host, SHOP_VTABLE));
    }
    shop_own.dressed = 0;
}

static int own_open(void) {
    (void)shop_node("OneShotRequestPauseControllerCameraForUI", "IsPause=true", 0);
    shop_own.node = node_start("ExecuteOpenScreen", "ScreenName=ShopMenu_00", 0, 0);
    return shop_own.node != 0;
}

static int own_up(void) {
    const uint64_t screen = shop_screen();
    return screen && game_u8(screen + SHOP_STATE) == 2 && (int8_t)game_u8(screen + SHOP_SUBSTATE) >= 0;
}

static void own_input(int on) {
    const uint64_t screen = shop_screen();
    if (screen && !shop_own.link.at) {
        shop_own.link =
            (ShopLink){.vtable = game_u64(AT(zn_host, SHOP_LINK_CLASS)) + 16, .next = 1, .id = -1, .on = (uint8_t)on};
        sg.link_add(screen + SHOP_LINKS, &shop_own.link);
    }
    (void)shop_node("OneShotOpenCloseShopGuide", on ? "is_open=true" : "is_open=false", 0);
}

static int own_input_done(void) {
    return ((volatile ShopLink *)&shop_own.link)->at == 0;
}

static int own_back(void) {
    const uint64_t screen = shop_screen();
    const uint64_t pad = screen && shop_own.pad ? shop_own.pad(screen) : 0;
    return pad && (game_u8(pad + 8) >> 1 & 1);
}

static int own_cursor(int *category, int *index) {
    const uint64_t pouch = pouch_now();
    if (pouch) {
        sg.cursor(pouch, category, index);
    }
    return pouch != 0;
}

static int own_filled(void) {
    const uint64_t screen = shop_screen();
    return screen && (game_u32(screen + SHOP_TYPE) != 0 || atomic_load(&shop_filled)) && !atomic_load(&shop_due);
}

static int own_fine(void) {
    return !atomic_load(&shop_refused);
}

static int own_dial(int most) {
    char args[64];
    snprintf(args, sizeof args, "MaxNum=%d MaxSelectBtnIndex=1", most);
    return shop_node("OneShotSetEnableNextMessageDialogChoiceNumber", args, 0);
}

static int own_dialled(int *n) {
    Call *k = call_begin("QueryGetLastMessageDialogChoiceNumberResult");
    const int ok = k && call_run(k, 0) && call_get_int(k, "ChoiceNum", n);
    if (k) {
        call_end(k);
    }
    return ok;
}

static void own_refresh(void) {
    atomic_store(&shop_filled, 0);
    atomic_store(&shop_due, 1); /* in the screen's turn */
}

static int own_close(void) {
    own_undress();
    (void)shop_node("OneShotOpenCloseShopGuide", "is_open=false", 0);
    shop_own.node = shop_screen() ? node_start("ExecuteCloseScreen", "ScreenName=ShopMenu_00", 0, 0) : 0;
    return 1;
}

/* the camera and the game's own value back */
static void own_let_go(void) {
    (void)shop_node("OneShotRequestPauseControllerCameraForUI", "IsPause=false", 0);
    if (shop_own.typed) {
        (void)sdk_gd_set_enum("UI_ShopMenuType", shop_own.type);
    }
    shop_own.typed = shop_own.dressed = shop_own.unloading = 0;
    shop_own.link = (ShopLink){0};
}

static int own_gone(void) {
    const uint64_t screen = shop_screen();
    if (screen) {
        if (!shop_own.unloading && game_u8(screen + SHOP_STATE) == 0 && own_input_done()) {
            shop_own.unloading = node_start("ExecuteWaitCloseAndUnloadScreen", "ScreenName=ShopMenu_00", 0, 0) != 0;
        }
        return 0;
    }
    own_let_go();
    return 1;
}

static const ShopOps shop_native = {
    own_ready,
    own_load,
    own_dress,
    own_open,
    own_up,
    own_input,
    own_input_done,
    own_back,
    own_cursor,
    own_filled,
    own_fine,
    own_dial,
    own_dialled,
    own_refresh,
    own_close,
    own_gone,
    own_let_go,
    own_undress,
};

/* ---- the driver: one step a frame ---- */
enum {
    SHOP_PATIENCE = 240
}; /* frames a step may take before the screen is given up */

static const ShopOps *shop_ops = &shop_native;

static struct {
    ShopStep step;
    enum ShopKind kind;
    int waited, wanted; /* wanted: its buttons on */
    int failed, broken;
} shop;

static void shop_to(ShopStep step) {
    shop.step = step;
    shop.waited = 0;
}

static int shop_open(enum ShopKind kind) {
    if (shop.broken || shop.step != SHOP_SHUT || !shop_ops->ready(kind) || !shop_ops->load(kind)) {
        return 0;
    }
    shop.kind = kind;
    shop.failed = 0;
    atomic_store(&shop_pressed, 0);
    atomic_store(&shop_listening, 0);
    atomic_store(&shop_refused, 0);
    atomic_store(&shop_due, 0);
    atomic_store(&shop_filled, 0);
    shop_to(SHOP_LOAD);
    return 1;
}

static void shop_close(void) {
    atomic_store(&shop_listening, 0);
    if (shop.step != SHOP_SHUT && shop.step != SHOP_CLOSE && shop.step != SHOP_UNLOAD) {
        shop_to(SHOP_CLOSE);
    }
}

/* a talk is about to be shown: nothing on the screen may answer the same buttons */
static void shop_hold(void) {
    if (shop.step == SHOP_INPUT) {
        atomic_store(&shop_listening, 0);
        shop_ops->input(0);
        shop_to(SHOP_HELD);
    }
}

static int shop_held(void) {
    return shop.step == SHOP_HELD && shop_ops->input_done();
}

/* the talk was read: the list or grid as it is now, its buttons on again */
static void shop_resume(void) {
    if (shop.step == SHOP_HELD) {
        shop_ops->refresh();
        atomic_store(&shop_stale, 1);
        shop_to(SHOP_READY);
    }
}

static void shop_fail(void) {
    ZN_LOG("campfire shop: step %d not done after %d frames", (int)shop.step, shop.waited);
    shop.failed = 1;
    shop_close();
}

static void shop_wait(void) {
    if (++shop.waited > SHOP_PATIENCE) {
        shop_fail();
    }
}

static ShopNews shop_input(void) {
    if (!shop_ops->up()) { /* closed by something else */
        shop_fail();
        return SHOP_NOTHING;
    }
    if (!shop_ops->input_done()) {
        shop_wait();
        return SHOP_NOTHING;
    }
    if (!atomic_load(&shop_listening)) {
        atomic_store(&shop_pressed, 0);
        atomic_store(&shop_listening, 1);
        ZN_LOG("campfire shop up kind=%d", (int)shop.kind);
        return SHOP_NOTHING;
    }
    if (atomic_exchange(&shop_pressed, 0)) {
        return SHOP_CHOSEN;
    }
    return shop_ops->back() ? SHOP_BACK : SHOP_NOTHING;
}

/* once a frame. SHOP_FAILED: told once the screen is gone */
static ShopNews shop_frame(void) {
    int done = 0;
    if (shop.step > SHOP_LOAD && shop.step < SHOP_CLOSE && !shop_ops->fine()) {
        ZN_LOG("campfire shop: the fire's goods cannot be read now");
        shop_fail();
    }
    switch (shop.step) {
        case SHOP_LOAD:
            done = shop_ops->dress(shop.kind);
            if (done > 0 && shop_ops->open()) {
                shop_to(SHOP_OPEN);
            } else if (done) {
                shop_fail();
            } else {
                shop_wait();
            }
            break;
        case SHOP_OPEN:
        case SHOP_READY:
            if (shop_ops->up() && shop_ops->input_done() && shop_ops->filled()) {
                shop_ops->input(1);
                shop_to(SHOP_INPUT);
            } else {
                shop_wait();
            }
            break;
        case SHOP_INPUT:
            return shop_input();
        case SHOP_CLOSE:
            (void)shop_ops->close();
            shop_to(SHOP_UNLOAD);
            break;
        case SHOP_UNLOAD:
            if (shop_ops->gone()) {
                shop_to(SHOP_SHUT);
                ZN_LOG("campfire shop gone failed=%d", shop.failed);
                return shop.failed ? SHOP_FAILED : SHOP_NOTHING;
            }
            if (++shop.waited > 2 * SHOP_PATIENCE) { /* never keep the event waiting for it: no shop again */
                ZN_LOG("campfire shop: the screen does not go, not used again");
                shop_ops->let_go();
                shop.broken = 1;
                shop_to(SHOP_SHUT);
                return SHOP_FAILED;
            }
            break;
        default:
            break;
    }
    return SHOP_NOTHING;
}
