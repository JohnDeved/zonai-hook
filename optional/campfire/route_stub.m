/* What takers.m needs of the loader, for route_test: one library, always in. */
#include "loader/internal.h"

Lib libs[LIBS];
int nlibs;

static int image;

const void *image_of(const void *fn) {
    (void)fn;
    return &image;
}

int image_in(const void *base) {
    return base == &image;
}

void say(const char *fmt, ...) {
    (void)fmt;
}
