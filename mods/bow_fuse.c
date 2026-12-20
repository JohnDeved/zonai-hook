/* Bow fuse: a material fused to one bow in the pouch, the way swords and shields are fused. Every arrow that bow draws
   gets the material, as if picked in the arrow-fuse menu, and none is taken for it. Fusing: aim with the bow and hold
   ZN_BUTTON_ZL: the game's material menu opens as Up opens it (Up held for the game while ZL is, ZL kept from it);
   let go, and the material picked goes on the arrow, then to the bow: bow_fuse.cost of it are taken from the pouch
   (B while the menu is up: nothing fused). The pouch shows it like a fused shield (the fused name, "Destroy fused
   material" unfusing it: the SDK's game data fields, gdfields, answer the bow's stand-in attachment), and its cell
   the bow's own icon with the material's in its top right corner (the game's icon of it, loaded here). A fuse is the
   SDK's pouch tag "bow_fuse" on the bow ("<material>"; a fuse made before the corner icons: "<material> <number>",
   its captured icon's, the file taken away): the SDK follows it as the pouch changes and keeps it with the save.
   How the game does it, and how this mod steers it: mods/README.md.
   The control guide says so: aiming with a bow, the guide shows its set SelectArrowAttachment ("Select material to
   attach  Up") in its first slot; each frame the set is up, this fills the next free slot as the guide fills its own
   (guide_slot_key ZL, guide_slot_text LayoutMsg/CtrlGuide_00's 0090, "Fuse to Bow": tools/gen/bow_fuse_ui.py puts
   the message in each language), so the guide draws "Fuse to Bow  ZL" itself, its button the button font's. */
#include <zonai/game.h>
#include <zonai/sdk.h>

#include <math.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* the game's places bow_fuse calls or reads (its hooks and replaced functions: SITES, below) */
#define PLACES(X, F)                                                                       \
    X(pause_actions_weapon_case) /* the actions switch's weapons' and shields' case */     \
    X(ui_screens)                                                                          \
    F(msg_init, void, (void *msg))                                                         \
    F(msg_get, int, (void *msg, const char *const *file, const char *const *label, int n)) \
    F(guide_slot_key, void, (uint64_t slot, int key))                                      \
    F(guide_slot_text, void, (uint64_t slot, void *msg))                                   \
    F(guide_slot_show, void, (uint64_t slot, int zero))                                    \
    F(ui_layout_pane, uint64_t, (uint64_t layout, const char *name))                       \
    F(ui_align_again, void, (uint64_t screen, uint64_t pane))
ZN_PLACES(game, PLACES)

enum {
    BOWS = GD_SIZE_POUCH_BOW_CONTENT, /* the pouch's bows at most */
    NAME = SDK_NAME,
    NAMES = 256, /* materials' names the game was given (kept: it may hold them) */
    BADGES = 64, /* cells with a material's icon */
};

/* the material's icon in a cell (148 wide, its centre 0, 0): the heart's pane (42 px) at 44, 44, 1.3 times (55 px) */
#define BADGE_AT    44.0f
#define BADGE_SCALE 1.3f

static const uint64_t SEEN_NS = ZN_MS(200);   /* an arrow with a material seen this recently: ZL fuses it */
static const uint64_t FOLLOW_NS = ZN_MS(4);   /* the nocked arrow looked at every 4 ms */
static const uint64_t SETTLE_NS = ZN_MS(400); /* the bow's material picked this long after the arrow is nocked */
static const uint64_t FUSE_WAIT_NS = ZN_S(1); /* ZL's fuse waits this long for a material picked in the menu */
static const uint64_t STALE_NS = ZN_MS(200);  /* past the wait by this much unseen (not aiming): no fuse */
static const uint64_t WANT_NS = ZN_MS(250);   /* the fused materials' icons asked for this often */

typedef struct {
    char material[NAME]; /* "" for none */
    int icon;            /* an older fuse's captured icon's number (its file to take away), -1 for none */
} Fuse;                  /* a bow's tag, read */

typedef struct {
    char untaken[NAME];      /* the material on the arrow the pouch did not give (a fused bow's): not given back */
    uint64_t bow_desc;       /* Pouch.Bow.Content's descriptor (a bow's entry's first word) */
    uint64_t synth[4];       /* the stand-in attachment's descriptor: zeroed, so other getters find no field */
    _Atomic int nnames;      /* names used */
    char names[NAMES][NAME]; /* the fused names given to the game: each written once, never changed */
} Kept;                      /* across reloads */

typedef struct {
    uint64_t pane;       /* a cell's P_HeartMark_00; 0: a free badge */
    int place;           /* the cell's bow */
    char material[NAME]; /* its icon drawn there, or waited for */
    int waiting, shown;  /* shown: the pane's own look kept */
    GamePaneLook own;    /* the pane's own look */
    uint64_t tex_now;    /* the material's texture put there */
} Badge;                 /* a fused bow's cell: the material in its corner */

