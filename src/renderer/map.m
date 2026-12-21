#include "renderer/map.h"
#import <AppKit/AppKit.h>
#include "mask.h"

static const CGFloat UI_W = 1920, UI_H = 1080;

#ifndef MAP_STROKE
#define MAP_STROKE 2
#endif

/* the UI's scale in a view of this size, and a UI point as a point of it (its centre the UI's) */
static CGFloat ui_scale(NSSize size) {
    return fmin(size.width / UI_W, size.height / UI_H);
}

static CGPoint ui_point(float x, float y, NSSize size) {
    const CGFloat s = ui_scale(size);
    return CGPointMake((size.width / 2) + ((CGFloat)x * s), (size.height / 2) + ((CGFloat)y * s));
}

static CGColorRef colour(uint32_t rgba) {
    return [NSColor colorWithCalibratedRed:((rgba >> 24) & 0xff) / 255.0
                                     green:((rgba >> 16) & 0xff) / 255.0
                                      blue:((rgba >> 8) & 0xff) / 255.0
                                     alpha:(rgba & 0xff) / 255.0]
        .CGColor;
}

/* a mark's layer in its set's container, whose corner is at origin in the view */
static CAShapeLayer *mark_layer(ZNShapeMark m, const float *xy, NSSize size, CGPoint origin) {
    const CGFloat s = ui_scale(size);
    CGMutablePathRef path = CGPathCreateMutable();
    if (m.count == 1) {
        const CGPoint c = ui_point(xy[0], xy[1], size);
        const CGFloat r = (CGFloat)m.size * s / 2;
        CGPathAddEllipseInRect(path, NULL, CGRectMake(c.x - origin.x - r, c.y - origin.y - r, r * 2, r * 2));
    } else {
        for (int i = 0; i < m.count; i++) {
            const CGPoint p = ui_point(xy[(size_t)2 * (size_t)i], xy[((size_t)2 * (size_t)i) + 1], size);
            if (i == 0) {
                CGPathMoveToPoint(path, NULL, p.x - origin.x, p.y - origin.y);
            } else {
                CGPathAddLineToPoint(path, NULL, p.x - origin.x, p.y - origin.y);
            }
        }
        CGPathCloseSubpath(path);
    }
    CAShapeLayer *l = [CAShapeLayer layer];
    l.path = path;
    CGPathRelease(path);
    l.fillColor = colour(m.fill);
    l.strokeColor = colour(m.line);
    l.lineWidth = (m.count == 1 ? MAP_STROKE : (CGFloat)m.size) * s;
    l.lineJoin = kCALineJoinRound;
    return l;
}

/* a set's container: its clip (or the whole view), its alpha, its marks */
static CALayer *set_layer(const ZNMarkSet *o, NSSize size) {
    CALayer *box = [CALayer layer];
    const BOOL cut = o->clip[2] > 0 && o->clip[3] > 0;
    const CGFloat s = ui_scale(size);
    const CGPoint c = ui_point(o->clip[0], o->clip[1], size);
    const CGFloat w = (CGFloat)o->clip[2] * s;
    const CGFloat h = (CGFloat)o->clip[3] * s;
    box.frame = cut ? CGRectMake(c.x - (w / 2), c.y - (h / 2), w, h) : CGRectMake(0, 0, size.width, size.height);
    box.masksToBounds = cut;
    box.opacity = fminf(fmaxf(o->alpha, 0), 1);
    const ZNShapeMark *m = o->marks;
    const float *xy = o->xy;
    const NSUInteger points = (NSUInteger)o->points;
    for (NSUInteger i = 0; i < (NSUInteger)o->n; i++) {
        if (m[i].count >= 1 && m[i].count != 2 && (NSUInteger)m[i].first + m[i].count <= points) {
            CALayer *paint = mark_layer(m[i], xy + ((size_t)2 * m[i].first), size, box.frame.origin);
            if (round_polygon(o, m[i].count)) {
                /* Keep ordering relative to dots. Mask after stroke + fill,
                   never draw a stroke along the mask itself. */
                CALayer *group = [CALayer layer];
                group.frame = box.bounds;
                CAShapeLayer *mask = [CAShapeLayer layer];
                mask.frame = group.bounds;
                CGPathRef disc = mini_disc(group.bounds);
                mask.path = disc;
                CGPathRelease(disc);
                group.mask = mask;
                [group addSublayer:paint];
                paint = group;
            }
            [box addSublayer:paint];
        }
    }
    return box;
}

#ifndef MAP_REVISION
#define MAP_REVISION 3
#endif
#ifndef MAP_ABI
#define MAP_ABI ZN_MAP_ABI
#endif
#ifdef MAP_PLUGIN
__attribute__((visibility("default"))) const ZNMapRenderer zn_map_renderer =
#else
const ZNMapRenderer zn_map_builtin =
#endif
    {MAP_ABI, sizeof(ZNMapRenderer), sizeof(ZNMarkSet), sizeof(ZNShapeMark), MAP_REVISION, set_layer};
