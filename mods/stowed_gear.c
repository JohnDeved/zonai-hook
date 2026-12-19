/* stowed_gear: the gear on Link's back hidden, the gear in his hands left alone. Each frame (h->on_frame, the game's
   main thread) the player's weapon, bow and shield slots are read: the actor in each (its ActorLink in the player's
   EquipmentUser, game.h) and its equipment state (QueryDynamicEquipmentGetEquipmentState as that actor: the player's
   QueryEquipmentUserGetCurrentEquipmentState answers 0 for every slot, seen live). Gear the
   game has had sheathed for stowed_gear.wait fades out over stowed_gear.fade (OneShotModelSetAlpha as the gear's actor,
   again each frame while it is faded); fully faded, its slot is made invisible too
   (OneShotEquipmentUserRequestSetVisible as the player: a fused material with it). The frame it is drawn or thrown, the
   slot is the game's again (OneShotEquipmentUserRequestResetVisible) and it fades in over stowed_gear.draw; the toggle
   and the switch going off give everything back the same way, an unload at once (ZN_STOP waits a frame for it). A faded
   actor that leaves its slot (dropped, swapped, a load) gets its look back while its handle (ActorLink object and id)
   says it is still there. A weapon's scabbard and the bow's quiver follow it (alpha; OneShotModelSetVisible): the
   player's static ActorLink (game.h, any slot) whose actor's name <data>/zonai/sheaths.txt gives the gear (Eightfold
   Blade: Weapon_Sheath_041, 111, 115); none, or two, and it stays; no distance asked. The nocked arrow and his outfit
   are never touched. Shield surfing is the shield in use, though the game has it sheathed: before it hides it, it asks
   QueryIsEquipmentUserPlayerShieldSurfing, QueryEquipmentUserShieldSurf and QueryBSAIsActionVerbAttribute(Surf) as the
   player; any yes, or any that does not answer, and the shield stays (or comes back at the draw's speed), till 0.75 s
   after the last yes (the dismount); the weapon and bow on his back stay hidden meanwhile. The first install in a
   game session waits 2 s before it hides anything (a reload goes on as it was). The toggle is a chord of the game's
   controller buttons (h->on_pad): Minus + Plus, or the one in <data>/zonai/stowed_gear.txt ("toggle = zl+down", "toggle
   = none"), read again when it changes; two buttons at least, never L3 + R3 (upstream's settings). Minus and Plus each
   open a menu alone and do nothing together, so the chord takes no binding; the price: its buttons are kept from the
   game for up to 80 ms after one is pressed, so a lone Minus or Plus opens its menu up to 80 ms late (a quick tap is
   replayed to the game for 70 ms), and two pressed more than 80 ms apart are no chord (the first has reached the game:
   its menu opens). The chord itself never reaches the game, and a button the game has seen never makes one. The command
   "stowed_gear" toggles too; "stowed_gear show", "hide", "status", "only <weapon|bow|shield|all>" (the slots it hides)
   and "fades <on|off>" (off: at once) set the rest, kept across reloads. Only the SDK's documented surfaces: its script
   nodes, its natives and game.h's readers; no patch of the game's code. The parts without the game:
   tests/stowed_gear_test.c (make test). */
#include <zonai/game.h>
#include <zonai/sdk.h>
#include <zonai/vec.h>

#include <ctype.h>
#include <limits.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

enum {
    SLOTS = 3,
    SLOT_SHIELD = 2,    /* the shield's place in SLOT_IDS: shield surfing keeps it */
    STATE_SHEATHED = 2, /* EquipmentState (docs/reference/enums.md): EquipedSheathed, on Link's back */
    STYLES = 5,         /* the game's controller reads (on_pad's style: its GetNpadStates imports) */
    BUTTONS = 16,       /* ZN_BUTTON_A .. ZN_BUTTON_DOWN */
    LINE = 160,
    NAME = 48,           /* an actor's name (the longest scabbard's: 22) */
    SHEATH_TEXT = 32768, /* sheaths.txt, at most (7.6 KB) */
    PICK_NONE = -1,      /* sheath_pick: no static slot holds one of them */
    PICK_MANY = -2,      /* more than one does: none is taken */
    PICK_UNNAMED = -3,   /* sheaths.txt names none for the gear */
};

/* the nodes it runs (docs/reference/nodes: Equipment.md, more-M.md) */
enum {
    CALL_STATE,      /* the gear's EquipmentState, as the gear's actor */
    CALL_ALPHA,      /* the gear's model alpha, as the gear's actor */
    CALL_SET_SLOT,   /* the slot made invisible (or visible), as the player */
    CALL_RESET_SLOT, /* the slot the game's again, as the player */
    CALL_SHOW_MODEL, /* an actor that left its slot made visible */
    CALL_SURFING,    /* shield surfing, as the player: three ways (any yes, or no answer, keeps the shield) */
    CALL_SHIELD_SURF,
    CALL_SURF_VERB,
    CALLS,
};

typedef struct {
    const char *name;  /* the node's class */
    const char *input; /* its other input, or NULL */
    const char *fixed; /* that input's text when it is always the same (an enum member), or NULL */
    int slot;          /* 1: it takes DynamicEquipmentSlot (by its member's name) */
    int type;          /* the other input's otherwise: ZN_NODE_BOOL or ZN_NODE_FLOAT */
} NodeCall;

