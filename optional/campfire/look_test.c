/* The windows' look (look.c) alone: a look written out and read back is the same; every wrong file leaves the last good
   look; rollback; files gone, replaced, cut short, linked or not files at all; and a reload allocates nothing (counted
   by the C library's own hook, in the build without sanitizers). look_test print: the built-in look as a file */
#include "look.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SANITIZED 1
#endif
#endif

typedef void MallocLogger(uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern MallocLogger *malloc_logger;
static volatile int allocations; /* volatile: malloc is thought not to touch it */

__attribute__((unused)) static void
count(uint32_t type, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uint32_t e) {
    (void)a, (void)b, (void)c, (void)d, (void)e;
    allocations = allocations + ((type & 2U) != 0); /* stack_logging_type_alloc */
}

/* the barriers: malloc is thought to read no global, so the compiler would drop the hook around it */
static void counting(int on) {
    allocations = on ? 0 : allocations;
    __asm__ volatile("" ::: "memory");
#ifndef SANITIZED
    malloc_logger = on ? count : NULL;
#endif
    __asm__ volatile("" ::: "memory");
}

static char dir[64], path[128];

static void put(const char *s) {
    char next[160];
    snprintf(next, sizeof next, "%s.new", path);
    FILE *f = fopen(next, "w");
    assert(f && fwrite(s, 1, strlen(s), f) == strlen(s) && !fclose(f) && !rename(next, path));
}

/* a reload as the game does it: whether the look became another one, and nothing allocated on the way */
static int reload(void) {
    counting(1);
    const int changed = look_opening();
    (void)look_word(0, W_REPAIR);
    counting(0);
    assert(!allocations);
    return changed;
}

static int number(enum LookNumber n) {
    return look_ui()->n[n];
}

static void round_trip(void) {
    static Look a;
    static Look b;
    static char text[LOOK_FILE];
    char why[160];
    a.ui = look_built_in;
    size_t n = look_print(&a, text, sizeof text);
    assert(n && look_parse(text, n, &b, why, sizeof why) && !why[0]);
    assert(!memcmp(&a.ui, &b.ui, sizeof a.ui) && !b.words);
    /* nothing said: the built-in look */
    const char *empty = "zonai-campfire-look 1\n; nothing\n\nend\n";
    assert(look_parse(empty, strlen(empty), &b, why, sizeof why) && !memcmp(&a.ui, &b.ui, sizeof a.ui));
    /* everything at another value, and as many words as there may be */
    const char *more = "zonai-campfire-look 1\r\nwidth 512.25\nscale 1.05\nright 0\ncolor.ground #101010\n"
                       "color.text #FFFFFFFE\nword.de.REPAIR  Rüstung flicken \nword.ja.BACK もどる\nend";
    assert(look_parse(more, strlen(more), &a, why, sizeof why));
    assert(a.ui.n[LN_width] == 51225 && a.ui.n[LN_scale] == 105 && a.ui.n[LN_right] == 0);
    assert(a.ui.c[LC_ground] == 0x101010FF && a.words == 2 && !strcmp(a.said[0].text, "Rüstung flicken"));
    for (int i = 2; i < LOOK_WORDS; i++) {
        a.said[i].language = (uint8_t)(2 + (i / W_COUNT));
        a.said[i].word = (uint8_t)(i % W_COUNT);
        snprintf(a.said[i].text, LOOK_WORD, "word %d", i);
    }
    a.words = LOOK_WORDS;
    n = look_print(&a, text, sizeof text);
    assert(n && look_parse(text, n, &b, why, sizeof why) && b.words == LOOK_WORDS);
    assert(!memcmp(&a.ui, &b.ui, sizeof a.ui) && !strcmp(b.said[63].text, "word 63"));
    static char again[LOOK_FILE];
    assert(look_print(&b, again, sizeof again) == n && !memcmp(text, again, n));
    assert(!look_print(&b, again, 50));
    for (int bytes = LOOK_WORD - 1; bytes <= LOOK_WORD; bytes++) { /* a word of as many bytes as fit, and one more */
        snprintf(again, sizeof again, "zonai-campfire-look 1\nword.en.BACK %0*d\nend\n", bytes, 0);
        assert(look_parse(again, strlen(again), &b, why, sizeof why) == (bytes < LOOK_WORD));
    }
}

static const char *const wrong[] = {
    "",
    "zonai-campfire-look 2\nend\n",
    "width 440\nend\n",
    "zonai-campfire-look 1\nwidth 440\n",
    "zonai-campfire-look 1\nend\nwidth 440\n",
    "zonai-campfire-look 1\nwidht 440\nend\n",
    "zonai-campfire-look 1\nwidth 440\nwidth 450\nend\n",
    "zonai-campfire-look 1\nwidth\nend\n",
    "zonai-campfire-look 1\nwidth 359.99\nend\n",
    "zonai-campfire-look 1\nwidth 640.01\nend\n",
    "zonai-campfire-look 1\nwidth 4e2\nend\n",
    "zonai-campfire-look 1\nwidth -440\nend\n",
    "zonai-campfire-look 1\nwidth 440.\nend\n",
    "zonai-campfire-look 1\nwidth 440.001\nend\n",
    "zonai-campfire-look 1\nwidth nan\nend\n",
    "zonai-campfire-look 1\nwidth 99999999999999999999\nend\n",
    "zonai-campfire-look 1\ncolor.text FFFFFF\nend\n",
    "zonai-campfire-look 1\ncolor.text #FFFFF\nend\n",
    "zonai-campfire-look 1\ncolor.text #GGGGGG\nend\n",
    "zonai-campfire-look 1\ncolor.nothing #FFFFFF\nend\n",
    "zonai-campfire-look 1\ncolor.text #101010\nend\n",     /* not to be read */
    "zonai-campfire-look 1\ncolor.text #FFFFFF10\nend\n",   /* nearly clear */
    "zonai-campfire-look 1\ncolor.ground #08080820\nend\n", /* the picture through it */
    "zonai-campfire-look 1\ncolor.good #FFA06B\nend\n",     /* as bad is */
    "zonai-campfire-look 1\nicon 60\nend\n",                /* larger than its row */
    "zonai-campfire-look 1\nname 22\nnote 18\nend\n",
    "zonai-campfire-look 1\nname 10\nname_least 11\nend\n",
    "zonai-campfire-look 1\ntitle 24\ntitle_height 24\nend\n",
    "zonai-campfire-look 1\nwidth 360\nvalue_width 160\npad 32\nend\n",
    "zonai-campfire-look 1\nword.en.NOTHING_SUCH x\nend\n",
    "zonai-campfire-look 1\nword.xx.REPAIR x\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR \nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR a\nword.en.REPAIR b\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR a\tb\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR \xff\xfe\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR \xe2\x82\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR \xc0\xaf\nend\n",
    "zonai-campfire-look 1\nword.en.REPAIR \xe2\x80\xaexyz\nend\n", /* turned round */
    /* nothing of the trade, the buttons or the repair can be said */
    "zonai-campfire-look 1\ncost 0\nend\n",
    "zonai-campfire-look 1\nyield 50\nend\n",
    "zonai-campfire-look 1\nbutton.A B\nend\n",
};

static void files(void) {
    char out[4096];
    static char big[LOOK_FILE + 64];
    look_init(path);
    /* none: the built-in look, again and again */
    assert(!reload() && !reload() && look_ui() == &look_built_in && !look_trouble()[0]);
    assert(!look_answer("campfire_look rollback", out, sizeof out));
    /* wrong before there ever was a good one: the built-in look */
    put(wrong[8]);
    assert(!reload() && look_ui() == &look_built_in && !strcmp(look_trouble(), "line 2: out of its range"));
    /* good, then every wrong one: it stays */
    put("zonai-campfire-look 1\nwidth 500\nword.en.REPAIR First\nend\n");
    assert(reload() && !reload() && number(LN_width) == 50000 && !strcmp(look_word(0, W_REPAIR), "First"));
    assert(!strcmp(look_word(1, W_REPAIR), "Ausrüstung reparieren") && !strcmp(look_word(0, W_BACK), "Back"));
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        put(wrong[i]);
        if (reload() || !look_trouble()[0]) {
            (void)printf("taken: %s\n", wrong[i]);
            abort();
        }
        assert(number(LN_width) == 50000 && !strcmp(look_word(0, W_REPAIR), "First"));
        assert(look_answer("campfire_look status", out, sizeof out) && strstr(out, look_trouble()));
    }
    memset(big, ';', sizeof big - 1);
    put(big);
    assert(!reload() && strstr(look_trouble(), "larger") && number(LN_width) == 50000);
    /* the same again after a wrong one: nothing new, nothing wrong */
    put("zonai-campfire-look 1\nwidth 500\nword.en.REPAIR First\nend\n");
    assert(!reload() && !look_trouble()[0] && number(LN_width) == 50000);
    /* a second one, and back: only at the next window; the file stays out until it says something else */
    put("zonai-campfire-look 1\nwidth 600\nend\n");
    assert(reload() && number(LN_width) == 60000 && !strcmp(look_word(0, W_REPAIR), "Repair Gear"));
    assert(look_answer("campfire_look rollback", out, sizeof out) && number(LN_width) == 60000);
    assert(reload() && number(LN_width) == 50000 && !strcmp(look_word(0, W_REPAIR), "First"));
    assert(!reload() && !look_answer("campfire_look rollback", out, sizeof out));
    put("zonai-campfire-look 1\nwidth 600\nend\n"); /* written once more, the same */
    assert(!reload() && number(LN_width) == 50000);
    put("zonai-campfire-look 1\nwidth 610\nend\n");
    assert(reload() && number(LN_width) == 61000);
    /* a wrong one between does not cost the one before */
    put(wrong[5]);
    assert(!reload() && look_answer("campfire_look rollback", out, sizeof out));
    assert(reload() && number(LN_width) == 50000);
    /* gone: built in; and that can be taken back as well */
    assert(!unlink(path));
    assert(reload() && look_ui() == &look_built_in && !reload());
    assert(look_answer("campfire_look rollback", out, sizeof out) && reload() && number(LN_width) == 50000);
    /* many, one after another: three looks' room is enough */
    for (int i = 0; i < 200; i++) {
        char s[96];
        snprintf(s, sizeof s, "zonai-campfire-look 1\nwidth %d\nend\n", 400 + (i % 100));
        put(s);
        assert(reload() && number(LN_width) == (400 + (i % 100)) * 100);
        if (i % 3 == 2) {
            assert(look_answer("campfire_look rollback", out, sizeof out) && reload());
            assert(number(LN_width) == (400 + ((i - 1) % 100)) * 100);
        }
    }
    /* not a plain file: a link, a folder, a pipe (which must not hold the game up) */
    char other[160];
    snprintf(other, sizeof other, "%s/other", dir);
    assert(!rename(path, other) && !symlink(other, path));
    assert(reload() && look_ui() == &look_built_in);
    assert(!unlink(path) && !unlink(other) && !mkdir(path, 0700) && !reload() && !rmdir(path));
    assert(!mkfifo(path, 0600) && !reload() && look_ui() == &look_built_in && !unlink(path));
    assert(!look_answer("campfire_look nonsense", out, sizeof out) && look_answer("campfire_look", out, sizeof out));
    assert(look_answer("campfire_look show", out, sizeof out) && !strncmp(out, "zonai-campfire-look 1\nscale 1\n", 30));
}

