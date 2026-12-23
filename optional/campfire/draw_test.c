/* The campfire's windows drawn offline exactly as the game would show them:
     draw_test <dir> [icon folder] [scenes] [look file]
   the scenes menu_test left (menu.c's own windows), the longest names there are, and small pictures, each into
   <dir>/campfire_*.png to be looked at. Checked here: every language's words are whole, long names lose nothing that
   tells two items apart, and every window fits its picture with its chosen row in it. */
#include "draw.c"

#include <assert.h>

static const char *folder = ".", *icon_folder = "/nonexistent";
static UiLook look;
static int drawn;

static void save(UiModel m, const char *name, double w, double h) {
    char path[1200];
    const double scale = ui_fit(&m, w, h);
    const CGSize size = ui_size(&m);
    CGImageRef image = ui_draw(&m, scale * 2, icon_folder);
    assert(image && CGImageGetWidth(image) == (size_t)(size.width * scale * 2));
    assert((size.width * scale) + 15.9 <= w && (size.height * scale) + 15.9 <= h);
    const int n = snprintf(path, sizeof path, "%s/campfire_%s.png", folder, name);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, n, 0);
    CGImageDestinationRef out = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    assert(out);
    CGImageDestinationAddImage(out, image, NULL);
    assert(CGImageDestinationFinalize(out));
    CFRelease(out);
    CFRelease(url);
    CGImageRelease(image);
    drawn++;
}

/* whole at a readable size in this width */
static void whole(const char *s, double size, int bold, double width, const char *what) {
    const Type t = {size, LEAST_TEXT, bold, 0xFFFFFFFF};
    const double w = width_of(s, size_for(s, &t, width), &t);
    if (w > width) {
        (void)printf("cut (%s, %.0f in %.0f): %s\n", what, w, width, s);
        abort();
    }
}

/* a picture's pixels of the row's right end: something is drawn there (a value is never lost, however short) */
static int lit(const UiModel *m, int at) {
    static uint8_t px[4 * 1200 * 1200];
    CGImageRef image = ui_draw(m, 1, NULL);
    const size_t w = CGImageGetWidth(image);
    const size_t h = CGImageGetHeight(image);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    memset(px, 0, sizeof px);
    CGContextRef c = CGBitmapContextCreate(px, w, h, 8, w * 4, space, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGContextDrawImage(c, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h), image);
    const size_t top = (size_t)(N(m, title_height) + (N(m, row_height) * at) + 6);
    int n = 0;
    for (size_t y = top; y < top + (size_t)N(m, row_height) - 12; y++) {
        for (size_t x = w - 100; x < w - (size_t)N(m, pad) - 6; x++) {
            n += px[(((y * w) + x) * 4)] > 150;
        }
    }
    CGContextRelease(c);
    CGColorSpaceRelease(space);
    CGImageRelease(image);
    return n;
}

static void values_drawn(void) {
    static const char *const values[] = {"0", "1", "7", "8", "12", "999", "9 / 9", "7 \u2192 15", "994 \u2192 999"};
    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        UiModel m =
            {.kind = UI_PREVIEW, .look = look, .title = "T", .rows = 2, .row = {{.name = "Wood"}, {.name = "Arrow"}}};
        assert(!lit(&m, 0) && !lit(&m, 1));
        snprintf(m.row[i % 2].value, sizeof m.row[0].value, "%s", values[i]);
        assert(lit(&m, (int)(i % 2)) > 5 && !lit(&m, (int)((i + 1) % 2)));
    }
}

static void words_fit(void) {
    const UiModel m = {.look = look};
    const double pad = N(&m, pad);
    for (int narrow = 0; narrow < 2; narrow++) {
        const double full = (narrow ? NARROWEST : N(&m, width)) - (2 * pad);
        for (size_t l = 0; l < sizeof languages / sizeof languages[0]; l++) {
            const char *const *w = languages[l].word;
            for (int i = 0; i < W_COUNT; i++) {
                char note[UI_TEXT];
                whole(w[i], N(&m, hint), 0, full, "hint");
                snprintf(note, sizeof note, "#20 · %s", w[i]);
                if (!narrow && i >= W_FULL && i <= W_UNKNOWN) { /* narrow: the hint says it whole for the chosen row */
                    whole(note, N(&m, note), 0, full - pad - N(&m, icon) - 64, "note");
                }
                if (i <= W_CRAFTING) {
                    whole(w[i], N(&m, title), 1, full, "title");
                }
            }
            whole(w[W_DURABILITY], N(&m, delta), 1, N(&m, value_width), "delta");
            UiModel three = {.look = look, .tabs = UI_TABS};
            double wide[UI_TABS];
            for (int i = 0; i < UI_TABS; i++) {
                snprintf(three.tab[i], sizeof three.tab[i], "%s (20)", w[W_MELEE + i]);
            }
            const double size = tab_widths(&three, full, wide);
            for (int i = 0; i < UI_TABS; i++) {
                whole(three.tab[i], size, 1, wide[i] - 8, "tab");
            }
            char all[UI_TEXT * 2];
            snprintf(all, sizeof all, "%s%s%s", w[W_DO_REPAIR], w[W_BACK], w[W_CATEGORY]);
            whole(all, N(&m, foot), 0, full - 20 - (3 * 6) - 26 - 22 - 22, "buttons");
        }
    }
}

