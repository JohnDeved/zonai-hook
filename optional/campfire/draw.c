/* The campfire's picker, preview and result card as one picture, by CoreGraphics and CoreText only, so it is the same
   in the game and in the offline test. The look (look.h) goes with each window: by default the game's own windows'
   dark translucent ground, cream text and a thin cream frame around the chosen row, with the game's item icons. */
#include "ui.h"

#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define N(m, name) ((double)(m)->look.n[LN_##name] / 100.0)

enum {
    LEFT = -1,
    MIDDLE = 0,
    RIGHT = 1
};

static const double SCROLL = 4, LEAST_TEXT = 8.5, NARROWEST = 340;

typedef struct {
    CGContextRef c;
    const UiModel *m;
    const char *icons;
} Pen;

static CGFloat part(uint32_t rgba, int i) {
    return (CGFloat)(rgba >> (24 - (8 * i)) & 0xFF) / 255.0;
}

static uint32_t tone(const UiModel *m, UiTone t) {
    return m->look.c[t == TONE_GOOD ? LC_good : t == TONE_BAD ? LC_bad : t == TONE_DIM ? LC_dim : LC_text];
}

static void fill(const Pen *p, uint32_t rgba) {
    CGContextSetRGBFillColor(p->c, part(rgba, 0), part(rgba, 1), part(rgba, 2), part(rgba, 3));
}

static void box(const Pen *p, CGRect at, double radius) {
    const double most = fmin(CGRectGetWidth(at), CGRectGetHeight(at)) / 2;
    CGPathRef path = CGPathCreateWithRoundedRect(at, fmin(radius, most), fmin(radius, most), NULL);
    CGContextAddPath(p->c, path);
    CGContextFillPath(p->c);
    CGPathRelease(path);
}

static void frame(const Pen *p, CGRect at, double radius, double width, uint32_t rgba) {
    const double r = fmin(radius, fmin(CGRectGetWidth(at), CGRectGetHeight(at)) / 2);
    CGPathRef path = CGPathCreateWithRoundedRect(at, r, r, NULL);
    CGContextSetRGBStrokeColor(p->c, part(rgba, 0), part(rgba, 1), part(rgba, 2), part(rgba, 3));
    CGContextSetLineWidth(p->c, width);
    CGContextAddPath(p->c, path);
    CGContextStrokePath(p->c);
    CGPathRelease(path);
}

/* ---- text ---- */
typedef struct {
    double size, least; /* least: how small it may get to be whole */
    int bold;
    uint32_t color;
} Type;

/* the system's font with digits of one width, so counts line up and do not jump */
static CTFontRef font_of(double size, int bold) {
    CTFontRef plain =
        CTFontCreateUIFontForLanguage(bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, size, NULL);
    CTFontDescriptorRef d = CTFontCopyFontDescriptor(plain);
    const int kind = kNumberSpacingType;
    const int one = kMonospacedNumbersSelector;
    CFNumberRef k = CFNumberCreate(NULL, kCFNumberIntType, &kind);
    CFNumberRef v = CFNumberCreate(NULL, kCFNumberIntType, &one);
    CTFontDescriptorRef digits = CTFontDescriptorCreateCopyWithFeature(d, k, v);
    CTFontRef font = CTFontCreateCopyWithAttributes(plain, size, NULL, digits);
    CFRelease(digits);
    CFRelease(v);
    CFRelease(k);
    CFRelease(d);
    CFRelease(plain);
    return font;
}

static CTLineRef line_of(const char *s, double size, const Type *t) {
    CFStringRef str = s[0] ? CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8) : NULL;
    if (!str) {
        return NULL;
    }
    CTFontRef font = font_of(size, t->bold);
    CGColorRef color = CGColorCreateSRGB(part(t->color, 0), part(t->color, 1), part(t->color, 2), part(t->color, 3));
    const void *keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
    const void *values[] = {font, color};
    CFDictionaryRef look =
        CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = CFAttributedStringCreate(NULL, str, look);
    CTLineRef line = CTLineCreateWithAttributedString(a);
    CFRelease(a);
    CFRelease(look);
    CGColorRelease(color);
    CFRelease(font);
    CFRelease(str);
    return line;
}

