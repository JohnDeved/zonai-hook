/* A marker's drawing in the loader's marks (dots and polygons only): a small arrow down and "128 m" over it. The
   digits' outlines are the system font's, taken once at the install; one with holes (0, 4, 6, 8, 9) is one polygon, its
   holes reached through a cut of no width. */
#pragma once
#include <zonai/zonai.h>

#include <CoreText/CoreText.h>
#include <math.h>

enum {
    GLYPHS = 11, /* 0 to 9, then m */
    GLYPH_M = 10,
    GLYPH_POINTS = 128, /* an outline's at most, its cuts too */
    CONTOURS = 4,
    CURVE_STEPS = 2,  /* a curve's straight pieces */
    LABEL_GLYPHS = 6, /* "9999" and " m" */
    LABEL_MARKS = (2 * LABEL_GLYPHS) + 1,
    LABEL_POINTS = (2 * LABEL_GLYPHS * GLYPH_POINTS) + 3,
};

#define LABEL_SIZE  19.0F /* the font's, in UI units */
#define LABEL_OVER  16.0F /* the text's foot over the arrow's tip */
#define LABEL_TALL  14.0F /* a digit's height, about */
#define ARROW_HALF  6.0F
#define ARROW_TALL  9.0F
#define LABEL_TEXT  0xffffffffU
#define LABEL_SHADE 0x000000b0U /* the text's and the arrow's edge */
#define LABEL_EDGE  3.0F

typedef struct {
    int n; /* 0: none */
    float wide, xy[GLYPH_POINTS][2];
} Glyph;

typedef struct {
    float pt[CONTOURS][GLYPH_POINTS][2];
    int n[CONTOURS], count, over; /* over: too large to hold */
} Outline;

static inline void outline_point(Outline *o, CGPoint p) {
    const int c = o->count - 1;
    if (c < 0 || o->n[c] == GLYPH_POINTS) {
        o->over = 1;
        return;
    }
    o->pt[c][o->n[c]][0] = (float)p.x;
    o->pt[c][o->n[c]++][1] = (float)p.y;
}

static inline void outline_step(void *info, const CGPathElement *e) {
    Outline *o = info;
    const int c = o->count - 1;
    const CGPoint *p = e->points;
    if (e->type == kCGPathElementMoveToPoint) {
        if (o->count == CONTOURS) {
            o->over = 1;
            return;
        }
        o->n[o->count++] = 0;
        outline_point(o, p[0]);
    } else if (e->type == kCGPathElementAddLineToPoint) {
        outline_point(o, p[0]);
    } else if (e->type != kCGPathElementCloseSubpath && c >= 0 && o->n[c]) {
        const int cubic = e->type == kCGPathElementAddCurveToPoint;
        const CGPoint a = {(CGFloat)o->pt[c][o->n[c] - 1][0], (CGFloat)o->pt[c][o->n[c] - 1][1]};
        for (int i = 1; i <= CURVE_STEPS; i++) {
            const CGFloat t = (CGFloat)i / (CGFloat)CURVE_STEPS;
            const CGFloat s = 1 - t;
            const CGFloat w[4] = {
                cubic ? s * s * s : s * s,
                cubic ? 3 * s * s * t : 2 * s * t,
                cubic ? 3 * s * t * t : t * t,
                cubic ? t * t * t : 0
            };
            const CGPoint last = cubic ? p[2] : p[0]; /* (weighted 0 for a quadratic) */
            outline_point(
                o,
                CGPointMake(
                    (w[0] * a.x) + (w[1] * p[0].x) + (w[2] * p[1].x) + (w[3] * last.x),
                    (w[0] * a.y) + (w[1] * p[0].y) + (w[2] * p[1].y) + (w[3] * last.y)
                )
            );
        }
    }
}

/* a hole into the outline, by the shortest cut between them: 1, or 0 when it has no room */
static inline int glyph_hole(Glyph *g, const float (*hole)[2], int n) {
    int at = 0;
    int from = 0;
    float best = INFINITY;
    if (g->n + n + 2 > GLYPH_POINTS) {
        return 0;
    }
    for (int i = 0; i < g->n; i++) {
        for (int k = 0; k < n; k++) {
            const float d = hypotf(g->xy[i][0] - hole[k][0], g->xy[i][1] - hole[k][1]);
            if (d < best) {
                best = d;
                at = i;
                from = k;
            }
        }
    }
    memmove(
        &g->xy[at + n + 2],
        &g->xy[at],
        sizeof g->xy[0] * (size_t)(g->n - at)
    ); /* the point itself again after it */
    for (int k = 0; k <= n; k++) {
        memcpy(g->xy[at + 1 + k], hole[(from + k) % n], sizeof g->xy[0]);
    }
    g->n += n + 2;
    return 1;
}

