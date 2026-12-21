/* Zonai Hook's API between the loader (libzonai.dylib: injected at start, never reloaded) and the mod
   libraries (mods/<lib>.c -> <lib>.dylib, each loaded, reloaded and unloaded on its own while the game runs). A
   library has ZN_MOD(...) registrations; each install uses the host's building blocks and returns 1 when that mod is
   in. ZN_ABI: a library built against another ABI is refused. ZNHost is only ever appended to. */
#pragma once
#include <os/lock.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define ZN_ABI 3 /* 3: Zonai Hook (2: the same table as totk-homebrew's hb_ names) */

typedef struct {
    uint64_t x[8];
    uint8_t q[8][16];
} ZNArgs; /* a function's arguments as it was entered (a postfix's) */

typedef struct {
    uint64_t x[31], sp, nzcv, skip;
    uint8_t q[32][16];
    uint64_t cont, args;
} ZNContext; /* a hook's registers. skip: ZN_SKIP not the instruction, ZN_RETURN (a prefix) back to the caller with x0 /
                q0 as set. A postfix's: the return registers, x30 the caller, args its ZNArgs * */

enum {
    ZN_RUN,    /* the instruction runs (the default) */
    ZN_SKIP,   /* not the instruction: on after it */
    ZN_RETURN, /* at a function's start: it is not run, the caller gets x0 / q0 */
};

typedef struct {
    int64_t sampling;
    uint64_t buttons;
    int32_t lx, ly, rx, ry;
    uint32_t attributes, pad;
} ZNNpad; /* the game's controller state */

typedef struct {
    const void *id;
    int touchpad;
    float left, right;
} ZNPad; /* a controller at the 120 Hz tick; touchpad: 1 on a tap's tick */

enum {
    ZN_BUTTON_A = 1 << 0, /* ZNNpad.buttons: nn::hid::NpadButton's bits */
    ZN_BUTTON_B = 1 << 1,
    ZN_BUTTON_X = 1 << 2,
    ZN_BUTTON_Y = 1 << 3,
    ZN_BUTTON_STICK_L = 1 << 4,
    ZN_BUTTON_STICK_R = 1 << 5,
    ZN_BUTTON_L = 1 << 6,
    ZN_BUTTON_R = 1 << 7,
    ZN_BUTTON_ZL = 1 << 8,
    ZN_BUTTON_ZR = 1 << 9,
    ZN_BUTTON_PLUS = 1 << 10,
    ZN_BUTTON_MINUS = 1 << 11,
    ZN_BUTTON_LEFT = 1 << 12,
    ZN_BUTTON_UP = 1 << 13,
    ZN_BUTTON_RIGHT = 1 << 14,
    ZN_BUTTON_DOWN = 1 << 15,
    ZN_SETTINGS_TOUCHPAD = 16, /* upstream("runtime_gamepad_settings_button")()'s answer for the touchpad */
};

enum {
    ZN_PROMPT_PLAYSTATION = 3, /* on_prompt's device: a PlayStation pad's button prompts */
    ZN_VR_CAM_GAMEPLAY = 8,    /* upstream("g_vr_cam") + this: the gameplay camera (an _Atomic uint64_t; 0: none yet) */
};