typedef struct {
    Badge badge[BADGES];
} Badges; /* across reloads: the panes' own values */

typedef void (*DestroyFn)(void *mgr, uint32_t category, int index);

static const SDK *sdk;
static uint32_t *on;
static const double *cost;
static Kept *kept;
static Badges *badges;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* a fuse made or taken off */
static os_unfair_lock names_lock = OS_UNFAIR_LOCK_INIT;  /* kept->names grown */

static const GDFields *gdfields;
static DestroyFn destroy; /* the game's own */

/* the game's thread */
static uint64_t nocked_arrow, nocked_ns, requested_arrow;
static char material[NAME]; /* the equipped bow's material, "" for none (read by the pouch hooks: names) */
static char attached[NAME]; /* the nocked arrow's material, "" for none (names) */
static os_unfair_lock names =
    OS_UNFAIR_LOCK_INIT; /* material and attached: the pouch hooks read them on other threads */
static char noted_none[NAME];
static unsigned picks;
static _Atomic uint64_t attached_ns, aiming_ns, fuse_from, fuse_until, last_follow, last_want;
static char before_pick[NAME]; /* the arrow's material as ZL was let go (names): the menu's pick is the next one */
static _Atomic int status_pending, zl_was, menu; /* menu: ZL held while aiming, the material menu up for it */

/* material and attached: written by the arrow's hook, read by the pouch hooks on the game's other threads */
static void name_set(char *name, const char *text) {
    os_unfair_lock_lock(&names);
    snprintf(name, NAME, "%s", text);
    os_unfair_lock_unlock(&names);
}

static void name_get(const char *name, char out[NAME]) {
    os_unfair_lock_lock(&names);
    snprintf(out, NAME, "%s", name);
    os_unfair_lock_unlock(&names);
}

/* ---- reading the game ---- */
static uint64_t bow_of(uint64_t user) {
    return game_equipped(user, DYNAMIC_EQUIPMENT_SLOT_BOW);
}

/* ---- the fuses: the bows' tags ---- */
/* a tag's text ("<material>", or an older fuse's "<material> <captured icon's number>") into f: 1, or 0 */
static int parse_fuse(const char *v, Fuse *f) {
    const char *space = strchr(v, ' ');
    const size_t len = space ? (size_t)(space - v) : strlen(v);
    char *end = NULL;
    f->material[0] = 0;
    f->icon = -1;
    if (!len || len >= NAME) {
        return 0;
    }
    memcpy(f->material, v, len);
    f->material[len] = 0;
    const long icon = space ? strtol(space + 1, &end, 10) : -1;
    f->icon = space && end != space + 1 ? (int)icon : -1;
    return 1;
}

/* a bow's fuse: 1 when it has one */
static int fuse_of(int place, Fuse *f) {
    char v[SDK_NAME] = "";
    if (place < 0 || place >= BOWS || !sdk->pouch_tag_get(POUCH_CATEGORY_BOW, place, "bow_fuse", v)) {
        v[0] = 0;
    }
    return parse_fuse(v, f);
}

static int fused_at(int place) {
    Fuse f;
    return fuse_of(place, &f);
}

/* a bow's fuse set ("" material: taken off): 1 when the SDK took it */
static int set_fuse(int place, const char *with) {
    return sdk->pouch_tag_set(POUCH_CATEGORY_BOW, place, "bow_fuse", with);
}

/* a bow's name in the pouch ("" for none) */
static void bow_name(int place, char out[NAME]) {
    if (place < 0 || !sdk_gd_stringf(sdk, out, "Pouch.Bow.Content[%d].Name", place)) {
        out[0] = 0;
    }
}

/* a material's name where it never changes once written: the game reads a fused name through the pointer it is given
   ("" when the table is full) */
static const char *interned(const char *name) {
    const char *found = "";
    os_unfair_lock_lock(&names_lock);
    const int n = atomic_load(&kept->nnames);
    for (int i = 0; i < n && !found[0]; i++) {
        found = strcmp(kept->names[i], name) == 0 ? kept->names[i] : "";
    }
    if (!found[0] && n < NAMES && name[0]) {
        snprintf(kept->names[n], NAME, "%s", name);
        atomic_store(&kept->nnames, n + 1);
        found = kept->names[n];
    }
    os_unfair_lock_unlock(&names_lock);
    return found;
}

/* ---- captured icons, from fuses made before the cells' corner icons (below): their files taken away ---- */
static void drop_icon(int number) {
    if (number >= 0) {
        (void)sdk->icon_drop(POUCH_CATEGORY_BOW, number);
    }
}

static void badges_unfused(int place);

