/* The campfire's picture in the game's window, as the loader's own HUD, note and panel are: one view over the game's,
   made and taken away on the Mac's main thread. No class of its own (a reloaded library would register it twice). */
#include "ui.h"

#import <AppKit/AppKit.h>

#import <QuartzCore/QuartzCore.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>

static NSString *const VIEW = @"zonai-campfire";

static char folder[1024];
static _Atomic uint64_t latest; /* the newest model asked for: an older block does nothing */

void ui_icons(const char *path) {
    snprintf(folder, sizeof folder, "%s", path);
}

static NSWindow *game_window(void) {
    Class game = NSClassFromString(@"TOTKInputView");
    for (NSWindow *w in NSApp.windows) {
        if (game && [w.contentView isKindOfClass:game]) {
            return w;
        }
    }
    return nil;
}

static UiModel shown; /* what is up, for a window made larger or smaller meanwhile (the Mac's main thread's) */
static __weak NSView *shown_view;
static id resized;

/* any campfire view, one of an earlier build of this library included */
static void clear(NSView *content) {
    if (resized) {
        [NSNotificationCenter.defaultCenter removeObserver:resized];
        resized = nil;
    }
    for (NSView *v in [content.subviews copy]) {
        if ([v.identifier isEqual:VIEW]) {
            [v removeFromSuperview];
        }
    }
}

static NSView *view_of(const UiModel *model, NSSize all, double pixels) {
    UiModel m = *model;
    const double scale = ui_fit(&m, all.width, all.height);
    CGImageRef image = ui_draw(&m, scale * pixels, folder);
    if (!image) {
        return nil;
    }
    const CGSize at_one = ui_size(&m);
    const double w = at_one.width * scale;
    const double h = at_one.height * scale;
    /* where the talk's choices were, by default: Link and the fire stay in the middle */
    const double x = all.width * (1 - ((double)m.look.n[LN_right] / 10000)) - w;
    const double y = (all.height - h) * (1 - ((double)m.look.n[LN_vertical] / 10000));
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(
                                                  floor(fmax(8, fmin(all.width - w - 8, x))),
                                                  floor(fmax(8, fmin(all.height - h - 8, y))),
                                                  w,
                                                  h
                                              )];
    v.identifier = VIEW;
    v.wantsLayer = YES;
    v.layer.contentsScale = pixels;
    v.layer.contentsGravity = kCAGravityResizeAspect;
    v.layer.contents = (__bridge id)image;
    CGImageRelease(image);
    return v;
}

static void place(void) {
    NSWindow *w = game_window();
    NSView *content = w.contentView;
    clear(content);
    if (!content || shown.kind == UI_NONE) {
        return;
    }
    NSView *v = view_of(&shown, content.bounds.size, w.backingScaleFactor > 0 ? w.backingScaleFactor : 2);
    if (!v) {
        return;
    }
    [content addSubview:v positioned:NSWindowAbove relativeTo:nil];
    shown_view = v;
    resized = [NSNotificationCenter.defaultCenter addObserverForName:NSViewFrameDidChangeNotification
                                                              object:content
                                                               queue:nil
                                                          usingBlock:^(NSNotification *n) {
                                                              (void)n;
                                                              if (shown_view.superview) { /* not taken away */
                                                                  place();
                                                              }
                                                          }];
}

void ui_show(const UiModel *m) {
    UiModel *copy = m && m->kind != UI_NONE ? malloc(sizeof *copy) : NULL;
    if (copy) {
        *copy = *m;
    }
    const uint64_t mine = atomic_fetch_add(&latest, 1) + 1;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (mine == atomic_load(&latest)) {
            shown = copy ? *copy : (UiModel){0};
            place();
        }
        free(copy);
    });
}