/* cut anywhere, and any byte another one: read or refused, never half taken */
static void damaged(void) {
    static Look a;
    static Look b;
    static char text[LOOK_FILE];
    char why[160];
    a.ui = look_built_in;
    a.words = 0;
    const size_t n = look_print(&a, text, sizeof text);
    for (size_t i = 0; i + 5 < n; i++) {
        char *cut = malloc(i + 1);
        assert(cut);
        memcpy(cut, text, i);
        assert(!look_parse(cut, i, &b, why, sizeof why) && why[0]);
        free(cut);
    }
    srand(1);
    int taken = 0;
    for (int i = 0; i < 60000; i++) {
        const size_t at = (size_t)rand() % n;
        const char was = text[at];
        text[at] = (char)rand();
        if (look_parse(text, n, &b, why, sizeof why)) {
            taken++;
            const size_t m = look_print(&b, (char[LOOK_FILE]){0}, LOOK_FILE);
            assert(m); /* what is taken is a look like any other */
        }
        text[at] = was;
    }
    assert(taken > 100 && taken < 30000);
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "print")) {
        static Look a;
        static char text[LOOK_FILE];
        a.ui = look_built_in;
        return look_print(&a, text, sizeof text) && fputs(text, stdout) >= 0 ? 0 : 1;
    }
    snprintf(dir, sizeof dir, "/tmp/look_test.%d", (int)getpid());
    snprintf(path, sizeof path, "%s/campfire_look.txt", dir);
    assert(!mkdir(dir, 0700));
#ifndef SANITIZED
    counting(1);                      /* the counter counts */
    void *volatile seen = malloc(64); /* volatile: not left out by the compiler */
    counting(0);
    free(seen);
    assert(allocations == 1);
#endif
    round_trip();
    files();
    damaged();
    assert(!rmdir(dir)); /* nothing else was left there */
#ifdef SANITIZED
    const char *counted = "sanitizers";
#else
    const char *counted = "no allocation in any reload";
#endif
    (void)printf(
        "PASS look: round trip, %zu wrong files, rollback, not files, damaged (%s)\n",
        sizeof wrong / sizeof wrong[0],
        counted
    );
    return 0;
}
