/* switch_store.m: the loader's own switches for runtime_test */
#pragma once
#include <stdint.h>

uint32_t *store_slot(const char *key);                                     /* h->sw's */
void store_commit(const char *const *own, int n, const char *parent);      /* a library in: its add_switch ones */
void store_turn(const char *key, int on);                                  /* the panel, tools/zn set */
const char *store_saved(void);                                             /* zonai-mods.txt */