/* a bow unfused, its icon dropped (the lock held): 1 when it was fused */
static int unfuse_locked(int place) {
    Fuse f;
    char bow[NAME];
    if (!fuse_of(place, &f)) {
        return 0;
    }
    bow_name(place, bow);
    drop_icon(f.icon);
    (void)set_fuse(place, "");
    badges_unfused(place);
    ZN_LOG("%s (place %d) unfused from %s", bow, place, f.material);
    return 1;
}

/* ---- on the game's thread: fusing, the arrow ---- */
/* the equipped bow's place, when the bow in hand is the pouch's equipped one; -1 otherwise */
static int equipped_place(uint64_t user) {
    char bow[NAME];
    char pouch[NAME];
    game_actor_name(bow_of(user), bow, NAME);
    const int place = sdk->pouch_equipped(POUCH_CATEGORY_BOW);
    bow_name(place, pouch);
    return bow[0] && strcmp(pouch, bow) == 0 ? place : -1;
}

/* the cost, n of the material: the one on the arrow (the game took it as the menu put it there) is the first, the rest
   from the pouch; 1 when paid */
static int pay(const char *what, int n) {
    if (n > 1 && !sdk->pouch_remove(what, n - 1, POUCH_REASON_SCRA_BUILD)) {
        ZN_NOTE(1, "Bow fuse needs %d of this material (you have %d)", n, sdk->pouch_count_now(what) + 1);
        return 0;
    }
    return 1;
}

/* ZN_BUTTON_ZL with a material on the arrow: the equipped bow fused with it */
static void fuse_now(uint64_t user) {
    Fuse had;
    char with[NAME];
    char bow[NAME];
    const int place = equipped_place(user);
    (void)fuse_of(place, &had);
    name_get(attached, with);
    if (place < 0 || !with[0]) {
        return;
    }
    if (strcmp(had.material, with) == 0) {
        zn_host->note("The bow is fused with this material already", 0);
        return;
    }
    const int n = (int)lround(*cost); /* read once: the note says what was taken */
    if (!pay(with, n)) {
        return;
    }
    bow_name(place, bow);
    ZN_LOCKED(&lock) {
        drop_icon(had.material[0] ? had.icon : -1);
        if (set_fuse(place, with)) {
            ZN_LOG("%s (place %d) fused with %s", bow, place, with);
        }
    }
    name_set(material, with);
    snprintf(kept->untaken, NAME, "%s", with); /* the arrow's one is paid: not given back when the arrow goes */
    noted_none[0] = 0;
    ZN_NOTE(0, "Bow fused (%d used)", n);
}

/* the menu's pick of the bow's material; a note (once) when the pouch has none to name */
static void pick_bows_material(const char *bows) {
    const int index = sdk->pouch_index(POUCH_CATEGORY_MATERIAL, bows);
    if (index >= 0 && sdk->pouch_use(POUCH_CATEGORY_MATERIAL, index)) {
        picks++;
    } else if (index < 0 && strcmp(noted_none, bows) != 0) {
        zn_host->note("Bow fuse: none of its material left to show (one is needed, none is used)", 1);
        snprintf(noted_none, sizeof noted_none, "%s", bows);
    }
}

/* the nocked arrow: its material noted (for ZN_BUTTON_ZL); without one, the bow's picked (once per arrow, once settled)
 */
static void follow_arrow(uint64_t user) {
    char now[NAME];
    char was[NAME];
    char on_arrow[NAME] = "";
    Fuse f;
    (void)fuse_of(*on ? equipped_place(user) : -1, &f);
    snprintf(now, NAME, "%s", f.material);
    name_get(material, was);
    if (strcmp(now, was) != 0) { /* written only when it changes: the pouch hooks read it */
        name_set(material, now);
    }
    const uint64_t arrow = sdk->player_nocked_arrow();
    if (arrow != nocked_arrow) {
        nocked_arrow = arrow;
        nocked_ns = zn_now_ns();
    }
    if (arrow) {
        atomic_store(&aiming_ns, zn_now_ns());
    }
    if (arrow) {
        (void)game_arrow_material(arrow, on_arrow, NAME);
    }
    name_set(attached, on_arrow);
    if (!arrow) {
        return;
    }
    if (on_arrow[0]) {
        atomic_store(&attached_ns, zn_now_ns());
        return;
    }
    if (now[0] && arrow != requested_arrow && zn_now_ns() - nocked_ns >= SETTLE_NS) {
        requested_arrow = arrow;
        pick_bows_material(now);
    }
}

/* each bow's place, name, life and fuse */
static void log_places(void) {
    SDKItem bows[BOWS];
    const int n = sdk_pouch_items(sdk, POUCH_CATEGORY_BOW, bows, BOWS);
    const int equip = sdk->pouch_equipped(POUCH_CATEGORY_BOW);
    for (int i = 0; i < n; i++) {
        Fuse f;
        const int fused = fuse_of(i, &f);
        ZN_LOG(
            "place %d %s life %d%s%s%s",
            i,
            bows[i].name,
            bows[i].count,
            i == equip ? " equipped" : "",
            fused ? ", fused with " : "",
            f.material
        );
    }
}

