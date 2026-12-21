/* The campfire's picker, preview and result card as one picture, by CoreGraphics and CoreText only, so it is the same
   in the game and in the offline test. The look follows the game's own windows: dark translucent ground, cream text,
   a thin cream frame around the chosen row, the game's item icons. */
#include "ui.h"

#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <stdio.h>
#include <string.h>

#define WIDTH    440.0
#define PAD      16.0
#define HEAD     34.0
#define TAB_H    26.0
#define ROW_H    50.0
#define HINT_H   22.0
#define FOOT_H   28.0
#define ICON_PX  40.0
#define VALUE_W  104.0
#define SCROLL_W 4.0

typedef struct {
    double r, g, b, a;
} Ink;

static const Ink CREAM = {1, 0.988, 0.776, 1}, GOOD = {0.55, 0.95, 0.62, 1}, BAD = {1, 0.62, 0.42, 1},
                 DIM = {0.78, 0.77, 0.68, 0.75}, GROUND = {0.03, 0.03, 0.03, 0.82}, CELL = {1, 1, 1, 0.06},
                 CHOSEN = {0.16, 0.45, 0.62, 0.55}, LINE = {1, 0.988, 0.776, 0.22};

static Ink ink_of(UiTone t) {
    return t == TONE_GOOD ? GOOD : t == TONE_BAD ? BAD : t == TONE_DIM ? DIM : CREAM;
}

static void fill(CGContextRef c, Ink i) {
    CGContextSetRGBFillColor(c, i.r, i.g, i.b, i.a);
}

static void box(CGContextRef c, CGRect at, double radius, int stroke) {
    CGPathRef p = CGPathCreateWithRoundedRect(at, radius, radius, NULL);
    CGContextAddPath(c, p);
    if (stroke) {
        CGContextStrokePath(c);
    } else {
        CGContextFillPath(c);
    }
    CGPathRelease(p);
}

/* a line of text in width (cut with an ellipsis), its baseline at y; align: -1 left, 0 centre, 1 right: its width
   uncut */
static double
text(CGContextRef c, const char *s, double size, int bold, Ink ink, double x, double y, double width, int align) {
    CFStringRef str = s && s[0] ? CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8) : NULL;
    if (!str) {
        return 0;
    }
    CTFontRef font =
        CTFontCreateUIFontForLanguage(bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, size, NULL);
    CGColorRef color = CGColorCreateSRGB(ink.r, ink.g, ink.b, ink.a);
    const void *keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
    const void *values[] = {font, color};
    CFDictionaryRef look =
        CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = CFAttributedStringCreate(NULL, str, look);
    CFAttributedStringRef dots = CFAttributedStringCreate(NULL, CFSTR("\u2026"), look);
    CTLineRef line = CTLineCreateWithAttributedString(a);
    CTLineRef more = CTLineCreateWithAttributedString(dots);
    const double all = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    CTLineRef cut = !c ? NULL : CTLineCreateTruncatedLine(line, width, kCTLineTruncationEnd, more);
    if (cut) {
        const double w = CTLineGetTypographicBounds(cut, NULL, NULL, NULL);
        CGContextSetTextPosition(c, align < 0 ? x : align ? x + width - w : x + ((width - w) / 2), y);
        CTLineDraw(cut, c);
        CFRelease(cut);
    }
    CFRelease(more);
    CFRelease(line);
    CFRelease(dots);
    CFRelease(a);
    CFRelease(look);
    CGColorRelease(color);
    CFRelease(font);
    return all;
}

/* a name: smaller when it is long, so what it is fused with is still read */
static void name_text(CGContextRef c, const char *s, Ink ink, double x, double y, double width) {
    enum {
        MOST = 29,
        LEAST = 20
    }; /* half points */

    int size = MOST;
    while (size > LEAST && text(NULL, s, size / 2.0, 1, ink, 0, 0, 0, -1) > width) {
        size--;
    }
    (void)text(c, s, size / 2.0, 1, ink, x, y, width, -1);
}

/* an actor's icon; nothing when there is none (the name still says it) */
static void icon(CGContextRef c, const char *folder, const char *name, CGRect at, double alpha) {
    char path[1200];
    if (!folder || !name[0] || strchr(name, '/')) {
        return;
    }
    const int n = snprintf(path, sizeof path, "%s/%s.png", folder, name);
    if (n <= 0 || (size_t)n >= sizeof path) {
        return;
    }
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, n, 0);
    CGImageSourceRef from = url ? CGImageSourceCreateWithURL(url, NULL) : NULL;
    CGImageRef image = from ? CGImageSourceCreateImageAtIndex(from, 0, NULL) : NULL;
    if (image) {
        CGContextSaveGState(c);
        CGContextSetAlpha(c, alpha);
        CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
        CGContextDrawImage(c, at, image);
        CGContextRestoreGState(c);
        CGImageRelease(image);
    }
    if (from) {
        CFRelease(from);
    }
    if (url) {
        CFRelease(url);
    }
}

CGSize ui_size(const UiModel *m) {
    const int rows = m->kind == UI_PICKER ? UI_ROWS : m->rows; /* the picker keeps its size as its tabs turn */
    return CGSizeMake(
        WIDTH,
        HEAD + (m->tabs ? TAB_H : 0) + (ROW_H * rows) + (m->hint[0] ? HINT_H : 4) + (m->foot[0] ? FOOT_H : 0) + 6
    );
}

