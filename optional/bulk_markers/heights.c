/* The marks' height chevrons (src/sdk/chevron.h says when): made after the marks are picked, for the player's height
   then. A dot's is inside it, and it is then the size of the SDK's icon the chevron is drawn for. A group's disc holds
   its count: its chevron is on its rim, over or under it, and says only what is so of every dot in it: all above the
   player, or all below, by the nearest one's height; none for a group with both, or with a dot whose height is not
   known. Each keeps the one drawn last for the hysteresis: a byte a dot of the batch (a group: its first dot's). */
#include "../../src/sdk/chevron.h"
#include "bulk.h"

/* the nearest of a mark's heights, from the player: 0 when the player is among them */
static float nearest(const BulkMark *m, float player) {
    return m->low > player ? m->low - player : m->high < player ? m->high - player : 0.0F;
}

int bulk_heights(const BulkSnap *s, const BulkView *v, BulkPick *p) {
    int changed = 0;
    p->up = p->down = 0;
    for (int i = 0; i < p->n; i++) {
        BulkMark *m = &p->mark[i];
        int8_t *was = &s->shown[m->place];
        int now = 0;
        if (m->tall && v->player_known && (m->rgba & 0xffU)) { /* (a ring's middle is what it is round) */
            now = zn_chevron_of(nearest(m, v->player_y), *was);
        }
        *was = (int8_t)now;
        p->up += now > 0;
        p->down += now < 0;
        const int white = m->count > 1 || zn_chevron_colour(m->rgba) == 0xffffffffU;
        const int chevron = now * (white ? 2 : 1);
        changed |= chevron != m->chevron;
        m->chevron = chevron;
        if (m->count == 1 && (m->rgba & 0xffU)) {
            m->radius = now ? ZN_CHEVRON_DOT : p->dot_radius;
        }
    }
    return changed;
}
