/* The windows' look from a file (look.h). Three looks in fixed memory: the one in use, the one before it, and room to
   read the next into. A read that is not right in every line leaves both others as they are. The lock is held for the
   few microseconds of a read or an answer: the game's thread changes looks, the loader's socket asks. */
#include "look.h"

#include <fcntl.h>
#include <os/lock.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define X(name, now, ...) [LN_##name] = (int32_t)((now) * 100.0 + 0.5),
#define Y(name, rgba)     [LC_##name] = (rgba),
const UiLook look_built_in = {{LOOK_NUMBERS(X)}, {LOOK_COLORS(Y)}};
#undef X
#undef Y

typedef struct {
    const char *name;
    int32_t least, most;
} Range;

#define X(name, now, low, high) {#name, (int32_t)((low) * 100.0 + 0.5), (int32_t)((high) * 100.0 + 0.5)},
static const Range ranges[LN_COUNT] = {LOOK_NUMBERS(X)};
#undef X
#define X(name, rgba) #name,
static const char *const colors[LC_COUNT] = {LOOK_COLORS(X)};
#undef X
#define X(name) #name,
static const char *const word_names[W_COUNT] = {WORDS(X)};
#undef X

static const char HEAD[] = "zonai-campfire-look 1";

enum {
    LANGUAGES = sizeof languages / sizeof languages[0],
    LINE = 256
};

/* ---- reading a file's text ---- */
static int same(const char *s, size_t n, const char *name) {
    return strlen(name) == n && !memcmp(s, name, n);
}

/* "12", "-3.5", "0.25": hundredths; 1, or 0 for anything else */
static int hundredths(const char *s, size_t n, int32_t *out) {
    int32_t v = 0;
    int after = -1; /* digits after the point */
    int digits = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '.' && after < 0 && digits) {
            after = 0;
        } else if (s[i] >= '0' && s[i] <= '9' && after < 2 && digits < 7) {
            v = (v * 10) + (s[i] - '0');
            digits++;
            after += after >= 0;
        } else {
            return 0;
        }
    }
    if (!digits || after == 0) {
        return 0;
    }
    *out = after < 0 ? v * 100 : after == 1 ? v * 10 : v;
    return 1;
}

/* "#RRGGBB" or "#RRGGBBAA" */
static int color(const char *s, size_t n, uint32_t *out) {
    uint32_t v = 0;
    if ((n != 7 && n != 9) || s[0] != '#') {
        return 0;
    }
    for (size_t i = 1; i < n; i++) {
        const char c = s[i];
        const int d = c >= '0' && c <= '9' ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;
        if (d < 0) {
            return 0;
        }
        v = v << 4 | (uint32_t)d;
    }
    *out = n == 7 ? v << 8 | 0xFF : v;
    return 1;
}

/* whole UTF-8 of printing characters: no controls, no marks that turn or hide text */
static int readable(const char *s, size_t n) {
    for (size_t i = 0; i < n;) {
        const uint8_t b = (uint8_t)s[i];
        const size_t more = b < 0x80              ? 0
                          : b >= 0xC2 && b < 0xE0 ? 1
                          : (b & 0xF0U) == 0xE0   ? 2
                          : b >= 0xF0 && b < 0xF5 ? 3
                                                  : 9;
        uint32_t c = more == 0 ? b : more == 1 ? b & 0x1FU : more == 2 ? b & 0x0FU : b & 0x07U;
        if (more == 9 || i + more >= n + (more == 0)) {
            return 0;
        }
        for (size_t k = 1; k <= more; k++) {
            if (((uint8_t)s[i + k] & 0xC0U) != 0x80) {
                return 0;
            }
            c = c << 6 | ((uint8_t)s[i + k] & 0x3FU);
        }
        const int whole = more == 2 ? c >= 0x800 && (c < 0xD800 || c > 0xDFFF)
                        : more == 3 ? c >= 0x10000 && c <= 0x10FFFF
                                    : 1;
        if (!whole || c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x200B && c <= 0x200F)
            || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF) {
            return 0;
        }
        i += more + 1;
    }
    return 1;
}

/* how far apart two colours are to the eye, much as WCAG has it (over a black picture), without libm: 21 at most */
static double light(uint32_t rgba) {
    double sum = 0;
    static const double part[3] = {0.2126, 0.7152, 0.0722};
    for (int i = 0; i < 3; i++) {
        const double v = (double)(rgba >> (24 - (8 * i)) & 0xFF) / 255.0;
        sum += part[i] * v * v;
    }
    return sum * (double)(rgba & 0xFF) / 255.0;
}

