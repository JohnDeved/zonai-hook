/* world_marker.dylib as built, offline: the game's own code on disk to find the camera in (main.patched.bin, read only),
   a camera of its own (a look-at and a field of view: the usual formulas, not view.h's) put into the view object by the
   game's own frustum update (main+0xab2c0, run from a copy of that code), so its rounding is the game's too, a small
   scene for the physics (ground, walls, Link, trees, each in its layer, met by the game's own ray masks: masks.txt of
   masks_test.py), the map screen of tests/shapes_test.c, and the renderer image given (a copy of the one that is in) for
   the pictures.
     world_marker_test <world_marker.dylib> <map.dylib> <main.patched.bin> <pictures' folder> <masks.txt> */
#define main shapes_test_main
#include "../../tests/shapes_test.c" /* NOLINT(bugprone-suspicious-include): its map screen and its checks */
#undef main
#include <zonai/map_icons.h>
#include <zonai/vec.h>
#include "renderer/map.h"

#import <AppKit/AppKit.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- the game's main on disk, and the memory about it ---- */
enum { SLOT = 0x395e090, UI = 0x3960158, FRUSTUM = 0x42d8, MATRIX = 0x43e0, PROJECTION = 0x4420, DEPTHS = 0x44a0, FOV = 0x44a8,
       ASPECT = 0x44ac, SIDES = 0x42e0, TEXT_END = 0x2bbc000, FRUSTUM_UPDATE = 0xab2c0, TANF_STUB = 0x2bb7470 };
static const uint8_t *file;
static size_t file_size;
static _Alignas(16) uint8_t view_object[0x4800];
static uint64_t view_variable;
static int all_reads, nodes_run, rays, most_rays;

static int read_game(uint64_t a, void *out, size_t n) {
    const uint64_t base = at(file);
    all_reads++;
    if (a == base + SLOT || a == base + UI) {
        const uint64_t v = a == base + SLOT ? at(&view_variable) : at(&w->ui_variable);
        memcpy(out, &v, sizeof v);
        return n == sizeof v;
    }
    if (a >= at(&view_variable) && a + n <= at(&view_variable) + sizeof view_variable) {
        memcpy(out, (const void *)(uintptr_t)a, n);
        return 1;
    }
    if (a >= at(view_object) && a + n <= at(view_object) + sizeof view_object) {
        memcpy(out, (const void *)(uintptr_t)a, n);
        return 1;
    }
    return read_world(a, out, n);
}

static uint32_t word_of(uint64_t off) {
    uint32_t v = 0;
    memcpy(&v, file + off, 4);
    return v;
}

/* the game's frustum update, from a copy of its code in this process: (frustum, view matrix 3 x 4, projection 4 x 4, the
   projection's shift, near, far, field of view, shape); it calls tanf alone */
typedef void (*FrustumUpdate)(void *, const float *, const float *, const float *, float, float, float, float);
static FrustumUpdate frustum_update;

static void game_code(void) {
    const size_t size = (file_size + 0x3fff) & ~(size_t)0x3fff;
    uint8_t *code = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
    if (code == MAP_FAILED) {
        check("room for the game's code", 0);
        exit(1);
    }
    uint32_t to_tanf[4] = {0x58000050, 0xd61f0200}; /* ldr x16, #8 / br x16 */
    float (*const real)(float) = tanf;
    memcpy(&to_tanf[2], &real, sizeof real);
    pthread_jit_write_protect_np(0);
    memcpy(code, file, file_size);
    memcpy(code + TANF_STUB, to_tanf, sizeof to_tanf);
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(code, size);
    frustum_update = (FrustumUpdate)(void *)(code + FRUSTUM_UPDATE);
}

static int finds, all_found = 1;
static uint64_t find(const char *pattern) { /* the loader's h_find: the only match in the code */
    uint8_t pat[64];
    uint8_t mask[64];
    size_t n = 0;
    for (const char *p = pattern; *p && n < 64; p += p[2] ? 3 : 2) {
        mask[n] = *p == '?' ? 0 : 0xff;
        pat[n++] = *p == '?' ? 0 : (uint8_t)strtoul((char[]){p[0], p[1], 0}, NULL, 16);
    }
    uint64_t found_at = 0;
    finds = 0;
    for (uint64_t o = 0; o + n <= TEXT_END; o += 4) {
        size_t i = 0;
        while (i < n && (file[o + i] & mask[i]) == pat[i]) {
            i++;
        }
        if (i == n) {
            finds++;
            found_at = o;
        }
    }
    all_found = all_found && finds == 1;
    return finds == 1 ? found_at : 0;
}

/* ---- the camera: a look-at and a field of view, laid out as the game's view object ---- */
static ZNVec3 eye, look_at;
static double fov = 50, aspect = 16.0 / 9.0;

static float near_z = 0.1F, far_z = 25000.0F, jitter[2];

static void camera(void) {
    const ZNVec3 back = zn_v3_norm(zn_v3_sub(eye, look_at));
    const ZNVec3 side = zn_v3_norm(zn_v3_cross(zn_v3(0, 1, 0), back));
    const ZNVec3 axis[3] = {side, zn_v3_cross(back, side), back};
    _Alignas(16) float m[12];
    for (int k = 0; k < 3; k++) {
        const float row[4] = {(float)axis[k].x, (float)axis[k].y, (float)axis[k].z, (float)-zn_v3_dot(axis[k], eye)};
        memcpy(&m[4 * k], row, sizeof row);
    }
    const double f = 1 / tan(fov / 2 * 3.14159265358979 / 180);
    _Alignas(16) const float p[16] = {(float)(f / aspect), 0, 2 * jitter[0], 0, 0, (float)f, 2 * jitter[1], 0, 0, 0,
        -(far_z + near_z) / (far_z - near_z), -2 * far_z * near_z / (far_z - near_z), 0, 0, -1, 0};
    frustum_update(view_object + FRUSTUM, m, p, jitter, near_z, far_z, (float)(fov * 3.14159265358979 / 180), (float)aspect);
    view_variable = at(view_object);
}

/* where a place is in the UI: the usual perspective */
static int project_usual(ZNVec3 p, double ui[2]) {
    const ZNVec3 back = zn_v3_norm(zn_v3_sub(eye, look_at));
    const ZNVec3 side = zn_v3_norm(zn_v3_cross(zn_v3(0, 1, 0), back));
    const ZNVec3 d = zn_v3_sub(p, eye);
    const double deep = -zn_v3_dot(d, back);
    const double f = 1 / tan(fov / 2 * 3.14159265358979 / 180);
    ui[0] = 960 * f / aspect * zn_v3_dot(d, side) / deep;
    ui[1] = 540 * f * zn_v3_dot(d, zn_v3_cross(back, side)) / deep;
    return deep > 0;
}

/* ---- the scene ---- */
/* the game's layers and masks (masks.txt) */
static struct { char name[64]; uint32_t bits; } game_mask[160], game_layer[32];
static int nmasks, nlayers;

static int masks_read(const char *path) {
    FILE *f = fopen(path, "r");
    char kind, a[64], b[64];
    while (f && fscanf(f, " %c %63s %63s", &kind, a, b) == 3) {
        if (kind == 'L' && nlayers < 32) {
            snprintf(game_layer[nlayers].name, 64, "%s", b);
            game_layer[nlayers++].bits = 1U << strtoul(a, NULL, 10);
        } else if (kind == 'M' && nmasks < 160) {
            snprintf(game_mask[nmasks].name, 64, "%s", a);
            game_mask[nmasks++].bits = (uint32_t)strtoul(b, NULL, 16);
        }
    }
    if (f) {
        fclose(f);
    }
    return nmasks > 100 && nlayers > 20;
}

static uint32_t mask_bits(const char *name) {
    for (int i = 0; i < nmasks; i++) {
        if (strcmp(game_mask[i].name, name) == 0) {
            return game_mask[i].bits;
        }
    }
    return 0;
}

static uint32_t layer_bit(const char *name) { /* NULL: a wall's */
    for (int i = 0; i < nlayers; i++) {
        if (strcmp(game_layer[i].name, name ? name : "GroundHighRes") == 0) {
            return game_layer[i].bits;
        }
    }
    check("a layer the game has", 0);
    return 0;
}

