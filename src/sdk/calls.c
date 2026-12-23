/* The node invoker's typed API, the surface "nodes" (sdk.h's ZNNodes; docs/sdk/nodes.md): a node begun by name, its
   inputs set and outputs read by name in their own types (0 for another type or none, why() saying which), run once
   or started over frames, ended. The building and running are nodes.c's. */
#include "nodes_int.h"

#include <string.h>

/* ---- the typed API: the surface "nodes" (sdk.h's ZNNodes): values set and read in their own types ---- */
static __thread char why_last[192]; /* the calling thread's last refusal or bad value */

/* "<node>: [<param> ]<what>" as the thread's why: 0 */
static int refused(const char *node, const char *param, const char *what) {
    snprintf(why_last, sizeof why_last, "%s: %s%s%s", node ? node : "", param ? param : "", param ? " " : "", what);
    return 0;
}

static const char *node_why(void) {
    return why_last;
}

static Call *node_begin(const char *name) {
    Call *k = name && find_class(name) ? call_begin(name) : NULL;
    if (!k) {
        (void)refused(name ? name : "(null)", NULL, "no such node (docs/reference/nodes)");
    }
    return k;
}

/* an input's (or fixed parameter's) cell of that type: NULL (why) for none or another type */
static Cell *typed_in(Call *k, const char *param, Type t) {
    const int i = k && param ? find_param(k, param) : -1;
    const int input = i >= 0 && param_of(k, i)->dir != D_OUT;
    if (!input || param_of(k, i)->type != t) {
        (void)refused(k ? k->c->name : "", param, input ? "takes another type" : "is not one of its inputs");
        return NULL;
    }
    return &k->cell[i];
}

static const Cell *typed_out(const Call *k, const char *param, Type t) {
    const int i = k && param ? find_param(k, param) : -1;
    if (i < 0 || param_of(k, i)->type != t) {
        (void)refused(k ? k->c->name : "", param, i < 0 ? "is not one of its parameters" : "is of another type");
        return NULL;
    }
    return &k->cell[i];
}

static int node_set_int(Call *k, const char *param, int v) {
    Cell *x = typed_in(k, param, T_INT);
    if (x) {
        x->i = v;
    }
    return x != NULL;
}

static int node_set_bool(Call *k, const char *param, int v) {
    Cell *x = typed_in(k, param, T_BOOL);
    if (x) {
        x->b = v != 0;
    }
    return x != NULL;
}

static int node_set_float(Call *k, const char *param, float v) {
    Cell *x = typed_in(k, param, T_FLOAT);
    if (x) {
        x->f = v;
    }
    return x != NULL;
}

static int node_set_vec3(Call *k, const char *param, const float *v) {
    Cell *x = typed_in(k, param, T_VEC3);
    if (x && v) {
        memcpy(x->v, v, sizeof x->v);
    }
    return x != NULL && v != NULL;
}

static int node_set_ptr(Call *k, const char *param, uint64_t v) {
    Cell *x = typed_in(k, param, T_PTR);
    if (x) {
        x->p = v;
    }
    return x != NULL;
}

static int node_set_string(Call *k, const char *param, const char *v) {
    Cell *x = typed_in(k, param, T_STRING);
    if (!x || !v || strlen(v) >= STR) {
        return x ? refused(k->c->name, param, "takes 127 bytes at most") : 0;
    }
    char *text = k->text[x - k->cell];
    snprintf(text, STR, "%s", v);
    x->s = text;
    return 1;
}

static int node_set_text(Call *k, const char *param, const char *v) {
    const int i = k && param ? find_param(k, param) : -1;
    if (i < 0 || param_of(k, i)->dir == D_OUT) {
        return refused(k ? k->c->name : "", param, "is not one of its inputs");
    }
    if (!v || !cell_from_text(k, i, v)) {
        char what[96];
        snprintf(what, sizeof what, "takes %s%s", param_of(k, i)->en[0] ? "a member of " : "", param_of(k, i)->en);
        return refused(k->c->name, param, param_of(k, i)->en[0] ? what : "takes another value");
    }
    return 1;
}

/* 1 ran, -1 the node reported a failure, 0 refused */
static int node_run(Call *k, uint64_t owner) {
    const char *why = k ? refusal(k->c, 0, 0) : "no node";
    if (why) {
        return refused(k ? k->c->name : "", NULL, why);
    }
    return call_run(k, owner) ? 1 : -1;
}

static int node_start_call(Call *k, uint64_t owner) {
    const char *why = k ? refusal(k->c, 1, 0) : "no node";
    const char *name = k ? k->c->name : ""; /* the schema's: it outlives the call */
    if (why) {
        call_end(k);
        return refused(name, NULL, why);
    }
    const int id = start_call(k, owner); /* the call is the runner's now (freed when there is no room) */
    return id ? id : refused(name, NULL, "no room: 16 nodes run already");
}

static int node_get_int(const Call *k, const char *param, int *v) {
    const Cell *x = typed_out(k, param, T_INT);
    if (x) {
        *v = x->i;
    }
    return x != NULL;
}

static int node_get_bool(const Call *k, const char *param, int *v) {
    const Cell *x = typed_out(k, param, T_BOOL);
    if (x) {
        *v = x->b;
    }
    return x != NULL;
}

static int node_get_float(const Call *k, const char *param, float *v) {
    const Cell *x = typed_out(k, param, T_FLOAT);
    if (x) {
        *v = x->f;
    }
    return x != NULL;
}

static int node_get_vec3(const Call *k, const char *param, float *v) {
    const Cell *x = typed_out(k, param, T_VEC3);
    if (x) {
        memcpy(v, x->v, sizeof x->v);
    }
    return x != NULL;
}

static int node_get_ptr(const Call *k, const char *param, uint64_t *v) {
    const Cell *x = typed_out(k, param, T_PTR);
    if (x) {
        *v = x->p;
    }
    return x != NULL;
}

static int node_get_string(const Call *k, const char *param, char *out) {
    const Cell *x = typed_out(k, param, T_STRING);
    out[0] = 0;
    return x && cell_string(x, out, SDK_NAME);
}

static int node_params(const char *name, ZNNodeParam *out, int most) {
    const Class *c = name ? find_class(name) : NULL;
    int n = 0;
    for (int i = 0; c && i < c->n && n < most; i++) {
        const Param *p = class_param(c, i);
        ZNNodeParam *o = &out[n++];
        snprintf(o->name, sizeof o->name, "%s", p->name);
        snprintf(o->en, sizeof o->en, "%s", p->en);
        o->type = p->type;
        o->dir = p->dir;
    }
    return c ? n : -1;
}

static const ZNNodes NODES = {
    node_begin,      node_set_int, node_set_bool,   node_set_float, node_set_vec3, node_set_string, node_set_ptr,
    node_set_text,   node_run,     node_start_call, node_get_int,   node_get_bool, node_get_float,  node_get_vec3,
    node_get_string, node_get_ptr, call_end,        node_why,       node_params,
};

int nodes_provide(const ZNHost *h) {
    return h->provide("nodes", NODES_VERSION, &NODES, sizeof NODES);
}

int node_select_quest(const char *id, uint64_t owner) {
    Call *k = node_begin("OneshotSelectChallenge");
    if (!k) {
        return 0;
    }
    int ran = 0;
    if (node_set_string(k, "ChallengeName", id) && node_set_bool(k, "IsRestoreWhenEventEnd", 0)) {
        ran = node_run(k, owner);
    }
    call_end(k);
    return ran;
}
