/* Marks into a texture, by the GPU: one instanced draw for every dot and group, one for the groups' digits. A mark's
   place stays the world's; the view's transform is the only thing that moves it. The buffers are made once
   (DRAW_FLIGHT of them, a frame's each); the digits' atlas when the picture's size changes. */
#include "../../src/sdk/chevron.h"
#include "bulk.h"
#include "shaders.h"

#import <CoreText/CoreText.h>
#include <math.h>
#include <string.h>

enum {
    ATLAS_W = 1024,
    ATLAS_H = 128,
};

#define DIGIT_UI   13.0F /* the digits' font size */
#define DARK_RGBA  0x101010ffU
#define LIGHT_RGBA 0xffffffffU
#define UI_HALF_W  960.0F /* the whole picture */
#define UI_HALF_H  540.0F

/* as shaders.h has it */
typedef struct {
    float at[2], off[2], half[2], from[2], size[2];
    uint32_t rgba;
} DigitIn;

_Static_assert(sizeof(DigitIn) == DRAW_DIGIT, "a digit");

static id<MTLDevice> device;
static id<MTLCommandQueue> queue;
static id<MTLRenderPipelineState> mark_pipe, digit_pipe, tip_pipe, route_pipe;
static id<MTLBuffer> marks_in[DRAW_FLIGHT], digits_in[DRAW_FLIGHT], routes_in[DRAW_FLIGHT];
static dispatch_semaphore_t flight;
static unsigned frame_no;

/* the digits as drawn for atlas_px pixels a UI unit: where each is, and how wide */
static id<MTLTexture> atlas;
static float atlas_px;
static float digit_x[10], digit_w[10], digit_h; /* pixels */

static id<MTLRenderPipelineState> pipe_of(id<MTLLibrary> lib, NSString *v, NSString *f, NSError **e) {
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [lib newFunctionWithName:v];
    d.fragmentFunction = [lib newFunctionWithName:f];
    MTLRenderPipelineColorAttachmentDescriptor *c = d.colorAttachments[0];
    c.pixelFormat = MTLPixelFormatBGRA8Unorm;
    c.blendingEnabled = YES; /* premultiplied */
    c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorOne;
    c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    return d.vertexFunction && d.fragmentFunction ? [device newRenderPipelineStateWithDescriptor:d error:e] : nil;
}

NSString *draw_shaders(void) {
    return [NSString
        stringWithFormat:@"#define CHEVRON_TIP %f\n#define CHEVRON_ENDS %f\n#define CHEVRON_HALF %f\n"
                         @"#define CHEVRON_IN %f\n#define RIM %f\n%@",
                         (double)ZN_CHEVRON_TIP,
                         (double)ZN_CHEVRON_ENDS,
                         (double)ZN_CHEVRON_HALF,
                         (double)ZN_CHEVRON_IN,
                         (double)BULK_RIM,
                         @(SHADERS)];
}

int draw_init(id<MTLDevice> d, char *why, size_t n) {
    NSError *e = nil;
    if (mark_pipe && digit_pipe && queue) {
        return 1;
    }
    device = d;
    queue = [d newCommandQueue];
    id<MTLLibrary> lib = [d newLibraryWithSource:draw_shaders() options:nil error:&e];
    mark_pipe = lib ? pipe_of(lib, @"mark_v", @"mark_f", &e) : nil;
    digit_pipe = lib ? pipe_of(lib, @"digit_v", @"digit_f", &e) : nil;
    tip_pipe = lib ? pipe_of(lib, @"tip_v", @"tip_f", &e) : nil;
    route_pipe = lib ? pipe_of(lib, @"route_v", @"route_f", &e) : nil;
    int ok = queue && mark_pipe && digit_pipe && tip_pipe && route_pipe;
    for (int i = 0; i < DRAW_FLIGHT && ok; i++) {
        marks_in[i] = [d newBufferWithLength:sizeof(BulkMark) * BULK_FULL options:MTLResourceStorageModeShared];
        digits_in[i] = [d newBufferWithLength:sizeof(DigitIn) * DRAW_DIGITS options:MTLResourceStorageModeShared];
        routes_in[i] = [d newBufferWithLength:sizeof(BulkSegment) * BULK_POINTS options:MTLResourceStorageModeShared];
        ok = marks_in[i] && digits_in[i] && routes_in[i];
    }
    flight = flight ? flight : dispatch_semaphore_create(DRAW_FLIGHT);
    if (!ok) {
        snprintf(why, n, "no Metal drawing: %s", e ? e.localizedDescription.UTF8String : "no buffers");
        mark_pipe = nil;
    }
    return ok;
}