typedef struct { ZNVec3 lo, hi; const char *layer; } Block;
static Block block[12];
static int nblocks;
static double ground_y, ground_reach = 1e9; /* the ground's collision is there this far about the player */
static double slope_left;                   /* the ground rises this much a metre to the west (-x) */

static double ground_at(double x) {
    return ground_y + (slope_left * ((double)player_at[0] - x));
}

static int answers_sight = 1; /* the line of sight's rays alone */
static int answers_rays = 1, in_shrine, in_dungeon, stage_unknown;

/* where on the way from a to c a block begins (0 to 1), -1: not met, or begun inside it (the node's ray leaves that out) */
static double block_at(const Block *b, ZNVec3 a, ZNVec3 c) {
    const double p[3] = {a.x, a.y, a.z}, q[3] = {c.x, c.y, c.z}, lo[3] = {b->lo.x, b->lo.y, b->lo.z}, hi[3] = {b->hi.x, b->hi.y, b->hi.z};
    double from = 0, to = 1;
    for (int i = 0; i < 3; i++) {
        const double d = q[i] - p[i];
        if (fabs(d) < 1e-12) {
            if (p[i] < lo[i] || p[i] > hi[i]) {
                return -1;
            }
            continue;
        }
        from = fmax(from, fmin((lo[i] - p[i]) / d, (hi[i] - p[i]) / d));
        to = fmin(to, fmax((lo[i] - p[i]) / d, (hi[i] - p[i]) / d));
    }
    return from <= to && from > 0 ? from : -1;
}
static int block_hit(const Block *b, ZNVec3 a, ZNVec3 c) { return block_at(b, a, c) >= 0; }

static int mask_unknown; /* an SDK whose lists lack the mask */
struct ZNNode { char name[64], mask[32]; ZNVec3 a, b; int out; float at[3]; };
static ZNNode the_node;
static int open_nodes;
static ZNNode *n_begin(const char *name) {
    memset(&the_node, 0, sizeof the_node);
    snprintf(the_node.name, sizeof the_node.name, "%s", name);
    open_nodes++;
    return &the_node;
}
static int n_vec(ZNNode *k, const char *p, const float *v) {
    *(strcmp(p, "StartPos") == 0 ? &k->a : &k->b) = zn_v3((double)v[0], (double)v[1], (double)v[2]);
    return 1;
}
static int n_text(ZNNode *k, const char *p, const char *v) {
    (void)p;
    snprintf(k->mask, sizeof k->mask, "%s", v);
    return mask_bits(v) != 0 && !(mask_unknown && strcmp(v, "CanBeMiasma") == 0);
}
static int n_run(ZNNode *k, uint64_t owner) {
    (void)owner;
    nodes_run++;
    if (strcmp(k->name, "QueryIsInSmallDungeon") == 0) {
        k->out = in_shrine;
        return stage_unknown ? 0 : 1;
    }
    if (strcmp(k->name, "QueryIsLargeDungeonMapMode") == 0) {
        k->out = in_dungeon;
        return 1;
    }
    rays++;
    const int down = k->a.x == k->b.x && k->a.z == k->b.z;
    const uint32_t mask = mask_bits(k->mask);
    const double far = hypot(k->b.x - (double)player_at[0], k->b.z - (double)player_at[2]);
    /* (the ground: a plane, its slope along x) */
    const double over_a = k->a.y - ground_at(k->a.x);
    const double over_b = k->b.y - ground_at(k->b.x);
    double first = far <= ground_reach && over_a >= 0 && over_b <= 0 && (mask & layer_bit(NULL))
                       ? over_a / fmax(over_a - over_b, 1e-9) : 2;
    for (int i = 0; i < nblocks; i++) { /* the nearest of what the mask lets the ray see, as the game's */
        const double at_block = mask & layer_bit(block[i].layer) ? block_at(&block[i], k->a, k->b) : -1;
        first = at_block >= 0 && at_block < first ? at_block : first;
    }
    k->out = first <= 1;
    const ZNVec3 hit = zn_v3_lerp(k->a, k->b, first);
    k->at[0] = (float)hit.x;
    k->at[1] = (float)hit.y;
    k->at[2] = (float)hit.z;
    return answers_rays && (down || answers_sight);
}
static int n_bool(const ZNNode *k, const char *p, int *v) {
    (void)p;
    *v = k->out;
    return 1;
}
static int n_place(const ZNNode *k, const char *p, float *v) {
    memcpy(v, k->at, sizeof k->at);
    return strcmp(p, "Position") == 0 && k->out;
}
static void n_end(ZNNode *k) {
    (void)k;
    open_nodes--;
}
static const ZNNodes NODES = {.begin = n_begin, .set_vec3 = n_vec, .set_text = n_text, .run = n_run, .get_bool = n_bool, .get_vec3 = n_place, .end = n_end};

/* ---- the icons ---- */
static ZNWorldIcon icon[70];
static int nicons;
static int icons_now(ZNWorldIcon *out, int most) {
    const int n = nicons < most ? nicons : most;
    memcpy(out, icon, sizeof icon[0] * (size_t)n);
    return n;
}
static const ZNMapIcons ICONS = {icons_now};

static void icon_at(int i, ZNVec3 p) {
    icon[i] = (ZNWorldIcon){.id = 100 + i, .xyz = {(float)p.x, (float)p.y, (float)p.z}, .rgba = 0xff4fd8ffU};
    nicons = nicons > i + 1 ? nicons : i + 1;
}

/* ---- the host ---- */
static void (*frame_fn)(void);
static void (*command_fn)(const char *);
static void (*menu_fn)(const char *, const void *, size_t);
static uint32_t the_switch = 1;
static uint64_t (*natives[256])(void);
static uint64_t surface_out(void) { return 0; }
static void on_frame(void (*fn)(void)) { frame_fn = fn; }
static void on_command(void (*fn)(const char *)) { command_fn = fn; }
static void on_event(const char *name, void (*fn)(const char *, const void *, size_t)) { (void)name; menu_fn = fn; }
static uint32_t *sw(const char *key) { return strcmp(key, "world_marker") == 0 ? &the_switch : NULL; }
static const void *use(const char *name, int version) {
    (void)version;
    return strcmp(name, "sdk") == 0 ? (const void *)natives : strcmp(name, "nodes") == 0 ? (const void *)&NODES
         : strcmp(name, "map_icons") == 0 ? (const void *)&ICONS : NULL;
}
static uint64_t sym_here(const char *name) { return strcmp(name, "ui_screens") == 0 ? UI : 0x3970780; }
static char last_log[1024];
static char all_logs[1 << 16];

static int logged(const char *text) { /* since the last call */
    const int is = strstr(all_logs, text) != NULL;
    all_logs[0] = 0;
    return is;
}
static void logger(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof last_log, fmt, ap);
    va_end(ap);
    printf("  log: %s\n", last_log);
    strlcat(all_logs, last_log, sizeof all_logs);
    strlcat(all_logs, "\n", sizeof all_logs);
}
static int touched;
static int on_game_thread(void (*fn)(void *), void *arg) { fn(arg); return 1; }
static int no_hook(uint64_t a, void (*fn)(ZNContext *)) { (void)a; (void)fn; touched++; return 0; }
static void no_patch(uint64_t a, const void *b, size_t n) { (void)a; (void)b; (void)n; touched++; }
static int no_write(uint64_t a, const void *b, size_t n) { (void)a; (void)b; (void)n; touched++; return 0; }
static uint64_t no_space(size_t n) { (void)n; touched++; return 0; }

/* ---- what is drawn ---- */
static ZNShapeMark drawn_mark[256];
static float drawn_xy[8192][2];
static ZNMarkSet drawn;
static int sets;
static void shape_marks(const char *owner, const ZNMarkSet *s) {
    check("its own marks", strcmp(owner, "world_marker") == 0);
    sets++;
    memset(&drawn, 0, sizeof drawn);
    if (s) {
        check("in the loader's bounds", s->n <= 256 && s->points <= 8192 && s->clip[2] == 0);
        memcpy(drawn_mark, s->marks, sizeof drawn_mark[0] * (size_t)s->n);
        memcpy(drawn_xy, s->xy, sizeof drawn_xy[0] * (size_t)s->points);
        drawn = *s;
        drawn.marks = drawn_mark;
        drawn.xy = drawn_xy[0];
        for (int i = 0; i < s->n; i++) {
            check("each mark a polygon of its own points", s->marks[i].count >= 3 && s->marks[i].first + s->marks[i].count <= s->points);
        }
    }
}