static const NodeCall NODE_CALLS[CALLS] = {
    [CALL_STATE] = {"QueryDynamicEquipmentGetEquipmentState", NULL, NULL, 0, 0},
    [CALL_ALPHA] = {"OneShotModelSetAlpha", "Alpha", NULL, 0, ZN_NODE_FLOAT},
    [CALL_SET_SLOT] = {"OneShotEquipmentUserRequestSetVisible", "IsVisible", NULL, 1, ZN_NODE_BOOL},
    [CALL_RESET_SLOT] = {"OneShotEquipmentUserRequestResetVisible", NULL, NULL, 1, 0},
    [CALL_SHOW_MODEL] = {"OneShotModelSetVisible", "IsVisible", NULL, 0, ZN_NODE_BOOL},
    [CALL_SURFING] = {"QueryIsEquipmentUserPlayerShieldSurfing", NULL, NULL, 0, 0},
    [CALL_SHIELD_SURF] = {"QueryEquipmentUserShieldSurf", NULL, NULL, 0, 0},
    [CALL_SURF_VERB] = {"QueryBSAIsActionVerbAttribute", "Attribute", "Surf", 0, 0},
};

static const int SURF_GUARDS[] = {CALL_SURFING, CALL_SHIELD_SURF, CALL_SURF_VERB};

static const enum DynamicEquipmentSlot SLOT_IDS[SLOTS] = {
    DYNAMIC_EQUIPMENT_SLOT_WEAPON,
    DYNAMIC_EQUIPMENT_SLOT_BOW,
    DYNAMIC_EQUIPMENT_SLOT_SHIELD,
};

static const char *const SLOT_NAMES[SLOTS] = {"Weapon", "Bow", "Shield"};

/* ZNNpad.buttons' bits by name, as tools/zn pad names them */
static const char *const BUTTON_NAMES[BUTTONS] =
    {"a", "b", "x", "y", "lstick", "rstick", "l", "r", "zl", "zr", "plus", "minus", "left", "up", "right", "down"};

static const uint64_t DEFAULT_CHORD = ZN_BUTTON_MINUS | ZN_BUTTON_PLUS;
static const uint64_t WINDOW_NS = ZN_MS(80);      /* a chord's buttons pressed within this of the first */
static const uint64_t REPLAY_NS = ZN_MS(70);      /* a tap given to the game late: held this long */
static const uint64_t TOGGLE_GAP_NS = ZN_MS(300); /* one toggle for one press (each style's reads see it) */
static const uint64_t ASK_AGAIN_NS = ZN_MS(250);  /* a hidden slot's invisibility asked for again */
static const uint64_t FIRST_WAIT_NS = ZN_S(2);    /* the first install's wait before it hides anything */
static const uint64_t SURF_GRACE_NS = ZN_MS(750); /* the shield kept this long after the last surf (the dismount) */

/* One slot's look as this mod left it. Its layout stays (kept memory, "stowed_gear.1"): a new one needs a new key. */
typedef struct {
    uint64_t obj; /* the handle of the actor this mod faded: its ActorLink object (0: none) and id */
    uint32_t id;
    int state;             /* its EquipmentState at the last frame (-1: not read) */
    int slot_off;          /* the slot made invisible */
    float faded;           /* 0 the game's own look .. 1 gone (its alpha: 1 - faded, eased) */
    uint64_t stowed_since; /* since when it is sheathed (0: not) */
    uint64_t asked_at;     /* when the slot's invisibility was last asked for */
} Slot;

typedef struct {
    _Atomic int shown;   /* the toggle: 1 while the stowed gear is shown (zeroed memory: hidden) */
    _Atomic int only;    /* the slots it hides: 0 all, 1 + a slot's index that one alone */
    _Atomic int instant; /* 1: no fades (all at once) */
    uint64_t last;       /* the last frame's time */
    Slot slot[SLOTS];
} Kept;

/* a slot's scabbard (the bow's: its quiver) as this mod left it (kept memory of its own: "stowed_gear.sheath.1") */
typedef struct {
    uint64_t obj; /* its handle: ActorLink object (0: none changed) and id */
    uint32_t id;
    float faded;   /* the look it gave it: its slot's */
    int model_off; /* made invisible */
} Sheath;

/* where a slot's scabbard was looked for last: for which gear (handle), the one found (0: none), when */
typedef struct {
    uint64_t gear_obj, obj, at;
    uint32_t gear_id, id;
} SheathScan;

/* a style's chord: the buttons it keeps from the game and gives it late */
typedef struct {
    uint64_t prev;         /* the buttons held at the last read */
    uint64_t pending;      /* the chord's buttons pressed and kept from the game while the chord may still come */
    uint64_t swallow;      /* the chord's buttons kept from the game till each is let go (the chord came) */
    uint64_t replay;       /* buttons tapped while pending: given to the game till replay_until */
    uint64_t since;        /* when the first pending one was pressed */
    uint64_t replay_until; /* zn_now_ns time */
} Chord;

typedef struct {
    uint64_t player, user, now;
    double dt;
    int hide;    /* stowed gear hidden: the switch on, the toggle hiding, not unloading, not the first wait */
    int only;    /* Kept.only */
    int instant; /* no fades: unloading, or "fades off" */
} Frame;

