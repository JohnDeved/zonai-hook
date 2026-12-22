/* game.marks: dots and polygons over the game picture (the loader's h->shape_marks), in the game's UI (1920 x 1080, 0, 0
   its centre, y up), for scripts that know where on the screen a thing is. A library has one set of marks, so every
   script's are kept here by "<script>.<key>" and handed over together, in the order of these names; a script changes only
   its own. They go with the scripts: stopped, installed again, or switched off (then back with the switch). On a map:
   game.map.icon_add, game.map.overlay. */
#include "scripts/scripts_int.h"

enum {
    MARKS = 256,   /* the loader's most for a library's set (marks_rt.h's MARKS_MOST) */
    POINTS = 8192, /* and its points (MARKS_POINTS_MOST) */
};

static const uint32_t COLOR = 0xff4fd8ffU;
static const double DOT = 16;    /* a dot's diameter */
static const double OUTLINE = 3; /* a polygon's outline */

/* one key's marks, checked: ZNShapeMark after ZNShapeMark, their points x, y after x, y (first counted from 0) */
@interface ScriptMarks : NSObject
@property(nonatomic, strong) NSMutableData *marks, *points;
@end
@implementation ScriptMarks
@end

/* the scripts' thread's; what is shown: the loader's */
static NSMutableDictionary<NSString *, ScriptMarks *> *kept;
static _Atomic int shown;

void marks_install(void) {
    kept = [NSMutableDictionary dictionary];
    atomic_store(&shown, 0);
}

