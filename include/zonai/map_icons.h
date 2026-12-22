/* The map icons that ask for a marker in the world (map.icon_add3's option 2), from the SDK to the library that draws
   it (optional/world_marker): the surface "map_icons". A read-only copy each call; any thread. While the SDK is out, or
   is one from before heights, every entry returns 0: no icons. */
#pragma once
#include <zonai/zonai.h>

#define MAP_ICONS_VERSION 1

typedef struct {
    int id;
    float xyz[3];  /* its place in the world, its height known */
    uint32_t rgba; /* its dot's colour, 0xRRGGBBAA */
} ZNWorldIcon;

typedef struct {
    int (*world)(ZNWorldIcon *out, int most); /* how many, most at most */
} ZNMapIcons;

static inline const ZNMapIcons *map_icons_use(const ZNHost *h) {
    return (const ZNMapIcons *)h->use("map_icons", MAP_ICONS_VERSION);
}
