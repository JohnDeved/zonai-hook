/* natext: the surface other libraries use (h->use("natext", 1)). Offline prototype: not in the mod set. */
#pragma once
#include <stdint.h>

enum { NATEXT_SURFACE_VERSION = 1 };

typedef struct {
    /* a mod string ("mod" lines) for owner/key in the active language: UTF-8, NUL-terminated, valid and unchanged for
       the rest of the process (generations are never freed). NULL: none, no language chosen, or the provider is out */
    const char *(*text)(const char *owner, const char *key);
    /* the id of the generation readers see now (0: none) */
    uint64_t (*generation)(void);
} NatextSurface;
