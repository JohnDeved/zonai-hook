/* The chains: every site's mods from every library's running generation, in the mods' order. */

#include "loader/internal.h"

/* u inserted into the first n of us, by order then library (stable) */
static int insert_use(Use *us, int n, int cap, Use u) {
    if (n == cap) {
        return n;
    }
    int at = n;
    while (at > 0 && (us[at - 1].order > u.order || (us[at - 1].order == u.order && us[at - 1].lib > u.lib))) {
        us[at] = us[at - 1];
        at--;
    }
    us[at] = u;
    return n + 1;
}

/* the hook uses at a site, in order */
int hook_uses(uint64_t site, Use *us) {
    int n = 0;
    for (int k = 0; k < ncore_hooks; k++) {
        if (core_hooks[k].site == site) {
            n = insert_use(us, n, CHAIN_MOST, (Use){INT_MIN, -1, {core_hooks[k].fn, ZN_LINK_BEFORE}, NULL, 0, 0});
        }
    }
    for (int l = 0; l < nlibs; l++) {
        const Gen *g = atomic_load(&libs[l].active);
        for (int k = 0; g && k < g->nhooks; k++) {
            if (g->hooks[k].site == site) {
                const HookUse *x = &g->hooks[k];
                const Use u = {g->mods[x->mod]->order, l, {x->fn, x->kind}, NULL, 0, x->mod};
                n = insert_use(us, n, CHAIN_MOST, u);
            }
        }
    }
    return n;
}

/* the replacements of a function, in order */
int repl_uses(uint64_t func, Use *us) {
    int n = 0;
    for (int l = 0; l < nlibs; l++) {
        const Gen *g = atomic_load(&libs[l].active);
        for (int k = 0; g && k < g->nrepls; k++) {
            if (g->repls[k].func == func) {
                const ReplUse *x = &g->repls[k];
                const Use u = {g->mods[x->mod]->order, l, {NULL, 0}, x->with, x->link, x->mod};
                n = insert_use(us, n, CHAIN_MOST, u);
            }
        }
    }
    return n;
}

/* the site's branch to `to` in, its table entry the chains' (made with the game's own bytes on first use) */
static void claim_branch(uint64_t site, uint64_t to, int *patched) {
    const Patch x = {site, 4, {0}, 0};
    const int i = table_slot(&x);
    if (i < 0) {
        return;
    }
    const uint32_t b = a64_b((uint64_t)(uintptr_t)main_base + site, to);
    table[i].owner = CHAINS;
    write_main(site, (const uint8_t *)&b, 4);
    *patched = 1;
}

static void release_branch(uint64_t site, int *patched) {
    for (int i = 0; i < ntable; i++) {
        if (table[i].owner == CHAINS && table[i].off == site && table[i].n == 4) {
            write_main(site, table[i].original, 4);
            table[i].owner = FREE;
            say("main+%#llx: the game's own again", (unsigned long long)site);
        }
    }
    *patched = 0;
}

/* a hook site's chain published, then its branch in; or, with none, its branch out first */
static void rebuild_hook_site(HookSite *hs) {
    Use us[CHAIN_MOST];
    const int n = hook_uses(hs->site, us);
    if (!n) {
        if (hs->patched) {
            release_branch(hs->site, &hs->patched);
        }
        atomic_store_explicit(&hs->rec->chain, NULL, memory_order_release);
        return;
    }
    ZNChain *c = calloc(1, sizeof *c + ((size_t)n * sizeof(ZNLink)));
    if (!c) {
        return;
    }
    c->n = n;
    for (int k = 0; k < n; k++) {
        c->e[k] = us[k].link;
        c->postfixes += us[k].link.kind == ZN_LINK_POSTFIX;
    }
    atomic_store_explicit(&hs->rec->chain, c, memory_order_release); /* the old one kept: a postfix may still run it */
    if (!hs->patched) {
        claim_branch(hs->site, hs->stub, &hs->patched);
    }
}

/* a function's replacements linked (each one's original the next one, the last the trampoline), the stub to the first
 */
static void rebuild_repl_site(ReplSite *rs) {
    Use us[CHAIN_MOST];
    const int n = repl_uses(rs->func, us);
    for (int k = 0; k < n; k++) {
        jump_retarget(us[k].own, k + 1 < n ? (uint64_t)(uintptr_t)us[k + 1].with : rs->tramp);
    }
    if (!n) {
        if (rs->patched) {
            release_branch(rs->func, &rs->patched);
        }
        jump_retarget(rs->stub, rs->tramp);
        return;
    }
    jump_retarget(rs->stub, (uint64_t)(uintptr_t)us[0].with);
    if (!rs->patched) {
        claim_branch(rs->func, rs->stub, &rs->patched);
    }
}

void rebuild_chains(void) {
    for (int s = 0; s < nhook_sites; s++) {
        rebuild_hook_site(&hook_sites[s]);
    }
    for (int s = 0; s < nrepl_sites; s++) {
        rebuild_repl_site(&repl_sites[s]);
    }
}

/* the batch's generations in: sites released before any is claimed */
void commit(Gen **gs, int n) {
    release_sites(gs, n);
    for (int b = 0; b < n; b++) {
        arm(gs[b]);
    }
    claim_sites(gs, n);
    for (int b = 0; b < n; b++) {
        Gen *g = gs[b];
        Gen *old = atomic_exchange(&libs[g->lib].active, g);
        retire_space(g, old);
        set_parents(g);
    }
    rebuild_chains();
    sw_derive();
    handlers_publish();
    surfaces_publish();
    work_drop_stale();
    timers_drop_stale();
    takers_drop_stale();
    hud_drop_stale();
    marks_drop_stale();
}
