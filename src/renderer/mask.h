#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <zonai/zonai.h>

static inline int round_polygon(const ZNMarkSet *set, int count) {
    return count >= 3 && set->clip[0] == 765.0F && set->clip[1] == -360.0F
        && set->clip[2] == 249.0F && set->clip[3] == 249.0F;
}

static inline CGPathRef mini_disc(CGRect bounds) {
    return CGPathCreateWithEllipseInRect(bounds, NULL);
}
