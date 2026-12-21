// Exercise production queue, staging, mark ownership and drawing without a window (the shell, marks.m, included:
// its statics read; the built-in runtime and the verifier linked from their sources). The data dir holds
// runtime-allow.txt with the fixtures' cdhashes (the Makefile's).
#include "../src/loader/ui/marks.m"
#include <assert.h>

char dir[1100];
NSWindow *game_window(void) { return nil; }
const void *image_of(const void *fn) { return fn; }
int image_in(const void *base) { return base != NULL; }
uint64_t zn_frames(void) { return 0; }
NSString *zn_string(const char *s) { return s ? [NSString stringWithUTF8String:s] : nil; }
#define LOGGER(name) void name(const char *fmt, ...) { va_list args; va_start(args, fmt); \
    vprintf(fmt, args); va_end(args); puts(""); }
LOGGER(say)
LOGGER(zn_say)

static void drain(void) {
    __block BOOL done = NO;
    dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
    while (!done) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    }
}

static void stage_fixture(const char *path, const char *action) {
    NSString *to = [[NSString stringWithUTF8String:dir] stringByAppendingPathComponent:@"map.dylib"];
    NSString *source = [NSString stringWithUTF8String:path]; assert(source);
    NSData *data = [NSData dataWithContentsOfFile:source];
    assert(data && [data writeToFile:to atomically:YES]);
    renderer_command(action);
}

static CALayer *render_slot(const ZNMarksSlot *o, CGSize size) {
    ZNMarkSet set = {o->marks, o->xy, o->n, o->points, {0}, o->alpha};
    memcpy(set.clip, o->clip, sizeof set.clip);
    return render(&set, size);
}

static void check(unsigned revision, CGFloat width) {
    ZNMarksState *s = marks_state();
    assert(active->revision == revision && s->owned_n == 2);
    assert(s->owned[0].legacy && !s->owned[1].legacy);
    CGSize size = CGSizeMake(1920, 1080);
    CALayer *dots = render_slot(&s->owned[0], size);
    CAShapeLayer *dot = (CAShapeLayer *)dots.sublayers.firstObject;
    assert(dot && dot.lineWidth == width && CGRectGetMidX(CGPathGetBoundingBox(dot.path)) == 1000);
    CALayer *poly = render_slot(&s->owned[1], size);
    assert(poly.sublayers.count == 1 && poly.opacity == 0.5F);
    assert(poly.masksToBounds && poly.bounds.size.width == 249);
    assert(poly.sublayers.firstObject.mask != nil); /* rev 3: the minimap polygon masked to its disc */
}

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 5);
        assert(strlcpy(dir, argv[1], sizeof dir) < sizeof dir);
        renderer_command("startup");
        assert(!atomic_load(&renderer_switching));
        stage_fixture(argv[2], "startup");
        renderer_frame();
        drain();
        assert(active != &zn_map_builtin && previous == &zn_map_builtin);
        const ZNMapRenderer *one = active;
        const char *owner = "fixture";
        ZNMark dot = {40, 0, 0xffffff};
        h_blips(owner, &dot, 1);
        dot.x = 0;
        float xy[] = {0,0,20,0,10,20};
        ZNShapeMark triangle = {.size = 1, .count = 3, .fill = 0xffffffff};
        ZNMarkSet set = {&triangle, xy, 1, 3, {765,-360,249,249}, 0.5F};
        h_marks(owner, &set);
        stage_fixture(argv[3], "reload");
        dispatch_async(dispatch_get_main_queue(), ^{ check(3, 2); });
        renderer_frame();
        renderer_command("rollback"); // busy
        assert(active == one);
        drain();
        check(2, 4);
        const ZNMapRenderer *two = active;
        stage_fixture(argv[4], "reload");
        renderer_frame();
        drain();
        assert(active == two && previous == one && !atomic_load(&renderer_switching));
        check(2, 4);
        renderer_command("rollback");
        renderer_frame();
        drain();
        assert(active == one && previous == two);
        check(3, 2);
        h_marks(owner, NULL);
        drain();
        assert(marks_state()->owned_n == 1 && marks_state()->owned[0].legacy);
        puts("PASS queued callback, legacy dot, polygon clip/alpha/round mask, ABI rejection, rollback, independent "
             "clear");
    }
}