static void log_status(void) {
    const uint64_t user = sdk->player_equip_user();
    char bows[NAME];
    char on_arrow[NAME];
    name_get(material, bows);
    name_get(attached, on_arrow);
    ZN_LOG(
        "player %s (its user %#llx), bow's material %s (%d in the pouch), on the arrow %s (%d), %u picked",
        user ? "found" : "not found yet",
        (unsigned long long)user,
        bows[0] ? bows : "-",
        bows[0] ? sdk->pouch_count_now(bows) : 0,
        on_arrow[0] ? on_arrow : "-",
        on_arrow[0] ? sdk->pouch_count_now(on_arrow) : 0,
        picks
    );
    log_places();
}

static void at_arrow_attachment(ZNContext *c) {
    const uint64_t user = c->x[0];
    if (!user || user != sdk->player_equip_user()) {
        return;
    }
    const uint64_t until = atomic_load(&fuse_until);
    char on_arrow[NAME];
    name_get(attached, on_arrow);
    const uint64_t now = zn_now_ns();
    if (until) { /* the menu's pick: the arrow's material once it changes, or the same one (picked again) */
        char before[NAME];
        name_get(before_pick, before);
        const int landed = on_arrow[0] && (strcmp(on_arrow, before) != 0 || now > until);
        if (now > until + STALE_NS || landed || now > until) {
            atomic_store(&fuse_until, 0);
        }
        if (landed && now <= until + STALE_NS && *on) { /* a later aim (not seen meanwhile): no fuse */
            ZN_LOG(
                "the menu's pick %s on the arrow %llu ms after ZL",
                on_arrow,
                (unsigned long long)((now - atomic_load(&fuse_from)) / 1000000ULL)
            );
            fuse_now(user);
        }
    }
    if (zn_every(&last_follow, FOLLOW_NS)) { /* many calls a frame: every few milliseconds is enough */
        follow_arrow(user);
    }
    if (atomic_exchange(&status_pending, 0)) {
        log_status();
    }
}

/* the material named by a pouch call's x1 (&name); "" when it cannot be read */
static void call_material(const ZNContext *c, char out[NAME]) {
    (void)game_cstr(c->x[1], out, NAME);
}

/* the arrow code's pouch check and take: the fused bow's material passes and is not taken */
/* the call's material is the fused bow's */
static int is_bows_material(const char *name) {
    char bows[NAME];
    name_get(material, bows);
    return *on && bows[0] && strcmp(name, bows) == 0;
}

static void at_check(ZNContext *c) {
    char name[NAME];
    call_material(c, name);
    if (is_bows_material(name)) {
        c->x[0] = 1;
        c->skip = ZN_SKIP;
    }
}

static void at_take(ZNContext *c) {
    char name[NAME];
    call_material(c, name);
    if (is_bows_material(name)) {
        c->skip = ZN_SKIP;
        snprintf(kept->untaken, NAME, "%s", name);
    } else if (strcmp(name, kept->untaken) == 0) { /* taken now: the untaken one was shot */
        kept->untaken[0] = 0;
    }
}

/* an unshot arrow's material goes back: one the pouch did not give is not given back */
static void at_give_back(ZNContext *c) {
    char name[NAME];
    call_material(c, name);
    if (name[0] && strcmp(name, kept->untaken) == 0) {
        c->skip = ZN_SKIP;
        kept->untaken[0] = 0;
    }
}

/* ---- the stand-in attachment: game data fields the SDK asks bow_fuse for (gdfields) ---- */
/* a bow's "Combined" (its fused material's struct): a fused bow's is the stand-in, at the bow's place */
static int bow_combined(const GDEntry *e, uint32_t hash, void *out) {
    const int place = (int)e->index;
    (void)hash;
    if (!*on || !e->record || e->record != kept->bow_desc || !fused_at(place)) {
        return 0;
    }
    GDEntry *stand_in = out;
    *stand_in = (GDEntry){(uint64_t)(uintptr_t)kept->synth, (uint32_t)place, 1, {0}};
    return 1;
}

/* the stand-in's Name: the material's (never changed once given: the game keeps the pointer) */
static int synth_name(const GDEntry *e, uint32_t hash, void *out) {
    Fuse f;
    const char *name = NULL;
    (void)hash;
    (void)fuse_of((int)e->index, &f);
    name = interned(f.material); /* "" once unfused */
    memcpy(out, (const void *)&name, sizeof name);
    return 1;
}