static inline int glyph_make(CTFontRef font, char letter, Glyph *g) {
    const UniChar c = (UniChar)letter;
    CGGlyph id = 0;
    CGSize wide = {0};
    if (!CTFontGetGlyphsForCharacters(font, &c, &id, 1)) {
        return 0;
    }
    (void)CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &id, &wide, 1);
    CGPathRef path = CTFontCreatePathForGlyph(font, id, NULL);
    static Outline o;
    memset(&o, 0, sizeof o);
    if (path) {
        CGPathApply(path, &o, outline_step);
        CGPathRelease(path);
    }
    int widest = 0; /* the outside: the contour with the most to its left and right */
    float most = 0;
    for (int k = 0; k < o.count; k++) {
        float lo = INFINITY;
        float hi = -INFINITY;
        for (int i = 0; i < o.n[k]; i++) {
            lo = fminf(lo, o.pt[k][i][1]);
            hi = fmaxf(hi, o.pt[k][i][1]);
        }
        if (hi - lo > most) {
            most = hi - lo;
            widest = k;
        }
    }
    if (o.over || !o.count || o.n[widest] < 3) {
        return 0;
    }
    g->wide = (float)wide.width;
    g->n = o.n[widest];
    memcpy(g->xy, o.pt[widest], sizeof g->xy[0] * (size_t)g->n);
    for (int k = 0; k < o.count; k++) {
        if (k != widest && o.n[k] >= 3 && !glyph_hole(g, (const float (*)[2])o.pt[k], o.n[k])) {
            return 0;
        }
    }
    return 1;
}

/* the digits and the m, once: 1, or 0 */
static inline int glyphs_make(Glyph g[GLYPHS]) {
    CTFontRef font = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem, (CGFloat)LABEL_SIZE, NULL);
    int ok = font != NULL;
    for (int i = 0; i < GLYPHS && ok; i++) {
        ok = glyph_make(font, "0123456789m"[i], &g[i]);
    }
    if (font) {
        CFRelease(font);
    }
    return ok;
}

/* the marks drawn: their own points */
typedef struct {
    ZNShapeMark *mark;
    float (*xy)[2];
    int marks, points, marks_most, points_most;
} Pen;

static inline int pen_room(const Pen *p, int marks, int points) {
    return p->marks + marks <= p->marks_most && p->points + points <= p->points_most;
}

static inline void
pen_polygon(Pen *p, const float (*xy)[2], int n, float x, float y, uint32_t fill, uint32_t line, float edge) {
    p->mark[p->marks++] =
        (ZNShapeMark){.fill = fill, .line = line, .size = edge, .first = (uint16_t)p->points, .count = (uint16_t)n};
    for (int i = 0; i < n; i++) {
        p->xy[p->points][0] = x + xy[i][0];
        p->xy[p->points++][1] = y + xy[i][1];
    }
}

static inline int label_glyphs(int metres, int id[LABEL_GLYPHS]) {
    int n = 0;
    int digits[4];
    int left = metres < 0 ? 0 : metres > 9999 ? 9999 : metres;
    do {
        digits[n++] = left % 10;
        left /= 10;
    } while (left);
    for (int i = 0; i < n; i++) {
        id[i] = digits[n - 1 - i];
    }
    id[n] = GLYPH_M;
    return n + 1;
}

#define LABEL_GAP 4.0F /* before the m */

static inline float label_wide(const Glyph g[GLYPHS], int metres) {
    int id[LABEL_GLYPHS];
    const int n = label_glyphs(metres, id);
    float wide = LABEL_GAP;
    for (int i = 0; i < n; i++) {
        wide += g[id[i]].wide;
    }
    return wide;
}

/* a marker with its arrow's tip at x, y: 1, or 0 when the marks are full (nothing of it drawn) */
static inline int label_draw(Pen *p, const Glyph g[GLYPHS], float x, float y, int metres, uint32_t rgba) {
    static const float ARROW[3][2] = {{0, 0}, {ARROW_HALF, ARROW_TALL}, {0 - ARROW_HALF, ARROW_TALL}};
    int id[LABEL_GLYPHS];
    const int n = label_glyphs(metres, id);
    if (!pen_room(p, LABEL_MARKS, LABEL_POINTS)) {
        return 0;
    }
    pen_polygon(p, ARROW, 3, x, y, rgba | 0xffU, LABEL_SHADE, 2.0F);
    for (int pass = 0; pass < 2; pass++) { /* the dark edges first, so that none lies on a letter beside it */
        float at = x - (label_wide(g, metres) / 2);
        for (int i = 0; i < n; i++) {
            at += id[i] == GLYPH_M ? LABEL_GAP : 0;
            pen_polygon(
                p,
                g[id[i]].xy,
                g[id[i]].n,
                at,
                y + LABEL_OVER,
                pass ? LABEL_TEXT : LABEL_SHADE,
                pass ? 0 : LABEL_SHADE,
                pass ? 0 : LABEL_EDGE
            );
            at += g[id[i]].wide;
        }
    }
    return 1;
}