enum {
    ZN_KEY_A = 0x00, /* on_key's codes: the Mac's virtual key codes (Carbon's kVK_ANSI_... and kVK_...) */
    ZN_KEY_S = 0x01,
    ZN_KEY_D = 0x02,
    ZN_KEY_F = 0x03,
    ZN_KEY_H = 0x04,
    ZN_KEY_G = 0x05,
    ZN_KEY_Z = 0x06,
    ZN_KEY_X = 0x07,
    ZN_KEY_C = 0x08,
    ZN_KEY_V = 0x09,
    ZN_KEY_B = 0x0b,
    ZN_KEY_Q = 0x0c,
    ZN_KEY_W = 0x0d,
    ZN_KEY_E = 0x0e,
    ZN_KEY_R = 0x0f,
    ZN_KEY_Y = 0x10,
    ZN_KEY_T = 0x11,
    ZN_KEY_DIGIT_1 = 0x12,
    ZN_KEY_DIGIT_2 = 0x13,
    ZN_KEY_DIGIT_3 = 0x14,
    ZN_KEY_DIGIT_4 = 0x15,
    ZN_KEY_DIGIT_6 = 0x16,
    ZN_KEY_DIGIT_5 = 0x17,
    ZN_KEY_DIGIT_9 = 0x19,
    ZN_KEY_DIGIT_7 = 0x1a,
    ZN_KEY_DIGIT_8 = 0x1c,
    ZN_KEY_DIGIT_0 = 0x1d,
    ZN_KEY_O = 0x1f,
    ZN_KEY_U = 0x20,
    ZN_KEY_I = 0x22,
    ZN_KEY_P = 0x23,
    ZN_KEY_RETURN = 0x24,
    ZN_KEY_L = 0x25,
    ZN_KEY_J = 0x26,
    ZN_KEY_K = 0x28,
    ZN_KEY_N = 0x2d,
    ZN_KEY_M = 0x2e,
    ZN_KEY_TAB = 0x30,
    ZN_KEY_SPACE = 0x31,
    ZN_KEY_DELETE = 0x33,
    ZN_KEY_ESCAPE = 0x35,
    ZN_KEY_F5 = 0x60,
    ZN_KEY_F6 = 0x61,
    ZN_KEY_F7 = 0x62,
    ZN_KEY_F3 = 0x63,
    ZN_KEY_F8 = 0x64,
    ZN_KEY_F9 = 0x65,
    ZN_KEY_F11 = 0x67,
    ZN_KEY_F10 = 0x6d,
    ZN_KEY_F12 = 0x6f,
    ZN_KEY_F4 = 0x76,
    ZN_KEY_F2 = 0x78,
    ZN_KEY_F1 = 0x7a,
    ZN_KEY_LEFT = 0x7b,
    ZN_KEY_RIGHT = 0x7c,
    ZN_KEY_DOWN = 0x7d,
    ZN_KEY_UP = 0x7e,
};

enum {
    ZN_NZCV_V = 1 << 28, /* ZNContext.nzcv's flags */
    ZN_NZCV_C = 1 << 29,
    ZN_NZCV_Z = 1 << 30,
    ZN_NZCV_N = (int)(1U << 31),
};

#define ZN_NOP 0xd503201fU /* an ARM64 nop (h->patch) */

typedef struct {
    uint64_t held, pressed; /* the buttons held now, those pressed since the last pad_read */
    int32_t lx, ly, rx, ry; /* the sticks */
    uint64_t at;            /* when the controller was last read (zn_now_ns) */
} ZNPadIn;                  /* the taken controller (take_pad, pad_read) */

enum {
    ZN_INPUT_KEY0 = 1, /* the Mac's key 0 */
    ZN_INPUT_TOUCHPAD, /* a DualSense / DualShock touchpad tap */
};

typedef struct {
    uint64_t held, pressed; /* the buttons held now, those pressed since the last read */
    int32_t lx, ly, rx, ry; /* the sticks */
    uint64_t at;            /* when the game last read the controller (zn_now_ns) */
    float lt, rt;           /* the analog triggers, 0..1: a Mac controller's at the 120 Hz tick (0 without one) */
    uint64_t triggers_at;   /* when they were last read (zn_now_ns; 0: never) */
} ZNPadNow; /* pad_now: the taken controller with its analog triggers (a newer loader may add fields at the end) */

enum {
    ZN_TOGGLE_KEY0 = 1 << 0,     /* on_toggle's inputs: key 0 */
    ZN_TOGGLE_TOUCHPAD = 1 << 1, /* a touchpad tap */
};

enum {
    ZN_ON_GAME, /* delay: on the game's main thread (at a frame) */
    ZN_ON_MAC,  /* on the Mac's main thread */
};

enum {
    ZN_DIR_ZONAI,      /* <data>/zonai (data_path's; a scripted session's own folder in one) */
    ZN_DIR_DATA,       /* <data>: beside controls.txt */
    ZN_DIR_USER,       /* the user's ~/Library/Application Support/MacNativeGames/TOTK (also in a session) */
    ZN_DIR_PROFILE,    /* the game's profile (TOTK_PROFILE_DIR, or the user's profile) */
    ZN_DIR_ROMFS_MODS, /* the romfs mods (TOTK_ROMFS_MODS): 0 when none */
};