/* its IsValid: no captured icon (the cells draw the bow's own, the material's in its corner) */
static int synth_valid(const GDEntry *e, uint32_t hash, void *out) {
    (void)e;
    (void)hash;
    *(uint8_t *)out = 0;
    return 1;
}

/* the fields, in or out (an add replaces bow_fuse's earlier one: a reload) */
static void fields(int in) {
    const uint64_t synth = (uint64_t)(uintptr_t)kept->synth;

    const struct {
        uint64_t record;
        uint32_t hash;
        int kind;
        GDAnswerFn fn;
    } all[] = {
        {0, GD_HASH_COMBINED, GD_FIELD_STRUCT, bow_combined},
        {synth, GD_HASH_NAME, GD_FIELD_STRING, synth_name},
        {synth, GD_HASH_IS_VALID, GD_FIELD_BOOL, synth_valid},
    };

    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (in) {
            (void)gdfields->add(all[i].record, -1, all[i].hash, all[i].kind, all[i].fn);
        } else {
            (void)gdfields->remove(all[i].record, -1, all[i].hash, all[i].kind);
        }
    }
}

/* "Destroy fused material" on a bow: unfused */
static void my_destroy(void *mgr, uint32_t category, int index) {
    if (category != POUCH_CATEGORY_BOW) {
        destroy(mgr, category, index);
        return;
    }
    ZN_LOCKED(&lock) {
        if (unfuse_locked(index)) {
            (void)sdk->menu_refresh(); /* the title unfused too, as a sword's is */
        }
    }
}

/* the bows' descriptor (a bow's entry's record: the stand-in's key), learned again (a load, the menu's bows) */
static void learn_bows(void) {
    const uint64_t record = sdk->gd_record("Pouch.Bow.Content[0].Name");
    if (record) {
        kept->bow_desc = record;
    }
}

/* ---- the pause menu's checks ---- */
/* the bows' item pass: the bows' descriptor learned before it reads them */
static void at_bow_pass(ZNContext *c) {
    (void)c;
    learn_bows();
}

/* ---- a fused bow's cell: the bow's own icon, the material's in its top right corner ----
   The material's icon is the game's, as a texture from the SDK (icon.texture: loaded as a cell loads its item's, a few
   frames after it is first asked for; want_icons asks for every fused bow's as a save's fuses come back, so the first
   picker or inventory already has them; a cell waits for one still loading). It is drawn
   by the cell's P_HeartMark_00 (a food's heart; hidden for a bow, and no animation drives it), its texture, colours,
   place and size the badge's; before the cell is set up for anything else, the pane's own again (the game then sets it
   up as it would). The icon's corner sparkle (P_Effect_00) was tried first: its animation keeps it hidden. */
static uint64_t badge_pane(uint64_t cell) {
    const uint64_t layout = cell ? game_u64(cell + PAUSE_CELL_LAYOUT) : 0;
    return layout ? game_pane_find(game_u64(layout + LAYOUT_ROOT), "P_HeartMark_00") : 0;
}

/* whether a badge's material is still on its pane (not: its pane rebuilt since, the inventory made anew) */
static int badge_live(const Badge *b) {
    const uint64_t slot = b->shown ? game_pane_texture_slot(b->pane) : 0;
    return slot && game_u64(slot) == b->tex_now;
}

/* the badge on a pane (add: a free one taken when it has none, else one no longer live), NULL for none */
static Badge *badge_on(uint64_t pane, int add) {
    Badge *free_one = NULL;
    for (int i = 0; pane && i < BADGES; i++) {
        if (badges->badge[i].pane == pane) {
            return &badges->badge[i];
        }
        free_one = (free_one || badges->badge[i].pane) ? free_one : &badges->badge[i];
    }
    for (int i = 0; pane && add && !free_one && i < BADGES; i++) {
        free_one = badges->badge[i].waiting || badge_live(&badges->badge[i]) ? NULL : &badges->badge[i];
    }
    if (add && free_one) {
        memset(free_one, 0, sizeof *free_one);
        free_one->pane = pane;
    }
    return add ? free_one : NULL;
}

/* the pane's own texture, colours, place, size and visibility back (only where the material's is still on it: a pane
   rebuilt since, the inventory made anew, is not this one), the badge free */
static void badge_off(Badge *b) {
    if (badge_live(b)) {
        game_pane_set_look(b->pane, &b->own);
    }
    memset(b, 0, sizeof *b);
}

/* the material's icon on the pane once it is loaded: 1 when drawn */
static int badge_draw(Badge *b) {
    const uint64_t tex = sdk->icon_texture(b->material);
    if (tex && !b->shown) {
        b->shown = game_pane_look(b->pane, &b->own);
    }
    if (!tex || !b->shown) {
        return 0;
    }
    /* the texture's own colours (not the heart's red tint), in the corner, shown */
    const GamePaneLook mine =
        {tex, 0, 0xffffffffU, {BADGE_AT, BADGE_AT}, {BADGE_SCALE, BADGE_SCALE}, (uint8_t)(b->own.flags | PANE_VISIBLE)};
    b->tex_now = tex;
    game_pane_set_look(b->pane, &mine);
    return 1;
}