static void hand_over(void) {
    static ZNShapeMark mark[MARKS];
    static float xy[POINTS][2];
    int n = 0;
    int points = 0;
    for (NSString *key in [kept.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        const NSData *m = kept[key].marks;
        const NSData *p = kept[key].points;
        const int count = (int)(m.length / sizeof *mark);
        memcpy(&mark[n], m.bytes, m.length);
        memcpy(&xy[points], p.bytes, p.length);
        for (int i = n; i < n + count; i++) {
            mark[i].first = (uint16_t)(mark[i].first + points);
        }
        n += count;
        points += (int)(p.length / sizeof *xy);
    }
    const ZNMarkSet set = {.marks = mark, .xy = &xy[0][0], .n = n, .points = points, .alpha = 1};
    zn_host->shape_marks(ZN_LIB, n ? &set : NULL);
    atomic_store(&shown, n);
}

/* the scripts' switch turned off or on: their marks out, or back (the scripts' thread) */
void marks_live(int live) {
    if (!kept.count || !live == !atomic_load(&shown)) {
        return;
    }
    if (live) {
        hand_over();
    } else {
        scripts_marks_clear();
    }
}

/* every script's marks out of the picture (stopping: any thread) */
void scripts_marks_clear(void) {
    if (atomic_exchange(&shown, 0)) {
        zn_host->shape_marks(ZN_LIB, NULL);
    }
}

/* ---- a script's marks checked ---- */
/* one of a place's two numbers: 1, or 0 when it is none */
static int coordinate_in(JSValue *v, float *out) {
    const double d = [v toDouble];
    *out = (float)d;
    return isfinite(d) && fabs(d) <= 1e5;
}

static NSString *point_in(JSValue *v, NSMutableData *points) {
    float xy[2] = {0, 0};
    if (points.length >= (size_t)POINTS * sizeof xy) {
        return @"8192 points at most";
    }
    if (!v.isArray || [v[@"length"] toInt32] != 2 || !coordinate_in(v[0], &xy[0]) || !coordinate_in(v[1], &xy[1])) {
        return @"a place is [x, y] in the game's UI";
    }
    [points appendBytes:xy length:sizeof xy];
    return nil;
}

/* a colour 0xRRGGBBAA, faded by alpha */
static uint32_t color_in(JSValue *v, uint32_t fallback, double alpha) {
    const uint32_t c = v.isNumber ? [v toUInt32] : fallback;
    return (c & ~0xffU) | (uint32_t)lround((double)(c & 0xffU) * alpha);
}

/* a mark's points: a dot's one place, a polygon's corners: nil, or why not */
static NSString *corners_in(JSValue *v, NSMutableData *points, int *count) {
    if (!v[@"at"].isUndefined) {
        *count = 1;
        return point_in(v[@"at"], points);
    }
    JSValue *list = v[@"points"];
    *count = list.isArray ? [list[@"length"] toInt32] : 0;
    if (*count < 3) {
        return @"a polygon has three points or more";
    }
    NSString *why = nil;
    for (int i = 0; i < *count && !why; i++) {
        why = point_in(list[(NSUInteger)i], points);
    }
    return why;
}

/* one mark: a dot {at, ...} or a polygon {points, ...}: nil, or why not */
static NSString *mark_in(JSValue *v, double alpha, ScriptMarks *out) {
    if (!v.isObject) {
        return @"a mark is {at: [x, y]} or {points: [[x, y], ...]}";
    }
    const size_t first = out.points.length / (2 * sizeof(float));
    int count = 0;
    NSString *why = corners_in(v, out.points, &count);
    if (why) {
        return why;
    }
    double size = count == 1 ? DOT : OUTLINE;
    size = v[@"size"].isNumber ? [v[@"size"] toDouble] : size;
    if (!(size >= 0 && size <= 1920)) {
        return @"a size of 0 to 1920";
    }
    const ZNShapeMark m = {
        .fill = color_in(v[@"color"], COLOR, alpha),
        .line = color_in(v[@"line"], 0, alpha),
        .size = (float)size,
        .first = (uint16_t)first,
        .count = (uint16_t)count,
    };
    [out.marks appendBytes:&m length:sizeof m];
    return nil;
}

static NSString *marks_in(JSValue *v, double alpha, ScriptMarks *out) {
    if (!v.isArray) {
        return @"marks: an array";
    }
    if (!(alpha >= 0 && alpha <= 1)) {
        return @"an alpha of 0 to 1";
    }
    const int n = [v[@"length"] toInt32];
    NSString *why = n > MARKS ? @"256 marks at most" : nil;
    for (int i = 0; i < n && !why; i++) {
        why = mark_in(v[(NSUInteger)i], alpha, out);
        why = why ? [NSString stringWithFormat:@"mark %d: %@", i + 1, why] : nil;
    }
    return why;
}

/* what is kept with these in key's place has room in the loader's one set */
static int room_for(NSString *full, const ScriptMarks *more) {
    size_t marks = more.marks.length;
    size_t points = more.points.length;
    for (NSString *key in kept) {
        if (![key isEqualToString:full]) {
            marks += kept[key].marks.length;
            points += kept[key].points.length;
        }
    }
    return marks <= MARKS * sizeof(ZNShapeMark) && points <= (size_t)POINTS * 2 * sizeof(float);
}

static JSValue *marks_set(NSString *stem, NSString *key, JSValue *marks, JSValue *alpha) {
    JSContext *cx = [JSContext currentContext];
    ScriptMarks *new = [ScriptMarks new];
    new.marks = [NSMutableData data];
    new.points = [NSMutableData data];
    NSString *full = [NSString stringWithFormat:@"%@.%@", stem, key];
    NSString *why = ZN_HAS(zn_host, shape_marks) ? marks_in(marks, alpha.isUndefined ? 1 : [alpha toDouble], new)
                                                 : @"this loader draws no marks for scripts";
    if (!why && !room_for(full, new)) {
        why = @"256 marks and 8192 points for all scripts";
    }
    if (why) {
        return fail(cx, [@"game.marks.set: " stringByAppendingString:why]);
    }
    kept[full] = new.marks.length ? new : nil;
    if (scripts_live()) {
        hand_over();
    }
    return [JSValue valueWithUndefinedInContext:cx];
}

void add_marks(JSValue *game, NSString *stem) {
    JSValue *marks = [JSValue valueWithNewObjectInContext:game.context];
    marks[@"set"] = ^JSValue *(NSString *key, JSValue *list, JSValue *alpha) {
        return marks_set(stem, key, list, alpha);
    };
    marks[@"clear"] = ^(JSValue *key) {
        NSString *own = [stem stringByAppendingString:@"."];
        NSString *one = key.isUndefined ? nil : [own stringByAppendingString:[key toString]];
        for (NSString *k in kept.allKeys) {
            if (one ? [k isEqualToString:one] : [k hasPrefix:own]) {
                [kept removeObjectForKey:k];
            }
        }
        if (atomic_load(&shown)) {
            hand_over();
        }
    };
    game[@"marks"] = marks;
}