static int apart(uint32_t text, uint32_t ground, double least) {
    const double a = light(text) + 0.05;
    const double b = light(ground) + 0.05;
    return (a > b ? a / b : b / a) >= least;
}

/* the parts fit in each other, and what must be read can be */
static const char *disagree(const UiLook *u) {
    const int32_t *n = u->n;
    if (n[LN_icon] + 600 > n[LN_row_height]) {
        return "icon does not fit in row_height (6 more)";
    }
    if (n[LN_badge] > n[LN_icon]) {
        return "badge is larger than icon";
    }
    if ((n[LN_name] + n[LN_note]) * 13 / 10 + 400 > n[LN_row_height]
        || (n[LN_value] + n[LN_delta]) * 13 / 10 + 400 > n[LN_row_height]) {
        return "name and note, or value and delta, do not fit in row_height";
    }
    if (n[LN_name_least] > n[LN_name]) {
        return "name_least is larger than name";
    }
    if (n[LN_title] + 1000 > n[LN_title_height] || n[LN_tab] + 800 > n[LN_tab_height]
        || n[LN_hint] + 500 > n[LN_hint_height] || n[LN_foot] + 800 > n[LN_foot_height]) {
        return "title, tab, hint or foot does not fit in its height";
    }
    if (n[LN_width] - (2 * n[LN_pad]) - n[LN_icon] - n[LN_value_width] < 14000) {
        return "less than 140 left for a name in width";
    }
    if ((u->c[LC_ground] & 0xFF) < 0x80) {
        return "ground lets too much of the picture through";
    }
    if (!apart(u->c[LC_text], u->c[LC_ground], 4.5) || !apart(u->c[LC_good], u->c[LC_ground], 3)
        || !apart(u->c[LC_bad], u->c[LC_ground], 3) || !apart(u->c[LC_dim], u->c[LC_ground], 3)
        || !apart(u->c[LC_frame], u->c[LC_ground], 3)) {
        return "text, good, bad, dim or frame cannot be read on ground";
    }
    if (u->c[LC_good] >> 8 == u->c[LC_bad] >> 8) {
        return "good and bad are the same colour";
    }
    return NULL;
}

static const char *put_word(Look *out, const char *key, size_t nkey, const char *v, size_t n) {
    /* word.<language>.<WORD> */
    const char *dot = memchr(key + 5, '.', nkey - 5);
    int language = -1;
    int w = -1;
    for (int i = 0; dot && i < LANGUAGES; i++) {
        language = same(key + 5, (size_t)(dot - key - 5), languages[i].code) ? i : language;
    }
    for (int i = 0; dot && i < W_COUNT; i++) {
        w = same(dot + 1, (size_t)(key + nkey - dot - 1), word_names[i]) ? i : w;
    }
    if (language < 0 || w < 0) {
        return "no such word";
    }
    if (!n || n >= LOOK_WORD || !readable(v, n)) {
        return "a word is 1 to 95 bytes of plain text";
    }
    for (int i = 0; i < out->words; i++) {
        if (out->said[i].language == language && out->said[i].word == w) {
            return "twice";
        }
    }
    if (out->words >= LOOK_WORDS) {
        return "more than 64 words";
    }
    out->said[out->words].language = (uint8_t)language;
    out->said[out->words].word = (uint8_t)w;
    memcpy(out->said[out->words].text, v, n);
    out->said[out->words++].text[n] = 0;
    return NULL;
}

/* one "<key> <value>" line */
static const char *put_line(Look *out, uint64_t *seen, const char *s, size_t n) {
    const char *space = memchr(s, ' ', n);
    if (!space) {
        return "not a key and its value";
    }
    const size_t nkey = (size_t)(space - s);
    const char *v = space + 1;
    size_t left = n - nkey - 1;
    while (left && *v == ' ') {
        v++;
        left--;
    }
    while (left && v[left - 1] == ' ') {
        left--;
    }
    if (nkey > 5 && !memcmp(s, "word.", 5)) {
        return put_word(out, s, nkey, v, left);
    }
    for (int i = 0; i < LN_COUNT; i++) {
        if (!same(s, nkey, ranges[i].name)) {
            continue;
        }
        if (*seen >> i & 1U) {
            return "twice";
        }
        *seen |= 1ULL << i;
        if (!hundredths(v, left, &out->ui.n[i])) {
            return "not a number";
        }
        return out->ui.n[i] < ranges[i].least || out->ui.n[i] > ranges[i].most ? "out of its range" : NULL;
    }
    for (int i = 0; i < LC_COUNT; i++) {
        if (nkey <= 6 || memcmp(s, "color.", 6) != 0 || !same(s + 6, nkey - 6, colors[i])) {
            continue;
        }
        if (*seen >> ((int)LN_COUNT + i) & 1U) {
            return "twice";
        }
        *seen |= 1ULL << ((int)LN_COUNT + i);
        return color(v, left, &out->ui.c[i]) ? NULL : "not #RRGGBB or #RRGGBBAA";
    }
    return "no such key";
}