id<MTLDevice> draw_device(void) {
    return device;
}

/* the ten digits drawn for px pixels a UI unit, a pixel apart */
static void atlas_make(float px) {
    static uint8_t bits[ATLAS_H][ATLAS_W];
    memset(bits, 0, sizeof bits);
    atlas_px = px;
    CGColorSpaceRef grey = CGColorSpaceCreateDeviceGray();
    CGContextRef c = CGBitmapContextCreate(bits, ATLAS_W, ATLAS_H, 8, ATLAS_W, grey, (CGBitmapInfo)kCGImageAlphaNone);
    CGColorSpaceRelease(grey);
    const CGFloat size = fmin((double)(DIGIT_UI * px), 90);
    CTFontRef font = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem, size, NULL);
    digit_h = (float)fmin(ceil(CTFontGetCapHeight(font)) + 4, ATLAS_H);
    CGFloat x = 2;
    CGContextSetGrayFillColor(c, 1, 1);
    for (int i = 0; i < 10; i++) {
        const UniChar u = (UniChar)('0' + i);
        CGGlyph g = 0;
        CGSize wide = CGSizeZero;
        CTFontGetGlyphsForCharacters(font, &u, &g, 1);
        CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &g, &wide, 1);
        const CGPoint at = CGPointMake(x, 2);
        CTFontDrawGlyphs(font, &g, &at, 1, c);
        digit_x[i] = (float)x;
        digit_w[i] = (float)ceil(wide.width);
        x += ceil(wide.width) + 2;
    }
    CFRelease(font);
    CGContextRelease(c);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                 width:ATLAS_W
                                                                                height:ATLAS_H
                                                                             mipmapped:NO];
    atlas = [device newTextureWithDescriptor:d]; /* (a frame in the GPU keeps the one before) */
    [atlas replaceRegion:MTLRegionMake2D(0, 0, ATLAS_W, ATLAS_H) mipmapLevel:0 withBytes:bits bytesPerRow:ATLAS_W];
}

static uint32_t on_colour(uint32_t rgba) {
    const uint32_t light = (((rgba >> 24) & 0xff) * 3) + (((rgba >> 16) & 0xff) * 6) + ((rgba >> 8) & 0xff);
    return light > 1300 ? DARK_RGBA : LIGHT_RGBA;
}

/* a group's count, centred on it: the digits put at out */
static int digits_of(const BulkMark *m, DigitIn *out) {
    char text[12];
    const int n = snprintf(text, sizeof text, "%u", m->count);
    float wide = 0;
    for (int i = 0; i < n; i++) {
        wide += digit_w[text[i] - '0'];
    }
    float x = wide / -2;
    for (int i = 0; i < n; i++) {
        const int g = text[i] - '0';
        out[i] = (DigitIn){
            .at = {m->x, m->z},
            .off = {(x + (digit_w[g] / 2)) / atlas_px, 0},
            .half = {digit_w[g] / 2 / atlas_px, digit_h / 2 / atlas_px},
            .from = {digit_x[g] / (float)ATLAS_W, ((float)ATLAS_H - digit_h) / (float)ATLAS_H},
            .size = {digit_w[g] / (float)ATLAS_W, digit_h / (float)ATLAS_H},
            .rgba = on_colour(m->rgba)
        };
        x += digit_w[g];
    }
    return n;
}

int draw_digits(const BulkPick *p, float px, void *out) {
    if (p->groups && atlas_px != px) {
        atlas_make(px);
    }
    DigitIn *to = out;
    int n = 0;
    for (int i = p->n - p->groups; i < p->n; i++) { /* (a count has 7 digits at most, BULK_DOTS_MOST's) */
        _Static_assert(BULK_FULL * 7 <= DRAW_DIGITS, "every group's digits fit");
        n += digits_of(&p->mark[i], &to[n]);
    }
    return n;
}

