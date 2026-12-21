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

/* any campfire view, one of an earlier build of this library included */
static void clear(NSView *content) {
    for (NSView *v in [content.subviews copy]) {
        if ([v.identifier isEqual:VIEW]) {
            [v removeFromSuperview];
        }
    }
}

static void place(const UiModel *m) {
    NSWindow *w = game_window();
    NSView *content = w.contentView;
    clear(content);
    if (!content || !m) {
        return;
    }
    const NSSize all = content.bounds.size;
    CGSize size = ui_size(m);
    /* as the picture grows, but readable in a small window and never larger than it */
    const double fit = fmin((all.width - 16) / size.width, (all.height - 16) / size.height);
    const double grow = fmin(fmax(fmin(all.height / 720, all.width / 1280), 0.7), fit);
    const double pixels = w.backingScaleFactor > 0 ? w.backingScaleFactor : 2;
    CGImageRef image = ui_draw(m, grow * pixels, folder);
    if (!image) {
        return;
    }
    size = CGSizeMake(size.width * grow, size.height * grow);
    /* Link and the fire stay in the middle: the window on the right, where the talk's choices were */
    const double x = fmax(8, fmin(all.width - size.width - 8, (all.width * 0.96) - size.width));
    NSView *v = [[NSView alloc]
        initWithFrame:NSMakeRect(floor(x), floor((all.height - size.height) / 2), size.width, size.height)];
    v.identifier = VIEW;
    v.wantsLayer = YES;
    v.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin | NSViewMaxYMargin;
    v.layer.contentsScale = pixels;
    v.layer.contentsGravity = kCAGravityResizeAspect;
    v.layer.contents = (__bridge id)image;
    CGImageRelease(image);
    [content addSubview:v positioned:NSWindowAbove relativeTo:nil];
}

void ui_show(const UiModel *m) {
    UiModel *copy = m && m->kind != UI_NONE ? malloc(sizeof *copy) : NULL;
    if (copy) {
        *copy = *m;
    }
    const uint64_t mine = atomic_fetch_add(&latest, 1) + 1;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (mine == atomic_load(&latest)) {
            place(copy);
        }
        free(copy);
    });
}
