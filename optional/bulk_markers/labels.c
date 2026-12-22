/* The labels of a batch while it is read: each text checked and kept once, however many markers have it. */
#include "bulk.h"

#include <stdlib.h>
#include <string.h>

/* the bytes of the character at s (n left) as UTF-8 has it, 0 for none: no overlong form, no surrogate, no control */
static size_t character(const uint8_t *s, size_t n) {
    static const struct {
        uint8_t mask, lead, more;
        uint32_t least;
    } FORM[] = {{0x80, 0x00, 0, 0x20}, {0xe0, 0xc0, 1, 0xa0}, {0xf0, 0xe0, 2, 0x800}, {0xf8, 0xf0, 3, 0x10000}};

    for (size_t f = 0; f < sizeof FORM / sizeof FORM[0]; f++) {
        if ((s[0] & FORM[f].mask) != FORM[f].lead || n <= FORM[f].more) {
            continue;
        }
        uint32_t c = s[0] & (uint8_t)~FORM[f].mask;
        for (size_t i = 1; i <= FORM[f].more; i++) {
            if ((s[i] & 0xc0) != 0x80) {
                return 0;
            }
            c = (c << 6) | (s[i] & 0x3fU);
        }
        const int none = c < FORM[f].least || c == 0x7f || (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff;
        return none ? 0 : FORM[f].more + 1U;
    }
    return 0;
}

static int is_label(const char *label, size_t n) {
    size_t i = 0;
    while (i < n && n <= BULK_LABEL) {
        const size_t c = character((const uint8_t *)label + i, n - i);
        if (!c) {
            return 0;
        }
        i += c;
    }
    return n > 0 && i == n;
}

static uint32_t hash_of(const char *s, size_t n) {
    uint32_t h = 2166136261U;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ (uint8_t)s[i]) * 16777619U;
    }
    return h;
}

/* where a label is in the table, or the free slot for it */
static uint32_t *slot_of(const BulkLabels *l, const char *label, size_t n) {
    uint32_t i = hash_of(label, n) & (l->slots - 1);
    while (l->slot[i] && (strncmp(l->text + l->slot[i], label, n) != 0 || l->text[l->slot[i] + n])) {
        i = (i + 1) & (l->slots - 1);
    }
    return &l->slot[i];
}

/* the table twice as large once it is half full */
static int more_slots(BulkLabels *l) {
    if (l->used * 2 < l->slots) {
        return 1;
    }
    BulkLabels larger = *l;
    larger.slots = l->slots ? l->slots * 2 : 256;
    larger.slot = calloc(larger.slots, sizeof *larger.slot);
    if (!larger.slot) {
        return 0;
    }
    for (uint32_t i = 0; i < l->slots; i++) {
        if (l->slot[i]) {
            const char *text = l->text + l->slot[i];
            *slot_of(&larger, text, strlen(text)) = l->slot[i];
        }
    }
    free(l->slot);
    *l = larger;
    return 1;
}

static int more_text(BulkLabels *l, size_t n) {
    if (l->bytes + n + 1 <= l->room) {
        return 1;
    }
    const uint32_t room = (l->room * 2) + 4096;
    char *text = realloc(l->text, room);
    if (!text) {
        return 0;
    }
    if (!l->bytes) {
        text[l->bytes++] = 0; /* (0: none) */
    }
    l->text = text;
    l->room = room;
    return 1;
}

uint32_t labels_add(BulkLabels *l, const char *label, size_t n) {
    if (!is_label(label, n) || !more_text(l, n) || !more_slots(l)) {
        return 0;
    }
    uint32_t *at = slot_of(l, label, n);
    if (!*at) {
        *at = l->bytes;
        memcpy(l->text + l->bytes, label, n);
        l->text[l->bytes + n] = 0;
        l->bytes += (uint32_t)n + 1;
        l->used++;
    }
    return *at;
}

void labels_free(BulkLabels *l) {
    free(l->text);
    free(l->slot);
    memset(l, 0, sizeof *l);
}
