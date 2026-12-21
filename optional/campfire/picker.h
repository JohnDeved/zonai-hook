/* The gear picker without the game: which rows, where the cursor is, what the controller asks for. */
#pragma once
#include "sdk/repair.h"

typedef struct {
    int n[GEAR_COUNT];           /* rows a tab */
    int able[GEAR_COUNT];        /* of them, those that can be repaired (they come first) */
    int slot[GEAR_COUNT][SHELF]; /* each row's place in its category */
    int tab, at[GEAR_COUNT], top[GEAR_COUNT];
} Picker;

/* The rows: what can be repaired in the pouch's order, then the rest. The cursor on an equipped item that can be
   repaired (melee, bow, shield), else on the first that can: a default the player sees, never a stand-in. */
static void picker_fill(Picker *p, const RepairShelf shelf[GEAR_COUNT]) {
    *p = (Picker){0};
    int tab = -1;
    int first = -1;
    for (int k = 0; k < GEAR_COUNT; k++) {
        const RepairShelf *s = &shelf[k];
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < s->size; i++) {
                if (!s->row[i].name[0] || (s->bar[i] == BAR_NONE) == pass) {
                    continue;
                }
                if (!pass && i == s->equip) {
                    p->at[k] = p->n[k];
                    tab = tab < 0 ? k : tab;
                }
                p->slot[k][p->n[k]++] = i;
                p->able[k] += !pass;
            }
        }
        first = first < 0 && p->able[k] ? k : first;
    }
    p->tab = tab >= 0 ? tab : first >= 0 ? first : 0;
}

static int picker_slot(const Picker *p) {
    return p->n[p->tab] ? p->slot[p->tab][p->at[p->tab]] : -1;
}

/* the cursor on this item again after the list was read anew, when it is still there to repair */
static void picker_keep(Picker *p, int tab, int slot) {
    if (!p->able[tab]) {
        return; /* the default: a tab with something left */
    }
    p->tab = tab;
    p->at[tab] = 0;
    for (int i = 0; i < p->able[tab]; i++) {
        if (p->slot[tab][i] <= slot) {
            p->at[tab] = i;
        }
    }
}

/* around the ends by a press of its own; a direction kept held stops there: 1 when the cursor moved */
static int picker_move(Picker *p, int d, int held) {
    const int n = p->n[p->tab];
    const int to = p->at[p->tab] + d;
    if (n < 2 || (held && (to < 0 || to >= n))) {
        return 0;
    }
    p->at[p->tab] = (to + n) % n;
    return 1;
}

static void picker_turn(Picker *p, int d) {
    p->tab = (p->tab + d + GEAR_COUNT) % GEAR_COUNT;
}

/* the first row shown of `rows`, the cursor's in view */
static int picker_top(Picker *p, int rows) {
    int *top = &p->top[p->tab];
    const int at = p->at[p->tab];
    *top = at < *top ? at : at >= *top + rows ? at - rows + 1 : *top;
    return *top;
}

/* ---- the taken controller ---- */
enum {
    PRESS_A = 1,
    PRESS_B = 2,
    PRESS_UP = 4,
    PRESS_DOWN = 8,
    PRESS_LEFT = 16,
    PRESS_RIGHT = 32,
    PRESS_AGAIN = 64 /* with a direction: it is kept held */
};

typedef struct {
    int armed;      /* every button was let go since this window came up */
    int way;        /* the direction held */
    uint64_t since; /* when it next counts again */
} Pad;

/* The direction the buttons or the left stick give, one at a time: a button before the stick, the stick's stronger
   axis. The stick counts from half way and lets go below a third, so one held near the edge does not flutter. */
static int pad_way(uint64_t buttons, int32_t x, int32_t y, int was) {
    enum {
        FROM = 16000,
        UNTIL = 10500
    };

    if (buttons & (ZN_BUTTON_UP | ZN_BUTTON_DOWN)) {
        return buttons & ZN_BUTTON_UP ? PRESS_UP : PRESS_DOWN;
    }
    if (buttons & (ZN_BUTTON_LEFT | ZN_BUTTON_L | ZN_BUTTON_RIGHT | ZN_BUTTON_R)) {
        return buttons & (ZN_BUTTON_LEFT | ZN_BUTTON_L) ? PRESS_LEFT : PRESS_RIGHT;
    }
    const int64_t ax = x < 0 ? -(int64_t)x : x;
    const int64_t ay = y < 0 ? -(int64_t)y : y;
    const int way = ay >= ax ? (y > 0 ? PRESS_UP : PRESS_DOWN) : x > 0 ? PRESS_RIGHT : PRESS_LEFT;
    return (ay >= ax ? ay : ax) > (way == was ? UNTIL : FROM) ? way : 0;
}

/* What this frame's controller asks for. Nothing until the buttons are let go once: the A that chose the menu's entry
   must not choose the first item too. One direction at once; up and down again while they are held, a tab turns once a
   press. A tap shorter than a frame counts too. */
static int pad_ask(Pad *p, const ZNPadIn *in, uint64_t now) {
    if (!in->at || now - in->at > ZN_MS(250)) {
        p->way = 0;
        return 0;
    }
    const int held = pad_way(in->held, in->lx, in->ly, p->way);
    if (!p->armed) {
        p->armed = !(in->held & (ZN_BUTTON_A | ZN_BUTTON_B)) && !held;
        return 0;
    }
    int ask = in->pressed & ZN_BUTTON_B ? PRESS_B : in->pressed & ZN_BUTTON_A ? PRESS_A : 0;
    const int way = held ? held : pad_way(in->pressed, 0, 0, 0);
    if (way && way != p->way) {
        p->since = now + ZN_MS(400);
        ask = ask ? ask : way;
    } else if (way & (PRESS_UP | PRESS_DOWN) && now >= p->since) {
        p->since = now + ZN_MS(110);
        ask = ask ? ask : way | PRESS_AGAIN;
    }
    p->way = held;
    return ask;
}