/* the markers drawn: their arrows (the only three-cornered ones), the nth's tip */
static int markers(int nth, float tip[2]) {
    int n = 0;
    for (int i = 0; i < drawn.n; i++) {
        if (drawn_mark[i].count == 3) {
            if (n++ == nth && tip) {
                memcpy(tip, drawn_xy[drawn_mark[i].first], sizeof(float) * 2);
            }
        }
    }
    return n;
}

static void frames_run(int n) {
    for (int i = 0; i < n; i++) {
        const int before = rays;
        frame_fn();
        most_rays = rays - before > most_rays ? rays - before : most_rays;
    }
}

/* the frames till the markers are this many (most: never) */
static int frames_till(int want, int most) {
    for (int i = 1; i <= most; i++) {
        frames_run(1);
        if (markers(0, NULL) == want) {
            return i;
        }
    }
    return most;
}

static ZNVec3 stand; /* the player's place */
static ZNVec3 from_player(double ahead, double side, double up) { /* ahead: north, -z */
    return zn_v3_add(stand, zn_v3(side, up, -ahead));
}

static void scene(void) {
    player_at[0] = (float)stand.x;
    player_at[1] = (float)stand.y;
    player_at[2] = (float)stand.z;
    player_there = 1;
    ground_y = stand.y;
    ground_reach = 1e9;
    answers_rays = answers_sight = 1;
    mask_unknown = 0;
    in_shrine = in_dungeon = stage_unknown = 0;
    nblocks = 1;
    block[0] = (Block){from_player(0.3, -0.3, 0), from_player(-0.3, 0.3, 1.7), "Player"}; /* Link */
    if (block[0].lo.z > block[0].hi.z) {
        const double z = block[0].lo.z;
        block[0].lo.z = block[0].hi.z;
        block[0].hi.z = z;
    }
    nicons = 0;
    eye = from_player(-5, 0.8, 3);
    look_at = from_player(20, 0.8, 1);
    fov = 50;
    aspect = 16.0 / 9.0;
    slope_left = 0;
    jitter[0] = jitter[1] = 0;
    near_z = 0.1F;
    far_z = 25000.0F;
    camera();
    world_new(MAP_VIEW_MINI, (float)stand.x, (float)stand.z, 0.28F, 0);
    frames_run(60);
    check("nothing asked for: nothing drawn", markers(0, NULL) == 0);
}

static Block wall(double ahead, double side0, double side1, double height) {
    const ZNVec3 a = from_player(ahead + 0.5, side0, 0);
    const ZNVec3 b = from_player(ahead, side1, height);
    return (Block){zn_v3(fmin(a.x, b.x), a.y, fmin(a.z, b.z)), zn_v3(fmax(a.x, b.x), b.y, fmax(a.z, b.z)), NULL};
}
static Block in_layer(Block b, const char *layer) {
    b.layer = layer;
    return b;
}

/* ---- the checks ---- */
static void open_ground(void) {
    scene();
    const ZNVec3 there = from_player(30, 2, 0);
    icon_at(0, there);
    const int took = frames_till(1, 60);
    check("a target 30 m ahead in the open: drawn within 12 frames", took <= 12);
    double ui[2];
    float tip[2];
    (void)project_usual(zn_v3_add(there, zn_v3(0, 2.2, 0)), ui);
    (void)markers(0, tip);
    check("its tip 2.2 m over it, as the usual perspective has it", fabs((double)tip[0] - ui[0]) < 0.3 && fabs((double)tip[1] - ui[1]) < 0.3);
    check("\"30 m\": the arrow, and three letters twice", drawn.n == 1 + (2 * 3));
    const int before = sets;
    frames_run(20);
    check("at rest: the loader told nothing new", sets == before);
    for (int i = 0; i < 12; i++) { /* every way the camera can stand to it */
        const double a = i * 0.5236;
        eye = zn_v3_add(stand, zn_v3(9 * sin(a), 2 + (i % 4), 9 * cos(a)));
        look_at = zn_v3_add(there, zn_v3((i % 3) - 1, 1, 0));
        fov = 30 + (4 * i);
        camera();
        nblocks = 0;
        frames_run(20);
        (void)project_usual(zn_v3_add(there, zn_v3(0, 2.2, 0)), ui);
        const int is = markers(0, tip) == 1;
        check("from every side, at every field of view", is && fabs((double)tip[0] - ui[0]) < 0.3 && fabs((double)tip[1] - ui[1]) < 0.3);
    }
}

static void walls(void) {
    scene();
    icon_at(0, from_player(30, 2, 0));
    frames_run(30);
    check("before the wall: drawn", markers(0, NULL) == 1);
    block[nblocks++] = wall(15, -20, 20, 10);
    const int took = frames_till(0, 60);
    check("a wall comes between: gone at the next answer", took <= 4);
    frames_run(60);
    check("and stays away", markers(0, NULL) == 0);
    block[1] = wall(35, -20, 20, 10);
    frames_run(30);
    check("the wall behind it: drawn", markers(0, NULL) == 1);
    /* a post that covers only the text's right end: the tip in sight, the letters would lie on it */
    double tip[2];
    (void)project_usual(from_player(30, 2, 2.2), tip);
    nblocks = 1;
    frames_run(30);
    int hidden_by_post = 0;
    for (double x = 2; x < 4 && !hidden_by_post; x += 0.05) {
        block[1] = wall(29, x, x + 0.4, 8);
        nblocks = 2;
        frames_run(30);
        hidden_by_post = markers(0, NULL) == 0 && !block_hit(&block[1], eye, from_player(30, 2, 2.2));
    }
    check("something before its text alone: not drawn either", hidden_by_post);
    nblocks = 1;
    icon_at(0, from_player(60, 0.8 - (5.0 * 0.8 / 65), 0)); /* right behind Link's back */
    eye = from_player(-5, 0, 1.4);
    look_at = from_player(60, 0, 1.4);
    icon_at(0, from_player(60, 0, -1));
    camera();
    frames_run(40);
    check("Link himself before it: he does not hide it", markers(0, NULL) == 1 && block_hit(&block[0], eye, from_player(60, 0, 1.2)));
}

/* what does not hide a marker, each in the layer its bodies have in the game (masks_test.py) */
static const struct { const char *what, *layer; double wide, tall; } LETS_SEE[] = {
    {"Link", "Player", 0.5, 1.7}, {"a character (an NPC, an enemy)", "Character", 1, 2.5},
    {"a companion", "Friendly", 0.8, 2}, {"a Hinox", "HugeCharacter", 5, 9}, {"a Talus, a door, a felled trunk", "GroundObject", 4, 7},
    {"a tree", "GroundStaticTree", 1, 14}, {"a low tree", "LowTree", 2, 3}, {"a loose object", "Object", 2, 2.6},
    {"a small object", "SmallObject", 0.6, 1.8},
};
enum { NLETS_SEE = sizeof LETS_SEE / sizeof LETS_SEE[0] };

/* the cameras: the game's own behind Link, follow_cam's shoulder, a free camera far off and high; the target 30 m ahead */
static const char *camera_of(int i) {
    static const char *const NAMES[] = {"the game's camera", "the shoulder", "the free camera"};
    fov = i == 1 ? 75 : 50;
    eye = i == 0 ? from_player(-5, 0.8, 3) : i == 1 ? from_player(-1.6, 0.55, 1.7) : from_player(-18, -14, 11);
    look_at = i == 2 ? from_player(30, 2, 2) : from_player(20, 0.8, 1);
    camera();
    return NAMES[i];
}

/* a body across the line of sight, this part of the way along it */
static Block across(double part, double wide, double tall, const char *layer) {
    const ZNVec3 p = zn_v3_lerp(eye, from_player(30, 2, 2.2), part);
    const double top = fmax(stand.y + tall, p.y + 0.8);
    return (Block){zn_v3(p.x - wide, stand.y, p.z - 0.3), zn_v3(p.x + wide, top, p.z + 0.3), layer};
}

static int says(const char *text) {
    all_logs[0] = 0;
    command_fn("world_marker");
    return logged(text);
}