id<MTLTexture> draw_atlas(void) {
    return atlas;
}

/* ---- the tooltip's text ---- */
#define TIP_FONT 19.0F  /* UI units */
#define TIP_WIDE 460.0F /* its text at most: a longer one ends in "..." */
#define TIP_SIDE 12.0F  /* left and right of it */
#define TIP_HIGH 32.0F

/* a texture more than frames the GPU may be reading, so the next text never changes one in use; made anew only when
   the picture's size is another */
enum {
    TIPS = 10 /* (picture.m keeps the last few drawings' texts) */
};
static id<MTLTexture> tip_text[TIPS];
static CGContextRef tip_bits;
static float tip_px, tip_size[2];
static unsigned tip_at;

static void tip_make(float px) {
    const size_t wide = (size_t)ceilf((TIP_WIDE + (2 * TIP_SIDE)) * px);
    const size_t high = (size_t)ceilf(TIP_HIGH * px);
    CGColorSpaceRef grey = CGColorSpaceCreateDeviceGray();
    CGContextRelease(tip_bits);
    tip_bits = CGBitmapContextCreate(NULL, wide, high, 8, wide, grey, (CGBitmapInfo)kCGImageAlphaNone);
    CGColorSpaceRelease(grey);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                 width:wide
                                                                                height:high
                                                                             mipmapped:NO];
    for (int i = 0; i < TIPS; i++) {
        tip_text[i] = [device newTextureWithDescriptor:d];
    }
    tip_px = px;
}

/* a line of the text, cut with "..." where it is wider than most pixels (the caller's) */
static CTLineRef tip_line(const char *utf8, CTFontRef font, double most) {
    CGColorRef white = CGColorCreateGenericGray(1, 1);
    NSDictionary *look =
        @{(id)kCTFontAttributeName : (__bridge id)font, (id)kCTForegroundColorAttributeName : (__bridge id)white};
    CGColorRelease(white);
    NSString *s = @(utf8);
    NSAttributedString *whole = [[NSAttributedString alloc] initWithString:s ? s : @"" attributes:look];
    CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)whole);
    if (CTLineGetTypographicBounds(line, NULL, NULL, NULL) <= most) {
        return line;
    }
    NSAttributedString *dots = [[NSAttributedString alloc] initWithString:@"\u2026" attributes:look];
    CTLineRef end = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)dots);
    CTLineRef cut = CTLineCreateTruncatedLine(line, most, kCTLineTruncationEnd, end);
    CFRelease(end);
    CFRelease(line);
    return cut;
}

void draw_tip_text(const char *utf8, float px, float size[2]) {
    if (tip_px != px) {
        tip_make(px);
    }
    const size_t wide = CGBitmapContextGetWidth(tip_bits);
    const size_t high = CGBitmapContextGetHeight(tip_bits);
    CGContextSetGrayFillColor(tip_bits, 0, 1);
    CGContextFillRect(tip_bits, CGRectMake(0, 0, (double)wide, (double)high));
    CTFontRef font = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, (double)(TIP_FONT * px), NULL);
    CTLineRef line = tip_line(utf8, font, (double)(TIP_WIDE * px));
    double text = 0;
    if (line) {
        text = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
        CGContextSetTextPosition(
            tip_bits,
            round((double)(TIP_SIDE * px)),
            round(((double)(TIP_HIGH * px) - CTFontGetCapHeight(font)) / 2)
        );
        CTLineDraw(line, tip_bits);
        CFRelease(line);
    }
    CFRelease(font);
    tip_at = (tip_at + 1) % TIPS;
    const void *bits = CGBitmapContextGetData(tip_bits);
    if (bits) {
        [tip_text[tip_at] replaceRegion:MTLRegionMake2D(0, 0, wide, high)
                            mipmapLevel:0
                              withBytes:bits
                            bytesPerRow:CGBitmapContextGetBytesPerRow(tip_bits)];
    }
    tip_size[0] = size[0] = (ceilf((float)text) / px) + (2 * TIP_SIDE);
    tip_size[1] = size[1] = TIP_HIGH;
}

