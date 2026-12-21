// The staged kit's data folder through the new loader's startup path (a copy of it, offline): renderer_command and
// runtime_command("startup") as start.m calls them, the kit's runtime-allow.txt and map.dylib verified, the rev 3
// renderer active, the built-in runtime kept (no marks-rt.dylib), a minimap polygon masked to its disc.
// argv: a copy of next/zonai (gen/ made)
#include "loader/internal.h"
#include "loader/ui/marks_rt.h"
#include "loader/ui/ui_int.h"
#import <AppKit/AppKit.h>
#include <assert.h>

char dir[1100];
_Atomic uint64_t frames;
static NSWindow *window;
NSWindow *game_window(void) { return window; }
const void *image_of(const void *fn) { return fn; }
int image_in(const void *base) { return base != NULL; }
uint64_t zn_frames(void) { return atomic_load(&frames); }
NSString *zn_string(const char *s) { return s ? [NSString stringWithUTF8String:s] : nil; }
#define LOGGER(name) void name(const char *fmt, ...) { va_list args; va_start(args, fmt); \
    vprintf(fmt, args); va_end(args); puts(""); }
LOGGER(say)
LOGGER(zn_say)

static void settle(void) {
    for (int i = 0; i < 4; i++) {
        atomic_fetch_add(&frames, 1);
        renderer_frame();
        __block BOOL done = NO;
        dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
        while (!done) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        }
    }
}

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 2 && strlcpy(dir, argv[1], sizeof dir) < sizeof dir);
        [NSApplication sharedApplication];
        window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1920, 1080)
                                             styleMask:NSWindowStyleMaskBorderless
                                               backing:NSBackingStoreBuffered
                                                 defer:YES];
        renderer_command("startup");
        runtime_command("startup");
        settle();
        assert(renderer_active() != &zn_map_builtin && renderer_active()->revision == 3);
        assert(rt_current()->rt == &zn_marks_rt_builtin);
        ZNShapeMark tri = {.fill = 0x40c0ff80U, .line = 0x40c0ffffU, .size = 3, .first = 0, .count = 3};
        float xy[6] = {700, -300, 880, -300, 765, -480};
        ZNMarkSet set = {&tri, xy, 1, 3, {765, -360, 249, 249}, 1};
        h_marks("kit", &set);
        settle();
        CALayer *root = nil;
        for (NSView *v in window.contentView.subviews) {
            root = [NSStringFromClass([v class]) isEqualToString:@"ZNMarksView"] ? v.layer : root;
        }
        assert(root && root.sublayers.count == 1 && root.sublayers[0].sublayers[0].mask != nil);
        puts("PASS kit: allow list and rev 3 map.dylib verified by the new loader, built-in runtime, round mask");
    }
}