static void lets_see(void) {
    for (int c = 0; c < 3; c++) {
        for (int i = 0; i < NLETS_SEE; i++) {
            char what[200];
            scene();
            const char *from = camera_of(c);
            double ui[2];
            float tip[2];
            icon_at(0, from_player(30, 2, 0));
            (void)project_usual(from_player(30, 2, 2.2), ui);
            block[nblocks++] = across(0.4, LETS_SEE[i].wide, LETS_SEE[i].tall, LETS_SEE[i].layer);
            check("it does stand before the tip", block_hit(&block[1], eye, from_player(30, 2, 2.2)));
            frames_run(30);
            snprintf(what, sizeof what, "%s: %s does not hide it, nor move it", from, LETS_SEE[i].what);
            check(what, markers(0, tip) == 1 && fabs((double)tip[0] - ui[0]) < 0.3 && fabs((double)tip[1] - ui[1]) < 0.3);
            block[nblocks++] = across(0.7, 30, 25, NULL);
            snprintf(what, sizeof what, "%s: a wall behind %s: gone at the next answer, and stays away", from, LETS_SEE[i].what);
            check(what, frames_till(0, 60) <= 4);
            frames_run(60);
            check(what, markers(0, NULL) == 0);
            block[2] = across(0.2, 30, 25, NULL);
            frames_run(30);
            snprintf(what, sizeof what, "%s: a wall before %s: hidden", from, LETS_SEE[i].what);
            check(what, markers(0, NULL) == 0);
            nblocks = 2;
            snprintf(what, sizeof what, "%s: the wall gone, %s still there: back", from, LETS_SEE[i].what);
            check(what, frames_till(1, 60) <= 6);
        }
        /* all of them in a row, then a wall behind the last */
        scene();
        (void)camera_of(c);
        icon_at(0, from_player(30, 2, 0));
        for (int i = 0; i < NLETS_SEE; i++) {
            block[nblocks++] = across(0.15 + (i * 0.06), LETS_SEE[i].wide, LETS_SEE[i].tall, LETS_SEE[i].layer);
        }
        frames_run(30);
        check("a whole crowd before it: drawn", markers(0, NULL) == 1);
        block[nblocks++] = across(0.8, 30, 25, NULL);
        frames_run(30);
        check("a wall behind the crowd: hidden", markers(0, NULL) == 0);
    }
}

static void structures(void) {
    static const char *const FIXED_LAYERS[] = {"GroundHighRes", "GroundHighResSmooth"};
    for (int c = 0; c < 3; c++) {
        for (int i = 0; i < 2; i++) {
            scene();
            (void)camera_of(c);
            icon_at(0, from_player(30, 2, 0));
            frames_run(30);
            check("nothing before it: drawn", markers(0, NULL) == 1);
            block[nblocks++] = across(0.5, 6, 4, FIXED_LAYERS[i]);
            check("a house's wall: hidden", frames_till(0, 60) <= 4);
            block[1] = across(0.5, 200, 90, FIXED_LAYERS[i]);
            frames_run(30);
            check("a cliff: hidden", markers(0, NULL) == 0);
        }
    }
    /* a cave under the ground he stands on: its ceiling between the camera and the target, from above and from below */
    scene();
    nblocks = 1;
    block[nblocks++] = (Block){from_player(60, -40, 8), from_player(5, 40, 10), NULL};
    if (block[1].lo.z > block[1].hi.z) {
        const double z = block[1].lo.z;
        block[1].lo.z = block[1].hi.z;
        block[1].hi.z = z;
    }
    icon_at(0, from_player(30, 2, 0));
    frames_run(30);
    check("in a cave, both under its ceiling: drawn", markers(0, NULL) == 1);
    eye = from_player(-5, 0.8, 25);
    look_at = from_player(30, 2, 0);
    camera();
    frames_run(30);
    check("the camera over the ceiling, the target under it: hidden", markers(0, NULL) == 0);
    eye = from_player(8, 0.8, 2);
    look_at = from_player(40, 2, 14);
    icon_at(0, from_player(40, 2, 14));
    camera();
    frames_run(30);
    check("the target over it, the camera under it: hidden", markers(0, NULL) == 0);
}

/* a free camera where no ground is under it: far over the 200 m the ground is looked for in, or past an island's edge */
static void no_ground_under_the_camera(void) {
    static const double UP[] = {5, 60, 190, 205, 400, 1500};
    static const char *const BEFORE[] = {NULL, "Player", "Character", "GroundStaticTree", "GroundObject"};
    const ZNVec3 tip_at = from_player(30, 2, 2.2);
    for (int past_edge = 0; past_edge < 2; past_edge++) {
        for (int i = 0; i < 6; i++) {
            for (int k = 0; k < 5; k++) {
                char what[160];
                scene();
                ground_reach = past_edge ? 45 : 1e9;
                icon_at(0, from_player(30, 2, 0));
                eye = from_player(past_edge ? -90 : 0, past_edge ? 60 : 2, UP[i]);
                look_at = zn_v3_add(tip_at, zn_v3(0.01, 0, 0));
                camera();
                nblocks = 1;
                if (BEFORE[k]) {
                    const ZNVec3 p = zn_v3_lerp(eye, tip_at, 0.3);
                    block[nblocks++] = (Block){zn_v3_add(p, zn_v3(-1, -1, -1)), zn_v3_add(p, zn_v3(1, 1, 1)), BEFORE[k]};
                    check("it is before the tip", block_hit(&block[1], eye, tip_at));
                }
                frames_run(30);
                snprintf(what, sizeof what, "the camera %.0f m up%s, %s before it: drawn", UP[i],
                         past_edge ? ", past the ground's edge" : "", BEFORE[k] ? BEFORE[k] : "nothing");
                check(what, markers(0, NULL) == 1);
                const ZNVec3 r = zn_v3_lerp(eye, tip_at, 0.7);
                block[nblocks++] = (Block){zn_v3_add(r, zn_v3(-20, -0.3, -20)), zn_v3_add(r, zn_v3(20, 0.3, 20)), NULL};
                check("the roof is between them", block_hit(&block[nblocks - 1], eye, tip_at));
                snprintf(what, sizeof what, "the camera %.0f m up%s, a roof behind %s: hidden", UP[i],
                         past_edge ? ", past the ground's edge" : "", BEFORE[k] ? BEFORE[k] : "nothing");
                check(what, frames_till(0, 60) <= 4);
                frames_run(40);
                check(what, markers(0, NULL) == 0);
            }
        }
    }
    /* flying up and down again (as a flight in the game did): in every frame */
    scene();
    icon_at(0, from_player(30, 2, 0));
    int gone = 0;
    for (int i = 0; i < 1200; i++) { /* 1 m a frame up to 600 m and back */
        eye = from_player(-4, 2, 3 + (i < 600 ? i : 1200 - i));
        look_at = zn_v3_add(tip_at, zn_v3(0.01, 0, 0));
        camera();
        frames_run(1);
        gone += i > 30 && markers(0, NULL) != 1;
    }
    check("flying up 600 m and down: not gone in any frame", gone == 0);
    /* the anchor of that flight: high over the sea of clouds, an island under it alone */
    const ZNVec3 kept = stand;
    stand = zn_v3(3900.25, 1400.5, 1100.75 + 25);
    scene();
    ground_reach = 60;
    command_fn("world_marker test 3900.25 1400.5 1100.75");
    eye = from_player(-70, 30, 90);
    look_at = zn_v3(3900.25, 1402.71, 1100.75);
    camera();
    frames_run(30);
    check("that anchor, the camera past the island's edge: drawn", markers(0, NULL) == 1 && says("in clear sight"));
    command_fn("world_marker clear");
    frames_run(2);
    stand = kept;
}