typedef void (*ZNSlope)(void *trigger, float start, float end, float lo, float hi);

typedef struct {
    float x, y;
    uint32_t rgb;
} ZNMark;

 /* a mark over the game picture (marks): a dot or a polygon, its points in the game's UI (1920 x 1080, 0, 0 its centre,
   y up, as its layouts place panes), its colours 0xRRGGBBAA (alpha 0: none) */
typedef struct {
    uint32_t fill, line;   /* the dot's or the polygon's inside, its outline */
    float size;            /* a dot's diameter, an outline's width, in UI units */
    uint16_t first, count; /* its points in the set's xy (x, y pairs): 1 a dot, 3 or more a polygon */
} ZNShapeMark;

/* a library's marks at one time (marks) */
typedef struct {
    const ZNShapeMark *marks;
    const float *xy; /* the marks' points, x, y pairs */
    int n, points;
    float clip[4]; /* x, y (its centre), width, height in the UI: the marks cut to it (width 0: the whole picture) */
    float alpha;   /* all of them, 0..1 (the game's own panes' fade) */
} ZNMarkSet;

typedef struct ZNHost {
    size_t size;                    /* the loader's sizeof(ZNHost): ZN_HAS(h, member) compares with it */
    int abi;                        /* the loader's ZN_ABI */
    uint8_t *main;                  /* where the game's main is mapped: main+off is h->main + off (AT(h, off)) */
    uint32_t (*word)(uint64_t off); /* main's word now */
    int (*expect)(uint64_t off, uint32_t want); /* 1.4.3's own word there, not another library's (else a log line) */
    uint64_t (*space)(size_t bytes);            /* veneer space within a branch of all of main */
    void (*put)(uint64_t at, const void *bytes, size_t n);    /* into it (this mod's own space only) */
    void (*patch)(uint64_t off, const void *bytes, size_t n); /* into main (4 or 8 bytes, aligned), at the commit */
    int (*jump)(uint64_t site, uint64_t to);                  /* a branch from main+site, when it reaches */
    int (*hook)(
        uint64_t site,
        void (*fn)(ZNContext *)
    ); /* fn before the instruction at main+site (with other mods' there) */
    void *(*replace)(
        uint64_t func,
        const void *with
    );                                           /* a game function replaced; returns its original (the next mod's) */
    void *(*keep)(const char *key, size_t size); /* zeroed memory kept across reloads (same key and size) */
    uint32_t *(*sw)(const char *key);            /* a switch: 1 when it and its parent are on */
    const double *(*value)(
        const char *key,
        const char *title,
        double lo,
        double hi,
        double fallback
    );                                                  /* a live number (menu, panel) */
    int (*read)(uint64_t address, void *out, size_t n); /* fault-safe */
    void *(*upstream)(const char *name); /* an exported function of upstream's runtime by its name, or NULL */
    /* a line in the log (<data>/zonai/zonai.log and stderr), any thread: ZN_LOG puts the library's name first */
    void (*log)(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
    int (*game_input)(void);                                 /* the game has the input (no settings panel) */
    void (*on_pad)(void (*fn)(int style, int n, ZNNpad *o)); /* each time the game reads its controller */
    void (*on_key)(void (*fn)(int code));                    /* a Mac key down (main thread) */
    void (*on_tick)(void (*fn)(const ZNPad *pads, int n));   /* 120 Hz with the controllers (main thread) */
    void (*on_prompt)(int (*fn)(int device, unsigned cp));   /* -1 upstream draws; 0 the font's own glyph */
    void (*on_slope)(int (*fn)(void *trigger, float s, float e, float lo, float hi, ZNSlope original)); /* 1 handled */
    void (*on_trigger_off)(void (*fn)(void *trigger)); /* a DualSense trigger's effect turned off by the game */
    /* a line of the command file (or the socket's) the loader does not take itself, on the command thread */
    void (*on_command)(void (*fn)(const char *line));
    void (*note)(const char *text, int bad); /* a line over the game picture (and in the log); check size first */
    /* fn before the function at main+func: it may change the arguments (x0..x7, q0..q7), or return at once (skip =
       ZN_RETURN, x0 / q0 the result); other mods' prefixes there run in their order */
    int (*prefix)(uint64_t func, void (*fn)(ZNContext *));
    /* fn when the function at main+func returns: x0 / q0 its result (changeable), args its arguments (ZNArgs *) */
    int (*postfix)(uint64_t func, void (*fn)(ZNContext *));
    /* fn after the instruction at main+site (before the next one; after a bl: once the call returns) */
    int (*after)(uint64_t site, void (*fn)(ZNContext *));
    /* ---- services: libraries for each other, the game's own thread, names ---- */
    /* fn(arg) on the game's main thread at its next frame (between the frame's draw and calc, where the game runs
       nothing else of its own), from any thread at any time: 0 when the queue (256) is full. Queued work runs in
       order, 2 ms a frame at most; a library's is dropped when it is reloaded or unloaded before it ran. */
    int (*on_game_thread)(void (*fn)(void *arg), void *arg);
    /* fn once a frame on the game's main thread, before the queued work (the same place) */
    void (*on_frame)(void (*fn)(void));
    /* a surface: other libraries call this one's functions through it. table: size / 8 function pointers (64 at
       most; a later version only appends). Its entries are swapped in place at this library's reload; once it is out
       they all return 0 */
    int (*provide)(const char *name, int version, const void *table, size_t size);
    /* a surface's table, stable for good (valid before its provider is in and after it is out: then its entries
       return 0); any thread. NULL: the name is too long, or 32 surfaces are in use */
    const void *(*use)(const char *name, int version);
    /* fn for each emit of the event: on the emitting thread, with its data */
    void (*on_event)(const char *name, void (*fn)(const char *name, const void *data, size_t n));
    void (*emit)(const char *name, const void *data, size_t n); /* any thread */
    /* developer-socket requests whose first word is `word` (tools/zn <word> ...), on the socket's thread: fn writes
       its answer into out (n bytes, NUL-terminated) and returns 1, or 0 for an "error: <out>" answer */
    void (*on_request)(const char *word, int (*fn)(const char *line, char *out, size_t n));
    /* main+off of a name in the mapping (<data>/zonai/names.txt, from data/names.txt with each entry's word),
       its word checked against main's now: 0 (and a log line) when the name is unknown or its word changed */
    uint64_t (*sym)(const char *name);
    /* main+off of the only match of a byte pattern (memory order, ?? any: "08 80 40 f9 ?? ?? ?? b4") in main's
       code: 0 for none or several (a log line says which) */
    uint64_t (*find)(const char *pattern);
    /* <data>/zonai/<file> into out (a scripted session's own folder in one): libraries' files go there */
    void (*data_path)(const char *file, char *out, size_t n);
    /* a loader command (as in commands.txt: "reload! <path>", "set <key> 0"...) for the command thread, run later: a
       library can have itself installed again (its scripts changed) */
    void (*post)(const char *line);
    /* ---- the controller, inputs, folders, kept memory ---- */
    /* the controller taken from the game (on: the game gets one at rest; buttons held as it is given back stay away
       from the game until let go), or given back: 1. key: a string literal of the taking library's (ZN_LIB: its
       name), which also tells the loader whose take it is (a library gone: its take ends) */
    int (*take_pad)(const char *key, int on);
    int (*pad_read)(const char *key, ZNPadIn *out); /* the taken controller: 1 while the take is on */
    void (*hold_back)(uint64_t buttons);            /* these buttons kept from the game until each one is let go */
    /* ZN_INPUT_KEY0, ZN_INPUT_TOUCHPAD: 1 when the game has the input and the player's layouts (keyboard.txt,
       controls.txt) do not use it (the touchpad: nor is it the settings button) */
    int (*input_free)(int input);
    int (*path)(int root, const char *file, char *out, size_t n);  /* ZN_DIR_<root>/file: 1 when the folder is known */
    void *(*keep_fresh)(const char *key, size_t size, int *fresh); /* keep's memory; *fresh 1 when it was just made */
    /* a switch of the library's own beside its mods: a row under it in the panel the player turns on and off (saved in
       zonai-mods.txt), its parent the library's first mod's switch; only while a mod installs (8 a library at most).
       Its slot, as sw gives it (scripts' game.switch) */
    uint32_t *(*add_switch)(const char *key, const char *title);
    /* n bytes written at an address, fault-safe (the kernel's write): 1, or 0 where the memory is not writable (main's
       code: patch it with patch) or not mapped; any thread */
    int (*write)(uint64_t address, const void *bytes, size_t n);
    /* 1 when a PlayStation glyph (a codepoint of the button font) names the same pad buttons as with the default
       layout: the player's controls.txt does not move them (on_prompt's ps_prompts) */
    int (*glyph_default)(unsigned cp);
    /* the taken controller as pad_read has it, with the analog triggers; n: sizeof(ZNPadNow) as the library knows it.
       1 while the take is on */
    int (*pad_now)(const char *key, ZNPadNow *out, size_t n);
    /* fn(input) on key 0 (ZN_TOGGLE_KEY0) or a touchpad tap (ZN_TOGGLE_TOUCHPAD), each only while input_free says the
       input is free, and on the command line command (NULL: none; input 0). On the thread the input came on (a key or
       a tap: the Mac's main thread; the command: the command thread): keep it to setting state */
    void (*on_toggle)(int inputs, const char *command, void (*fn)(int input));
    /* fn(arg) once ns have passed: on the game's main thread at the first frame after (ZN_ON_GAME), or on the Mac's
       (ZN_ON_MAC); dropped when its library is reloaded or unloaded. Its id, 0 when 64 wait already */
    int (*delay)(uint64_t ns, int where, void (*fn)(void *arg), void *arg);
    int (*cancel_delay)(int id); /* 1 when it had not run */
    /* a row of the HUD, a box of rows over the game's bottom left (16 for all): key's row set from spec, a JSON object
       {"label", "value" (0..1: a bar), "text", "color" ("#rrggbb", green, red, yellow, blue, white)}, or taken out
       (spec NULL or ""; key NULL: all of owner's). owner: a string literal of the library's (ZN_LIB): its rows go
       with it. Any thread (drawn on the Mac's) */
    void (*hud)(const char *owner, const char *key, const char *spec);
    /* marks over the game picture (the SDK's map shapes): owner's marks all replaced by the set's (NULL or none: no
       marks), in the game's UI fitted to the window as the picture is (the UI's 16:9 in it, centred), without
       animation. owner: a string literal of the library's (ZN_LIB): its marks go with it. Any thread (drawn on the
       Mac's main thread at its next turn) */
    void (*marks)(const char *owner, const ZNMark *marks, int n);
    void (*shape_marks)(const char *owner, const ZNMarkSet *set);
} ZNHost;

typedef struct {
    int order;
    const char *key, *title, *section, *parent;
    int (*install)(const ZNHost *h);
} ZNMod;

/* this library's host (lib/module.c): set by MOD before an install runs, the helpers below use it */
extern const ZNHost *zn_host;

#define ZN_MOD(name, order, key, title, sect, parent)                                \
    static int name##_body(__attribute__((unused)) const ZNHost *h);                 \
    static int name##_install(const ZNHost *h) {                                     \
        zn_host = h;                                                                 \
        return name##_body(h);                                                       \
    }                                                                                \
    __attribute__((used, section("__DATA,zn_mods"))) static const ZNMod name##_mod = \
        {order, key, title, sect, parent, name##_install};                           \
    static int name##_body(__attribute__((unused)) const ZNHost *h)
/* A library's exports (lib/module.c, and ZN_STOP): its ABI, its registrations, its optional landing. */
extern const int zn_abi;
const ZNMod *zn_module(int *n);
int zn_stop(void);
void zn_save(void);
/* A library's optional landing before it is unloaded: called until it returns 1 (up to a second). */
#define ZN_STOP __attribute__((visibility("default"))) int zn_stop(void)
/* A library's optional last word before its running generation is replaced (a reload, installed again; not an
   unload: ZN_STOP): what the next generation needs put in kept memory (h->keep). On the command thread, once. */
#define ZN_SAVE __attribute__((visibility("default"))) void zn_save(void)

/* ---- helpers for the libraries (header only; zn_host) ---- */
#ifndef ZN_LIB
#define ZN_LIB "zonai" /* the Makefile passes each library's name */
#endif
/* a line in the log, after the library's name: ZN_LOG("%d fused", n) */
#define ZN_LOG(...) zn_host->log(ZN_LIB ": " __VA_ARGS__)
/* the loader has an appended call (a library built for a newer loader than the one running checks first) */
#define ZN_HAS(h, member) ((h)->size > offsetof(ZNHost, member))
#define ZN_MS(n)          ((uint64_t)(n) * 1000000ULL)
#define ZN_S(n)           ((uint64_t)(n) * 1000000000ULL)

/* a note over the game picture (and in the log), formatted: ZN_NOTE(1, "needs %d", n) (bad: 1 a warning) */
#define ZN_NOTE(bad, ...) zn_note((bad), __VA_ARGS__)

__attribute__((format(printf, 2, 3))) static inline void zn_note(int bad, const char *fmt, ...) {
    char text[256];
    va_list ap = NULL;
    va_start(ap, fmt);
    (void)vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (ZN_HAS(zn_host, note)) {
        zn_host->note(text, bad);
    }
}

static inline uint64_t zn_now_ns(void) {
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((uint64_t)ts.tv_sec * 1000000000ULL) + (uint64_t)ts.tv_nsec;
}

/* 1 at most once each ns (its time in last), for one caller even when threads ask at once */
static inline int zn_every(_Atomic uint64_t *last, uint64_t ns) {
    const uint64_t now = zn_now_ns();
    uint64_t was = atomic_load(last);
    return now - was >= ns && atomic_compare_exchange_strong(last, &was, now);
}

/* a float's bits and back (atomics hold the bits) */
static inline uint32_t zn_f32_bits(float f) {
    uint32_t u = 0;
    memcpy(&u, &f, sizeof u);
    return u;
}

static inline float zn_bits_f32(uint32_t u) {
    float f = 0;
    memcpy(&f, &u, sizeof f);
    return f;
}

/* a hook's vector register r as its float (s) or double (d); a set writes it as the scalar instruction does (the rest
   of the register zeroed) */
static inline float zn_q_f(const ZNContext *c, int r) {
    float v = 0;
    memcpy(&v, c->q[r], sizeof v);
    return v;
}

static inline double zn_q_d(const ZNContext *c, int r) {
    double v = 0;
    memcpy(&v, c->q[r], sizeof v);
    return v;
}

static inline void zn_set_q_f(ZNContext *c, int r, float v) {
    memset(c->q[r], 0, sizeof c->q[r]);
    memcpy(c->q[r], &v, sizeof v);
}

static inline void zn_set_q_d(ZNContext *c, int r, double v) {
    memset(c->q[r], 0, sizeof c->q[r]);
    memcpy(c->q[r], &v, sizeof v);
}

/* ZN_LOCKED(&m) { ... }: the block under the lock, a pthread_mutex_t or an os_unfair_lock (a return or break in it
   unlocks too) */
typedef struct {
    void *lock; /* NULL: let go */
    int unfair;
} ZNHeld;

static inline ZNHeld zn_hold_mutex(pthread_mutex_t *m) {
    pthread_mutex_lock(m);
    return (ZNHeld){m, 0};
}

static inline ZNHeld zn_hold_unfair(os_unfair_lock *l) {
    os_unfair_lock_lock(l);
    return (ZNHeld){l, 1};
}

static inline void zn_let_go(ZNHeld *held) {
    if (held->lock && held->unfair) {
        os_unfair_lock_unlock((os_unfair_lock *)held->lock);
    } else if (held->lock) {
        pthread_mutex_unlock((pthread_mutex_t *)held->lock);
    }
    held->lock = NULL;
}

#define ZN_LOCKED(m)                                                                               \
    for (ZNHeld zn_held_ __attribute__((cleanup(zn_let_go))) =                                     \
             _Generic((m), pthread_mutex_t *: zn_hold_mutex, os_unfair_lock *: zn_hold_unfair)(m); \
         zn_held_.lock != NULL;                                                                    \
         zn_let_go(&zn_held_))

/* Places in the game by name (data/names.txt). LIST(X, F): X(name) a place (var.at.name: its main+ offset),
   F(name, ret, params) a function there (var.at.name too, and var.name to call). ZN_PLACES(var, LIST) declares them
   and var_resolve(), which looks each up (h->sym, its word checked) and logs the missing ones (0 and NULL): 1 when
   all are there.
     #define PLACES(X, F) X(g_pouch_mgr) F(pouch_use, uint64_t, (void *mgr, int index, int category))
     ZN_PLACES(game, PLACES)   ...   if (!game_resolve()) return 0;   game.pouch_use(mgr, 3, 5);   game.at.pouch_use */
#define ZN_PLACE_AT_X(name)              uint64_t name;
#define ZN_PLACE_AT_F(name, ret, params) uint64_t name;
#define ZN_PLACE_FN_X(name)
#define ZN_PLACE_FN_F(name, ret, params)   ret(*name) params; /* NOLINT(bugprone-macro-parentheses) */
#define ZN_PLACE_NAME_X(name)              #name,
#define ZN_PLACE_NAME_F(name, ret, params) #name,
#define ZN_PLACE_SET_X(name)
#define ZN_PLACE_SET_F(name, ret, params) /* NOLINTNEXTLINE(bugprone-macro-parentheses) */ \
    p->name = (ret(*) params)zn_place_fn(p->at.name);
#define ZN_PLACE_ONE_X(name)              +1 /* NOLINT(bugprone-macro-parentheses): a term of a count */
#define ZN_PLACE_ONE_F(name, ret, params) +1 /* NOLINT(bugprone-macro-parentheses): the same */
#define ZN_PLACES(var, LIST)                                                          \
    static struct {                                                                   \
        union {                                                                       \
            struct {                                                                  \
                LIST(ZN_PLACE_AT_X, ZN_PLACE_AT_F)                                    \
            } at;                                                                     \
            uint64_t offsets[0 LIST(ZN_PLACE_ONE_X, ZN_PLACE_ONE_F)];                 \
        };                                                                            \
        LIST(ZN_PLACE_FN_X, ZN_PLACE_FN_F)                                            \
    }(var);                                                                           \
    static int var##_resolve(void) {                                                  \
        static const char *const names[] = {LIST(ZN_PLACE_NAME_X, ZN_PLACE_NAME_F)};  \
        __typeof__(var) *p = &(var);                                                  \
        const int ok = zn_resolve(names, p->offsets, sizeof names / sizeof names[0]); \
        LIST(ZN_PLACE_SET_X, ZN_PLACE_SET_F)                                          \
        return ok;                                                                    \
    }

