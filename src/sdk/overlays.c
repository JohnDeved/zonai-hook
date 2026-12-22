/* map.overlay_set, overlay_clear, overlay_state: an owner's markers and routes on the maps, handed to the library that
   draws them (optional/bulk_markers, the surface "bulk_markers"). While it is out each answers 0. */
#include "sdk_int.h"
#include <zonai/bulk_markers.h>

static const ZNBulkMarkers *bulk; /* (stable for good, its entries 0 while the library is out) */

void overlays_init(const ZNHost *h) {
    bulk = zn_bulk_markers(h);
}

int sdk_map_overlay_set(const char *owner, const char *text) {
    return bulk ? bulk->overlay_set(owner, text) : 0;
}

int sdk_map_overlay_clear(const char *owner) {
    return bulk ? bulk->overlay_clear(owner) : 0;
}

int sdk_map_overlay_state(const char *owner, int *markers, int *routes, int *hidden, char *why) {
    *markers = *routes = *hidden = 0;
    why[0] = 0;
    return bulk ? bulk->overlay_state(owner, markers, routes, hidden, why) : 0;
}