static double width_of(const char *s, double size, const Type *t) {
    CTLineRef line = line_of(s, size, t);
    const double w = line ? CTLineGetTypographicBounds(line, NULL, NULL, NULL) : 0;
    if (line) {
        CFRelease(line);
    }
    return w;
}

/* the size a text is whole at in width, its type's least at the smallest */
static double size_for(const char *s, const Type *t, double width) {
    double size = t->size;
    while (size - 0.5 >= t->least && width_of(s, size, t) > width) {
        size -= 0.5;
    }
    return size;
}

/* one line in width with its baseline at y: smaller when it is long, then cut with an ellipsis */
static void put(const Pen *p, const char *s, const Type *t, double x, double y, double width, int align) {
    const double size = size_for(s, t, width);
    CTLineRef line = line_of(s, size, t);
    if (!line) {
        return;
    }
    CTLineRef cut = NULL;
    if (CTLineGetTypographicBounds(line, NULL, NULL, NULL) <= width) {
        cut = CFRetain(line); /* whole (cutting would lose one narrower than the ellipsis) */
    } else {
        CTLineRef dots = line_of("\u2026", size, t);
        cut = CTLineCreateTruncatedLine(line, width, kCTLineTruncationEnd, dots);
        CFRelease(dots);
    }
    if (cut) {
        const double w = CTLineGetTypographicBounds(cut, NULL, NULL, NULL);
        const double left = align == LEFT ? 0 : align == RIGHT ? width - w : (width - w) / 2;
        CGContextSetTextPosition(p->c, x + left, y);
        CTLineDraw(cut, p->c);
        CFRelease(cut);
    }
    CFRelease(line);
}

/* the baseline that puts capitals of this size in the middle of a band */
static double middle(double bottom, double height, double size) {
    return bottom + ((height - (size * 0.71)) / 2);
}

/* ---- parts ---- */
/* an actor's icon; nothing when there is none (the name still says it) */
static void icon(const Pen *p, const char *name, CGRect at, double alpha) {
    char path[1200];
    if (!p->icons || !name[0] || strchr(name, '/')) {
        return;
    }
    const int n = snprintf(path, sizeof path, "%s/%s.png", p->icons, name);
    if (n <= 0 || (size_t)n >= sizeof path) {
        return;
    }
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, n, 0);
    CGImageSourceRef from = url ? CGImageSourceCreateWithURL(url, NULL) : NULL;
    CGImageRef image = from ? CGImageSourceCreateImageAtIndex(from, 0, NULL) : NULL;
    if (image) {
        CGContextSaveGState(p->c);
        CGContextSetAlpha(p->c, alpha);
        CGContextSetInterpolationQuality(p->c, kCGInterpolationHigh);
        CGContextDrawImage(p->c, at, image);
        CGContextRestoreGState(p->c);
        CGImageRelease(image);
    }
    if (from) {
        CFRelease(from);
    }
    if (url) {
        CFRelease(url);
    }
}

/* the right column: the value, and the delta under it (high: beside the name, the line under it is the fusion's). How
   wide it is; high < 0: that alone */
static double column(const Pen *p, const UiRow *r, CGRect cell, double right, int high) {
    const UiModel *m = p->m;
    const uint32_t color = r->dim ? m->look.c[LC_dim] : tone(m, r->tone);
    const Type value = {N(m, value), LEAST_TEXT, 1, color};
    const Type delta = {N(m, delta), LEAST_TEXT, 1, color};
    if (!r->value[0] && !r->delta[0]) {
        return 0;
    }
    const double w = fmin(
        fmax(width_of(r->value, value.size, &value), width_of(r->delta, delta.size, &delta)) + 1,
        N(m, value_width)
    );
    const double mid = CGRectGetMidY(cell);
    if (high < 0) {
        return w + 12;
    }
    if (high && !r->delta[0]) {
        put(p, r->value, &value, right - w, mid + 3, w, RIGHT);
    } else if (r->delta[0]) {
        put(p, r->value, &value, right - w, mid + 3, w, RIGHT);
        put(p, r->delta, &delta, right - w, mid - 3 - (delta.size * 0.75), w, RIGHT);
    } else {
        put(p, r->value, &value, right - w, middle(CGRectGetMinY(cell), CGRectGetHeight(cell), value.size), w, RIGHT);
    }
    return w + 12;
}

