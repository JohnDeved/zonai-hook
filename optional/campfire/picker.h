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

static void picker_move(Picker *p, int d) {
    const int n = p->n[p->tab];
    if (n) {
        p->at[p->tab] = (p->at[p->tab] + d + n) % n;
    }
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
    PRESS_RIGHT = 32
};

typedef struct {
    int armed;            /* every button was let go since this window came up */
    uint64_t held, since; /* the direction held, and when it next counts again */
} Pad;

/* What this frame's controller asks for. Nothing until the buttons are let go once: the A that chose the menu's entry
   must not choose the first item too. One direction at once, then again while it is held. */
static int pad_ask(Pad *p, const ZNPadIn *in, uint64_t now) {
    enum {
        STICK = 16000
    };

    const uint64_t any = ZN_BUTTON_A | ZN_BUTTON_B;
    if (!in->at || now - in->at > ZN_MS(250)) {
        p->held = 0;
        return 0;
    }
    int way = 0;
    way = in->held & ZN_BUTTON_UP || in->ly > STICK ? PRESS_UP : way;
    way = !way && (in->held & ZN_BUTTON_DOWN || in->ly < -STICK) ? PRESS_DOWN : way;
    way = !way && (in->held & (ZN_BUTTON_LEFT | ZN_BUTTON_L) || in->lx < -STICK) ? PRESS_LEFT : way;
    way = !way && (in->held & (ZN_BUTTON_RIGHT | ZN_BUTTON_R) || in->lx > STICK) ? PRESS_RIGHT : way;
    if (!p->armed) {
        p->armed = !(in->held & any) && !way;
        return 0;
    }
    int ask = in->pressed & ZN_BUTTON_B ? PRESS_B : in->pressed & ZN_BUTTON_A ? PRESS_A : 0;
    if (way && (uint64_t)way != p->held) {
        p->since = now + ZN_MS(400);
        ask |= ask ? 0 : way;
    } else if (way && now >= p->since) {
        p->since = now + ZN_MS(110);
        ask |= ask ? 0 : way;
    }
    p->held = (uint64_t)way;
    return ask;
}