/* a cell about to be set up (x1 the cell): its pane the game's own again, till the bows' pass (below) puts a material
   on it */
static void at_any_cell(ZNContext *c) {
    Badge *b = badge_on(badge_pane(c->x[1]), 0);
    if (b) {
        badge_off(b);
    }
}

/* a bow's cell set up (x1 the cell, w2 the bow's place): a fused one's material on it */
static void at_bow_cell(ZNContext *c) {
    const ZNArgs *a = (const ZNArgs *)(uintptr_t)c->args;
    Fuse f;
    if (!*on || !fuse_of((int)a->x[2], &f)) {
        return;
    }
    Badge *b = badge_on(badge_pane(a->x[1]), 1);
    if (b) {
        b->place = (int)a->x[2];
        snprintf(b->material, NAME, "%s", f.material);
        b->waiting = !badge_draw(b);
    }
}

/* a bow unfused: its cells' material gone now (the menu shows them on) */
static void badges_unfused(int place) {
    for (int i = 0; i < BADGES; i++) {
        if (badges->badge[i].pane && badges->badge[i].place == place) {
            badge_off(&badges->badge[i]);
        }
    }
}

/* each frame: cells waiting for their material's icon (a pane gone meanwhile: its badge too), and the shown ones
   visible (the layouts' calculation, on other threads, writes the pane's flags back as it read them: a show made
   meanwhile is lost) */
static void badges_frame(void) {
    for (int i = 0; i < BADGES; i++) {
        Badge *b = &badges->badge[i];
        if (b->pane && b->waiting) {
            b->waiting = game_pane_named(b->pane, "P_HeartMark_00") && !badge_draw(b);
        } else if (b->pane && badge_live(b) && !(game_u8(b->pane + PANE_FLAGS) & PANE_VISIBLE)) {
            game_pane_show(b->pane, 1);
        }
    }
}

static void at_pane_check(ZNContext *c) {
    if (*on && (uint32_t)c->x[21] == POUCH_CATEGORY_BOW && fused_at((int)c->x[22])) {
        c->skip = ZN_SKIP; /* on to the attachment's part */
    }
}

static void at_title_check(ZNContext *c) {
    if (*on && (uint32_t)c->x[8] == POUCH_CATEGORY_BOW && fused_at((int)game_u32(c->x[29] - 0x10))) {
        c->skip = ZN_SKIP;
    }
}

static void at_actions_switch(ZNContext *c) {
    if (*on && (uint32_t)c->x[8] == POUCH_CATEGORY_BOW && fused_at((int)c->x[21])) {
        c->x[10] = AT(zn_host, game.at.pause_actions_weapon_case);
    }
}

/* a bow's fused name: its "_Name" for the "_BaseName" it lacks */
static void at_base_name(ZNContext *c) {
    char text[NAME];
    if (!game_cstr(c->x[2], text, sizeof text)) { /* read fault-safe first: the label is the game's */
        return;
    }
    const size_t n = strlen(text);
    const uint64_t label = game_u64(c->x[2]);
    if (label && n > 9 && strncmp(text, "Weapon_Bow_", 11) == 0 && strcmp(text + n - 9, "_BaseName") == 0) {
        memcpy((char *)(uintptr_t)(label + n - 9), "_Name", 6);
    }
}

/* ---- ZL while aiming: the material menu, as Up opens it; let go, the material picked fused to the bow ---- */
static void pad(int style, int n, ZNNpad *o) {
    (void)style;
    if (n < 1) {
        return;
    }
    const int held = (o[0].buttons & ZN_BUTTON_ZL) != 0;
    const int was = atomic_exchange(&zl_was, held);
    if (held && !was && *on && zn_now_ns() - atomic_load(&aiming_ns) < SEEN_NS) {
        atomic_store(&menu, 1);
    }
    if (!atomic_load(&menu)) {
        return;
    }
    if (o[0].buttons & ZN_BUTTON_B) { /* B: the menu closed as the game closes it, nothing fused */
        atomic_store(&menu, 0);
        return;
    }
    if (held) { /* the game sees Up held, not ZL */
        for (int k = 0; k < n; k++) {
            o[k].buttons = (o[k].buttons & ~(uint64_t)ZN_BUTTON_ZL) | ZN_BUTTON_UP;
        }
        return;
    }
    atomic_store(&menu, 0); /* let go: Up too (this read has neither); the pick goes on the arrow, then the fuse */
    char now_on[NAME];
    name_get(attached, now_on);
    name_set(before_pick, now_on);
    atomic_store(&fuse_from, zn_now_ns());
    atomic_store(&fuse_until, zn_now_ns() + FUSE_WAIT_NS);
}