static Kept *kept;
static Sheath *sheaths;               /* SLOTS of them */
static SheathScan scans[SLOTS];       /* the frame's */
static char sheath_text[SHEATH_TEXT]; /* sheaths.txt ("": none, no scabbard touched), the frame's */
static uint64_t sheath_stamp;         /* its time and size when read */
static int sheath_seen[SLOTS];        /* each slot's last sheath_pick (for status, a line when it changes) */
static char sheath_gear[SLOTS][NAME]; /* and its gear's name */
static uint64_t surf_until;           /* the shield kept till then: shield surfing (the frame's) */
static int surf_seen;                 /* the guards' last answer, for status */
static uint32_t *on;
static const SDK *sdk;
static const ZNNodes *nodes;
static const double *v_fade, *v_draw, *v_wait;
static uint64_t hold_until;  /* the first install's wait (zn_now_ns) */
static _Atomic int stopping; /* ZN_STOP asked: everything back at once */
static _Atomic int landed;   /* a frame since gave every slot back */
static _Atomic uint64_t chord_mask;
static _Atomic uint64_t toggled_at, file_at;
static _Atomic uint64_t told_at[CALLS];
static _Atomic uint64_t cost_ns, cost_frames;
static uint64_t file_stamp; /* stowed_gear.txt's time and size when last read (the frame's) */
static int file_seen;
static Chord chords[STYLES];
static os_unfair_lock chord_lock = OS_UNFAIR_LOCK_INIT;

/* ---- the toggle ---- */
static void set_shown(int shown, const char *by) {
    atomic_store(&kept->shown, shown);
    ZN_NOTE(0, "Stowed gear %s (%s)%s", shown ? "shown" : "hidden", by, *on ? "" : "; the mod is switched off");
}

static void toggle(const char *by) {
    if (zn_every(&toggled_at, TOGGLE_GAP_NS)) {
        set_shown(!atomic_load(&kept->shown), by);
    }
}

/* One read of a style's buttons (raw: as the game would get them): 1 when the chord came. The game then gets them less
   pending and swallow, with replay. Each chord button is pending from its press: all of them pending (or still kept
   from a chord before) is the chord; one let go, or the window over, and the pending ones go to the game (a tap
   replayed), so a chord can only come from presses the game has not seen. */
static int chord_step(Chord *c, uint64_t raw, uint64_t mask, uint64_t now) {
    const uint64_t fresh = raw & ~c->prev & mask;
    int came = 0;
    c->prev = raw;
    c->swallow &= raw & mask;
    c->pending &= mask;
    if (fresh && !c->pending) {
        c->since = now;
    }
    c->pending |= fresh;
    if (c->pending && ((c->pending | c->swallow) & mask) == mask) {
        c->swallow |= c->pending;
        c->pending = 0;
        came = 1;
    } else if ((c->pending & ~raw) || (c->pending && now - c->since >= WINDOW_NS)) {
        c->replay |= c->pending & ~raw;
        c->replay_until = now + REPLAY_NS;
        c->pending = 0;
    }
    if (now >= c->replay_until) {
        c->replay = 0;
    }
    return came;
}

/* each time the game reads its controller (o[0] its newest state): the chord's buttons kept or given late */
static void pad(int style, int n, ZNNpad *o) {
    if (n < 1 || style < 0 || style >= STYLES) {
        return;
    }
    const uint64_t mask = (*on && zn_host->game_input()) ? atomic_load(&chord_mask) : 0;
    const uint64_t now = zn_now_ns();
    uint64_t hide = 0;
    uint64_t add = 0;
    int came = 0;
    ZN_LOCKED(&chord_lock) {
        Chord *c = &chords[style];
        came = chord_step(c, o[0].buttons, mask, now);
        hide = c->pending | c->swallow;
        add = c->replay;
    }
    for (int k = 0; (hide | add) && k < n; k++) {
        o[k].buttons = (o[k].buttons & ~hide) | add;
    }
    if (came) {
        toggle("controller");
    }
}

/* ---- the chord's buttons: <data>/zonai/stowed_gear.txt ---- */
/* s without its spaces into out (n bytes) */
static void squeeze(const char *s, char *out, size_t n) {
    size_t len = 0;
    for (; *s && len + 1 < n; s++) {
        if (!isspace((unsigned char)*s)) {
            out[len++] = *s;
        }
    }
    out[len] = 0;
}

/* a button's bit by its name (len chars at s, any case): -1 for none */
static int button_bit(const char *s, size_t len) {
    for (int b = 0; b < BUTTONS; b++) {
        if (len > 0 && strlen(BUTTON_NAMES[b]) == len && strncasecmp(s, BUTTON_NAMES[b], len) == 0) {
            return b;
        }
    }
    return -1;
}

/* 1 when a chord takes no button from the game alone and is not upstream's; else 0 and why */
static int chord_valid(uint64_t mask, char *why, size_t n) {
    if (__builtin_popcountll(mask) < 2) {
        (void)snprintf(why, n, "a chord needs two buttons at least (one alone would be taken from the game)");
        return 0;
    }
    if (mask == (uint64_t)(ZN_BUTTON_STICK_L | ZN_BUTTON_STICK_R)) {
        (void)snprintf(why, n, "lstick+rstick opens upstream's settings");
        return 0;
    }
    return 1;
}