int look_parse(const char *text, size_t n, Look *out, char *why, size_t size) {
    uint64_t seen = 0;
    int line = 0;
    int ended = 0;
    _Static_assert((int)LN_COUNT + (int)LC_COUNT <= 64, "a bit for each key");
    out->ui = look_built_in; /* what a file does not say */
    out->words = 0;
    for (size_t at = 0; at < n;) {
        const char *s = text + at;
        const char *nl = memchr(s, '\n', n - at);
        size_t len = nl ? (size_t)(nl - s) : n - at;
        const char *wrong = NULL;
        line++;
        at += len + (nl != NULL);
        len -= len && s[len - 1] == '\r';
        if (len >= LINE) {
            wrong = "too long";
        } else if (line == 1) {
            wrong = same(s, len, HEAD) ? NULL : "not \"zonai-campfire-look 1\"";
        } else if (!len || s[0] == ';') {
            continue; /* a remark (# starts a colour) */
        } else if (ended) {
            wrong = "after end";
        } else if (same(s, len, "end")) {
            ended = 1;
        } else {
            wrong = put_line(out, &seen, s, len);
        }
        if (wrong) {
            snprintf(why, size, "line %d: %s", line, wrong);
            return 0;
        }
    }
    const char *wrong = ended ? disagree(&out->ui) : "no \"end\": not the whole file";
    snprintf(why, size, "%s", wrong ? wrong : "");
    return !wrong;
}

size_t look_print(const Look *look, char *out, size_t size) {
    size_t used = 0;
#define PUT(...)                                                       \
    do {                                                               \
        const int n_ = snprintf(out + used, size - used, __VA_ARGS__); \
        if (n_ < 0 || (size_t)n_ >= size - used) {                     \
            return 0;                                                  \
        }                                                              \
        used += (size_t)n_;                                            \
    } while (0)
    PUT("%s\n", HEAD);
    for (int i = 0; i < LN_COUNT; i++) {
        const int v = look->ui.n[i];
        if (v % 100 && v % 10 == 0) {
            PUT("%s %d.%d\n", ranges[i].name, v / 100, v % 100 / 10);
        } else if (v % 100) {
            PUT("%s %d.%02d\n", ranges[i].name, v / 100, v % 100);
        } else {
            PUT("%s %d\n", ranges[i].name, v / 100);
        }
    }
    for (int i = 0; i < LC_COUNT; i++) {
        PUT("color.%s #%08X\n", colors[i], look->ui.c[i]);
    }
    for (int i = 0; i < look->words; i++) {
        PUT("word.%s.%s %s\n",
            languages[look->said[i].language].code,
            word_names[look->said[i].word],
            look->said[i].text);
    }
    PUT("end\n");
#undef PUT
    return used;
}

/* ---- the looks in use ---- */
typedef struct {
    int there;
    ino_t file;
    off_t size;
    struct timespec changed, status;
} Stamp;

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static Look looks[3] = {{.ui = {{0}, {0}}}};
static int now_at = -1, before_at = -1; /* -1: the built-in look */
static int has_before, back, refused_bytes_set, generation;
static uint64_t now_bytes, before_bytes, refused_bytes; /* what was read (0: the built-in) */
static Stamp last;
static char file_path[1200], trouble[160], text[LOOK_FILE + 1];

static uint64_t bytes_of(const char *s, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ (uint8_t)s[i]) * 1099511628211ULL;
    }
    return h | 1U;
}

static int same_stamp(const Stamp *a, const Stamp *b) {
    return a->there == b->there
        && (!a->there
            || (a->file == b->file && a->size == b->size && a->changed.tv_sec == b->changed.tv_sec
                && a->changed.tv_nsec == b->changed.tv_nsec && a->status.tv_sec == b->status.tv_sec
                && a->status.tv_nsec == b->status.tv_nsec));
}

static Stamp stamp_of(const struct stat *st) {
    return (Stamp){1, st->st_ino, st->st_size, st->st_mtimespec, st->st_ctimespec};
}

void look_init(const char *path) {
    os_unfair_lock_lock(&lock);
    snprintf(file_path, sizeof file_path, "%s", path);
    now_at = before_at = -1;
    has_before = back = refused_bytes_set = generation = 0;
    now_bytes = before_bytes = 0;
    last = (Stamp){0};
    trouble[0] = 0;
    os_unfair_lock_unlock(&lock);
}