/* a function's address at main+off (0: none) */
static inline uintptr_t zn_place_fn(uint64_t off) {
    return off ? (uintptr_t)zn_host->main + (uintptr_t)off : 0;
}

/* the game's function at main+off (a known place's: not 0) as a function pointer type:
   ZN_FN(void (*)(void *, int), at)(obj, 3) */
#define ZN_FN(type, off) ((type)(uintptr_t)AT(zn_host, off)) /* NOLINT(bugprone-macro-parentheses): a type */

/* each name's main+ offset into at[i]: 1 when every one is there (the missing ones logged) */
static inline int zn_resolve(const char *const *names, uint64_t *at, size_t n) {
    int ok = 1;
    for (size_t i = 0; i < n; i++) {
        at[i] = zn_host->sym(names[i]);
        if (!at[i]) {
            ZN_LOG("no place %s (data/names.txt; or the game's word there is not 1.4.3's)", names[i]);
            ok = 0;
        }
    }
    return ok;
}

/* A library's sites, installed by name in one go: zn_sites(SITES, sizeof SITES / sizeof SITES[0]) is 1 when every one
   is in (each missing place logged). ZN_REPLACE's original is where the original (the next library's) goes. A site
   marked ZN_OPTIONAL (ZN_HOOK(at, f, ZN_OPTIONAL)) may be missing: logged and left out, the rest still in. */
