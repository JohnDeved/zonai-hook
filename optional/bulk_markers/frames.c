/* Which picture of the game shows which view of the map. The game draws a frame on its main thread, a thread of its own
   gives the picture to the port's renderer (nvnQueuePresentTexture), which numbers it, and a third puts the newest one
   given into the window's drawable at the display's next turn, leaving out the older ones (nvn_mtl.m: g_pq, the "ticket").
   So a view is kept with its draw, then under its picture's number, and taken by that number as the picture goes to the
   screen: whatever is late, left out or shown twice, marks and map are of one draw. Nothing here waits, guesses or looks
   ahead. */
#include "bulk.h"

#include <os/lock.h>

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static BulkFrame last; /* under lock; seq 0: none */
static int waiting;    /* last has not gone to the renderer */

static struct {
    uint64_t ticket;
    BulkFrame f;
} given[FRAMES_KEPT]; /* under lock */

void frames_clear(void) {
    os_unfair_lock_lock(&lock);
    memset(given, 0, sizeof given);
    memset(&last, 0, sizeof last);
    waiting = 0;
    os_unfair_lock_unlock(&lock);
}

void frames_drawn(const BulkFrame *f) {
    os_unfair_lock_lock(&lock);
    last = *f;
    waiting = 1;
    os_unfair_lock_unlock(&lock);
}

int frames_last(BulkFrame *f) {
    os_unfair_lock_lock(&lock);
    *f = last;
    os_unfair_lock_unlock(&lock);
    return f->seq != 0;
}

/* (a draw is one picture's: a second picture without a draw of its own has none) */
int frames_given(uint64_t ticket, uint64_t now_ns) {
    os_unfair_lock_lock(&lock);
    const int has = waiting;
    const int i = (int)(ticket % FRAMES_KEPT);
    given[i].ticket = has ? ticket : 0;
    if (has) {
        given[i].f = last;
        given[i].f.given_ns = now_ns;
    }
    waiting = 0;
    os_unfair_lock_unlock(&lock);
    return has;
}

int frames_of(uint64_t ticket, BulkFrame *f) {
    os_unfair_lock_lock(&lock);
    const int i = (int)(ticket % FRAMES_KEPT);
    const int has = ticket && given[i].ticket == ticket;
    if (has) {
        *f = given[i].f;
    }
    os_unfair_lock_unlock(&lock);
    return has;
}

/* Every number taken off the renderer's queue is either shown (counted in shown) or left out (merged), in order; the
   pictures MetalFX makes between two of the game's are counted in shown and in generated, and go before their game
   picture, whose number is not taken yet. */
uint64_t frames_ticket(const BulkCounts *now, const BulkCounts *before, int *between) {
    *between = now->generated != before->generated;
    return now->shown - now->generated + now->merged + (uint64_t)*between;
}