/* the longest item and fusion names of each language, as the game's message packs have them */
static const struct {
    const char *code, *gear, *material;
} longest[] = {
    {"de", "Mächtiges Sonanium-Großschwert", "Tiefer Schwur von Mineru, Weise des Geistes"},
    {"en", "Mighty Zonaite Longsword", "Solemn Vow of Riju, Sage of Lightning"},
    {"es", "Mandoble de zonnanio reforzado", "Pacto eterno con Mineru, sabia del espíritu"},
    {"fr", "Espadon de sonium surpuissant", "Serment éternel de Riju, Sage de la foudre"},
    {"it", "Lancia di zonanio rinforzata", "Patto saldo con Mineru, saggia dello spirito"},
    {"nl", "Extra sterke houten stok", "Eeuwige eed van Riju, Wijze van de Bliksem"},
    {"pt", "Espada longa de zonaíta poderosa", "Voto solene da Mineru, sábia do espírito"},
    {"ru", "Узловатая длинная палка", "Верная клятва Минеру, Мудреца духа"},
    {"ja", "朽ちたマスターソード", "雷の賢者 ルージュとの固い盟約"},
    {"ko", "견고한 조나니움 방패", "영혼의 현자 미넬과의 굳은 맹약"},
    {"cn", "左纳尼乌姆之强大剑", "和魂之贤者米涅鲁的牢固盟约"},
    {"tw", "左納尼烏姆之強大劍", "和魂之賢者米涅魯的牢固盟約"},
};

static void long_names(void) {
    UiModel m = {
        .kind = UI_PICKER,
        .look = look,
        .tabs = 3,
        .title = "Repair Gear",
        .lines = UI_ROWS,
        .buttons = 1,
        .button = {{"B", "Back"}},
        .tab = {"1", "2", "3"}
    };
    for (int page = 0; page < 2; page++) {
        for (int i = 0; i < UI_ROWS; i++) {
            const size_t k = (size_t)((page * UI_ROWS) + i);
            int l = 0;
            while (strcmp(languages[l].code, longest[k].code) != 0) {
                l++;
            }
            UiRow *r = &m.row[i];
            *r = (UiRow){
                .icon = "Weapon_Lsword_163",
                .badge = "Item_Ore_D",
                .value = "18 / 18",
                .chosen = i == 1,
                .equipped = i == 0
            };
            snprintf(r->name, sizeof r->name, "%s", longest[k].gear);
            snprintf(r->fusion, sizeof r->fusion, "%s", longest[k].material);
            snprintf(
                r->note,
                sizeof r->note,
                "#%d%s%s",
                12 + i,
                i ? "" : " · ",
                i ? "" : languages[l].word[W_EQUIPPED]
            );
            /* the item's own name whole, and the fusion with the place and the word Equipped under it */
            const double w = N(&m, width) - (3 * N(&m, pad)) - N(&m, icon) - 20 - 12 - 60;
            char under[UI_TEXT * 3];
            snprintf(under, sizeof under, "%s · + %s", r->note, r->fusion);
            const Type t = {N(&m, name), N(&m, name_least), 1, 0xFFFFFFFF};
            assert(width_of(r->name, size_for(r->name, &t, w), &t) <= w);
            whole(under, N(&m, note), 0, w + 60, "fusion");
        }
        m.rows = m.total = UI_ROWS;
        m.total = 12;
        m.first = page * UI_ROWS;
        save(m, page ? "long_names_2" : "long_names", 1280, 720);
    }
    save(m, "long_names_narrow", 360, 480);
}

/* a small picture keeps the chosen row, gives up rows and width first, and its text last */
static void small(UiModel picker) {
    static const double sizes[][2] =
        {{1280, 720}, {2560, 1440}, {640, 360}, {500, 300}, {360, 640}, {900, 1600}, {320, 200}};
    for (int chosen = 0; chosen < UI_ROWS; chosen++) {
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
            UiModel m = picker;
            for (int r = 0; r < m.rows; r++) {
                m.row[r].chosen = r == chosen;
            }
            char want[UI_TEXT];
            snprintf(want, sizeof want, "%s", m.row[chosen].note);
            const double scale = ui_fit(&m, sizes[i][0], sizes[i][1]);
            int found = 0;
            for (int r = 0; r < m.rows; r++) {
                found += m.row[r].chosen && !strcmp(m.row[r].note, want);
            }
            assert(found == 1 && m.rows <= m.lines && m.first + m.rows <= m.total && m.first >= picker.first);
            assert(scale >= (i < 5 ? 0.79 : i == 5 ? 0.8 : 0.5) && ui_size(&m).width * scale <= sizes[i][0]);
        }
    }
    save(picker, "small_640x360", 640, 360);
    save(picker, "small_500x300", 500, 300);
    save(picker, "narrow_360x640", 360, 640);
}