typedef enum {
    ZN_SITE_HOOK,
    ZN_SITE_AFTER,
    ZN_SITE_PREFIX,
    ZN_SITE_POSTFIX,
    ZN_SITE_REPLACE,
    ZN_SITE_PATCH,
} ZNSiteKind;

typedef struct {
    const char *place;
    void (*fn)(ZNContext *);
    const void *with; /* ZN_REPLACE: the replacement */
    void *original;   /* ZN_REPLACE: a function pointer's address */
    ZNSiteKind kind;
    uint32_t word; /* ZN_PATCH: the word */
    int optional;  /* ZN_OPTIONAL: missing, it is left out */
} ZNSite;

#define ZN_OPTIONAL            .optional = 1
#define ZN_HOOK(at, f, ...)    {.place = (at), .fn = (f), .kind = ZN_SITE_HOOK, __VA_ARGS__}
#define ZN_AFTER(at, f, ...)   {.place = (at), .fn = (f), .kind = ZN_SITE_AFTER, __VA_ARGS__}
#define ZN_PREFIX(at, f, ...)  {.place = (at), .fn = (f), .kind = ZN_SITE_PREFIX, __VA_ARGS__}
#define ZN_POSTFIX(at, f, ...) {.place = (at), .fn = (f), .kind = ZN_SITE_POSTFIX, __VA_ARGS__}
#define ZN_REPLACE(at, w, o, ...) \
    {.place = (at), .with = (const void *)(w), .original = (void *)(o), .kind = ZN_SITE_REPLACE, __VA_ARGS__}
