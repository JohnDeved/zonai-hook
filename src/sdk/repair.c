/* Main-thread equipment repair. No name lookup or fallback to another item. */
#include "repair.h"

#include <stdlib.h>
#include <string.h>

/* ---- an item's life when new ---- */
enum { LIMITS = 320 };

static struct {
    char name[SDK_NAME];
    int life;
} limits[LIMITS];

static int nlimits;

int repair_limits(const char *path) {
    char line[SDK_NAME + 32];
    FILE *f = fopen(path, "r");
    nlimits = 0;
    if (!f) {
        return -1;
    }
    while (nlimits < LIMITS && fgets(line, sizeof line, f)) {
        char *space = strchr(line, ' ');
        const long life = space ? strtol(space + 1, NULL, 10) : 0;
        if (!space || space == line || space - line >= SDK_NAME || life <= 0 || life > 9999) {
            continue;
        }
        *space = 0;
        snprintf(limits[nlimits].name, SDK_NAME, "%s", line);
        limits[nlimits++].life = (int)life;
    }
    (void)fclose(f);
    return nlimits;
}

int repair_limit(const char *name) {
    for (int i = 0; i < nlimits; i++) {
        if (!strcmp(limits[i].name, name)) {
            return limits[i].life;
        }
    }
    return 0;
}

static int equipped(const GearType *g, int index) {
    int current = -1;
    return sdk_gd_get_int(g->index, &current) && current == index;
}

/* a place as the game data has it: 1, or 0 when it cannot be read (its name "" for a free one) */
static int read_row(const GearType *g, int index, RepairWeapon *item) {
    char path[SDK_PATH];
    *item = (RepairWeapon){.index = index};
    if (index < 0 || index >= sdk_gd_size(g->content)) {
        return 0;
    }
#define FIELD(get, suffix, dst)                                                 \
    do {                                                                        \
        snprintf(path, sizeof path, "%s[%d]." suffix, g->content, index); \
        if (!get(path, dst))                                                    \
            return 0;                                                           \
    } while (0)
    FIELD(sdk_gd_get_string, "Name", item->name);
    if (!item->name[0]) {
        return 1;
    }
    FIELD(sdk_gd_get_int, "Life", &item->life);

    FIELD(sdk_gd_get_enum, "Effect.Type", item->effect);
    FIELD(sdk_gd_get_int, "Effect.Value", &item->value);
    if (g->category != POUCH_CATEGORY_BOW) {
        FIELD(sdk_gd_get_int, "ExtraLife", &item->extra);
        FIELD(sdk_gd_get_bool, "Combined.IsValid", &item->fused);
    }
    if (item->fused == 1) {
        FIELD(sdk_gd_get_string, "Combined.Name", item->fusion);
        FIELD(sdk_gd_get_int, "Combined.Life", &item->fused_life);
        FIELD(sdk_gd_get_int, "Combined.SerialNumber", &item->icon);
    }
#undef FIELD
    return 1;
}

/* Do not guess how an outstanding fusion life pool or a durability bonus is spent. */
static enum RepairBar excluded(const GearType *g, const RepairWeapon *item) {
    const int none = !strcmp(item->effect, "None") && item->value == 0;
    const int fusion = item->fused == 0 || (item->fused == 1 && item->fusion[0]);
    if (!strcmp(item->name, "Weapon_Sword_070")) {
        return BAR_MASTER;
    }
    if (item->extra != 0) {
        return BAR_EXTRA;
    }
    if (!strncmp(item->effect, "DurabilityUp", 12)) {
        return BAR_DURABILITY;
    }
    if (none && fusion) {
        return item->life > 0 ? BAR_NONE : BAR_UNKNOWN;
    }
    const int attack = g->category == POUCH_CATEGORY_WEAPON && item->fused == 0 && !strcmp(item->effect, "AttackUpPlus")
                    && item->value > 0;
    if (!attack) {
        return BAR_BONUS;
    }
    return item->life > 0 ? BAR_NONE : BAR_UNKNOWN;
}

static int read_item(const GearType *g, int index, RepairWeapon *item) {
    return read_row(g, index, item) && item->name[0] && excluded(g, item) == BAR_NONE;
}

