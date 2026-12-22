/* The two layers the marks are drawn into, in a view of their own over the game's picture that lets every click
   through: one the size of the picture (the full map), one of the minimap's square, so that playing composites no more
   than that. Under the loader's own overlays (its marks, HUD and panel: views of ZN classes), so other mods' pins stay
   on top. Everything here touches AppKit on the Mac's main thread only; the drawing thread takes a layer and its scale
   by overlay_layer. The view's class is made at run time under a name of its own: a library loaded again is a second
   image, and two images' Objective-C classes of one name are one class. */
#include "bulk.h"

#import <AppKit/AppKit.h>

#include <math.h>
#import <objc/runtime.h>
#include <os/lock.h>

static const CGFloat UI_W = 1920, UI_H = 1080, MINI_X = 765, MINI_Y = -360, MINI_SIZE = 249;

/* the main thread's */
static NSView *view;
static id<NSObject> size_seen, scale_seen;

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static CAMetalLayer *layers[2]; /* the full map's, the minimap's; under lock */
static float px[2];             /* under lock */
static _Atomic uint32_t fits;
static _Atomic int wanted = BULK_OVERLAY_OFF;
static _Atomic int up;

static NSWindow *window_of_game(void) { /* (the loader's game_window) */
    Class game = NSClassFromString(@"TOTKInputView");
    for (NSWindow *w in NSApp.windows) {
        if (game && [w.contentView isKindOfClass:game]) {
            return w;
        }
    }
    return nil;
}

static NSView *no_hit(id self, SEL cmd, NSPoint at) {
    (void)self;
    (void)cmd;
    (void)at;
    return nil;
}

static Class view_class(void) {
    static Class made;
    if (!made) {
        char name[64];
        snprintf(name, sizeof name, "ZNBulkMarkersView_%p", (void *)&view);
        made = objc_allocateClassPair(NSView.class, name, 0);
        if (made) {
            class_addMethod(made, @selector(hitTest:), (IMP)(void *)no_hit, "@@:{CGPoint=dd}");
            objc_registerClassPair(made);
        }
    }
    return made;
}

/* the layers where the picture is in the window: the UI's 16:9 fitted and centred (as the loader's marks) */
static void fit(void) {
    const CGSize size = view.bounds.size;
    const CGFloat scale = view.window ? view.window.backingScaleFactor : 1;
    const CGFloat s = fmin(size.width / UI_W, size.height / UI_H);
    if (!(s > 0)) {
        return;
    }
    const CGPoint mid = {size.width / 2, size.height / 2};
    const CGRect at[2] = {
        CGRectMake(mid.x - (UI_W * s / 2), mid.y - (UI_H * s / 2), UI_W * s, UI_H * s),
        CGRectMake(
            mid.x + ((MINI_X - (MINI_SIZE / 2)) * s),
            mid.y + ((MINI_Y - (MINI_SIZE / 2)) * s),
            MINI_SIZE * s,
            MINI_SIZE * s
        ),
    };
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (int i = 0; i < 2; i++) {
        CAMetalLayer *l = layers[i];
        l.frame = at[i];
        l.contentsScale = scale;
        l.drawableSize =
            CGSizeMake(fmax(round(at[i].size.width * scale), 1), fmax(round(at[i].size.height * scale), 1));
    }
    [CATransaction commit];
    ZN_LOCKED(&lock) {
        px[0] = px[1] = (float)(s * scale);
    }
    atomic_fetch_add(&fits, 1);
}

static CAMetalLayer *layer_new(void) {
    CAMetalLayer *l = [CAMetalLayer layer];
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    l.device = draw_device();
    l.pixelFormat = MTLPixelFormatBGRA8Unorm;
    l.colorspace = rgb;
    CGColorSpaceRelease(rgb);
    l.opaque = NO;
    l.framebufferOnly = YES;
    l.maximumDrawableCount = 3;
    l.hidden = YES;
    return l;
}

/* one of the loader's own views over the picture (its marks, panel and note: ZN classes; its HUD's box: a plain view)
 */
static BOOL loaders(NSView *v) {
    return [NSStringFromClass(v.class) hasPrefix:@"ZN"]
        || ([v isMemberOfClass:NSView.class] && ![v.layer isKindOfClass:CAMetalLayer.class]);
}

/* under the lowest of the loader's views in the window, or on top */
static void put_in(NSView *content) {
    for (NSView *v in content.subviews) {
        if (loaders(v)) {
            [content addSubview:view positioned:NSWindowBelow relativeTo:v];
            return;
        }
    }
    [content addSubview:view positioned:NSWindowAbove relativeTo:nil];
}

static void take_out(void) {
    if (size_seen) {
        [NSNotificationCenter.defaultCenter removeObserver:size_seen];
        [NSNotificationCenter.defaultCenter removeObserver:scale_seen];
    }
    size_seen = scale_seen = nil;
    ZN_LOCKED(&lock) {
        layers[0] = layers[1] = nil;
    }
    [view removeFromSuperview];
    view = nil;
    atomic_store(&up, 0);
}

static void put_up(void) {
    NSView *content = window_of_game().contentView;
    if (!content || !view_class()) {
        return;
    }
    NSView *made_view = class_createInstance(view_class(), 0);
    view = [made_view initWithFrame:content.bounds];
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    view.wantsLayer = YES;
    CAMetalLayer *made[2] = {layer_new(), layer_new()};
    ZN_LOCKED(&lock) {
        layers[0] = made[0];
        layers[1] = made[1];
    }
    put_in(content);
    [view.layer addSublayer:made[0]];
    [view.layer addSublayer:made[1]];
    fit();
    view.postsFrameChangedNotifications = YES;
    NSNotificationCenter *c = NSNotificationCenter.defaultCenter;
    size_seen = [c addObserverForName:NSViewFrameDidChangeNotification
                               object:view
                                queue:nil
                           usingBlock:^(NSNotification *n) {
                               (void)n;
                               fit();
                           }];
    scale_seen = [c addObserverForName:NSWindowDidChangeBackingPropertiesNotification
                                object:content.window
                                 queue:nil
                            usingBlock:^(NSNotification *n) {
                                (void)n;
                                fit();
                            }];
    atomic_store(&up, 1);
}

/* the main thread: as wanted last */
static void sync_now(void *none) {
    (void)none;
    const int want = atomic_load(&wanted);
    if (want == BULK_OVERLAY_OFF) {
        if (view) {
            take_out();
        }
        return;
    }
    if (view && view.superview != window_of_game().contentView) {
        take_out(); /* another window's content */
    }
    if (!view) {
        put_up();
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    layers[0].hidden = want != BULK_VIEW_FULL;
    layers[1].hidden = want != BULK_VIEW_MINI;
    [CATransaction commit];
}

void overlay_show(int show) {
    if (atomic_exchange(&wanted, show) != show || (show != BULK_OVERLAY_OFF && !atomic_load(&up))) {
        dispatch_async_f(dispatch_get_main_queue(), NULL, sync_now);
    }
}

int overlay_up(void) {
    return atomic_load(&up);
}

CAMetalLayer *overlay_layer(int show, float *px_per_ui) {
    CAMetalLayer *l = nil;
    ZN_LOCKED(&lock) {
        const int i = show == BULK_VIEW_MINI;
        l = layers[i];
        *px_per_ui = px[i];
    }
    return l;
}

uint32_t overlay_fitted(void) {
    return atomic_load(&fits);
}