#define ZN_PATCH(at, w, ...) {.place = (at), .kind = ZN_SITE_PATCH, .word = (w), __VA_ARGS__}

static inline int zn_site(const ZNSite *s, uint64_t at) {
    switch (s->kind) {
        case ZN_SITE_HOOK:
            return zn_host->hook(at, s->fn);
        case ZN_SITE_AFTER:
            return zn_host->after(at, s->fn);
        case ZN_SITE_PREFIX:
            return zn_host->prefix(at, s->fn);
        case ZN_SITE_POSTFIX:
            return zn_host->postfix(at, s->fn);
        case ZN_SITE_REPLACE: {
            void *orig = zn_host->replace(at, s->with);
            memcpy(s->original, (const void *)&orig, sizeof orig);
            return orig != NULL;
        }
        default:
            zn_host->patch(at, &s->word, 4);
            return 1;
    }
}

static inline int zn_sites(const ZNSite *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const uint64_t at = zn_host->sym(s[i].place);
        const char *left = s[i].optional ? ": left out" : "";
        if (!at) {
            ZN_LOG("no place %s (data/names.txt; or the game's word there is not 1.4.3's)%s", s[i].place, left);
        } else if (!zn_site(&s[i], at)) {
            ZN_LOG("%s: not installed%s", s[i].place, left);
        } else {
            continue;
        }
        if (!s[i].optional) {
            return 0;
        }
    }
    return 1;
}