/* ---- the control guide's hint ---- */
enum {
    MSG = 0x18,         /* a message (msg_init) */
    SCREENS_MOST = 512, /* the UI's screens' index entries looked at */
};

/* the control guide's screen (the UI's index of its screens by name hash, as guide_release finds it): 0 for none */
static uint64_t guide_screen(void) {
    const uint64_t ui = game_u64(game_global(game.at.ui_screens));
    const uint64_t index = ui ? game_u64(ui + UI_SCREEN_INDEX) : 0;
    const uint64_t entries = index ? game_u64(index + SCREEN_INDEX_ENTRIES) : 0;
    const uint32_t n = entries ? GAME(uint32_t, index + SCREEN_INDEX_COUNT) : 0;
    for (uint32_t i = 0; i < n && i < SCREENS_MOST; i++) {
        if (GAME(uint32_t, entries + (8ULL * i)) == GUIDE_SCREEN_HASH) {
            const uint32_t place = GAME(uint32_t, entries + (8ULL * i) + 4);
            return place < GAME(uint32_t, ui + UI_SCREEN_COUNT)
                     ? game_u64(game_u64(ui + UI_SCREEN_LIST) + (8ULL * place))
                     : 0;
        }
    }
    return 0;
}

/* a slot's part pane (alpha 0: a slot the guide's set does not use) */
static uint64_t slot_pane(uint64_t slot) {
    const uint64_t layout = slot ? game_u64(slot + GUIDE_SLOT_LAYOUT) : 0;
    return layout ? game_u64(layout + LAYOUT_ROOT) : 0;
}

static uint64_t hint_slot; /* the slot the hint is in (its pane's alpha back to 0: the guide built anew) */

/* each frame: while the guide shows its aiming set, its next free slot "Fuse to Bow  ZL", filled as the guide fills */
static void guide_hint(void) {
    static const char *const file_name = "LayoutMsg/CtrlGuide_00";
    static const char *const label = "0090";
    const uint64_t screen = *on ? guide_screen() : 0;
    const uint64_t types = screen ? GAME(uint64_t, screen + GUIDE_TYPES) : 0;
    if (!types || __builtin_ctzll(types) != GUIDE_TYPE_AIM) {
        return;
    }
    if (hint_slot && slot_pane(hint_slot) && GAME(uint8_t, slot_pane(hint_slot) + PANE_ALPHA) != 0) {
        return; /* filled since the guide last built */
    }
    const uint32_t n = GAME(uint32_t, screen + GUIDE_SLOT_COUNT);
    const uint64_t slots = game_u64(screen + GUIDE_SLOTS);
    uint64_t slot = 0;
    for (uint32_t i = 0; i < n && slots && !slot; i++) {
        const uint64_t s = game_u64(slots + (8ULL * i));
        const uint64_t pane = slot_pane(s);
        if (pane && GAME(uint8_t, pane + PANE_ALPHA) == 0) {
            slot = s;
        }
    }
    if (!slot) {
        return; /* every slot used */
    }
    hint_slot = slot;
    _Alignas(16) uint8_t msg[MSG] = {0};
    game.guide_slot_key(slot, GUIDE_KEY_ZL);
    game.msg_init(msg);
    if (game.msg_get(msg, &file_name, &label, 1) & 1) {
        game.guide_slot_text(slot, msg);
    }
    GAME(uint8_t, slot_pane(slot) + PANE_ALPHA) = 0xff;
    game.guide_slot_show(slot, 0);
    game.ui_align_again(screen, game.ui_layout_pane(game_u64(screen + GUIDE_LAYOUT), "A_Align_00"));
}

/* every WANT_NS: each fused bow's material icon asked for, so the SDK loads it (and keeps it) before a cell shows it:
   the fuses a save brings back, a new fuse */
static void want_icons(void) {
    if (!*on || !zn_every(&last_want, WANT_NS)) {
        return;
    }
    for (int i = 0; i < BOWS; i++) {
        Fuse f;
        if (fuse_of(i, &f)) {
            (void)sdk->icon_texture(f.material);
        }
    }
}

/* each frame: the guide's hint, the cells' material icons */
static void frame(void) {
    guide_hint();
    want_icons();
    badges_frame();
}

/* ---- the SDK's events ---- */
/* a fused bow gone from the pouch (its tag dropped: "to": -1): its icon with it */
static void tag_moved(const char *name, const void *data, size_t n) {
    const char *json = data;
    const char *value = n && json[n - 1] == 0 ? strstr(json, "\"value\": \"") : NULL;
    Fuse f = {"", -1};
    (void)name;
    if (!value || !strstr(json, "\"mod\": \"bow_fuse\"") || !strstr(json, "\"to\": -1")
        || !parse_fuse(value + 10, &f)) {
        return;
    }
    ZN_LOCKED(&lock) {
        drop_icon(f.icon);
    }
    ZN_LOG("a bow fused with %s gone from the pouch", f.material);
}