/* a chord by its buttons' names joined by + ("minus+plus", spaces and case left out; "none": no chord): 1 and its
   buttons in *mask, or 0 and why */
static int chord_parse(const char *text, uint64_t *mask, char *why, size_t n) {
    char t[LINE] = {0};
    squeeze(text, t, sizeof t);
    *mask = 0;
    if (strcasecmp(t, "none") == 0) {
        return 1;
    }
    const size_t len = strlen(t);
    for (size_t at = 0; at <= len;) { /* each name, a + after each but the last */
        const size_t part = strcspn(t + at, "+");
        const int bit = button_bit(t + at, part);
        if (bit < 0) {
            (void)snprintf(why, n, "no button \"%.*s\" (%s)", (int)part, t + at, "a b x y l r zl zr plus minus up ...");
            return 0;
        }
        *mask |= 1ULL << bit;
        at += part + 1;
    }
    return chord_valid(*mask, why, n);
}

/* a chord's buttons' names ("minus+plus", "none") into out (n bytes) */
static void chord_name(uint64_t mask, char *out, size_t n) {
    size_t used = 0;
    (void)snprintf(out, n, "none");
    for (int b = 0; mask && b < BUTTONS && used < n; b++) {
        if (mask & (1ULL << b)) {
            const int w = snprintf(out + used, n - used, "%s%s", used ? "+" : "", BUTTON_NAMES[b]);
            used += w > 0 ? (size_t)w : 0;
        }
    }
}

/* the file's "toggle = ..." line (# starts a comment) into *mask: 1, or 0 and why; none: the default */
static int chord_file_parse(FILE *f, uint64_t *mask, char *why, size_t n) {
    char line[LINE];
    char t[LINE] = {0};
    *mask = DEFAULT_CHORD;
    while (fgets(line, (int)sizeof line, f)) {
        char *comment = strchr(line, '#');
        if (comment) {
            *comment = 0;
        }
        squeeze(line, t, sizeof t);
        if (strncasecmp(t, "toggle=", 7) == 0) {
            return chord_parse(t + 7, mask, why, n);
        }
    }
    return 1;
}

/* stowed_gear.txt read again when it changed (the frame's, once a second): a bad one keeps the chord there was */
static void chord_file_read(void) {
    char path[PATH_MAX];
    char name[LINE];
    char why[LINE] = "";
    struct stat st;
    zn_host->data_path("stowed_gear.txt", path, sizeof path);
    const int have = stat(path, &st) == 0;
    const uint64_t stamp = have ? ((uint64_t)st.st_mtimespec.tv_sec * 1000000000ULL) + (uint64_t)st.st_mtimespec.tv_nsec
                                      + (uint64_t)st.st_size
                                : 0;
    if (file_seen && stamp == file_stamp) {
        return;
    }
    file_seen = 1;
    file_stamp = stamp;
    uint64_t mask = DEFAULT_CHORD;
    FILE *f = have ? fopen(path, "r") : NULL;
    const int from_file = f != NULL;
    const int ok = !from_file || chord_file_parse(f, &mask, why, sizeof why);
    if (from_file) {
        (void)fclose(f);
    }
    if (!ok) {
        chord_name(atomic_load(&chord_mask), name, sizeof name);
        ZN_NOTE(1, "stowed_gear.txt: %s; the toggle stays %s", why, name);
        return;
    }
    atomic_store(&chord_mask, mask);
    chord_name(mask, name, sizeof name);
    ZN_LOG("toggle: %s (%s)", name, from_file ? "stowed_gear.txt" : "the default");
}

/* ---- the scabbards: <data>/zonai/sheaths.txt (data/game/sheaths.txt, tools/gen/catalogs.py) ---- */
/* the line of text whose first word is item ("<item> <sheath> ..."): its start, its length into *len; NULL for none */
static const char *sheath_line(const char *text, const char *item, size_t *len) {
    const size_t n = strlen(item);
    const char *at = n ? text : NULL;
    while (at && !(strncmp(at, item, n) == 0 && at[n] == ' ')) {
        at = strchr(at, '\n');
        at = at ? at + 1 : NULL;
    }
    *len = at ? strcspn(at, "\r\n") : 0;
    return at;
}