/* the name with what it is fused with in one line; when that is too long the fusion goes under it, behind the note, and
   may run on under the value (full: that line's room). 1 when it did */
static int names(const Pen *p, const UiRow *r, CGRect cell, double x, double width, double full) {
    const UiModel *m = p->m;
    const uint32_t color = m->look.c[r->dim ? LC_dim : LC_text];
    const Type name = {N(m, name), N(m, name_least), 1, color};
    const Type note = {N(m, note), LEAST_TEXT, 0, m->look.c[r->chosen && !r->dim ? LC_text : LC_dim]};
    char whole[(2 * UI_TEXT) + 8];
    char under[(2 * UI_TEXT) + 16];
    snprintf(whole, sizeof whole, "%s%s%s", r->name, r->fusion[0] ? " + " : "", r->fusion);
    const int split = r->fusion[0] && width_of(whole, name.least, &name) > width;
    snprintf(
        under,
        sizeof under,
        "%s%s%s",
        r->note,
        split ? (r->note[0] ? " · + " : "+ ") : "",
        split ? r->fusion : ""
    );
    const char *first = split ? r->name : whole;
    const double mid = CGRectGetMidY(cell);
    if (under[0]) {
        put(p, first, &name, x, mid + 3, width, LEFT);
        put(p, under, &note, x, mid - 4 - (note.size * 0.75), split && !r->delta[0] ? full : width, LEFT);
    } else {
        put(p, first, &name, x, middle(CGRectGetMinY(cell), CGRectGetHeight(cell), name.size), width, LEFT);
    }
    return split;
}

static void row(const Pen *p, const UiRow *r, double top, double width) {
    const UiModel *m = p->m;
    const double pad = N(m, pad);
    const double inner = pad / 2;
    const double height = N(m, row_height) - N(m, row_gap);
    const CGRect cell = CGRectMake(pad, top - N(m, row_height) + (N(m, row_gap) / 2), width, height);
    const double size = N(m, icon);
    const double alpha = r->dim ? 0.45 : 1;
    fill(p, m->look.c[r->chosen ? LC_chosen : LC_cell]);
    box(p, cell, 6);
    if (r->chosen) {
        frame(p, CGRectInset(cell, 0.75, 0.75), 5.5, 1.5, m->look.c[LC_frame]);
    }
    if (r->equipped) { /* a bar on the edge, as well as its word */
        fill(p, m->look.c[LC_equipped]);
        box(p, CGRectMake(pad + 3, CGRectGetMinY(cell) + 8, 3, height - 16), 1.5);
    }
    const CGRect at = CGRectMake(pad + inner, CGRectGetMidY(cell) - (size / 2), size, size);
    icon(p, r->icon, at, alpha);
    const double badge = N(m, badge);
    icon(p, r->badge, CGRectMake(CGRectGetMaxX(at) - (badge * 0.85), CGRectGetMinY(at) - 1, badge, badge), alpha);
    const double x = CGRectGetMaxX(at) + 10;
    const double right = pad + width - inner - 2;
    const int split = names(p, r, cell, x, right - x - column(p, r, cell, right, -1), right - x);
    (void)column(p, r, cell, right, split);
}

/* the tabs' widths, each as its text needs and the rest shared, and the one size they are all whole at */
static double tab_widths(const UiModel *m, double full, double *w) {
    Type t = {N(m, tab), LEAST_TEXT, 1, 0};
    for (;; t.size -= 0.5) {
        double all = 0;
        for (int i = 0; i < m->tabs; i++) {
            w[i] = width_of(m->tab[i], t.size, &t) + 12;
            all += w[i];
        }
        if (all <= full || t.size - 0.5 < LEAST_TEXT) {
            for (int i = 0; i < m->tabs; i++) {
                w[i] = all <= full ? w[i] + ((full - all) / m->tabs) : w[i] * full / all;
            }
            return t.size;
        }
    }
}