static int same_row(const RepairWeapon *a, const RepairWeapon *b, int life) {
    return b->index == a->index && b->life == life && b->extra == a->extra && b->value == a->value
        && b->fused == a->fused && b->fused_life == a->fused_life && b->icon == a->icon && !strcmp(b->name, a->name)
        && !strcmp(b->effect, a->effect) && !strcmp(b->fusion, a->fusion);
}

static int life_is(uint64_t actor, int expected, int *maximum) {
    int now = 0;
    Call *call = actor ? call_begin("QueryActorLife") : NULL;
    int ok = call && call_run(call, actor) && call_get_int(call, "Now", &now) && now == expected
          && call_get_int(call, "Max", maximum);
    call_end(call);
    return ok;
}

static int unchanged(const RepairPlan *p, int expected) {
    RepairWeapon row;
    return !sdk_loading() && p->player && sdk_player_actor() == p->player && read_item(p->gear, p->before.index, &row)
        && same_row(&p->before, &row, expected);
}

/* ---- a whole category ---- */
/* what the item in a place could be repaired to (an equipped one: as its actor has it), and why not */
static void judge(RepairShelf *s, const GearType *g, int i) {
    const RepairWeapon *item = &s->row[i];
    int maximum = 0;
    s->bar[i] = excluded(g, item);
    s->maximum[i] = repair_limit(item->name);
    if (s->bar[i] != BAR_NONE) {
        return;
    }
    if (i == s->equip) {
        s->maximum[i] = life_is(sdk_player_equipped(g->actor_slot), item->life, &maximum) ? maximum : 0;
    }
    if (s->maximum[i] <= 0) {
        s->bar[i] = BAR_UNKNOWN;
    } else if (item->life >= s->maximum[i]) {
        s->bar[i] = BAR_FULL;
    }
}

int repair_shelf(RepairShelf *s, enum GearKind kind) {
    *s = (RepairShelf){.equip = -1};
    if ((unsigned)kind >= GEAR_COUNT || sdk_loading() || !sdk_player_actor()) {
        return 0;
    }
    const GearType *g = &gear_types[kind];
    const int size = sdk_gd_size(g->content);
    if (size <= 0 || size > SHELF || !sdk_gd_get_int(g->index, &s->equip) || s->equip >= size) {
        return 0;
    }
    for (int i = 0; i < size; i++) {
        if (!read_row(g, i, &s->row[i])) {
            if (!s->row[i].name[0]) {
                return 0;
            }
            snprintf(s->row[i].effect, SDK_NAME, "?"); /* one place not understood: listed, never repaired */
            s->bar[i] = BAR_UNKNOWN;
        } else if (s->row[i].name[0]) {
            judge(s, g, i);
        }
    }
    s->size = size;
    return 1;
}

int repair_shelf_same(const RepairShelf *was, const RepairShelf *now, int index, int life) {
    if (was->size <= 0 || was->size != now->size || was->equip != now->equip) {
        return 0;
    }
    for (int i = 0; i < was->size; i++) {
        if (!same_row(&was->row[i], &now->row[i], i == index ? life : was->row[i].life)) {
            return 0;
        }
    }
    return 1;
}

int repair_capture(RepairPlan *p, int selected) {
    return repair_target(p, MELEE, selected);
}

int repair_target(RepairPlan *p, enum GearKind kind, int selected) {
    *p = (RepairPlan){0};
    if ((unsigned)kind >= GEAR_COUNT) return 0;
    p->gear = &gear_types[kind];
    if (sdk_loading() || !equipped(p->gear, selected) || !read_item(p->gear, selected, &p->before)) {
        return 0;
    }
    p->player = sdk_player_actor();
    p->actor = sdk_player_equipped(p->gear->actor_slot);
    int matched = life_is(p->actor, p->before.life, &p->maximum) && p->maximum > p->before.life
               && unchanged(p, p->before.life) && equipped(p->gear, selected)
               && sdk_player_equipped(p->gear->actor_slot) == p->actor;
    p->equip = selected;
    p->state = matched ? PLAN_CAPTURED : PLAN_EMPTY;
    return matched;
}

/* The item in this place, equipped or not. One that is not equipped has no actor: its maximum is the game's own table's,
   and it stays where it is. */
