/* What the campfire shows over the game: a picker, a purchase preview or a result card. Plain data made on the game's
   thread (menu.c), drawn on the Mac's main thread (draw.c, overlay.m). */
#pragma once
#include <CoreGraphics/CoreGraphics.h>

enum {
    UI_ROWS = 6,
    UI_TABS = 3,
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
    char icon[UI_ICON], badge[UI_ICON]; /* actor names of the game's icons (<data>/zonai/icons): "" for none */
    char name[UI_TEXT], note[UI_TEXT];  /* the note: under the name */
    char value[48], delta[24];          /* right: "8 → 7", and under it "-1" */
    UiTone tone;                        /* the value's and the delta's */
    int chosen, dim, equipped;
} UiRow;

typedef struct {
    UiKind kind;
    char title[UI_TEXT], hint[UI_TEXT], foot[UI_TEXT]; /* hint: a line under the rows; foot: the buttons */
    UiTone tone;                                       /* the title's and the hint's */
    char tab[UI_TABS][UI_TEXT];
    int tabs, on;
    UiRow row[UI_ROWS];
    int rows, first, total; /* a longer list: the rows first.. of total are here */
} UiModel;

/* its size in points for a 720 points high game picture */
CGSize ui_size(const UiModel *m);
/* drawn at scale pixels a point, the icons from this folder: owned by the caller, NULL when it cannot be made */
CGImageRef ui_draw(const UiModel *m, double scale, const char *icons) CF_RETURNS_RETAINED;
/* shown in the game's window from now on, in place of the one before; NULL: gone (any thread) */
void ui_show(const UiModel *m);
/* the icons' folder (once, before the first ui_show) */
void ui_icons(const char *folder);