/* each marker's own farthest distance, from Link */
static void distances(void) {
    char line[128];
    scene();
    nblocks = 0;
    icon_at(0, from_player(30, -6, 0));
    icon_at(1, from_player(60, 0, 0));
    icon_at(2, from_player(120, 14, 0));
    ZNWorldIcon before[3];
    memcpy(before, icon, sizeof before);
    frames_run(60);
    check("none set: all three, as before", markers(0, NULL) == 3);
    command_fn("world_marker distance 101 50");
    frames_run(5);
    check("50 m for the one 60 m away: it alone goes", markers(0, NULL) == 2);
    command_fn("world_marker distance 101 60.5");
    frames_run(30);
    check("60.5 m: back", markers(0, NULL) == 3);
    command_fn("world_marker distance 102 100");
    command_fn("world_marker distance 101 59.5");
    frames_run(5);
    check("two with their own: the third as before", markers(0, NULL) == 1);
    command_fn("world_marker distance 101 default");
    command_fn("world_marker distance 102 default");
    frames_run(40);
    check("default again: all three", markers(0, NULL) == 3);
    check("the map's icons untouched", memcmp(before, icon, sizeof before) == 0 && nicons == 3);

    nicons = 0;
    icon_at(0, from_player(400, 0, 0));
    frames_run(40);
    check("400 m away, none set: not drawn", markers(0, NULL) == 0);
    command_fn("world_marker distance 100 500");
    frames_run(40);
    check("500 m: drawn", markers(0, NULL) == 1);
    block[0] = wall(200, -100, 100, 60);
    nblocks = 1;
    frames_run(10);
    check("a wall before it: hidden all the same", markers(0, NULL) == 0);
    nblocks = 0;
    ground_reach = 300;
    frames_run(40);
    check("no collision loaded there: hidden all the same", markers(0, NULL) == 0);
    command_fn("world_marker distance 100 default");

    /* from Link, wherever the camera is */
    scene();
    icon_at(0, from_player(30, 0, 0));
    command_fn("world_marker distance 100 40");
    eye = from_player(-300, 0, 260);
    look_at = from_player(30, 0.01, 2);
    camera();
    frames_run(30);
    check("30 m from Link, the camera 400 m off: drawn", markers(0, NULL) == 1);
    icon_at(0, from_player(60, 0, 0));
    eye = from_player(48, 0, 4);
    look_at = from_player(60, 0.01, 2);
    camera();
    frames_run(30);
    check("60 m from Link, the camera 12 m off: not drawn", markers(0, NULL) == 0);
    command_fn("world_marker distance 100 default");
    frames_run(30);
    check("its limit gone: drawn", markers(0, NULL) == 1);

    static const char *const BAD[] = {"distance 100", "distance 100 4", "distance 100 -5", "distance 100 nan", "distance 100 inf",
        "distance 100 10000", "distance 100 5x", "distance x 50", "distance 0 50", "distance -1 50", "distance 100 50 60",
        "test 1 2 3 2"};
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        snprintf(line, sizeof line, "world_marker %s", BAD[i]);
        all_logs[0] = 0;
        command_fn(line);
        frames_run(5);
        check(BAD[i], logged("world_marker [test") && markers(0, NULL) == 1);
    }
    for (int i = 0; i < 200; i++) { /* ids long gone make room */
        snprintf(line, sizeof line, "world_marker distance %d 77", 5000 + i);
        command_fn(line);
    }
    all_logs[0] = 0;
    command_fn("world_marker distance 100 40");
    frames_run(5);
    check("old markers' distances make room", logged("marker 100: up to 40 m") && markers(0, NULL) == 0);
    command_fn("world_marker distance 100 default");

    scene(); /* the test's own target */
    nicons = 0;
    const ZNVec3 there = from_player(60, 1, 0);
    snprintf(line, sizeof line, "world_marker test %.3f %.3f %.3f 100", there.x, there.y, there.z);
    command_fn(line);
    frames_run(30);
    check("the test's target with 100 m, 60 m away: drawn, and said", markers(0, NULL) == 1 && says("shown up to 100 m"));
    command_fn("world_marker distance test 50");
    frames_run(5);
    check("50 m: not drawn", markers(0, NULL) == 0);
    snprintf(line, sizeof line, "world_marker test %.3f %.3f %.3f", there.x, there.y, there.z);
    command_fn(line);
    frames_run(30);
    check("a new one without: 150 m", markers(0, NULL) == 1 && says("shown up to 150 m"));
    command_fn("world_marker clear");
    frames_run(2);
}

/* the test's own target says what it is looked at past */
static void says_past(void) {
    static const char PAST[] = "past something that does not hide it";
    scene();
    char line[128];
    const ZNVec3 there = from_player(25, 1, 0);
    snprintf(line, sizeof line, "world_marker test %.3f %.3f %.3f", there.x, there.y, there.z);
    command_fn(line);
    nblocks = 0;
    frames_run(30);
    check("nothing before it: said", markers(0, NULL) == 1 && says("in clear sight (") && !says(PAST));
    block[nblocks++] = in_layer(wall(10, -3, 4, 12), "GroundStaticTree");
    frames_run(30);
    check("a tree before it: drawn, and the tree said", markers(0, NULL) == 1 && says(PAST));
    block[nblocks++] = wall(20, -9, 9, 12);
    frames_run(30);
    check("a wall behind the tree: hidden, the wall said", markers(0, NULL) == 0 && says("terrain or a building on the way") && !says(PAST));
    command_fn("world_marker clear");
    frames_run(2);
}

static void not_certain(void) {
    scene();
    icon_at(0, from_player(80, 2, 0));
    frames_run(30);
    check("80 m away, all known: drawn", markers(0, NULL) == 1);
    ground_reach = 60;
    frames_run(8);
    check("no collision loaded there: not drawn", markers(0, NULL) == 0);
    ground_reach = 1e9;
    frames_run(30);
    answers_rays = 0;
    frames_run(8);
    check("the physics does not answer: not drawn", markers(0, NULL) == 0);
    answers_rays = 1;
    frames_run(30);
    answers_sight = 0;
    frames_run(8);
    check("the ground answers, the line of sight does not: not drawn", markers(0, NULL) == 0);
    answers_sight = 1;
    frames_run(30);
    check("again", markers(0, NULL) == 1);
    ground_reach = 60;
    block[nblocks++] = in_layer(wall(80, 0, 4, 1), "GroundStaticTree");
    block[nblocks++] = in_layer(wall(80, 0, 4, 1.5), "GroundObject");
    frames_run(30);
    check("the terrain not loaded there, a stump and a plank are: not taken for the ground, not drawn", markers(0, NULL) == 0);
    ground_reach = 1e9;
    nblocks = 1;
    frames_run(30);
    check("loaded: drawn", markers(0, NULL) == 1);
    mask_unknown = 1;
    frames_run(8);
    check("an SDK without the mask: not drawn", markers(0, NULL) == 0);
    frames_run(100);
    check("and never", markers(0, NULL) == 0);
    mask_unknown = 0;
    frames_run(30);
    player_there = 0;
    frames_run(1);
    check("no player: not drawn", markers(0, NULL) == 0);
    player_there = 1;
    frames_run(30);
    const float good = *(float *)(void *)(view_object + MATRIX);
    const float bad[] = {NAN, 0.5F, INFINITY};
    for (int i = 0; i < 3; i++) {
        memcpy(view_object + MATRIX, &bad[i], 4);
        frames_run(1);
        check("a matrix that is no camera's: not drawn", markers(0, NULL) == 0);
    }
    memcpy(view_object + MATRIX, &good, 4);
    aspect = 4.0 / 3.0;
    camera();
    frames_run(30);
    check("a picture that is not the UI's shape: not drawn", markers(0, NULL) == 0);
    aspect = 16.0 / 9.0;
    camera();
    memset(view_object + SIDES, 0, 16);
    frames_run(30);
    check("a side missing: not drawn", markers(0, NULL) == 0);
    camera();
    view_variable = 0;
    frames_run(30);
    check("no view object: not drawn", markers(0, NULL) == 0);
    camera();
    int *const flags[] = {&in_shrine, &in_dungeon, &stage_unknown};
    for (int i = 0; i < 3; i++) {
        *flags[i] = 1;
        frames_run(40);
        check("in a shrine, a large dungeon, or not said: not drawn", markers(0, NULL) == 0);
        *flags[i] = 0;
    }
    frames_run(60);
    check("back in the open", markers(0, NULL) == 1);
}

