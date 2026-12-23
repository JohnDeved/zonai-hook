/* What the campfire shows over the game: a picker, a purchase preview or a result card. Plain data made on the game's
   thread (menu.c), drawn on the Mac's main thread (draw.c, overlay.m). */
#pragma once
#include "look.h"

#include <CoreGraphics/CoreGraphics.h>

enum {
    UI_ROWS = 6,
    UI_TABS = 3,
    UI_BUTTONS = 3,
    UI_TEXT = 160,
    UI_ICON = 64
};

typedef enum {
    UI_NONE,
    UI_PICKER,
    UI_PREVIEW,
    UI_RESULT
} UiKind;

typedef enum {
    TONE_PLAIN,
    TONE_GOOD,
    TONE_BAD,
    TONE_DIM
} UiTone;

typedef struct {
    char icon[UI_ICON], badge[UI_ICON];                 /* actor names of the game's icons: "" for none */
    char name[UI_TEXT], fusion[UI_TEXT], note[UI_TEXT]; /* fusion: what it is fused with; note: under the name */
    char value[48], delta[48];                          /* right: "8 → 7", and under it "−1" */
    UiTone tone;                                        /* the value's and the delta's */
    int chosen, dim, equipped;
} UiRow;

typedef struct {
    char key[8], word[UI_TEXT]; /* the controller's button, what it does here */
} UiButton;

typedef struct {
    UiKind kind;
    UiLook look;
    char title[UI_TEXT], hint[UI_TEXT]; /* hint: a line under the rows */
    UiTone tone;                        /* the title's (a result's) and the hint's */
    UiButton button[UI_BUTTONS];
    int buttons;
    char tab[UI_TABS][UI_TEXT];
    int tabs, on;
    UiRow row[UI_ROWS];
    int rows, first, total; /* a longer list: the rows first.. of total are here */
    int lines;              /* the picker's height in rows, the same on every tab */
} UiModel;

/* made to fit a game picture of this size (points): a small one gets a narrower window and fewer rows around the
   chosen one before its text gets smaller than the look's min_scale. The scale to draw it at */
double ui_fit(UiModel *m, double width, double height);
/* its size in points at scale 1 */
CGSize ui_size(const UiModel *m);
/* drawn at scale pixels a point, the icons from this folder: owned by the caller, NULL when it cannot be made */
CGImageRef ui_draw(const UiModel *m, double scale, const char *icons) CF_RETURNS_RETAINED;
/* shown in the game's window from now on, in place of the one before; NULL: gone (any thread) */
void ui_show(const UiModel *m);
/* the icons' folder (once, before the first ui_show) */
void ui_icons(const char *folder);
