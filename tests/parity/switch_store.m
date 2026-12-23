/* The loader's own store of the switches (src/loader/settings.m as it is) for runtime_test's stand-in loader: what the
   panel and the "set" command call (zn_switch), its slots, a switch under its parent, zonai-mods.txt. What settings.m
   needs of the rest of the loader is here. */
#include "switch_store.h"
#include "loader/internal.h"

pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
char dir[1100];
static char written[1024]; /* zonai-mods.txt as last saved */

void say(const char *fmt, ...) {
    (void)fmt;
}

void ui_changed(void) {
}

void save_file(const char *path, const char *text) {
    (void)path;
    snprintf(written, sizeof written, "%s", text);
}

uint32_t *store_slot(const char *key) {
    const int i = sw_index(key);
    return i < 0 ? &sw_none : &sw_on[i];
}

/* (chains.m's commit: the parents set, then every slot) */
void store_commit(const char *const *own, int n, const char *parent) {
    pthread_mutex_lock(&lock);
    for (int i = 0; i < n; i++) {
        switches[sw_index(own[i])].parent = sw_index(parent);
    }
    sw_derive();
    pthread_mutex_unlock(&lock);
}

void store_turn(const char *key, int on) {
    zn_switch(key, on);
}

const char *store_saved(void) {
    return written;
}