static void picture_edges(void) {
    scene();
    nblocks = 0;
    int wrong = 0;
    int shown = 0;
    for (double side = -40; side <= 40; side += 2) {
        for (double up = -12; up <= 14; up += 2) {
            const ZNVec3 p = from_player(40, side, up);
            ground_y = stand.y - 50;
            icon_at(0, p);
            frames_run(20);
            double ui[2];
            (void)project_usual(zn_v3_add(p, zn_v3(0, 2.2, 0)), ui);
            const int well_in = fabs(ui[0]) < 860 && fabs(ui[1]) < 460 && hypot(ui[0] - 765, ui[1] + 360) > 210;
            const int out = fabs(ui[0]) > 920 || fabs(ui[1]) > 500 || hypot(ui[0] - 765, ui[1] + 360) < 150;
            const int is = markers(0, NULL);
            wrong += (well_in && !is) || (out && is);
            shown += is;
            for (int i = 0; i < drawn.points; i++) {
                wrong += fabsf(drawn_xy[i][0]) > 925 || fabsf(drawn_xy[i][1]) > 510;
            }
        }
    }
    check("across the picture and past its edges, by the minimap: only where it has room", wrong == 0 && shown > 100);
    icon_at(0, from_player(-30, 0, 0));
    frames_run(30);
    check("behind the camera: not drawn", markers(0, NULL) == 0);
    ground_y = stand.y;
    const double metres[][2] = {{3, 0}, {5, 1}, {149, 1}, {151, 0}, {400, 0}};
    for (int i = 0; i < 5; i++) {
        icon_at(0, from_player(metres[i][0], 0, 0));
        frames_run(40);
        check("from 4 to 150 m", markers(0, NULL) == (int)metres[i][1]);
    }
}

static void moving(void) {
    scene();
    block[nblocks++] = wall(20, 3, 30, 10); /* it walks behind this, to the right */
    int late = 0;
    int worst = 0;
    int was_shown = 0;
    double off = 0;
    for (int i = 0; i < 900; i++) { /* 100 frames a second, 5 m/s */
        const ZNVec3 p = from_player(40, -8 + (i * 0.05), 0);
        icon_at(0, p);
        frames_run(1);
        const int blocked = block_hit(&block[1], eye, zn_v3_add(p, zn_v3(0, 2.2, 0)));
        const int is = markers(0, NULL);
        was_shown += is && !blocked;
        late = is && blocked ? late + 1 : 0;
        worst = late > worst ? late : worst;
        if (is) {
            double ui[2];
            float tip[2];
            (void)project_usual(zn_v3_add(p, zn_v3(0, 2.2, 0)), ui);
            (void)markers(0, tip);
            off = fmax(off, hypot((double)tip[0] - ui[0], (double)tip[1] - ui[1]));
        }
    }
    check("a walking target: its marker goes with it", was_shown > 200 && off < 0.3);
    check("behind a wall: gone within 2 frames", worst <= 2);
    scene();
    for (int i = 0; i < 3; i++) {
        icon_at(i, from_player(40, (i * 12) - 12, 0));
    }
    frames_run(40);
    check("three shown", markers(0, NULL) == 3);
    eye = zn_v3_add(eye, zn_v3(3, 0, 0));
    camera();
    frames_run(1);
    check("the camera jumps 3 m: only the one asked again in this frame, none on an old answer", markers(0, NULL) == 1);
    frames_run(30);
    check("all asked again: shown", markers(0, NULL) == 3);
    block[nblocks++] = wall(15, -30, 30, 12);
    eye = zn_v3_add(eye, zn_v3(-3, 0, 0));
    camera();
    frames_run(1);
    check("it jumps behind a wall: none, at once", markers(0, NULL) == 0);
}

static void switches(void) {
    scene();
    icon_at(0, from_player(30, 2, 0));
    frames_run(30);
    menu_fn("menu_open", "", 1);
    frames_run(1);
    check("the pause menu: gone at once", markers(0, NULL) == 0);
    menu_fn("menu_close", "", 1);
    frames_run(30);
    check("closed: back", markers(0, NULL) == 1);
    minimap_on = 0;
    frames_run(1);
    check("the minimap off: gone", markers(0, NULL) == 0);
    minimap_on = 1;
    wf(w->anim, MAP_ANIM_FRAME, 0.0F);
    frames_run(1);
    check("the full map: gone", markers(0, NULL) == 0);
    wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
    frames_run(30);
    w8(w->icons, PANE_ALPHA, 0x80);
    frames_run(1);
    check("the game's HUD fades: as much", markers(0, NULL) == 1 && fabsf(drawn.alpha - (128.0F / 255)) < 0.01F);
    w8(w->icons, PANE_ALPHA, 0xff);
    the_switch = 0;
    frames_run(1);
    check("its switch off: gone", markers(0, NULL) == 0);
    the_switch = 1;
    frames_run(30);
    check("on: back", markers(0, NULL) == 1);
    nicons = 0;
    frames_run(1);
    check("the icon no longer asks: gone", markers(0, NULL) == 0);
    const int asked = nodes_run + all_reads + player_asked;
    frames_run(200);
    check("no icon asks: the game neither read nor asked", nodes_run + all_reads + player_asked == asked);
}

static void many(void) {
    scene();
    nblocks = 0;
    for (int i = 0; i < 64; i++) {
        icon_at(i, from_player(12 + (2 * i), ((i * 7) % 23) - 11, 0));
    }
    most_rays = 0;
    int most = 0;
    for (int i = 0; i < 300; i++) {
        frames_run(1);
        most = markers(0, NULL) > most ? markers(0, NULL) : most;
    }
    printf("  64 icons: %d drawn at most, %d rays a frame at most\n", most, most_rays);
    check("64 ask: three drawn at most, four rays a frame at most", most >= 2 && most <= 3 && most_rays <= 4);
    nicons = 0;
    icon_at(0, from_player(30, 0, 0));
    icon_at(1, from_player(33, 0.2, 0));
    frames_run(60);
    double ui[2];
    float tip[2];
    (void)project_usual(from_player(30, 0, 2.2), ui);
    check("two in one place: the nearer alone", markers(0, tip) == 1 && fabs((double)tip[1] - ui[1]) < 0.3);
}

/* the cameras the game was in when the first build refused every one of them (2026-12-22): follow_cam's shoulder, 25
   degrees wider, at the places its log has; and each with other depths and the picture's jitter */
static double lean(void) { /* how far the game's own side planes lean out of level, the most of the four */
    float side[4][4];
    memcpy(side, view_object + SIDES, sizeof side);
    double most = 0;
    for (int i = 0; i < 4; i++) {
        most = fmax(most, (double)fminf(fabsf(side[i][0]), fabsf(side[i][1])));
    }
    return most;
}