/* A look's own English words in a window menu_test had up with the built-in ones: the longest built-in word that stands
   by itself in the text, once. Another language's words are only measured (words_said). */
static Look from_file;

static void say_in(char *field, size_t size) {
    const char *at = NULL;
    size_t most = 0;
    const char *instead = NULL;
    for (int i = 0; i < from_file.words; i++) {
        const char *was = languages[0].word[from_file.said[i].word];
        const char *found = from_file.said[i].language ? NULL : strstr(field, was);
        const size_t n = strlen(was);
        const char after = found ? found[n] : 0;
        if (found && n > most && (found == field || found[-1] == ' ') && (!after || after == ' ' || after == ':')) {
            at = found;
            most = n;
            instead = from_file.said[i].text;
        }
    }
    if (at) {
        char all[UI_TEXT * 3];
        snprintf(all, sizeof all, "%.*s%s%s", (int)(at - field), field, instead, at + most);
        snprintf(field, size, "%s", all);
    }
}

static void say(UiModel *m) {
    say_in(m->title, sizeof m->title);
    say_in(m->hint, sizeof m->hint);
    for (int i = 0; i < m->tabs; i++) {
        say_in(m->tab[i], sizeof m->tab[i]);
    }
    for (int i = 0; i < m->buttons; i++) {
        say_in(m->button[i].word, sizeof m->button[i].word);
    }
    for (int i = 0; i < m->rows; i++) {
        say_in(m->row[i].note, sizeof m->row[i].note);
        say_in(m->row[i].delta, sizeof m->row[i].delta);
    }
}

static void words_said(void) {
    const UiModel m = {.look = look};
    for (int i = 0; i < from_file.words; i++) {
        const int title = from_file.said[i].word <= W_CRAFTING;
        const Type t = {title ? N(&m, title) : N(&m, hint), LEAST_TEXT, title, 0xFFFFFFFF};
        const double full = N(&m, width) - (2 * N(&m, pad));
        const char *s = from_file.said[i].text;
        if (width_of(s, size_for(s, &t, full), &t) > full) {
            (void)printf("will be cut: %s\n", s);
        }
    }
}

static void scenes(const char *path) {
    char name[32];
    char seen[64][32] = {{0}};
    int n = 0;
    UiModel m;
    FILE *f = fopen(path, "r");
    assert(f);
    while (fread(name, sizeof name, 1, f) == 1) {
        int again = 0;
        assert(fread(&m, sizeof m, 1, f) == 1);
        for (int i = 0; i < n; i++) {
            again |= !strcmp(seen[i], name);
        }
        if (again) {
            continue;
        }
        assert(n < 64);
        snprintf(seen[n++], sizeof seen[0], "%s", name);
        m.look = look;
        say(&m);
        save(m, name, 1280, 720);
        if (!strcmp(name, "picker")) {
            small(m);
        }
        if (!strcmp(name, "stock_changed")) {
            save(m, "stock_changed_narrow", 360, 480);
        }
    }
    (void)fclose(f);
    assert(n == 17);
}

int main(int argc, char **argv) {
    static char text[LOOK_FILE + 1];
    char why[160];
    folder = argc > 1 ? argv[1] : folder;
    icon_folder = argc > 2 ? argv[2] : icon_folder;
    look = look_built_in;
    if (argc > 4) {
        FILE *f = fopen(argv[4], "r");
        const size_t n = f ? fread(text, 1, sizeof text, f) : 0;
        if (!f || n > LOOK_FILE || !look_parse(text, n, &from_file, why, sizeof why)) {
            (void)printf("NOT USABLE %s: %s\n", argv[4], !f ? "cannot be read" : n > LOOK_FILE ? "too large" : why);
            return 1;
        }
        (void)fclose(f);
        look = from_file.ui;
        words_said();
        (void)printf("OK %s\n", argv[4]);
    } else {
        words_fit();
        values_drawn();
    }
    long_names();
    if (argc > 3) {
        scenes(argv[3]);
    }
    const UiModel nothing = {.look = look};
    assert(!ui_draw(&nothing, 2, NULL));
    (void)printf("PASS %d windows drawn, words and names whole\n", drawn);
    return 0;
}
