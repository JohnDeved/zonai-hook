/* overlay.m in a window of its own (never shown, no game): the view comes up over the picture, is replaced and goes,
   the latest one asked for wins, and every size of window holds it. */
#include "ui.h"

#import <AppKit/AppKit.h>

#include <assert.h>

@interface TOTKInputView : NSView
@end

@implementation TOTKInputView
@end

static void settle(void) {
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
}

static NSView *only(NSView *content) {
    assert(content.subviews.count <= 2 && [content.subviews[0].identifier isEqual:@"game"]);
    return content.subviews.count == 2 ? content.subviews[1] : nil;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        (void)NSApplication.sharedApplication;
        UiModel m = {
            .kind = UI_PICKER,
            .title = "Repair Gear",
            .look = look_built_in,
            .buttons = 1,
            .button = {{"B", "Back"}},
            .tabs = 3,
            .rows = 1
        };
        ui_icons(argc > 1 ? argv[1] : "/nonexistent");
        ui_show(&m); /* no game window yet */
        settle();
        NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1280, 720)
                                                  styleMask:NSWindowStyleMaskTitled
                                                    backing:NSBackingStoreBuffered
                                                      defer:YES];
        w.releasedWhenClosed = NO;
        NSView *content = [[TOTKInputView alloc] initWithFrame:NSMakeRect(0, 0, 1280, 720)];
        NSView *game = [[NSView alloc] initWithFrame:content.bounds];
        game.identifier = @"game";
        [content addSubview:game];
        w.contentView = content;
        const NSSize sizes[] = {{1280, 720}, {640, 360}, {2560, 1440}, {500, 300}, {1000, 1400}};
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
            [w setContentSize:sizes[i]];
            ui_show(&m);
            settle();
            NSView *v = only(content);
            assert(v && v.layer.contents && NSContainsRect(content.bounds, v.frame));
            assert(NSWidth(v.frame) > 200 && NSMidX(v.frame) >= NSMidX(content.bounds));
        }
        /* made larger, smaller and turned while it is up: it follows, one view */
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
            [w setContentSize:sizes[i]];
            settle();
            NSView *v = only(content);
            assert(v && v.layer.contents && NSContainsRect(content.bounds, v.frame));
        }
        [w setContentSize:NSMakeSize(1280, 720)];
        settle();
        /* the look's place: at the left and the top, never outside */
        m.look.n[LN_right] = 6000;
        m.look.n[LN_vertical] = 0;
        ui_show(&m);
        settle();
        assert(NSMinX(only(content).frame) < 200 && NSMaxY(only(content).frame) > 700);
        m.look = look_built_in;
        for (int i = 0; i < 50; i++) { /* many at once: one view, the last one's */
            m.kind = i % 2 ? UI_PICKER : UI_RESULT;
            ui_show(&m);
        }
        settle();
        assert(only(content) && NSHeight(only(content).frame) > 300);
        ui_show(&m);
        ui_show(NULL);
        settle();
        assert(!only(content));
        [w setContentSize:NSMakeSize(900, 500)]; /* gone stays gone */
        settle();
        assert(!only(content));
        puts("PASS window host: comes, is replaced, goes, fits");
    }
    return 0;
}