static void live_cameras(void) {
    static const double PLACES[][3] = {{-3500.9, 250.1, -2200.5}, {-3800.5, 850.8, -2900.0}, {3600.40, 90.56, -150.5},
                                       {1900.69, 230.28, 950.3}, {-204, 120, 451}};
    static const double FOVS[] = {20, 36, 50, 60, 75, 85};
    static const float DEPTHS_OF[][2] = {{0.1F, 25000}, {0.1F, 10000}, {0.05F, 50000}, {0.2F, 30000}, {0.1F, 1000}};
    const ZNVec3 kept_stand = stand;
    int wrong = 0;
    int read = 0;
    int refused_before = 0;
    int shown = 0;
    double worst = 0;
    scene();
    nblocks = 0;
    for (int i = 0; i < 5 * 6 * 5 * 2; i++) {
        const double *p = PLACES[i % 5];
        fov = FOVS[(i / 5) % 6];
        near_z = DEPTHS_OF[(i / 30) % 5][0];
        far_z = DEPTHS_OF[(i / 30) % 5][1];
        jitter[0] = i / 150 ? 0.0003F : 0;
        jitter[1] = i / 150 ? -0.0004F : 0;
        stand = zn_v3(p[0], p[1], p[2]);
        player_at[0] = (float)p[0];
        player_at[1] = (float)p[1];
        player_at[2] = (float)p[2];
        ground_y = p[1];
        /* over the right shoulder, 1.6 m back, looking a little down; the turn another each time */
        const double a = i * 0.7;
        const ZNVec3 ahead = zn_v3(sin(a), 0, cos(a));
        eye = zn_v3_add(stand, zn_v3((-1.6 * ahead.x) + (0.55 * -ahead.z), 1.7, (-1.6 * ahead.z) + (0.55 * ahead.x)));
        look_at = zn_v3_add(eye, zn_v3((10 * ahead.x), -1.3, (10 * ahead.z)));
        camera();
        const double leans = lean();
        worst = fmax(worst, leans);
        refused_before += leans > 1e-3;
        all_logs[0] = 0;
        const ZNVec3 there = zn_v3_add(stand, zn_v3(20 * ahead.x, 0, 20 * ahead.z));
        icon_at(0, there);
        icon[0].id = 1000 + i;
        frame_fn();
        command_fn("world_marker");
        read += strstr(all_logs, "camera read;") != NULL;
        double ui[2];
        (void)project_usual(zn_v3_add(there, zn_v3(0, 2.2, 0)), ui);
        frames_run(20);
        float tip[2] = {NAN, NAN};
        const int is = markers(0, tip);
        shown += is;
        wrong += is != (fov > 20); /* (the narrowest view, looking down, has the tip over its upper edge) */
        wrong += is && (fabs((double)tip[0] - ui[0]) > 1 || fabs((double)tip[1] - ui[1]) > 1);
    }
    printf("  300 cameras by the game's own code: %d read, %d with sides leaning more than 0.001 (the most %.4f)\n", read,
           refused_before, worst);
    check("every one is read as a camera", read == 300);
    check("most of them are ones the first build refused", refused_before > 150);
    printf("  %d of the 300 with a marker\n", shown);
    check("and a marker is where the usual perspective has it, to a pixel", wrong == 0 && shown == 250);
    stand = kept_stand;
    scene();
    icon_at(0, from_player(30, 2, 0));
    fov = 75;
    camera();
    frames_run(30);
    check("follow_cam's shoulder, 25 degrees wider: drawn", markers(0, NULL) == 1);
    for (int i = 0; i <= 25; i++) { /* it hands the camera back to the game: the view narrows over a few frames */
        fov = 75 - i;
        camera();
        frames_run(1);
        check("while it eases back: drawn in every frame", markers(0, NULL) == 1);
    }
}

/* the first build's rule, as it met the game's side planes: 1 when it took them */
static int first_rule(void) {
    float side[4][4];
    memcpy(side, view_object + SIDES, sizeof side);
    int ok = lean() <= 1e-3;
    for (int i = 0; i < 4; i++) {
        const float *n = side[i];
        ok = ok && fabsf((n[0] * n[0]) + (n[1] * n[1]) + (n[2] * n[2]) - 1) <= 1e-3F && fabsf(n[3]) <= 1e-2F;
    }
    return ok;
}

/* the log's pattern (2026-12-22, 00:31:07 to 00:32:32): the first rule's answer is one and the same while the view rests,
   mostly a refusal, and changes as follow_cam eases the view back; this build's is yes throughout */
static void log_pattern(void) {
    int refused = 0;
    int same = 1;
    int swept = 0;
    int read = 0;
    scene();
    for (int i = 0; i < 100; i++) { /* a view at rest at 100 angles, the camera turning about */
        fov = 60 + (i * 0.25);
        int first = 0;
        for (int k = 0; k < 8; k++) {
            look_at = zn_v3_add(eye, zn_v3(9 * sin(k + i), -1, 9 * cos(k + i)));
            camera();
            first = k ? first : first_rule();
            same = same && first_rule() == first;
        }
        refused += !first;
    }
    for (int start = 0; start < 100; start++) { /* 0.4 s of easing, 100 frames a second */
        int once = 0;
        for (int k = 0; k <= 40; k++) {
            const double t = k / 40.0;
            fov = 75 + (start * 0.01) - (25 * t * t * (3 - (2 * t)));
            camera();
            once |= first_rule();
        }
        swept += once;
    }
    icon_at(0, from_player(30, 2, 0));
    look_at = from_player(20, 0.8, 1);
    for (int i = 0; i < 100; i++) {
        fov = 60 + (i * 0.25);
        camera();
        frame_fn();
        all_logs[0] = 0;
        command_fn("world_marker");
        read += strstr(all_logs, "camera read;") != NULL;
    }
    printf("  the first rule: %d of 100 angles at rest refused, %d of 100 easings taken in some frame; now %d of 100 read\n",
           refused, swept, read);
    check("the first rule's answer does not change while the view rests", same);
    check("at rest mostly refused, easing mostly taken: the log's pattern", refused > 80 && swept > 50);
    check("this build reads every one", read == 100);
}

/* a view object that is not this camera's, each refused by its own name and never drawn with */
static void refusals_named(void) {
    static const float BAD[] = {0, 1};
    struct { const char *what, *says; size_t at; float v; } cases[] = {
        {"the matrix", "its matrix is no turn and place", MATRIX, 0.5F},
        {"near", "near and far are none", DEPTHS, -1},
        {"far", "near and far are none", DEPTHS + 4, INFINITY},
        {"the projection's last row", "its projection is no perspective", PROJECTION + (14 * 4), 1},
        {"the projection's width", "its picture is not 16:9", PROJECTION, 1.9F},
        {"the field of view", "its field of view and its projection differ", FOV, 0.3F},
        {"the field of view: none", "its field of view and its projection differ", FOV, 0},
        {"the shape", "its field of view and its projection differ", ASPECT, 1.3F},
    };
    (void)BAD;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        scene();
        icon_at(0, from_player(30, 2, 0));
        frames_run(30);
        check("drawn before", markers(0, NULL) == 1);
        memcpy(view_object + cases[i].at, &cases[i].v, 4);
        frames_run(1);
        all_logs[0] = 0;
        command_fn("world_marker");
        const int named = strstr(all_logs, cases[i].says) != NULL;
        check(cases[i].what, markers(0, NULL) == 0 && named && strstr(all_logs, "fov ") && strstr(all_logs, "projection "));
    }
    scene();
    icon_at(0, from_player(30, 2, 0));
    memset(view_object + SIDES, 0, 64);
    frames_run(30);
    check("no sides: not drawn", markers(0, NULL) == 0);
    camera();
    frames_run(400);
    all_logs[0] = 0;
    view_variable = 0;
    frames_run(400);
    check("a change says itself in the log, once", logged("none drawn: no view object"));
    frames_run(400);
    check("and not again", !logged("none drawn"));
}

