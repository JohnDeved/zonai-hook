# The host API (`<zonai/zonai.h>`)

<!-- Made by tools/gen/reference.py from include/zonai/zonai.h: edit that, then make docs. -->

Every mod library gets the loader's table, `ZNHost`, in its install (`ZN_MOD`'s `h`, and `zn_host` for
the helpers). The table is only ever appended to: `ZN_HAS(h, member)` tells whether the running loader has
a call.
How to use them: [getting started](getting-started.md), [patching](patching.md), [services](services.md).

## ZNHost

| Member | Declaration | What it does |
| --- | --- | --- |
| `size` | `size_t size;` | the loader's sizeof(ZNHost): ZN_HAS(h, member) compares with it |
| `abi` | `int abi;` | the loader's ZN_ABI |
| `main` | `uint8_t *main;` | where the game's main is mapped: main+off is h->main + off (AT(h, off)) |
| `word` | `uint32_t (*word)(uint64_t off);` | main's word now |
| `expect` | `int (*expect)(uint64_t off, uint32_t want);` | 1.4.3's own word there, not another library's (else a log line) |
| `space` | `uint64_t (*space)(size_t bytes);` | veneer space within a branch of all of main |
| `put` | `void (*put)(uint64_t at, const void *bytes, size_t n);` | into it (this mod's own space only) |
| `patch` | `void (*patch)(uint64_t off, const void *bytes, size_t n);` | into main (4 or 8 bytes, aligned), at the commit |
| `jump` | `int (*jump)(uint64_t site, uint64_t to);` | a branch from main+site, when it reaches |
| `hook` | `int (*hook)(uint64_t site, void (*fn)(ZNContext *));` | fn before the instruction at main+site (with other mods' there) |
| `replace` | `void *(*replace)(uint64_t func, const void *with);` | a game function replaced; returns its original (the next mod's) |
| `keep` | `void *(*keep)(const char *key, size_t size);` | zeroed memory kept across reloads (same key and size) |
| `sw` | `uint32_t *(*sw)(const char *key);` | a switch: 1 when it and its parent are on |
| `value` | `const double *(*value)(const char *key, const char *title, double lo, double hi, double fallback);` | a live number (menu, panel) |
| `read` | `int (*read)(uint64_t address, void *out, size_t n);` | fault-safe |
| `upstream` | `void *(*upstream)(const char *name);` | an exported function of upstream's runtime by its name, or NULL |
| `log` | `void (*log)(const char *fmt, ...) __attribute__((format(printf, 1, 2)));` | a line in the log (<data>/zonai/zonai.log and stderr), any thread: ZN_LOG puts the library's name first |
| `game_input` | `int (*game_input)(void);` | the game has the input (no settings panel) |
| `on_pad` | `void (*on_pad)(void (*fn)(int style, int n, ZNNpad *o));` | each time the game reads its controller |
| `on_key` | `void (*on_key)(void (*fn)(int code));` | a Mac key down (main thread) |
| `on_tick` | `void (*on_tick)(void (*fn)(const ZNPad *pads, int n));` | 120 Hz with the controllers (main thread) |
| `on_prompt` | `void (*on_prompt)(int (*fn)(int device, unsigned cp));` | -1 upstream draws; 0 the font's own glyph |
| `on_slope` | `void (*on_slope)(int (*fn)(void *trigger, float s, float e, float lo, float hi, ZNSlope original));` | 1 handled |
| `on_trigger_off` | `void (*on_trigger_off)(void (*fn)(void *trigger));` | a DualSense trigger's effect turned off by the game |
| `on_command` | `void (*on_command)(void (*fn)(const char *line));` | a line of the command file (or the socket's) the loader does not take itself, on the command thread |
| `note` | `void (*note)(const char *text, int bad);` | a line over the game picture (and in the log); check size first |
| `prefix` | `int (*prefix)(uint64_t func, void (*fn)(ZNContext *));` | fn before the function at main+func: it may change the arguments (x0..x7, q0..q7), or return at once (skip = ZN_RETURN, x0 / q0 the result); other mods' prefixes there run in their order |
| `postfix` | `int (*postfix)(uint64_t func, void (*fn)(ZNContext *));` | fn when the function at main+func returns: x0 / q0 its result (changeable), args its arguments (ZNArgs *) |
| `after` | `int (*after)(uint64_t site, void (*fn)(ZNContext *));` | fn after the instruction at main+site (before the next one; after a bl: once the call returns) |
| `on_game_thread` | `int (*on_game_thread)(void (*fn)(void *arg), void *arg);` | fn(arg) on the game's main thread at its next frame (between the frame's draw and calc, where the game runs nothing else of its own), from any thread at any time: 0 when the queue (256) is full. Queued work runs in order, 2 ms a frame at most; a library's is dropped when it is reloaded or unloaded before it ran. |
| `on_frame` | `void (*on_frame)(void (*fn)(void));` | fn once a frame on the game's main thread, before the queued work (the same place) |
| `provide` | `int (*provide)(const char *name, int version, const void *table, size_t size);` | a surface: other libraries call this one's functions through it. table: size / 8 function pointers (64 at most; a later version only appends). Its entries are swapped in place at this library's reload; once it is out they all return 0 |
| `use` | `const void *(*use)(const char *name, int version);` | a surface's table, stable for good (valid before its provider is in and after it is out: then its entries return 0); any thread. NULL: the name is too long, or 32 surfaces are in use |
| `on_event` | `void (*on_event)(const char *name, void (*fn)(const char *name, const void *data, size_t n));` | fn for each emit of the event: on the emitting thread, with its data |
| `emit` | `void (*emit)(const char *name, const void *data, size_t n);` | any thread |
| `on_request` | `void (*on_request)(const char *word, int (*fn)(const char *line, char *out, size_t n));` | developer-socket requests whose first word is `word` (tools/zn <word> ...), on the socket's thread: fn writes its answer into out (n bytes, NUL-terminated) and returns 1, or 0 for an "error: <out>" answer |
| `sym` | `uint64_t (*sym)(const char *name);` | main+off of a name in the mapping (<data>/zonai/names.txt, from data/names.txt with each entry's word), its word checked against main's now: 0 (and a log line) when the name is unknown or its word changed |
| `find` | `uint64_t (*find)(const char *pattern);` | main+off of the only match of a byte pattern (memory order, ?? any: "08 80 40 f9 ?? ?? ?? b4") in main's code: 0 for none or several (a log line says which) |
| `data_path` | `void (*data_path)(const char *file, char *out, size_t n);` | <data>/zonai/<file> into out (a scripted session's own folder in one): libraries' files go there |
| `post` | `void (*post)(const char *line);` | a loader command (as in commands.txt: "reload! <path>", "set <key> 0"...) for the command thread, run later: a library can have itself installed again (its scripts changed) |
| `take_pad` | `int (*take_pad)(const char *key, int on);` | the controller taken from the game (on: the game gets one at rest; buttons held as it is given back stay away from the game until let go), or given back: 1. key: a string literal of the taking library's (ZN_LIB: its name), which also tells the loader whose take it is (a library gone: its take ends) |
| `pad_read` | `int (*pad_read)(const char *key, ZNPadIn *out);` | the taken controller: 1 while the take is on |
| `hold_back` | `void (*hold_back)(uint64_t buttons);` | these buttons kept from the game until each one is let go |
| `input_free` | `int (*input_free)(int input);` | ZN_INPUT_KEY0, ZN_INPUT_TOUCHPAD: 1 when the game has the input and the player's layouts (keyboard.txt, controls.txt) do not use it (the touchpad: nor is it the settings button) |
| `path` | `int (*path)(int root, const char *file, char *out, size_t n);` | ZN_DIR_<root>/file: 1 when the folder is known |
| `keep_fresh` | `void *(*keep_fresh)(const char *key, size_t size, int *fresh);` | keep's memory; *fresh 1 when it was just made |
| `add_switch` | `uint32_t *(*add_switch)(const char *key, const char *title);` | a switch of the library's own beside its mods: a row under it in the panel the player turns on and off (saved in zonai-mods.txt), its parent the library's first mod's switch; only while a mod installs (8 a library at most). Its slot, as sw gives it (scripts' game.switch) |
| `write` | `int (*write)(uint64_t address, const void *bytes, size_t n);` | n bytes written at an address, fault-safe (the kernel's write): 1, or 0 where the memory is not writable (main's code: patch it with patch) or not mapped; any thread |
| `glyph_default` | `int (*glyph_default)(unsigned cp);` | 1 when a PlayStation glyph (a codepoint of the button font) names the same pad buttons as with the default layout: the player's controls.txt does not move them (on_prompt's ps_prompts) |
| `pad_now` | `int (*pad_now)(const char *key, ZNPadNow *out, size_t n);` | the taken controller as pad_read has it, with the analog triggers; n: sizeof(ZNPadNow) as the library knows it. 1 while the take is on |
| `on_toggle` | `void (*on_toggle)(int inputs, const char *command, void (*fn)(int input));` | fn(input) on key 0 (ZN_TOGGLE_KEY0) or a touchpad tap (ZN_TOGGLE_TOUCHPAD), each only while input_free says the input is free, and on the command line command (NULL: none; input 0). On the thread the input came on (a key or a tap: the Mac's main thread; the command: the command thread): keep it to setting state |
| `delay` | `int (*delay)(uint64_t ns, int where, void (*fn)(void *arg), void *arg);` | fn(arg) once ns have passed: on the game's main thread at the first frame after (ZN_ON_GAME), or on the Mac's (ZN_ON_MAC); dropped when its library is reloaded or unloaded. Its id, 0 when 64 wait already |
| `cancel_delay` | `int (*cancel_delay)(int id);` | 1 when it had not run |
| `hud` | `void (*hud)(const char *owner, const char *key, const char *spec);` | a row of the HUD, a box of rows over the game's bottom left (16 for all): key's row set from spec, a JSON object {"label", "value" (0..1: a bar), "text", "color" ("#rrggbb", green, red, yellow, blue, white)}, or taken out (spec NULL or ""; key NULL: all of owner's). owner: a string literal of the library's (ZN_LIB): its rows go with it. Any thread (drawn on the Mac's) |
| `marks` | `void (*marks)(const char *owner, const ZNMark *marks, int n);` | marks over the game picture (the SDK's map shapes): owner's marks all replaced by the set's (NULL or none: no marks), in the game's UI fitted to the window as the picture is (the UI's 16:9 in it, centred), without animation. owner: a string literal of the library's (ZN_LIB): its marks go with it. Any thread (drawn on the Mac's main thread at its next turn) |
| `shape_marks` | `void (*shape_marks)(const char *owner, const ZNMarkSet *set);` |  |

## Types, registration and helpers

### `ZN_ABI`



```c
#define ZN_ABI 3 /* 3: Zonai Hook (2: the same table as totk-homebrew's hb_ names) */
```

### `ZNArgs`

a function's arguments as it was entered (a postfix's)

```c
typedef struct {
    uint64_t x[8];
    uint8_t q[8][16];
} ZNArgs; /* a function's arguments as it was entered (a postfix's) */
```

### `ZNNpad`

the game's controller state

```c
typedef struct {
    int64_t sampling;
    uint64_t buttons;
    int32_t lx, ly, rx, ry;
    uint32_t attributes, pad;
} ZNNpad; /* the game's controller state */
```

### `ZNPad`



```c
typedef struct {
    const void *id;
    int touchpad;
    float left, right;
} ZNPad; /* a controller at the 120 Hz tick; touchpad: 1 on a tap's tick */
```

### `enum {ZN_BUTTON_A, ...}`



```c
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
```

### `enum {ZN_PROMPT_PLAYSTATION, ...}`



```c
enum {
    ZN_PROMPT_PLAYSTATION = 3, /* on_prompt's device: a PlayStation pad's button prompts */
    ZN_VR_CAM_GAMEPLAY = 8,    /* upstream("g_vr_cam") + this: the gameplay camera (an _Atomic uint64_t; 0: none yet) */
};
```

### `enum {ZN_KEY_A, ...}`



```c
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
```

### `enum {ZN_NZCV_V, ...}`



```c
enum {
    ZN_NZCV_V = 1 << 28, /* ZNContext.nzcv's flags */
    ZN_NZCV_C = 1 << 29,
    ZN_NZCV_Z = 1 << 30,
    ZN_NZCV_N = (int)(1U << 31),
};
```

### `ZN_NOP`



```c
#define ZN_NOP 0xd503201fU /* an ARM64 nop (h->patch) */
```

### `ZNPadIn`

the taken controller (take_pad, pad_read)

```c
typedef struct {
    uint64_t held, pressed; /* the buttons held now, those pressed since the last pad_read */
    int32_t lx, ly, rx, ry; /* the sticks */
    uint64_t at;            /* when the controller was last read (zn_now_ns) */
} ZNPadIn;                  /* the taken controller (take_pad, pad_read) */
```

### `enum {ZN_INPUT_KEY0, ...}`



```c
enum {
    ZN_INPUT_KEY0 = 1, /* the Mac's key 0 */
    ZN_INPUT_TOUCHPAD, /* a DualSense / DualShock touchpad tap */
};
```

### `ZNPadNow`

pad_now: the taken controller with its analog triggers (a newer loader may add fields at the end)

```c
typedef struct {
    uint64_t held, pressed; /* the buttons held now, those pressed since the last read */
    int32_t lx, ly, rx, ry; /* the sticks */
    uint64_t at;            /* when the game last read the controller (zn_now_ns) */
    float lt, rt;           /* the analog triggers, 0..1: a Mac controller's at the 120 Hz tick (0 without one) */
    uint64_t triggers_at;   /* when they were last read (zn_now_ns; 0: never) */
} ZNPadNow; /* pad_now: the taken controller with its analog triggers (a newer loader may add fields at the end) */
```

### `enum {ZN_TOGGLE_KEY0, ...}`



```c
enum {
    ZN_TOGGLE_KEY0 = 1 << 0,     /* on_toggle's inputs: key 0 */
    ZN_TOGGLE_TOUCHPAD = 1 << 1, /* a touchpad tap */
};
```

### `enum {ZN_ON_GAME, ...}`



```c
enum {
    ZN_ON_GAME, /* delay: on the game's main thread (at a frame) */
    ZN_ON_MAC,  /* on the Mac's main thread */
};
```

### `enum {ZN_DIR_ZONAI, ...}`



```c
enum {
    ZN_DIR_ZONAI,      /* <data>/zonai (data_path's; a scripted session's own folder in one) */
    ZN_DIR_DATA,       /* <data>: beside controls.txt */
    ZN_DIR_USER,       /* the user's ~/Library/Application Support/MacNativeGames/TOTK (also in a session) */
    ZN_DIR_PROFILE,    /* the game's profile (TOTK_PROFILE_DIR, or the user's profile) */
    ZN_DIR_ROMFS_MODS, /* the romfs mods (TOTK_ROMFS_MODS): 0 when none */
};
```

### `ZNSlope`



```c
typedef void (*ZNSlope)(void *trigger, float start, float end, float lo, float hi);
```

### `ZNMark`



```c
typedef struct {
    float x, y;
    uint32_t rgb;
} ZNMark;
```

### `ZNShapeMark`

a mark over the game picture (marks): a dot or a polygon, its points in the game's UI (1920 x 1080, 0, 0 its centre, y up, as its layouts place panes), its colours 0xRRGGBBAA (alpha 0: none)

```c
typedef struct {
    uint32_t fill, line;   /* the dot's or the polygon's inside, its outline */
    float size;            /* a dot's diameter, an outline's width, in UI units */
    uint16_t first, count; /* its points in the set's xy (x, y pairs): 1 a dot, 3 or more a polygon */
} ZNShapeMark;
```

### `ZNMarkSet`

a library's marks at one time (marks)

```c
typedef struct {
    const ZNShapeMark *marks;
    const float *xy; /* the marks' points, x, y pairs */
    int n, points;
    float clip[4]; /* x, y (its centre), width, height in the UI: the marks cut to it (width 0: the whole picture) */
    float alpha;   /* all of them, 0..1 (the game's own panes' fade) */
} ZNMarkSet;
```

### `ZNMod`



```c
typedef struct {
    int order;
    const char *key, *title, *section, *parent;
    int (*install)(const ZNHost *h);
} ZNMod;
```

### `zn_host`

this library's host (lib/module.c): set by MOD before an install runs, the helpers below use it

```c
extern const ZNHost *zn_host;
```

### `ZN_MOD(name, order, key, title, sect, parent)`



```c
#define ZN_MOD(name, order, key, title, sect, parent)                                \
    static int name##_body(__attribute__((unused)) const ZNHost *h);                 \
    static int name##_install(const ZNHost *h) {                                     \
        zn_host = h;                                                                 \
        return name##_body(h);                                                       \
    }                                                                                \
    __attribute__((used, section("__DATA,zn_mods"))) static const ZNMod name##_mod = \
        {order, key, title, sect, parent, name##_install};                           \
    static int name##_body(__attribute__((unused)) const ZNHost *h)
```

### `zn_abi`

A library's exports (lib/module.c, and ZN_STOP): its ABI, its registrations, its optional landing.

```c
extern const int zn_abi;
```

### `zn_module()`



```c
const ZNMod *zn_module(int *n);
```

### `zn_stop()`



```c
int zn_stop(void);
```

### `zn_save()`



```c
void zn_save(void);
```

### `ZN_STOP`

A library's optional landing before it is unloaded: called until it returns 1 (up to a second).

```c
#define ZN_STOP __attribute__((visibility("default"))) int zn_stop(void)
```

### `ZN_SAVE`

A library's optional last word before its running generation is replaced (a reload, installed again; not an unload: ZN_STOP): what the next generation needs put in kept memory (h->keep). On the command thread, once.

```c
#define ZN_SAVE __attribute__((visibility("default"))) void zn_save(void)
```

### `ZN_LIB`



```c
#define ZN_LIB "zonai" /* the Makefile passes each library's name */
```

### `ZN_LOG(...)`

a line in the log, after the library's name: ZN_LOG("%d fused", n)

```c
#define ZN_LOG(...) zn_host->log(ZN_LIB ": " __VA_ARGS__)
```

### `ZN_HAS(h, member)`

the loader has an appended call (a library built for a newer loader than the one running checks first)

```c
#define ZN_HAS(h, member) ((h)->size > offsetof(ZNHost, member))
```

### `ZN_MS(n)`



```c
#define ZN_MS(n)          ((uint64_t)(n) * 1000000ULL)
```

### `ZN_S(n)`



```c
#define ZN_S(n)           ((uint64_t)(n) * 1000000000ULL)
```

### `ZN_NOTE(bad, ...)`

a note over the game picture (and in the log), formatted: ZN_NOTE(1, "needs %d", n) (bad: 1 a warning)

```c
#define ZN_NOTE(bad, ...) zn_note((bad), __VA_ARGS__)
```

### `__attribute__()`



```c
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
```

### `zn_now_ns()`



```c
static inline uint64_t zn_now_ns(void);
```

### `zn_every()`

1 at most once each ns (its time in last), for one caller even when threads ask at once

```c
static inline int zn_every(_Atomic uint64_t *last, uint64_t ns);
```

### `zn_f32_bits()`

a float's bits and back (atomics hold the bits)

```c
static inline uint32_t zn_f32_bits(float f);
```

### `zn_bits_f32()`



```c
static inline float zn_bits_f32(uint32_t u);
```

### `zn_q_f()`

a hook's vector register r as its float (s) or double (d); a set writes it as the scalar instruction does (the rest of the register zeroed)

```c
static inline float zn_q_f(const ZNContext *c, int r);
```

### `zn_q_d()`



```c
static inline double zn_q_d(const ZNContext *c, int r);
```

### `zn_set_q_f()`



```c
static inline void zn_set_q_f(ZNContext *c, int r, float v);
```

### `zn_set_q_d()`



```c
static inline void zn_set_q_d(ZNContext *c, int r, double v);
```

### `ZNHeld`

ZN_LOCKED(&m) { ... }: the block under the lock, a pthread_mutex_t or an os_unfair_lock (a return or break in it unlocks too)

```c
typedef struct {
    void *lock; /* NULL: let go */
    int unfair;
} ZNHeld;
```

### `zn_hold_mutex()`



```c
static inline ZNHeld zn_hold_mutex(pthread_mutex_t *m);
```

### `zn_hold_unfair()`



```c
static inline ZNHeld zn_hold_unfair(os_unfair_lock *l);
```

### `zn_let_go()`



```c
static inline void zn_let_go(ZNHeld *held);
```

### `ZN_LOCKED(m)`



```c
#define ZN_LOCKED(m)                                                                               \
    for (ZNHeld zn_held_ __attribute__((cleanup(zn_let_go))) =                                     \
             _Generic((m), pthread_mutex_t *: zn_hold_mutex, os_unfair_lock *: zn_hold_unfair)(m); \
         zn_held_.lock != NULL;                                                                    \
         zn_let_go(&zn_held_))
```

### `ZN_PLACES(var, LIST)`



```c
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
```

### `ZN_FN(type, off)`

the game's function at main+off (a known place's: not 0) as a function pointer type: ZN_FN(void (*)(void *, int), at)(obj, 3)

```c
#define ZN_FN(type, off) ((type)(uintptr_t)AT(zn_host, off))
```

### `ZNSiteKind`

A library's sites, installed by name in one go: zn_sites(SITES, sizeof SITES / sizeof SITES[0]) is 1 when every one is in (each missing place logged). ZN_REPLACE's original is where the original (the next library's) goes. A site marked ZN_OPTIONAL (ZN_HOOK(at, f, ZN_OPTIONAL)) may be missing: logged and left out, the rest still in.

```c
typedef enum {
    ZN_SITE_HOOK,
    ZN_SITE_AFTER,
    ZN_SITE_PREFIX,
    ZN_SITE_POSTFIX,
    ZN_SITE_REPLACE,
    ZN_SITE_PATCH,
} ZNSiteKind;
```

### `ZNSite`



```c
typedef struct {
    const char *place;
    void (*fn)(ZNContext *);
    const void *with; /* ZN_REPLACE: the replacement */
    void *original;   /* ZN_REPLACE: a function pointer's address */
    ZNSiteKind kind;
    uint32_t word; /* ZN_PATCH: the word */
    int optional;  /* ZN_OPTIONAL: missing, it is left out */
} ZNSite;
```

### `ZN_OPTIONAL`



```c
#define ZN_OPTIONAL            .optional = 1
```

### `ZN_HOOK(at, f, ...)`



```c
#define ZN_HOOK(at, f, ...)    {.place = (at), .fn = (f), .kind = ZN_SITE_HOOK, __VA_ARGS__}
```

### `ZN_AFTER(at, f, ...)`



```c
#define ZN_AFTER(at, f, ...)   {.place = (at), .fn = (f), .kind = ZN_SITE_AFTER, __VA_ARGS__}
```

### `ZN_PREFIX(at, f, ...)`



```c
#define ZN_PREFIX(at, f, ...)  {.place = (at), .fn = (f), .kind = ZN_SITE_PREFIX, __VA_ARGS__}
```

### `ZN_POSTFIX(at, f, ...)`



```c
#define ZN_POSTFIX(at, f, ...) {.place = (at), .fn = (f), .kind = ZN_SITE_POSTFIX, __VA_ARGS__}
```

### `ZN_REPLACE(at, w, o, ...)`



```c
#define ZN_REPLACE(at, w, o, ...) \
    {.place = (at), .with = (const void *)(w), .original = (void *)(o), .kind = ZN_SITE_REPLACE, __VA_ARGS__}
```

### `ZN_PATCH(at, w, ...)`



```c
#define ZN_PATCH(at, w, ...) {.place = (at), .kind = ZN_SITE_PATCH, .word = (w), __VA_ARGS__}
```

### `zn_sites()`



```c
static inline int zn_sites(const ZNSite *s, size_t n);
```

### `ZN_SITES(table)`

a sites table (a static array) installed: ZN_SITES(SITES)

```c
#define ZN_SITES(table) zn_sites((table), sizeof(table) / sizeof((table)[0]))
```

### `AT(h, off)`

A64 encodings with absolute addresses (veneer space is within reach of every site in main).

```c
#define AT(h, off) ((uint64_t)(uintptr_t)(h)->main + (off))
```

### `a64_b()`



```c
static inline uint32_t a64_b(uint64_t at, uint64_t to);
```

### `a64_o19()`



```c
static inline uint32_t a64_o19(uint64_t at, uint64_t to);
```

### `a64_ldr_lit()`



```c
static inline uint32_t a64_ldr_lit(uint64_t at, uint64_t lit, unsigned x);
```

### `a64_cbz()`



```c
static inline uint32_t a64_cbz(uint64_t at, uint64_t to, unsigned w);
```

### `a64_bcond()`



```c
static inline uint32_t a64_bcond(uint64_t at, uint64_t to, unsigned c);
```

### `a64_tbz()`



```c
static inline uint32_t a64_tbz(uint64_t at, uint64_t to, unsigned bit, unsigned w, int nz);
```

### `a64_lit()`



```c
static inline void a64_lit(uint32_t *w, unsigned word, const void *p);
```