/* the fuses kept before the SDK's tags ("fuse.<place>" in bow_fuse's store) onto their bows, once */
static void old_fuses(void) {
    for (int i = 0; i < BOWS; i++) {
        char key[16];
        char bow[NAME];
        char was[NAME];
        char with[NAME];
        int life = 0;
        int value = 0;
        int icon = -1;
        unsigned type = 0;
        snprintf(key, sizeof key, "fuse.%d", i);
        if (sdk_store_scanf(sdk, key, "%d %u %d %63s %63s %d", &life, &type, &value, was, with, &icon) == 6) {
            bow_name(i, bow);
            drop_icon(icon);
            if (strcmp(bow, was) == 0 && !fused_at(i) && set_fuse(i, with)) {
                ZN_LOG("%s (place %d): its fuse with %s now the SDK's tag", bow, i, with);
            }
        }
        (void)sdk->store_set("bow_fuse", key, "");
    }
}

/* a save applied: its fuses are the bows' tags now; a captured icon of an older fuse taken away (the cells draw the
   material's own icon now) */
static void game_loaded(const char *name, const void *data, size_t n) {
    (void)name;
    (void)data;
    (void)n;
    learn_bows();
    old_fuses();
    ZN_LOCKED(&lock) {
        for (int i = 0; i < BOWS; i++) {
            Fuse f;
            if (fuse_of(i, &f) && f.icon >= 0) {
                drop_icon(f.icon);
                (void)set_fuse(i, f.material);
            }
        }
    }
}

/* "bowfuse": the state in the log (while aiming); "bowfuse clear": every bow unfused */
static void command(const char *line) {
    if (strcmp(line, "bowfuse") == 0) {
        atomic_store(&status_pending, 1);
    } else if (strcmp(line, "bowfuse clear") == 0) {
        ZN_LOCKED(&lock) {
            for (int i = 0; i < BOWS; i++) {
                (void)unfuse_locked(i);
            }
        }
        ZN_LOG("every bow unfused");
    }
}

/* the replaced destroy (its original kept), then the hooks */
static const ZNSite SITES[] = {
    ZN_REPLACE("pouch_destroy_attachment", my_destroy, &destroy),
    ZN_HOOK("equipment_arrow_attachment", at_arrow_attachment),
    ZN_HOOK("arrow_material_check", at_check),
    ZN_HOOK("arrow_material_take", at_take),
    ZN_HOOK("arrow_material_give_back_call", at_give_back),
    ZN_HOOK("attachment_return_call", at_give_back),
    ZN_HOOK("pause_bow_item_pass", at_bow_pass),
    ZN_HOOK("pause_item_cell_setup", at_any_cell),
    ZN_POSTFIX("pause_bow_item_pass", at_bow_cell),
    ZN_HOOK("pause_details_category_test", at_pane_check),
    ZN_HOOK("pause_title_category_test", at_title_check),
    ZN_HOOK("pause_actions_switch", at_actions_switch),
    ZN_HOOK("fused_name_base_lookup", at_base_name),
    ZN_HOOK("fused_name_base_lookup2", at_base_name),
};

ZN_MOD(bow_fuse, 60, "bow_fuse", "Fuse a material to a bow: its arrows get it free", "Bow fuse", NULL) {
    int fresh = 0;
    on = h->sw("bow_fuse");
    cost = h->value("bow_fuse.cost", "Bow fuse cost (materials)", 1, 41, 5); /* 1 to 41: the panel steps by 1 */
    kept = h->keep_fresh("bow_fuse.kept4", sizeof(Kept), &fresh);
    badges = h->keep("bow_fuse.badges2", sizeof(Badges));
    sdk = sdk_use(h);
    gdfields = sdk_gdfields(h);
    if (!cost || !kept || !badges || !sdk || !gdfields || !game_resolve()) {
        return 0;
    }
    h->on_event("game_loaded", game_loaded);
    h->on_event("pouch_tag", tag_moved);
    h->on_pad(pad);
    h->on_command(command);
    hint_slot = 0;
    h->on_frame(frame);
    if (!ZN_SITES(SITES)) {
        return 0;
    }
    learn_bows(); /* a reload mid-game: the pouch is there */
    fields(1);
    return 1;
}

/* before an unload: the SDK's fields answered by the game again (this library's code is going), the cells' panes
   their own again (the icons stay loaded, in kept memory; a reload keeps the badges there too, for the next build) */
ZN_STOP {
    if (gdfields && kept) {
        fields(0);
    }
    for (int i = 0; badges && i < BADGES; i++) {
        badge_off(&badges->badge[i]);
    }
    return 1;
}