/* 1 when name is one of a line's (len < LINE * 4 chars) scabbards: a word after its first */
static int sheath_named(const char *line, size_t len, const char *name) {
    char words[LINE * 4];
    char *save = NULL;
    memcpy(words, line, len);
    words[len] = 0;
    (void)strtok_r(words, " ", &save); /* the item */
    for (const char *w = strtok_r(NULL, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        if (strcmp(w, name) == 0) {
            return 1;
        }
    }
    return 0;
}

/* which of n names (static slots' actors) item's line names: its index, PICK_NONE, PICK_MANY (two), PICK_UNNAMED */
static int sheath_pick(const char *text, const char *item, char names[][NAME], int n) {
    size_t len = 0;
    const char *line = sheath_line(text, item, &len);
    int found = line && len < (size_t)LINE * 4 ? PICK_NONE : PICK_UNNAMED;
    for (int k = 0; found != PICK_UNNAMED && k < n; k++) {
        if (names[k][0] && sheath_named(line, len, names[k])) {
            if (found != PICK_NONE) {
                return PICK_MANY;
            }
            found = k;
        }
    }
    return found;
}

/* sheaths.txt read again when it changed (the frame's, once a second): none, or too long, and none is touched */
static void sheath_file_read(void) {
    char path[PATH_MAX];
    struct stat st;
    zn_host->data_path("sheaths.txt", path, sizeof path);
    const uint64_t stamp = stat(path, &st) == 0 ? ((uint64_t)st.st_mtimespec.tv_sec * 1000000000ULL)
                                                      + (uint64_t)st.st_mtimespec.tv_nsec + (uint64_t)st.st_size
                                                : 0;
    if (stamp == sheath_stamp) {
        return;
    }
    sheath_stamp = stamp;
    FILE *f = stamp ? fopen(path, "r") : NULL;
    const size_t n = f ? fread(sheath_text, 1, sizeof sheath_text, f) : 0;
    sheath_text[n < sizeof sheath_text ? n : 0] = 0;
    if (f) {
        (void)fclose(f);
    }
    ZN_LOG("sheaths.txt: %zu bytes%s", strlen(sheath_text), sheath_text[0] ? "" : ": none, no scabbard is touched");
}

/* ---- the game's nodes (sdk_nodes), on the game's main thread ---- */
/* a node's inputs set: 1, or 0 when one was refused */
static int node_inputs(ZNNode *k, const NodeCall *c, const char *slot, float value) {
    if (c->slot && !(slot && nodes->set_text(k, "DynamicEquipmentSlot", slot))) {
        return 0;
    }
    if (!c->input) {
        return 1;
    }
    if (c->fixed) {
        return nodes->set_text(k, c->input, c->fixed);
    }
    return c->type == ZN_NODE_BOOL ? nodes->set_bool(k, c->input, value != 0) : nodes->set_float(k, c->input, value);
}

/* a node run as owner, its inputs set (slot: a DynamicEquipmentSlot member's name; value: its other input's): the node
   for its outputs (the caller ends it), or NULL when it did not run (logged once in 10 s a kind) */
static ZNNode *node_call(int kind, uint64_t owner, const char *slot, float value) {
    const NodeCall *c = &NODE_CALLS[kind];
    ZNNode *k = nodes->begin(c->name);
    const int r = k && node_inputs(k, c, slot, value) ? nodes->run(k, owner) : 0;
    if (r == 1) {
        return k;
    }
    if (zn_every(&told_at[kind], ZN_S(10))) {
        const char *why = r < 0 ? "the node reported a failure" : nodes->why();
        ZN_LOG("%s did not run: %s", c->name, why ? why : "");
    }
    nodes->end(k);
    return NULL;
}

static int node_oneshot(int kind, uint64_t owner, const char *slot, float value) {
    ZNNode *k = node_call(kind, owner, slot, value);
    const int ran = k != NULL;
    nodes->end(k);
    return ran;
}

/* the gear's EquipmentState (2: sheathed), -1 when it could not be read */
static int gear_state(uint64_t actor) {
    ZNNode *k = node_call(CALL_STATE, actor, NULL, 0);
    int state = -1;
    if (k && !nodes->get_int(k, "EquipmentState", &state)) {
        state = -1;
    }
    nodes->end(k);
    return state;
}

/* 1 while Link shield-surfs, or may: a guard's yes, or a guard that did not answer (the shield stays visible) */
static int surfing(uint64_t player) {
    for (size_t g = 0; g < sizeof SURF_GUARDS / sizeof SURF_GUARDS[0]; g++) {
        ZNNode *k = node_call(SURF_GUARDS[g], player, NULL, 0);
        int yes = 1;
        if (k && !nodes->get_bool(k, "Bool", &yes)) {
            yes = 1;
        }
        nodes->end(k);
        if (yes) {
            return 1;
        }
    }
    return 0;
}

/* 1 while the shield is in use by a surf now or within the grace after it: *until moved on by a surf */
static int surf_keeps(int surf, uint64_t now, uint64_t *until) {
    if (surf) {
        *until = now + SURF_GRACE_NS;
    }
    return now < *until;
}

/* ---- the slots ---- */
/* the actor behind a handle (an ActorLink's object and id; game_link_actor's test): 0 when it is gone */
static uint64_t handle_actor(uint64_t obj, uint32_t id) {
    if (!obj || id == (uint32_t)LINK_NONE || game_u32(obj + LINK_OBJECT_ID) != id) {
        return 0;
    }
    return game_u64(obj + LINK_OBJECT_ACTOR);
}

/* the actor in the player's slot now (0: none), its handle into obj and id */
static uint64_t slot_actor(uint64_t user, int i, uint64_t *obj, uint32_t *id) {
    const uint64_t link = user + EQUIP_USER_SLOTS + ((uint64_t)SLOT_IDS[i] * EQUIP_USER_SLOT_SIZE);
    *obj = game_u64(link + LINK_OBJECT);
    *id = game_u32(link + LINK_ID);
    return handle_actor(*obj, *id);
}

/* faded moved toward want (1 gone, 0 back) over secs seconds (0: at once) */
static float fade_step(float faded, int want, double dt, double secs) {
    if (secs < 0.001) {
        return want ? 1.0F : 0.0F;
    }
    const double step = want ? dt / secs : -dt / secs;
    return (float)zn_clamp((double)faded + step, 0, 1);
}

/* the alpha of a fade, eased (smoothstep) */
static float alpha_of(float faded) {
    return 1.0F - (faded * faded * (3.0F - (2.0F * faded)));
}

/* a fade's time: none on an unload or with fades off, stowed_gear.draw for gear Link holds or surfs on, else
   stowed_gear.fade */
static double fade_secs(int want, int state, int in_use, const Frame *f) {
    if (f->instant) {
        return 0;
    }
    if (!want && (in_use || (state >= 0 && state != STATE_SHEATHED))) {
        return *v_draw;
    }
    return *v_fade;
}

/* the slot the game's again (reset; made visible when the reset did not run): slot_off 0 once one ran */
static void slot_back(uint64_t player, int i, Slot *s) {
    if (node_oneshot(CALL_RESET_SLOT, player, SLOT_NAMES[i], 0)
        || node_oneshot(CALL_SET_SLOT, player, SLOT_NAMES[i], 1)) {
        s->slot_off = 0;
    }
}

/* The faded actor left the slot (dropped, thrown, swapped, a load): its look back while its handle says it is still
   there, the slot the game's again. */
static void release(uint64_t player, int i, Slot *s) {
    const uint64_t old = handle_actor(s->obj, s->id);
    if (old && s->faded > 0) {
        (void)node_oneshot(CALL_ALPHA, old, NULL, 1);
    }
    if (old && s->slot_off) {
        (void)node_oneshot(CALL_SHOW_MODEL, old, NULL, 1);
    }
    if (s->slot_off) {
        slot_back(player, i, s);
    }
    s->obj = 0;
    s->id = 0;
    s->faded = 0;
    s->stowed_since = 0;
}

/* 1 when the slot is to be hidden now: sheathed for stowed_gear.wait, the mod hiding it */
static int stowed_long_enough(Slot *s, int hide, uint64_t now) {
    if (s->state != STATE_SHEATHED) {
        s->stowed_since = 0;
        return 0;
    }
    if (!s->stowed_since) {
        s->stowed_since = now;
    }
    return hide && (double)(now - s->stowed_since) >= *v_wait * 1e9;
}

/* the slot's look a step toward want: the slot the game's at once when not wanted hidden, the alpha a step (again each
   frame while faded), the slot invisible once fully faded */
static void slot_apply(const Frame *f, int i, uint64_t actor, int want, int in_use) {
    Slot *s = &kept->slot[i];
    if (!want && s->slot_off) {
        slot_back(f->player, i, s);
    }
    const float faded = fade_step(s->faded, want, f->dt, fade_secs(want, s->state, in_use, f));
    if (faded > 0 || s->faded > 0) {
        (void)node_oneshot(CALL_ALPHA, actor, NULL, alpha_of(faded));
    }
    s->faded = faded;
    if (want && faded >= 1 && (!s->slot_off || f->now - s->asked_at >= ASK_AGAIN_NS)) {
        s->asked_at = f->now;
        s->slot_off |= node_oneshot(CALL_SET_SLOT, f->player, SLOT_NAMES[i], 0);
    }
}

/* 1 while the shield is surfed on, or within the dismount's grace: the guards asked only when it would be hidden */
static int surfed_on(const Frame *f, int i, int stowed) {
    if (!stowed || i != SLOT_SHIELD) {
        return 0;
    }
    surf_seen = surfing(f->player);
    return surf_keeps(surf_seen, f->now, &surf_until);
}

/* 1 when the mod hides this slot's stowed gear now ("only" may leave it out) */
static int slot_hidden(const Frame *f, int i) {
    return f->hide && (!f->only || f->only == i + 1);
}

/* a slot with nothing to do (no gear, or not hidden and not changed): the slot given back if it still is not; 1 while
   it is not */
static int slot_rest(const Frame *f, int i, Slot *s) {
    if (s->slot_off) {
        slot_back(f->player, i, s);
    }
    s->state = -1;
    s->stowed_since = 0;
    return s->slot_off;
}

/* one slot this frame: 1 while this mod has it changed */
static int slot_frame(const Frame *f, int i) {
    Slot *s = &kept->slot[i];
    const int hide = slot_hidden(f, i);
    uint64_t obj = 0;
    uint32_t id = 0;
    const uint64_t actor = slot_actor(f->user, i, &obj, &id);
    const int same = actor && s->obj == obj && s->id == id;
    if (s->obj && !same) {
        release(f->player, i, s);
    }
    if (!actor || (!hide && !s->obj && !s->slot_off)) {
        return slot_rest(f, i, s);
    }
    s->state = gear_state(actor);
    const int stowed = stowed_long_enough(s, hide, f->now);
    const int in_use = surfed_on(f, i, stowed); /* sheathed to the game, maybe under Link's feet */
    slot_apply(f, i, actor, stowed && !in_use, in_use);
    const int faded = s->faded > 0;
    s->obj = faded ? obj : 0;
    s->id = faded ? id : 0;
    return s->obj != 0 || s->slot_off;
}

static int slots_changed(void) {
    for (int i = 0; i < SLOTS; i++) {
        if (kept->slot[i].obj || kept->slot[i].slot_off || sheaths[i].obj) {
            return 1;
        }
    }
    return 0;
}

/* ---- the scabbards in the player's static equipment ---- */
/* the static slot whose actor's name sheaths.txt gives slot i's gear: its handle (0: none, or two); a line on change */
static void sheath_find(const Frame *f, int i, uint64_t gear, uint64_t *obj, uint32_t *id) {
    char item[NAME] = "";
    char names[EQUIP_USER_STATIC_COUNT][NAME] = {{0}};
    uint64_t objs[EQUIP_USER_STATIC_COUNT];
    uint32_t ids[EQUIP_USER_STATIC_COUNT];
    game_actor_name(gear, item, sizeof item);
    for (int k = 0; k < EQUIP_USER_STATIC_COUNT; k++) {
        const uint64_t link = game_static_link(f->user, k);
        objs[k] = game_u64(link + LINK_OBJECT);
        ids[k] = game_u32(link + LINK_ID);
        const uint64_t actor = handle_actor(objs[k], ids[k]);
        if (actor) {
            game_actor_name(actor, names[k], NAME);
        }
    }
    const int pick = sheath_pick(sheath_text, item, names, EQUIP_USER_STATIC_COUNT);
    *obj = pick >= 0 ? objs[pick] : 0;
    *id = pick >= 0 ? ids[pick] : 0;
    if (pick != sheath_seen[i] || strcmp(item, sheath_gear[i]) != 0) {
        sheath_seen[i] = pick;
        (void)snprintf(sheath_gear[i], NAME, "%s", item);
        static const char *const why[] = {"none of its found", "two of its: none followed", "none named (sheaths.txt)"};
        ZN_LOG("%s %s: scabbard %s", SLOT_NAMES[i], item, pick >= 0 ? names[pick] : why[-pick - 1]);
    }
}

/* slot i's scabbard (handle, actor): looked for again when the gear's handle changes and every ASK_AGAIN_NS */
static uint64_t
sheath_of(const Frame *f, int i, uint64_t gear, uint64_t gear_obj, uint32_t gear_id, uint64_t *obj, uint32_t *id) {
    SheathScan *sc = &scans[i];
    if (!sc->at || sc->gear_obj != gear_obj || sc->gear_id != gear_id || f->now - sc->at >= ASK_AGAIN_NS) {
        *sc = (SheathScan){.gear_obj = gear_obj, .gear_id = gear_id, .at = f->now};
        sheath_find(f, i, gear, &sc->obj, &sc->id);
    }
    *obj = sc->obj;
    *id = sc->id;
    return handle_actor(sc->obj, sc->id);
}

/* a scabbard this mod changed given its look back while its handle says it is still there; then none changed */
static void sheath_back(Sheath *c) {
    const uint64_t old = handle_actor(c->obj, c->id);
    if (old && c->faded > 0) {
        (void)node_oneshot(CALL_ALPHA, old, NULL, 1);
    }
    if (old && c->model_off) {
        (void)node_oneshot(CALL_SHOW_MODEL, old, NULL, 1);
    }
    memset(c, 0, sizeof *c);
}

/* the scabbard given its slot's look: visible first when the slot is back, the alpha, invisible after the slot */
static void sheath_look(uint64_t actor, Sheath *c, const Slot *s) {
    if (!s->slot_off && c->model_off && node_oneshot(CALL_SHOW_MODEL, actor, NULL, 1)) {
        c->model_off = 0;
    }
    if (s->faded > 0 || c->faded > 0) {
        (void)node_oneshot(CALL_ALPHA, actor, NULL, alpha_of(s->faded));
    }
    c->faded = s->faded;
    if (s->slot_off && !c->model_off) {
        c->model_off = node_oneshot(CALL_SHOW_MODEL, actor, NULL, 0);
    }
}

/* slot i's scabbard after its slot: its look; one changed no longer the slot's gets its look back. 1 while changed */
static int sheath_frame(const Frame *f, int i) {
    const Slot *s = &kept->slot[i];
    Sheath *c = &sheaths[i];
    uint64_t gear_obj = 0;
    uint32_t gear_id = 0;
    uint64_t obj = 0;
    uint32_t id = 0;
    if (!c->obj && s->faded <= 0 && !s->slot_off) {
        return 0;
    }
    const uint64_t gear = slot_actor(f->user, i, &gear_obj, &gear_id);
    const uint64_t actor = gear ? sheath_of(f, i, gear, gear_obj, gear_id, &obj, &id) : 0;
    if (c->obj && (!actor || c->obj != obj || c->id != id)) {
        sheath_back(c);
    }
    if (!actor) {
        return 0;
    }
    sheath_look(actor, c, s);
    const int changed = c->faded > 0 || c->model_off;
    c->obj = changed ? obj : 0;
    c->id = changed ? id : 0;
    return changed;
}

/* the game's main thread, once a frame: nothing to read while nothing is hidden or to give back */
static void frame(void) {
    const uint64_t start = zn_now_ns();
    const int stop = atomic_load(&stopping);
    if (zn_every(&file_at, ZN_S(1))) {
        chord_file_read();
        sheath_file_read();
    }
    const int hide = !stop && *on && !atomic_load(&kept->shown) && start >= hold_until;
    const double dt = zn_dt(&kept->last, start, 0.1);
    const uint64_t player = (hide || slots_changed()) ? sdk->player_actor() : 0;
    const uint64_t user = player ? game_equip_user(player) : 0;
    int changed = 0;
    if (user) {
        const Frame f = {
            .player = player,
            .user = user,
            .now = start,
            .dt = dt,
            .hide = hide,
            .only = atomic_load(&kept->only),
            .instant = stop || atomic_load(&kept->instant),
        };
        for (int i = 0; i < SLOTS; i++) {
            changed |= slot_frame(&f, i);
        }
        for (int i = 0; i < SLOTS; i++) {
            changed |= sheath_frame(&f, i);
        }
    }
    if (stop) {
        atomic_store(&landed, !changed);
    }
    atomic_fetch_add(&cost_ns, zn_now_ns() - start);
    atomic_fetch_add(&cost_frames, 1);
}

/* ---- commands ---- */
static void status(void) {
    char name[LINE];
    const uint64_t frames = atomic_load(&cost_frames);
    const int only = atomic_load(&kept->only);
    chord_name(atomic_load(&chord_mask), name, sizeof name);
    ZN_LOG(
        "%s, stowed gear %s (%s, fades %s), toggle %s, %.1f us a frame",
        *on ? "on" : "off",
        atomic_load(&kept->shown) ? "shown" : "hidden",
        only > 0 && only <= SLOTS ? SLOT_NAMES[only - 1] : "all",
        atomic_load(&kept->instant) ? "off" : "on",
        name,
        frames ? (double)atomic_load(&cost_ns) / (double)frames / 1e3 : 0.0
    );
    for (int i = 0; i < SLOTS; i++) { /* its scabbard's pick: a static slot, -1 none found, -2 two, -3 none named */
        const Slot *s = &kept->slot[i];
        ZN_LOG(
            "%s: state %d, alpha %.2f, slot %s; scabbard: pick %d, alpha %.2f, model %s",
            SLOT_NAMES[i],
            s->state,
            (double)alpha_of(s->faded),
            s->slot_off ? "invisible" : "the game's",
            sheath_seen[i],
            (double)alpha_of(sheaths[i].faded),
            sheaths[i].model_off ? "invisible" : "the game's"
        );
    }
    ZN_LOG("Shield surf guard: %s at its last look", surf_seen ? "surfing (or no answer): shield kept" : "not surfing");
}

/* "only <weapon|bow|shield|all>": the slots it hides */
static void only(const char *what) {
    int pick = strcasecmp(what, "all") == 0 ? 0 : -1;
    for (int i = 0; i < SLOTS; i++) {
        if (strcasecmp(what, SLOT_NAMES[i]) == 0) {
            pick = i + 1;
        }
    }
    if (pick < 0) {
        ZN_LOG("only: weapon, bow, shield or all");
        return;
    }
    atomic_store(&kept->only, pick);
    ZN_LOG("hiding %s", pick ? SLOT_NAMES[pick - 1] : "all three");
}

/* "stowed_gear": the toggle; then show, hide, status (the log), only <slot|all>, fades <on|off> */
static void command(const char *line) {
    if (strncmp(line, "stowed_gear", 11) != 0 || (line[11] && line[11] != ' ')) {
        return;
    }
    const char *arg = line[11] ? line + 12 : "";
    if (!arg[0]) {
        toggle("command");
    } else if (strcmp(arg, "show") == 0 || strcmp(arg, "hide") == 0) {
        set_shown(arg[0] == 's', "command");
    } else if (strcmp(arg, "status") == 0) {
        status();
    } else if (strncmp(arg, "only ", 5) == 0) {
        only(arg + 5);
    } else if (strcmp(arg, "fades on") == 0 || strcmp(arg, "fades off") == 0) {
        atomic_store(&kept->instant, arg[7] == 'f');
        ZN_LOG("fades %s", arg[7] == 'f' ? "off" : "on");
    } else {
        ZN_LOG("stowed_gear [show|hide|status|only <weapon|bow|shield|all>|fades <on|off>]");
    }
}

ZN_MOD(stowed_gear, 70, "stowed_gear", "Hide stowed weapons, shields and bows", "Stowed gear", NULL) {
    int fresh = 0;
    kept = h->keep_fresh("stowed_gear.1", sizeof(Kept), &fresh);
    sheaths = h->keep("stowed_gear.sheath.1", sizeof(Sheath) * SLOTS);
    on = h->sw("stowed_gear");
    v_fade = h->value("stowed_gear.fade", "Fade out once stowed, and on the toggle (s)", 0, 1, 0.25);
    v_draw = h->value("stowed_gear.draw", "Fade in as it is drawn (s)", 0, 0.5, 0.06);
    v_wait = h->value("stowed_gear.wait", "Wait once stowed (s)", 0, 2, 0.1);
    sdk = sdk_use(h);
    nodes = sdk_nodes(h);
    if (!ZN_HAS(h, keep_fresh) || !kept || !sheaths || !v_fade || !v_draw || !v_wait || !sdk || !nodes) {
        return 0;
    }
    for (int i = 0; i < SLOTS; i++) {
        sheath_seen[i] = PICK_NONE;
    }
    sheath_stamp = ~0ULL; /* read at the first frame, even when there is none */
    hold_until = fresh ? zn_now_ns() + FIRST_WAIT_NS : 0;
    atomic_store(&chord_mask, DEFAULT_CHORD);
    h->on_frame(frame);
    h->on_pad(pad);
    h->on_command(command);
    return 1;
}

/* before an unload: every slot the game's again (the next frame does it) */
ZN_STOP {
    if (!kept) {
        return 1;
    }
    atomic_store(&stopping, 1);
    return atomic_load(&landed);
}