static void row(CGContextRef c, const UiRow *r, double top, const char *folder) {
    const CGRect cell = CGRectMake(PAD - 6, top - ROW_H + 2, WIDTH - (2 * PAD) + 12 - SCROLL_W, ROW_H - 4);
    const double alpha = r->dim ? 0.45 : 1;
    const Ink name = r->dim ? DIM : CREAM;
    fill(c, r->chosen ? CHOSEN : CELL);
    box(c, cell, 5, 0);
    if (r->chosen) {
        CGContextSetRGBStrokeColor(c, CREAM.r, CREAM.g, CREAM.b, 0.95);
        CGContextSetLineWidth(c, 1.5);
        box(c, CGRectInset(cell, 0.75, 0.75), 5, 1);
    }
    const CGRect at = CGRectMake(PAD, top - ROW_H + 5, ICON_PX, ICON_PX);
    icon(c, folder, r->icon, at, alpha);
    icon(c, folder, r->badge, CGRectMake(at.origin.x + 22, at.origin.y - 2, 20, 20), alpha);
    if (r->equipped) { /* the game's blue for an equipped item, as a bar on its icon */
        fill(c, (Ink){0.2, 0.72, 0.95, 1});
        box(c, CGRectMake(PAD - 5, top - ROW_H + 7, 3, ROW_H - 14), 1.5, 0);
    }
    const double x = PAD + ICON_PX + 10;
    const double right = WIDTH - PAD - SCROLL_W;
    const double w = right - x - (r->value[0] ? VALUE_W : 0) - 6;
    name_text(c, r->name, name, x, r->note[0] ? top - 21 : top - 30, w);
    (void)text(c, r->note, 11, 0, DIM, x, top - 38, r->delta[0] ? w : right - x, -1);
    (void)text(
        c,
        r->value,
        14.5,
        1,
        r->dim ? DIM : ink_of(r->tone),
        right - VALUE_W,
        r->delta[0] || r->note[0] ? top - 21 : top - 30,
        VALUE_W,
        1
    );
    (void)text(c, r->delta, 12, 1, ink_of(r->tone), right - VALUE_W, top - 38, VALUE_W, 1);
}

static void tabs(CGContextRef c, const UiModel *m, double top) {
    const double w = (WIDTH - (2 * PAD)) / m->tabs;
    for (int i = 0; i < m->tabs; i++) {
        const double x = PAD + (w * i);
        (void)text(c, m->tab[i], 12, i == m->on, i == m->on ? CREAM : DIM, x + 2, top - 17, w - 4, 0);
        fill(c, i == m->on ? CREAM : LINE);
        CGContextFillRect(c, CGRectMake(x, top - TAB_H + 2, w - 2, i == m->on ? 2 : 1));
    }
}

static void paint(CGContextRef c, const UiModel *m, const char *folder) {
    const CGSize size = ui_size(m);
    double top = size.height;
    fill(c, GROUND);
    box(c, CGRectMake(0, 0, size.width, size.height), 9, 0);
    CGContextSetRGBStrokeColor(c, LINE.r, LINE.g, LINE.b, LINE.a);
    CGContextSetLineWidth(c, 1);
    box(c, CGRectMake(3.5, 3.5, size.width - 7, size.height - 7), 7, 1);
    (void)text(c, m->title, 16, 1, m->kind == UI_RESULT ? ink_of(m->tone) : CREAM, PAD, top - 24, WIDTH - (2 * PAD), 0);
    top -= HEAD;
    if (m->tabs) {
        tabs(c, m, top);
        top -= TAB_H;
    }
    const double list = top;
    for (int i = 0; i < m->rows && i < UI_ROWS; i++, top -= ROW_H) {
        row(c, &m->row[i], top, folder);
    }
    if (m->kind == UI_PICKER) {
        top = list - (ROW_H * (double)UI_ROWS);
        if (m->total > UI_ROWS) {
            const double all = ROW_H * (double)UI_ROWS;
            const double h = all * (double)UI_ROWS / m->total;
            fill(c, LINE);
            box(c, CGRectMake(WIDTH - PAD + 1, list - all, SCROLL_W, all), 2, 0);
            fill(c, CREAM);
            box(c, CGRectMake(WIDTH - PAD + 1, list - (all * m->first / m->total) - h, SCROLL_W, h), 2, 0);
        }
    }
    if (m->hint[0]) {
        (void)text(c, m->hint, 12, 0, ink_of(m->tone), PAD, top - 16, WIDTH - (2 * PAD), 0);
        top -= HINT_H;
    }
    if (m->foot[0]) {
        (void)text(c, m->foot, 12, 0, CREAM, PAD, 14, WIDTH - (2 * PAD), 0);
    }
}

CGImageRef ui_draw(const UiModel *m, double scale, const char *icons) {
    const CGSize size = ui_size(m);
    if (m->kind == UI_NONE || !(scale > 0.1) || scale > 12) {
        return NULL;
    }
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(
        NULL,
        (size_t)(size.width * scale),
        (size_t)(size.height * scale),
        8,
        0,
        space,
        (uint32_t)kCGImageAlphaPremultipliedLast
    );
    CGColorSpaceRelease(space);
    if (!c) {
        return NULL;
    }
    CGContextScaleCTM(c, scale, scale);
    paint(c, m, icons);
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    return image;
}