static void tabs(const Pen *p, double top) {
    const UiModel *m = p->m;
    const double height = N(m, tab_height);
    const double full = N(m, width) - (2 * N(m, pad));
    double w[UI_TABS];
    const double size = tab_widths(m, full, w);
    double x = N(m, pad);
    fill(p, m->look.c[LC_line]);
    CGContextFillRect(p->c, CGRectMake(x, top - height + 4, full, 1));
    for (int i = 0; i < m->tabs; x += w[i++]) {
        const int on = i == m->on;
        const Type t = {size, LEAST_TEXT, on, m->look.c[on ? LC_text : LC_dim]};
        put(p, m->tab[i], &t, x + 4, middle(top - height + 5, height - 5, size), w[i] - 8, MIDDLE);
        if (on) {
            fill(p, m->look.c[LC_text]);
            box(p, CGRectMake(x + 6, top - height + 3.5, w[i] - 12, 2.5), 1.25);
        }
    }
}

/* the buttons: each one's letter in a cap, then what it does */
static void buttons(const Pen *p, double bottom) {
    const UiModel *m = p->m;
    const double room = N(m, width) - (2 * N(m, pad));
    const double height = N(m, foot_height);
    Type word = {N(m, foot), N(m, foot), 0, m->look.c[LC_text]};
    Type key = {0, 0, 1, m->look.c[LC_text]};
    double wide[UI_BUTTONS] = {0};
    double cap[UI_BUTTONS] = {0};
    double gap = 22;
    double all = 0;
    for (;; word.size -= 0.5, gap = fmax(10, gap - 2)) {
        key.size = word.size * 0.88;
        all = gap * (m->buttons - 1);
        for (int i = 0; i < m->buttons; i++) {
            cap[i] = fmax(width_of(m->button[i].key, key.size, &key) + 10, word.size + 6);
            wide[i] = width_of(m->button[i].word, word.size, &word);
            all += cap[i] + 6 + wide[i];
        }
        if (all <= room || word.size <= LEAST_TEXT) {
            break;
        }
    }
    word.least = key.least = LEAST_TEXT;
    double x = N(m, pad) + (fmax(0, room - all) / 2);
    const double high = word.size + 6;
    for (int i = 0; i < m->buttons; i++) {
        const CGRect at = CGRectMake(x, bottom + ((height - high) / 2), cap[i], high);
        fill(p, m->look.c[LC_cell]);
        box(p, at, high / 2);
        frame(p, CGRectInset(at, 0.5, 0.5), high / 2, 1, m->look.c[LC_dim]);
        put(p, m->button[i].key, &key, x, middle(CGRectGetMinY(at), high, key.size), cap[i], MIDDLE);
        x += cap[i] + 6;
        put(p,
            m->button[i].word,
            &word,
            x,
            middle(bottom, height, word.size),
            fmin(wide[i] + 1, N(m, pad) + room - x),
            LEFT);
        x += wide[i] + gap;
    }
}

/* ---- the whole ---- */
static int shown_rows(const UiModel *m) {
    return m->kind == UI_PICKER ? m->lines : m->rows;
}

CGSize ui_size(const UiModel *m) {
    return CGSizeMake(
        N(m, width),
        N(m, title_height) + (m->tabs ? N(m, tab_height) : 0) + (N(m, row_height) * shown_rows(m))
            + (m->hint[0] ? N(m, hint_height) : 0) + (m->buttons ? N(m, foot_height) : N(m, pad) / 2) + 6
    );
}