static void anchor_test(void) {
    float tip[2];
    scene();
    fov = 75;
    camera();
    all_logs[0] = 0;
    most_rays = 0;
    command_fn("world_marker test");
    frames_run(60);
    check("a wide view: one anchor, 8 m left and 5 m forward, in sight", markers(0, tip) == 1 && tip[0] < -300
          && logged("8 m left and 5 m forward, in sight now"));
    double ui[2];
    (void)project_usual(from_player(5, -8, 2.2), ui);
    check("over the ground it found", fabs((double)tip[0] - ui[0]) < 0.3 && fabs((double)tip[1] - ui[1]) < 0.3);
    check("its search: one place a frame, 11 rays at most", most_rays <= 11);
    const ZNVec3 kept = eye;
    eye = zn_v3_add(eye, zn_v3(0.4, 0, 0.2));
    look_at = zn_v3_add(look_at, zn_v3(-6, 0, 0));
    camera();
    frames_run(30);
    (void)project_usual(from_player(5, -8, 2.2), ui);
    check("it stays where it is as the camera turns", markers(0, tip) == 1 && fabs((double)tip[0] - ui[0]) < 0.3);
    eye = kept;
    command_fn("world_marker clear");
    frames_run(2);
    check("cleared", markers(0, NULL) == 0);

    scene(); /* the game's own view: it is beside the picture */
    all_logs[0] = 0;
    command_fn("world_marker test");
    frames_run(60);
    check("a narrow view: put all the same, and where to look", logged("not in sight now: about 41 degrees left"));
    look_at = from_player(5, -8, 1);
    camera();
    frames_run(30);
    check("the camera turned to it: drawn", markers(0, NULL) == 1);
    command_fn("world_marker clear");

    scene();
    fov = 75;
    slope_left = 0.2; /* 1.6 m up at 8 m */
    camera();
    command_fn("world_marker test");
    frames_run(60);
    (void)project_usual(from_player(5, -8, 1.6 + 2.2), ui);
    check("rising ground: on it, not in it", markers(0, tip) == 1 && fabs((double)tip[1] - ui[1]) < 0.5);
    command_fn("world_marker clear");

    scene();
    slope_left = 0.5;
    all_logs[0] = 0;
    command_fn("world_marker test");
    frames_run(60);
    check("a hillside: none put, and said", markers(0, NULL) == 0 && logged("no good ground"));

    scene();
    fov = 75;
    camera();
    block[nblocks++] = (Block){from_player(7, -8.6, 0), from_player(1, -7.4, 6), NULL}; /* a wall over the 8 m row */
    if (block[1].lo.z > block[1].hi.z) {
        const double z = block[1].lo.z;
        block[1].lo.z = block[1].hi.z;
        block[1].hi.z = z;
    }
    all_logs[0] = 0;
    command_fn("world_marker test");
    frames_run(60);
    check("something stands there: not inside it", !strstr(all_logs, "8 m left") && strstr(all_logs, "anchor: "));
    command_fn("world_marker clear");

    scene();
    char line[128];
    const ZNVec3 there = from_player(25, 1, 0);
    snprintf(line, sizeof line, "world_marker test %.3f %.3f %.3f", there.x, there.y, there.z);
    command_fn(line);
    frames_run(30);
    (void)project_usual(zn_v3_add(there, zn_v3(0, 2.2, 0)), ui);
    check("a place given: there", markers(0, tip) == 1 && fabs((double)tip[0] - ui[0]) < 0.3);
    command_fn("world_marker here");
    frames_run(30);
    check("where he stands: too near to say anything", markers(0, NULL) == 0);
    player_at[2] += 12; /* he walks 12 m on, the camera after him */
    eye = zn_v3_add(eye, zn_v3(0, 1, 12));
    camera();
    frames_run(30);
    check("seen from 12 m away", markers(0, NULL) == 1);
    all_logs[0] = 0;
    command_fn("world_marker");
    check("the report: drawn, the camera, the target in clear sight", strstr(all_logs, "drawn") && strstr(all_logs, "camera read")
          && strstr(all_logs, "in clear sight"));
    block[nblocks++] = (Block){zn_v3(stand.x - 9, stand.y, stand.z + 5), zn_v3(stand.x + 9, stand.y + 9, stand.z + 6), NULL};
    frames_run(20);
    all_logs[0] = 0;
    command_fn("world_marker");
    check("behind a wall: the report says so", markers(0, NULL) == 0 && strstr(all_logs, "terrain or a building on the way"));
    command_fn("world_marker clear");
    frames_run(2);
    command_fn("world_markers test");
    frames_run(60);
    check("another's command: not taken", markers(0, NULL) == 0);
    command_fn("world_marker tests");
    check("a wrong word: said", strstr(last_log, "[test") != NULL);
}

/* ---- the pictures ---- */
static void picture(const ZNMapRenderer *renderer, const char *path, CGRect part, CGFloat zoom) {
    const CGSize size = {1920, 1080};
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, (size_t)(part.size.width * zoom), (size_t)(part.size.height * zoom), 8, 0, space,
                                           (uint32_t)kCGImageAlphaPremultipliedLast);
    CGContextScaleCTM(c, zoom, zoom);
    CGContextTranslateCTM(c, -part.origin.x, -part.origin.y);
    double ground[2];
    (void)project_usual(from_player(2000, 0, 0), ground);
    CGContextSetRGBFillColor(c, 0.62, 0.78, 0.92, 1);
    CGContextFillRect(c, CGRectMake(0, 0, 1920, 1080));
    CGContextSetRGBFillColor(c, 0.45, 0.58, 0.32, 1);
    CGContextFillRect(c, CGRectMake(0, 0, 1920, 540 + ground[1]));
    for (int i = 0; i < nicons; i++) { /* a grey body under each */
        double foot[2], head[2];
        const ZNVec3 p = zn_v3((double)icon[i].xyz[0], (double)icon[i].xyz[1], (double)icon[i].xyz[2]);
        (void)project_usual(p, foot);
        (void)project_usual(zn_v3_add(p, zn_v3(0, 1.7, 0)), head);
        const double tall = head[1] - foot[1];
        CGContextSetRGBFillColor(c, 0.3, 0.3, 0.33, 1);
        CGContextFillRect(c, CGRectMake(960 + foot[0] - (tall * 0.18), 540 + foot[1], tall * 0.36, tall));
    }
    CALayer *root = [CALayer layer];
    root.frame = CGRectMake(0, 0, size.width, size.height);
    [root addSublayer:renderer->draw(&drawn, size)];
    [root renderInContext:c];
    CGImageRef image = CGBitmapContextCreateImage(c);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:image];
    check("the picture written", [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]] atomically:YES]);
    CGImageRelease(image);
    CGContextRelease(c);
    CGColorSpaceRelease(space);
}

static void pictures(const char *map_path, const char *folder) {
    void *image = dlopen(map_path, RTLD_NOW | RTLD_LOCAL);
    const ZNMapRenderer *renderer = image ? dlsym(image, "zn_map_renderer") : NULL;
    check("the renderer that is in", renderer && renderer->abi == ZN_MAP_ABI && renderer->mark_bytes == sizeof(ZNShapeMark));
    scene();
    icon_at(0, from_player(16, -4, 0));
    icon_at(1, from_player(48, 9, 0));
    icon[1].rgba = 0xffd23cffU;
    icon_at(2, from_player(130, -20, 0));
    icon[2].rgba = 0x4fc3ffffU;
    frames_run(60);
    check("three markers", markers(0, NULL) == 3);
    char path[1200];
    snprintf(path, sizeof path, "%s/world.png", folder);
    picture(renderer, path, CGRectMake(0, 0, 1920, 1080), 1);
    float tip[2];
    (void)markers(1, tip);
    snprintf(path, sizeof path, "%s/world-close.png", folder);
    picture(renderer, path, CGRectMake(960 + (double)tip[0] - 60, 540 + (double)tip[1] - 40, 120, 90), 8);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        static ZNHost h;
        struct stat st;
        const int fd = argc == 6 ? open(argv[3], O_RDONLY) : -1;
        if (fd < 0 || fstat(fd, &st) != 0) {
            return 2;
        }
        file_size = (size_t)st.st_size;
        file = mmap(NULL, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
        w = calloc(1, sizeof *w);
        h = (ZNHost){.size = sizeof h, .abi = ZN_ABI, .shapes_test_main = (uint8_t *)(uintptr_t)file /* main */, .word = word_of,
            .find = find, .read = read_game, .sym = sym_here, .log = logger, .keep = keep, .shape_marks = shape_marks,
            .on_frame = on_frame, .on_command = on_command, .on_event = on_event, .on_game_thread = on_game_thread, .sw = sw, .use = use, .hook = no_hook,
            .patch = no_patch, .write = no_write, .space = no_space};
        zn_host = &h;
        for (size_t i = 0; i < 256; i++) {
            natives[i] = surface_out;
        }
        ((SDK *)(void *)natives)->gd_get_bool = sdk_gd_get_bool;
        ((SDK *)(void *)natives)->player_pos = sdk_player_pos;
        game_code();
        void *image = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        check("the library opens, the loader's ABI", image && *(const int *)dlsym(image, "zn_abi") == ZN_ABI);
        int n = 0;
        const ZNMod *m = ((const ZNMod *(*)(int *))dlsym(image, "zn_module"))(&n);
        check("one mod, in", n == 1 && m->install(&h) && frame_fn && command_fn && menu_fn);
        check("the game's own code found once each, its places read out of it", all_found
              && strstr(last_log, "main+0x25bfbec and main+0x64a1b4: view main+0x395e090, matrix +0x43e0, projection +0x4420, "
                                  "near +0x44a0, fov +0x44a8; hidden by terrain and buildings alone (CanBeMiasma)") != NULL);

        check("the game's masks", masks_read(argv[5]));
        stand = zn_v3(-5000, 100, -4000);
        open_ground();
        walls();
        lets_see();
        structures();
        no_ground_under_the_camera();
        distances();
        says_past();
        not_certain();
        picture_edges();
        moving();
        switches();
        many();
        live_cameras();
        log_pattern();
        refusals_named();
        anchor_test();
        pictures(argv[2], argv[4]);
        check("each node call ended, nothing hooked, patched or written", open_nodes == 0 && touched == 0);
        printf(failures ? "world_marker: %d FAILED\n" : "world_marker: ok\n", failures);
        return failures != 0;
    }
}