/* the look in use from now on; the one until now kept for a rollback */
static int use(int at, uint64_t bytes) {
    if (bytes == now_bytes) {
        return 0;
    }
    before_at = now_at;
    before_bytes = now_bytes;
    has_before = 1;
    now_at = at;
    now_bytes = bytes;
    generation++;
    return 1;
}

static int roll_back(void) {
    if (!has_before) {
        return 0;
    }
    refused_bytes = now_bytes; /* this file's bytes stay out until they are others */
    refused_bytes_set = 1;
    now_at = before_at;
    now_bytes = before_bytes;
    has_before = 0;
    generation++;
    return 1;
}

/* the file's whole text into text: its bytes; -1 and why when it cannot be read whole */
static long read_text(int fd, const Stamp *was) {
    size_t n = 0;
    struct stat st;
    while (n <= LOOK_FILE) {
        const ssize_t got = read(fd, text + n, LOOK_FILE + 1 - n);
        if (got <= 0) {
            break;
        }
        n += (size_t)got;
    }
    const Stamp now = !fstat(fd, &st) ? stamp_of(&st) : (Stamp){0};
    if (n > LOOK_FILE || (off_t)n != was->size || !same_stamp(&now, was)) {
        snprintf(trouble, sizeof trouble, n > LOOK_FILE ? "larger than 16384 bytes" : "changed while it was read");
        return -1;
    }
    return (long)n;
}

static int read_look(int fd, const Stamp *stamp) {
    const long n = read_text(fd, stamp);
    if (n < 0) {
        return 0;
    }
    const uint64_t bytes = bytes_of(text, (size_t)n);
    if (bytes == now_bytes || (refused_bytes_set && bytes == refused_bytes)) {
        trouble[0] = 0;
        return 0;
    }
    int room = 0; /* neither the look in use nor the one before */
    while (room == now_at || (has_before && room == before_at)) {
        room++;
    }
    if (!look_parse(text, (size_t)n, &looks[room], trouble, sizeof trouble)) {
        return 0;
    }
    refused_bytes_set = 0;
    return use(room, bytes);
}

int look_opening(void) {
    struct stat st;
    int changed = 0;
    os_unfair_lock_lock(&lock);
    changed = back && roll_back();
    back = 0;
    /* a plain file only: no link, and no pipe that would keep the game waiting */
    const int fd = file_path[0] ? open(file_path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    const int plain = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode);
    const Stamp stamp = plain ? stamp_of(&st) : (Stamp){0};
    if (!same_stamp(&stamp, &last)) {
        if (plain) {
            changed |= read_look(fd, &stamp);
        } else {
            trouble[0] = 0;
            refused_bytes_set = 0;
            changed |= use(-1, 0);
        }
        last = stamp;
    }
    if (fd >= 0) {
        (void)close(fd);
    }
    os_unfair_lock_unlock(&lock);
    return changed;
}

/* The game's thread alone changes the looks: it reads them without the lock. */
const UiLook *look_ui(void) {
    return now_at < 0 ? &look_built_in : &looks[now_at].ui;
}

const char *look_trouble(void) {
    return trouble;
}

const char *look_word(int language, enum Word w) {
    const Look *l = now_at < 0 ? NULL : &looks[now_at];
    for (int i = 0; l && i < l->words; i++) {
        if (l->said[i].language == language && l->said[i].word == w) {
            return l->said[i].text;
        }
    }
    return languages[language].word[w];
}

int look_answer(const char *line, char *out, size_t size) {
    const char *what = strchr(line, ' ');
    int ok = 1;
    what = what ? what + 1 : "status";
    os_unfair_lock_lock(&lock);
    if (!strcmp(what, "status")) {
        snprintf(
            out,
            size,
            "look %d: %s%s%s%s\nread when a campfire window is opened from the menu: %s\n",
            generation,
            now_at < 0 ? "built in" : "from the file",
            has_before ? ", one before it kept" : "",
            back ? ", rollback at the next window" : "",
            refused_bytes_set ? ", the file rolled back stays out" : "",
            trouble[0] ? trouble : file_path
        );
    } else if (!strcmp(what, "show")) {
        static Look built_in;
        built_in.ui = look_built_in;
        ok = look_print(now_at < 0 ? &built_in : &looks[now_at], out, size) > 0;
    } else if (!strcmp(what, "rollback")) {
        ok = back = has_before;
        snprintf(out, size, ok ? "the look before comes back with the next window\n" : "no look before this one\n");
    } else {
        snprintf(out, size, "campfire_look [status|show|rollback]\n");
        ok = 0;
    }
    os_unfair_lock_unlock(&lock);
    return ok;
}
