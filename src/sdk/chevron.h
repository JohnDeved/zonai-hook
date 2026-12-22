/* The height chevron of a mark on the maps, its one meaning for whoever draws it: up while the target is above the
   player, down while it is below, by the target's height less the player's (never by a height in the world alone); a
   plain mark when they are about as high, or when either height is not known. The icons
   (shapes.c: map.icon_add3 with SDK_ICON_ALTITUDE) and the bulk markers (optional/bulk_markers) both draw by it. */
#pragma once
#include <math.h>
#include <stdint.h>

#define ZN_HEIGHT_SHOW 4.0F /* metres above or below the player from which a chevron shows (about a storey) */
#define ZN_HEIGHT_HIDE 2.5F /* and under which it goes again: between them it stays as it was (no flicker) */
#define ZN_HEIGHT_MOST 10000.0F /* a height past it is no place's */

enum {
    ZN_HEIGHT_AGAIN = 4,   /* frames the player's height is kept before it is asked again */
    ZN_CHEVRON_POINTS = 6, /* its corners */
};

/* a chevron pointing up about its dot's centre, in UI units, for a dot of radius 8 with a ring of 2: every corner
   within 6 of it, inside the dot's fill; down: mirrored */
#define ZN_CHEVRON_DOT  8.0F /* the dot's radius */
#define ZN_CHEVRON_HALF 4.7F /* to its ends, left and right */
#define ZN_CHEVRON_TIP  3.6F
#define ZN_CHEVRON_IN   0.7F  /* the inner corner */
#define ZN_CHEVRON_ENDS 0.7F  /* below the middle: its ends' upper corners */
#define ZN_CHEVRON_FOOT 3.6F  /* and their lower ones */

static const float ZN_CHEVRON[ZN_CHEVRON_POINTS][2] = {
    {0.0F, ZN_CHEVRON_TIP},
    {ZN_CHEVRON_HALF, -ZN_CHEVRON_ENDS},
    {ZN_CHEVRON_HALF, -ZN_CHEVRON_FOOT},
    {0.0F, ZN_CHEVRON_IN},
    {-ZN_CHEVRON_HALF, -ZN_CHEVRON_FOOT},
    {-ZN_CHEVRON_HALF, -ZN_CHEVRON_ENDS},
};

/* the chevron of a target dy metres above the player (NaN: not known): 1 up, -1 down, 0 none; was: the one drawn last,
   which stays down to ZN_HEIGHT_HIDE */
static inline int zn_chevron_of(float dy, int was) {
    const float least = was && (dy > 0.0F) == (was > 0) ? ZN_HEIGHT_HIDE : ZN_HEIGHT_SHOW;
    if (isnan(dy) || fabsf(dy) < least) {
        return 0;
    }
    return dy > 0.0F ? 1 : -1;
}

/* black or white, the one that stands out more on a dot of this fill (WCAG's relative luminance: they are equal at
   0.179) */
static inline uint32_t zn_chevron_colour(uint32_t fill) {
    static const float parts[3] = {0.2126F, 0.7152F, 0.0722F};
    float light = 0.0F;
    for (int i = 0; i < 3; i++) {
        const float c = (float)((fill >> (24 - (8 * i))) & 0xffU) / 255.0F;
        light += parts[i] * (c <= 0.04045F ? c / 12.92F : powf((c + 0.055F) / 1.055F, 2.4F));
    }
    return light > 0.179F ? 0x000000ffU : 0xffffffffU;
}