int repair_choose(RepairPlan *p, enum GearKind kind, int index) {
    if ((unsigned)kind < GEAR_COUNT && equipped(&gear_types[kind], index)) {
        return repair_target(p, kind, index);
    }
    *p = (RepairPlan){0};
    if ((unsigned)kind >= GEAR_COUNT || sdk_loading() || !sdk_gd_get_int(gear_types[kind].index, &p->equip)) {
        return 0;
    }
    p->gear = &gear_types[kind];
    p->stowed = 1;
    p->player = sdk_player_actor();
    if (p->equip == index || !read_item(p->gear, index, &p->before)) {
        return 0;
    }
    p->maximum = repair_limit(p->before.name);
    if (p->maximum <= p->before.life || !unchanged(p, p->before.life) || !equipped(p->gear, p->equip)) {
        return 0;
    }
    p->state = PLAN_CAPTURED;
    return 1;
}

/* the item is in the pouch only: not equipped, and nothing about what is equipped has changed for a stowed one */
static int detached(const RepairPlan *p) {
    if (p->stowed) {
        return p->equip != p->before.index && equipped(p->gear, p->equip);
    }
    return equipped(p->gear, -1) && !sdk_player_equipped(p->gear->actor_slot);
}

enum RepairResult repair_store(RepairPlan *p) {
    char path[SDK_PATH];
    if (p->state != PLAN_CAPTURED) {
        return REPAIR_REFUSED;
    }
    p->state = PLAN_EMPTY;
    if (!unchanged(p, p->before.life) || !detached(p)) {
        return REPAIR_REFUSED;
    }
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, p->before.index);
    pouch_raised(p->gear->category, p->before.index, p->maximum); /* a tag (a bow's fuse) stays on it */
    if (!sdk_gd_set_int(path, p->maximum)) {
        return REPAIR_REFUSED;
    }
    pouch_dirty(p->gear->category);
    p->state = PLAN_SUBMITTED;
    return REPAIR_PENDING;
}

enum RepairResult repair_check(const RepairPlan *p, int active) {
    int maximum = 0;
    if (p->state != PLAN_SUBMITTED || !unchanged(p, p->maximum)) {
        return REPAIR_REFUSED;
    }
    if (!active) {
        return detached(p) ? REPAIR_STORED : REPAIR_REFUSED;
    }
    uint64_t actor = sdk_player_equipped(p->gear->actor_slot);
    return equipped(p->gear, p->before.index) && life_is(actor, p->maximum, &maximum) && maximum == p->maximum
                && sdk_player_equipped(p->gear->actor_slot) == actor
             ? REPAIR_ACTIVE
             : REPAIR_REFUSED;
}

/* The request has already observed both an empty index and no actor before
   storing. A subsequent native selection can publish its index before its
   actor appears. Only undo our old, inactive row. Never select anything on
   cancellation or infer the target from a name or the new active actor. */
static int inactive_target(const RepairPlan *p, int life) {
    int index = -1;
    if (!unchanged(p, life) || !sdk_gd_get_int(p->gear->index, &index)) {
        return 0;
    }
    if (index == -1) {
        return detached(p);
    }
    if (index < 0 || index == p->before.index || index >= sdk_gd_size(p->gear->content)) {
        return 0;
    }
    char path[SDK_PATH];
    int other_life = 0;
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, index);
    return sdk_gd_get_int(path, &other_life) && other_life > 0 && equipped(p->gear, index);
}

/* Cancellation before native equip only. Never write to a changed row, to an
   active weapon or after loading. A submitted change still needs readback. */
int repair_revert(RepairPlan *p) {
    char path[SDK_PATH];
    if (p->state != PLAN_SUBMITTED || p->before.life <= 0 || p->before.life >= p->maximum
        || !inactive_target(p, p->maximum)) {
        return 0;
    }
    p->state = PLAN_EMPTY;
    snprintf(path, sizeof path, "%s[%d].Life", p->gear->content, p->before.index);
    if (!sdk_gd_set_int(path, p->before.life)) {
        return 0;
    }
    pouch_dirty(p->gear->category);
    p->state = PLAN_REVERTING;
    return 1;
}

int repair_reverted(const RepairPlan *p) {
    return p->state == PLAN_REVERTING && inactive_target(p, p->before.life);
}