/* a sites table (a static array) installed: ZN_SITES(SITES) */
#define ZN_SITES(table) zn_sites((table), sizeof(table) / sizeof((table)[0]))

/* A64 encodings with absolute addresses (veneer space is within reach of every site in main). */
#define AT(h, off) ((uint64_t)(uintptr_t)(h)->main + (off))

static inline uint32_t a64_b(uint64_t at, uint64_t to) {
    return 0x14000000U | ((uint32_t)((int64_t)(to - at) >> 2) & 0x3ffffffU);
}

static inline uint32_t a64_o19(uint64_t at, uint64_t to) {
    return ((uint32_t)((int64_t)(to - at) >> 2) & 0x7ffffU) << 5;
}

static inline uint32_t a64_ldr_lit(uint64_t at, uint64_t lit, unsigned x) {
    return 0x58000000U | a64_o19(at, lit) | x;
}

static inline uint32_t a64_cbz(uint64_t at, uint64_t to, unsigned w) {
    return 0x34000000U | a64_o19(at, to) | w;
}

static inline uint32_t a64_bcond(uint64_t at, uint64_t to, unsigned c) {
    return 0x54000000U | a64_o19(at, to) | c;
}

static inline uint32_t a64_tbz(uint64_t at, uint64_t to, unsigned bit, unsigned w, int nz) {
    return (nz ? 0x37000000U : 0x36000000U) | bit << 19 | ((uint32_t)((int64_t)(to - at) >> 2) & 0x3fffU) << 5 | w;
}

static inline void a64_lit(uint32_t *w, unsigned word, const void *p) {
    const uint64_t a = (uint64_t)(uintptr_t)p;
    memcpy(&w[word], &a, 8);
}
