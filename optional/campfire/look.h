/* How the campfire's windows look: sizes, colours and words, as data. The built-in look needs no file. A player's own
   is <data>/zonai/campfire_look.txt, read when a window comes up from the event's menu and never while one is up: a
   file that is not right in every line changes nothing (the last good look stays), and the one before can be had back.
   Only looks: no button, cost, item, count or check is in here. No allocation, and nothing is written anywhere. */
#pragma once
#include "words.h"

#include <stddef.h>
#include <stdint.h>

/* name, built-in, least, most (points for a 720 high picture unless said) */
#define LOOK_NUMBERS(X)                                                                 \
    X(scale, 1, 0.7, 1.6)       /* of everything */                                     \
    X(min_scale, 0.8, 0.5, 1.2) /* a small window: narrower and fewer rows, not less */ \
    X(right, 4, 0, 60)          /* percent of the picture free at the right */          \
    X(vertical, 50, 0, 100)     /* percent: 0 top, 50 middle, 100 bottom */             \
    X(width, 440, 360, 640)                                                             \
    X(pad, 16, 8, 32)                                                                   \
    X(corner, 9, 0, 24)                                                                 \
    X(title, 17, 12, 24)                                                                \
    X(title_height, 40, 24, 60)                                                         \
    X(tab, 12.5, 9, 18)                                                                 \
    X(tab_height, 28, 20, 44)                                                           \
    X(row_height, 52, 40, 80)                                                           \
    X(row_gap, 4, 0, 16)                                                                \
    X(icon, 40, 20, 64)                                                                 \
    X(badge, 20, 10, 32)                                                                \
    X(name, 15, 10, 22)                                                                 \
    X(name_least, 11, 9, 16) /* a long name shrinks to this, then it is cut */          \
    X(note, 11.5, 9, 18)                                                                \
    X(value, 15, 10, 22)                                                                \
    X(delta, 12, 9, 18)                                                                 \
    X(value_width, 96, 72, 160)                                                         \
    X(hint, 12.5, 9, 18)                                                                \
    X(hint_height, 28, 18, 44)                                                          \
    X(foot, 12.5, 9, 18)                                                                \
    X(foot_height, 34, 22, 56)

#define LOOK_COLORS(X)                               \
    X(text, 0xFFFCC6FF)                              \
    X(dim, 0xCFCBB4E0)                               \
    X(good, 0x8CF29EFF)                              \
    X(bad, 0xFFA06BFF)                               \
    X(ground, 0x080808D6)                            \
    X(cell, 0xFFFFFF0F)                              \
    X(chosen, 0x29739EA0)                            \
    X(frame, 0xFFFCC6F2) /* around the chosen row */ \
    X(line, 0xFFFCC638)                              \
    X(equipped, 0x33B8F2FF)

#define X(name, ...) LN_##name,

enum LookNumber {
    LOOK_NUMBERS(X) LN_COUNT
};

#undef X
#define X(name, ...) LC_##name,

enum LookColor {
    LOOK_COLORS(X) LC_COUNT
};

#undef X

/* what the windows are drawn with: goes with each window's picture, so a change of look never meets a drawing */
typedef struct {
    int32_t n[LN_COUNT];  /* hundredths */
    uint32_t c[LC_COUNT]; /* 0xRRGGBBAA */
} UiLook;

enum {
    LOOK_WORDS = 64,  /* words said another way, all languages */
    LOOK_WORD = 96,   /* bytes of one, its end included */
    LOOK_FILE = 16384 /* a file's bytes at most */
};

typedef struct {
    UiLook ui;
    int words;

    struct {
        uint8_t language, word;
        char text[LOOK_WORD];
    } said[LOOK_WORDS];
} Look;

extern const UiLook look_built_in;

/* a whole file's text into out: 1, or 0 and why (out is then not to be used) */
int look_parse(const char *text, size_t n, Look *out, char *why, size_t size);
/* a look as a file's text: its bytes, 0 when there is no room */
size_t look_print(const Look *look, char *out, size_t size);

/* the file's path; the built-in look until look_opening */
void look_init(const char *path);
/* a window comes up from the menu (the game's thread; never while one is up): the file read if it is another one, a
   rollback asked for done. 1 when the look is another one now */
int look_opening(void);
const char *look_trouble(void); /* why the file as it is now is not used, "" for nothing wrong (the game's thread) */
const UiLook *look_ui(void);
const char *look_word(int language, enum Word w);
/* the socket's "campfire_look [status|show|rollback]" (any thread) */
int look_answer(const char *line, char *out, size_t size);