/* the picker with fewer rows: those around the chosen one */
static void fewer(UiModel *m, int lines) {
    int chosen = 0;
    for (int i = 0; i < m->rows; i++) {
        chosen = m->row[i].chosen ? i : chosen;
    }
    const int skip = chosen >= lines ? chosen - lines + 1 : 0;
    m->rows = m->rows - skip < lines ? m->rows - skip : lines;
    memmove(m->row, m->row + skip, sizeof m->row[0] * (size_t)m->rows);
    m->first += skip;
    m->lines = lines;
}

double ui_fit(UiModel *m, double width, double height) {
    enum {
        FEWEST = 2
    };

    const double w = fmax(width - 16, 1); /* 8 free around */
    const double h = fmax(height - 16, 1);
    const double want = fmax(fmin(width / 1280, height / 720), N(m, min_scale)) * N(m, scale);
    m->lines = m->lines > 0 && m->lines < UI_ROWS ? m->lines : UI_ROWS;
    if (N(m, width) * want > w) {
        const double narrow = fmax(w / want, NARROWEST);
        m->look.n[LN_width] = (int32_t)(fmin(narrow, N(m, width)) * 100);
    }
    while (m->kind == UI_PICKER && m->lines > FEWEST && ui_size(m).height * want > h) {
        fewer(m, m->lines - 1);
    }
    const CGSize size = ui_size(m);
    return fmin(want, fmin(w / size.width, h / size.height));
}

static void scroll_bar(const Pen *p, double top, double width) {
    const UiModel *m = p->m;
    const double all = (N(m, row_height) * m->lines) - N(m, row_gap);
    const double high = all * m->lines / m->total;
    const double x = N(m, pad) + width + 5;
    top -= N(m, row_gap) / 2;
    fill(p, m->look.c[LC_line]);
    box(p, CGRectMake(x, top - all, SCROLL, all), SCROLL / 2);
    fill(p, m->look.c[LC_text]);
    box(p, CGRectMake(x, top - (all * m->first / m->total) - high, SCROLL, high), SCROLL / 2);
}

static void paint(const Pen *p) {
    const UiModel *m = p->m;
    const CGSize size = ui_size(m);
    const double pad = N(m, pad);
    const double corner = N(m, corner);
    const double full = size.width - (2 * pad);
    const int scrolls = m->kind == UI_PICKER && m->total > m->lines;
    const double wide = full - (scrolls ? SCROLL + 5 : 0);
    double top = size.height;
    fill(p, m->look.c[LC_ground]);
    box(p, CGRectMake(0, 0, size.width, size.height), corner);
    frame(p, CGRectMake(3.5, 3.5, size.width - 7, size.height - 7), fmax(corner - 3, 0), 1, m->look.c[LC_line]);
    const Type title = {N(m, title), LEAST_TEXT, 1, m->kind == UI_RESULT ? tone(m, m->tone) : m->look.c[LC_text]};
    top -= N(m, title_height);
    put(p, m->title, &title, pad, middle(top, N(m, title_height) - 3, title.size), full, MIDDLE);
    if (m->tabs) {
        tabs(p, top);
        top -= N(m, tab_height);
    }
    const double list = top;
    for (int i = 0; i < m->rows && i < UI_ROWS; i++) {
        row(p, &m->row[i], list - (N(m, row_height) * i), wide);
    }
    if (scrolls) {
        scroll_bar(p, list, wide);
    }
    top -= N(m, row_height) * shown_rows(m);
    if (m->hint[0]) {
        const Type hint = {N(m, hint), LEAST_TEXT, 0, tone(m, m->tone)};
        top -= N(m, hint_height);
        const int empty = m->kind == UI_PICKER && !m->rows; /* in the middle of the list that is not there */
        put(p, m->hint, &hint, pad, middle(top, empty ? list - top : N(m, hint_height), hint.size), full, MIDDLE);
    }
    if (m->buttons) {
        buttons(p, 5);
    }
}

CGImageRef ui_draw(const UiModel *m, double scale, const char *icons) {
    if (m->kind == UI_NONE || !(scale > 0.1) || scale > 12) {
        return NULL;
    }
    const CGSize size = ui_size(m);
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
    paint(&(Pen){c, m, icons});
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    return image;
}