id<MTLTexture> draw_tip(float *px) {
    *px = tip_px;
    return tip_text[tip_at];
}

/* (the view's constants are in the encoder) */
static void encode_tip(id<MTLRenderCommandEncoder> e, const float mid[2]) {
    id<MTLTexture> t = tip_text[tip_at];

    const struct {
        float mid[2], half[2], part[2];
    } in = {
        .mid = {mid[0], mid[1]},
        .half = {tip_size[0] / 2, tip_size[1] / 2},
        .part = {tip_size[0] * tip_px / (float)t.width, tip_size[1] * tip_px / (float)t.height}
    };

    [e setRenderPipelineState:tip_pipe];
    [e setVertexBytes:&in length:sizeof in atIndex:1];
    [e setFragmentBytes:&in length:sizeof in atIndex:1];
    [e setFragmentTexture:t atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
}

id<MTLCommandBuffer> draw_begin(void) {
    dispatch_semaphore_wait(flight, DISPATCH_TIME_FOREVER);
    return [queue commandBuffer];
}

void draw_end(id<MTLCommandBuffer> cb, id<MTLDrawable> drawable) {
    dispatch_semaphore_t s = flight;
    if (drawable) {
        [cb presentDrawable:drawable];
    }
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        (void)done;
        dispatch_semaphore_signal(s);
    }];
    [cb commit];
    frame_no++;
}

BulkViewIn draw_view_in(const BulkView *v, float px, int whole) {
    const BulkXf f = bulk_xf(v);
    const float mid[2] = {whole ? f.mid[0] : 0.0F, whole ? f.mid[1] : 0.0F};
    return (BulkViewIn){
        .centre = {f.centre[0], f.centre[1]},
        .turn = {f.cos_r, f.sin_r},
        .half = {whole ? UI_HALF_W : f.half[0], whole ? UI_HALF_H : f.half[1]},
        .origin = {f.origin[0] - f.mid[0] + mid[0], f.origin[1] - f.mid[1] + mid[1]},
        .mid = {mid[0], mid[1]},
        .per_unit = f.per_unit,
        .px = px,
        .disc = f.disc,
        .alpha = v->alpha
    };
}

static void encode(id<MTLRenderCommandEncoder> e, const BulkPick *p, const BulkView *v, float px) {
    const BulkViewIn in = draw_view_in(v, px, 0);
    id<MTLBuffer> marks = marks_in[frame_no % DRAW_FLIGHT];
    id<MTLBuffer> digits = digits_in[frame_no % DRAW_FLIGHT];
    memcpy(marks.contents, p->mark, sizeof p->mark[0] * (size_t)p->n);
    [e setVertexBytes:&in length:sizeof in atIndex:0];
    [e setFragmentBytes:&in length:sizeof in atIndex:0];
    if (p->segments) { /* (under the marks) */
        id<MTLBuffer> routes = routes_in[frame_no % DRAW_FLIGHT];
        memcpy(routes.contents, p->segment, sizeof p->segment[0] * (size_t)p->segments);
        [e setRenderPipelineState:route_pipe];
        [e setVertexBuffer:routes offset:0 atIndex:1];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip
              vertexStart:0
              vertexCount:4
            instanceCount:(NSUInteger)p->segments];
    }
    if (!p->n) {
        return;
    }
    [e setRenderPipelineState:mark_pipe];
    [e setVertexBuffer:marks offset:0 atIndex:1];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)p->n];
    if (!p->groups) {
        return;
    }
    const int n = draw_digits(p, px, digits.contents);
    [e setRenderPipelineState:digit_pipe];
    [e setVertexBuffer:digits offset:0 atIndex:1];
    [e setFragmentTexture:atlas atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)n];
}

void draw_marks(
    id<MTLCommandBuffer> cb,
    id<MTLTexture> target,
    const BulkPick *p,
    const BulkView *v,
    float px,
    const float tip[2]
) {
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass];
    if (p && (p->n || p->segments)) {
        encode(e, p, v, px);
        if (tip) {
            encode_tip(e, tip);
        }
    }
    [e endEncoding];
}
