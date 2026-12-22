/* Bulk map markers for other libraries (the surface "bulk_markers", optional/bulk_markers): thousands of coloured dots
   on the map as one batch. There is one batch for all: a replace puts the whole of it in place of the one before, a
   clear takes it out; other mods' icons, pins and stamps and the owners' overlays are never touched. It is temporary: never saved, gone with
   the library. While the library is out every entry returns 0. Any thread. */
#pragma once
#include <zonai/zonai.h>

#define ZN_BULK_VERSION 1

typedef struct {
    float x, z;        /* world */
    int layer;         /* 0 sky, 1 surface, 2 depths */
    int color;         /* its place in colors */
    const char *label; /* UTF-8, 255 bytes at most, said while the full map's cursor is on it; NULL or "": none */
} ZNBulkMarker;

/* one with its height, and a route, for replace_all */
typedef struct {
    float x, y, z;     /* world; y NaN: not known. Known, its mark says by a chevron while it is above or below the player
                          (src/sdk/chevron.h: 4 metres and more), never by y alone */
    int layer, color;  /* as ZNBulkMarker's */
    const char *label; /* the same */
} ZNBulkPlace;

typedef struct {
    const float *xz; /* world x, z of each place, in order: an open line through them */
    int points;      /* 2 or more; 16384 in all a batch's */
    int layer, color;
    float width; /* 1 to 24, pixels of a 1080p picture */
    int dashed;
} ZNBulkRoute;

typedef struct {
    const ZNBulkPlace *places;
    int nplaces;
    const ZNBulkRoute *routes; /* 256 at most, drawn under the marks and beside their budget, opaque */
    int nroutes;
    const uint32_t *colors; /* 0xRRGGBBAA */
    int ncolors;
} ZNBulkBatch;

typedef struct {
    /* the batch now these n (1 or more; copied; each on a layer, with a colour 0xRRGGBBAA of colors): how many it
       holds, always n, or 0 when one is not as it should be (the batch before stays; the log says which) */
    int (*replace)(const ZNBulkMarker *markers, int n, const uint32_t *colors, int ncolors);
    int (*clear)(void); /* how many went */
    int (*count)(void); /* how many there are */
    /* the batch now all of this, copied: 1, or 0 and the batch before stays (the log says why; also from a library
       before heights and routes) */
    int (*replace_all)(const ZNBulkBatch *batch);
    /* ---- an owner's own markers and routes, beside the batch and every other owner's (the SDK's map.overlay_set,
       overlay_clear and overlay_state, natives.def: use those) ---- */
    int (*overlay_set)(const char *owner, const char *text);
    int (*overlay_clear)(const char *owner);
    int (*overlay_state)(const char *owner, int *markers, int *routes, int *hidden, char *why);
} ZNBulkMarkers;

static inline const ZNBulkMarkers *zn_bulk_markers(const ZNHost *h) {
    return (const ZNBulkMarkers *)h->use("bulk_markers", ZN_BULK_VERSION);
}
