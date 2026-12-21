/* naticon: the surface other libraries use (h->use("naticon", 1)). */
#pragma once
#include <stdint.h>

enum { NATICON_SURFACE_VERSION = 1 };

typedef struct {
    /* the icon an item icon name is shown with in the pause menu's cells now: the bundle's (valid and unchanged for
       the rest of the process: generations are never freed) or name itself */
    const char *(*icon)(const char *name);
    /* the id of the generation readers see now (0: none) */
    uint64_t (*generation)(void);
} NaticonSurface;
