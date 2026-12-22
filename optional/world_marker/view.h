/* The picture's camera, from the game's own view object: the one QueryActorIsInScreen, and some 27 more of the game's
   functions, test a place against. It holds a camera and its projection as the game's frustum update left them
   (main+0x649ed0): the view matrix, near and far, the field of view and shape, the projection matrix. The code that
   reads them and the code that writes them are found by their own bytes, and where the values are is read out of their
   instructions: nothing is assumed of another build.

   Its four side planes are NOT used to place anything: the game makes them in 32-bit floats from points at near and at
   far (main+0xac07c), whose differences cancel, so they lean by some thousandths, by an amount that jumps with the
   exact view angle (what the log of 2026-12-22 points to, and seen by running the game's own code offline). They only
   say that this is the object meant. The projection matrix is exact, and is what the picture is drawn with.

   Each reading is checked to be a camera before anything is placed with it; why it is not has a name (VIEW_WHY). Read
   only. */
#pragma once
#include <zonai/game.h>
#include <zonai/vec.h>

enum {
    VIEW_SLOT_AT = 0, /* words of the reading code: adrp, x8: the view object's variable */
    VIEW_SLOT_LOW = 2,
    VIEW_DEPTHS_AT = 4,
    VIEW_MATRIX_AT = 12,
    VIEW_SIDES_AT = 36,
    VIEW_ASPECT_STR = 0, /* words of the writing code: str s0, [x19, #aspect] and so on */
    VIEW_NEAR_STR = 2,
    VIEW_FAR_STR = 3,
    VIEW_FOV_STR = 4,
    VIEW_PROJECTION_BACK = 22, /* this many words before it: add x21, x19, #projection */
};

typedef enum {
    VIEW_OK,
    VIEW_NO_OBJECT,
    VIEW_NO_TURN,
    VIEW_NO_DEPTHS,
    VIEW_NO_PROJECTION,
    VIEW_OTHER_SHAPE,
    VIEW_OTHER_FIELD,
    VIEW_OTHER_SIDES,
    VIEW_REASONS,
} ViewWhy;

static const char *const VIEW_WHY[VIEW_REASONS] = {
    "read",
    "no view object",
    "its matrix is no turn and place",
    "near and far are none",
    "its projection is no perspective",
    "its picture is not 16:9",
    "its field of view and its projection differ",
    "its sides are another camera's",
};

typedef struct {
    uint64_t slot;          /* main+: *slot is the variable, *variable the view object */
    uint32_t matrix, sides; /* in the view object: four columns of four; four planes */
    uint32_t near_z, far_z, fov, aspect, projection;
} ViewPlaces;

/* the view object's values as they are, for the checks and for a report */
typedef struct {
    float matrix[16], projection[16], sides[4][4], near_z, far_z, fov, aspect;
} ViewRaw;

typedef struct {
    double col[4][3];                /* the view matrix's columns: x, y, z axes and the place */
    double near_z, far_z;            /* metres before the camera */
    double wide, high, off_x, off_y; /* the projection's: x and y at 1 m, its centre's shift */
    ZNVec3 eye;
} View;

/* adrp x8 / mov x19, x0 / ldr x8, [x8, #] / ldr x20, [x8] / mov w8, #depths / add x21, x20, x8 / bl / ldr x8, [x19,
   #0x20] / and x8, x8, #~3 / ldr s5, [x0, #0x2b4] / ldr s6, [x0, #0x2b8] / ldr s0, [x8] / mov w8, #matrix / add x8,
   x20, x8 / ld1.4s {v1-v4}, [x8] */
#define VIEW_CODE                                                                                      \
    "?? ?? ?? ?? f3 03 00 aa ?? ?? ?? f9 14 01 40 f9 ?? ?? ?? 52 95 02 08 8b ?? ?? ?? ?? 68 12 40 f9 " \
    "08 f5 7e 92 05 b4 42 bd 06 b8 42 bd 00 01 40 bd ?? ?? ?? 52 88 02 08 8b 01 29 40 4c"

/* str s0, [x19, #aspect] / mov s22, v17[3] / str s9, [x19, #near] / str s10, [x19, #far] / str s8, [x19, #fov] / stur
   x8, [x21, #0x9c] */
#define VIEW_WRITER "60 ?? ?? bd 36 06 1c 5e 69 ?? ?? bd 6a ?? ?? bd 68 ?? ?? bd a8 c2 09 f8"

static inline int view_mov(uint32_t word, uint32_t *imm) { /* mov w8, #imm (movz) */
    *imm = (word >> 5) & 0xffffU;
    return (word & 0xffe0001fU) == 0x52800008U;
}

static inline int view_str(uint32_t word, uint32_t reg, uint32_t *imm) { /* str s<reg>, [x19, #imm] */
    *imm = ((word >> 10) & 0xfffU) * 4;
    return (word & 0xffc003ffU) == (0xbd000260U | reg);
}

/* the places, from the reading code at main+at and the writing code at main+writer (word: main's word there): 1, or 0
   when they are not that code, or do not mean one object */
static inline int view_places(uint64_t at, uint64_t writer, uint32_t (*word)(uint64_t), ViewPlaces *p) {
    const uint32_t page = word(at + (4ULL * VIEW_SLOT_AT));
    const uint32_t low = word(at + (4ULL * VIEW_SLOT_LOW));
    uint32_t depths = 0;
    uint32_t near_in = 0;
    if ((page & 0x9f00001fU) != 0x90000008U || (low & 0xffc003ffU) != 0xf9400108U) {
        return 0;
    }
    const uint32_t imm = ((page >> 29) & 3U) | (((page >> 5) & 0x7ffffU) << 2);
    const int64_t pages = (int64_t)(int32_t)(imm << 11) >> 11; /* 21 bits, signed */
    p->slot = (uint64_t)((int64_t)(at & ~0xfffULL) + (pages * 4096)) + (((low >> 10) & 0xfffU) * 8ULL);
    /* ld4.4s {v2-v5}, [x8]: the four sides, after mov w8, #sides / add x8, x20, x8 */
    if (!view_mov(word(at + (4ULL * VIEW_DEPTHS_AT)), &depths)
        || !view_mov(word(at + (4ULL * VIEW_MATRIX_AT)), &p->matrix)
        || !view_mov(word(at + (4ULL * VIEW_SIDES_AT)), &p->sides)
        || word(at + (4ULL * VIEW_SIDES_AT) + 8) != 0x4c400902U
        || !view_str(word(writer + (4ULL * VIEW_ASPECT_STR)), 0, &p->aspect)
        || !view_str(word(writer + (4ULL * VIEW_NEAR_STR)), 9, &near_in)
        || !view_str(word(writer + (4ULL * VIEW_FAR_STR)), 10, &p->far_z)
        || !view_str(word(writer + (4ULL * VIEW_FOV_STR)), 8, &p->fov)) {
        return 0;
    }
    const uint32_t add = word(writer - (4ULL * VIEW_PROJECTION_BACK)); /* add x21, x19, #projection */
    const uint32_t frustum = depths - near_in; /* the frustum in the view object: both name its near */
    p->near_z = depths;
    p->far_z += frustum;
    p->fov += frustum;
    p->aspect += frustum;
    p->projection = frustum + ((add >> 10) & 0xfffU);
    return (add & 0xffc003ffU) == 0x91000275U && near_in < depths && p->far_z == p->near_z + 4 && p->matrix > p->sides
        && p->projection == p->matrix + 0x40;
}

static inline int view_near(double a, double b, double by) {
    return fabs(a - b) <= by; /* (a NaN is near nothing) */
}

/* the matrix is a turn and a place: its axes one long and square to each other, its last row 0 0 0 1 */
static inline int view_matrix(const float m[16], View *v) {
    for (size_t c = 0; c < 4; c++) {
        for (size_t r = 0; r < 3; r++) {
            v->col[c][r] = (double)m[(4 * c) + r];
        }
        if (!view_near((double)m[(4 * c) + 3], c == 3 ? 1 : 0, 1e-5)
            || !isfinite(v->col[c][0] + v->col[c][1] + v->col[c][2])) {
            return 0;
        }
    }
    for (int a = 0; a < 3; a++) {
        for (int b = a; b < 3; b++) {
            const double dot =
                (v->col[a][0] * v->col[b][0]) + (v->col[a][1] * v->col[b][1]) + (v->col[a][2] * v->col[b][2]);
            if (!view_near(dot, a == b ? 1 : 0, 1e-3)) {
                return 0;
            }
        }
    }
    const double *t = v->col[3];
    double eye[3];
    for (int a = 0; a < 3; a++) {
        eye[a] = 0 - ((v->col[a][0] * t[0]) + (v->col[a][1] * t[1]) + (v->col[a][2] * t[2]));
    }
    v->eye = zn_v3(eye[0], eye[1], eye[2]);
    return 1;
}

/* a perspective, row by row: wide 0 off_x 0 / 0 high off_y 0 / 0 0 . . / 0 0 -1 0, its depths near and far */
static inline int view_projection(const float m[16], View *v) {
    static const int NONE[] = {1, 3, 4, 7, 8, 9, 12, 13, 15};
    for (size_t i = 0; i < sizeof NONE / sizeof NONE[0]; i++) {
        if (!view_near((double)m[NONE[i]], 0, 1e-5)) {
            return 0;
        }
    }
    v->wide = (double)m[0];
    v->high = (double)m[5];
    v->off_x = (double)m[2]; /* (the picture's jitter, far under a pixel) */
    v->off_y = (double)m[6];
    const double depth = 2 * v->near_z * v->far_z / (v->far_z - v->near_z);
    return view_near((double)m[14], -1, 1e-5) && v->wide > 0.05 && v->wide < 50 && v->high > 0.05 && v->high < 50
        && view_near(v->off_x, 0, 0.1) && view_near(v->off_y, 0, 0.1)
        && view_near(0 - (double)m[11], depth, depth * 0.01);
}

/* the sides are about this projection's: each of the four has one within about 20 degrees (they lean: see above) */
static inline int view_sides(const float sides[4][4], const View *v) {
    int seen = 0;
    for (int k = 0; k < 4; k++) {
        const double by = k < 2 ? v->wide : v->high; /* the side's normal, outwards: (wide, 0, 1) to one length */
        const double len = sqrt((by * by) + 1);
        const double part = (k % 2 ? by : 0 - by) / len;
        for (int i = 0; i < 4; i++) {
            const double dot = ((double)sides[i][k < 2 ? 0 : 1] * part) + ((double)sides[i][2] / len);
            if (dot > 0.94) {
                seen |= 1 << k;
                break;
            }
        }
    }
    return seen == 0xf;
}

/* the camera from the view object's values: VIEW_OK, or why they are none */
static inline ViewWhy view_from(const ViewRaw *r, View *v) {
    v->near_z = (double)r->near_z;
    v->far_z = (double)r->far_z;
    if (!view_matrix(r->matrix, v)) {
        return VIEW_NO_TURN;
    }
    if (!(v->near_z > 0) || !(v->far_z > v->near_z) || !isfinite(v->far_z)) {
        return VIEW_NO_DEPTHS;
    }
    if (!view_projection(r->projection, v)) {
        return VIEW_NO_PROJECTION;
    }
    if (!view_near(v->high / v->wide, 16.0 / 9.0, 0.05)) {
        return VIEW_OTHER_SHAPE;
    }
    const double high = 1 / tan((double)r->fov / 2);
    if (!(r->fov > 0) || !view_near(v->high, high, high * 0.02)
        || !view_near((double)r->aspect, v->high / v->wide, 0.05)) {
        return VIEW_OTHER_FIELD;
    }
    return view_sides(r->sides, v) ? VIEW_OK : VIEW_OTHER_SIDES;
}

/* the view object's values now: 1, or 0 when it is not there */
static inline int view_read(const ViewPlaces *p, ViewRaw *r) {
    const uint64_t at = game_u64(game_global(p->slot));
    memset(r, 0, sizeof *r);
    return at && zn_host->read(at + p->matrix, r->matrix, sizeof r->matrix)
        && zn_host->read(at + p->projection, r->projection, sizeof r->projection)
        && zn_host->read(at + p->sides, r->sides, sizeof r->sides)
        && zn_host->read(at + p->near_z, &r->near_z, sizeof r->near_z)
        && zn_host->read(at + p->far_z, &r->far_z, sizeof r->far_z)
        && zn_host->read(at + p->fov, &r->fov, sizeof r->fov)
        && zn_host->read(at + p->aspect, &r->aspect, sizeof r->aspect);
}

/* a place in the game's UI (1920 x 1080 about 0, 0, y up) and its depth: 1 when it is between near and far (it may be
   beside the picture) */
static inline int view_project(const View *v, ZNVec3 p, double ui[2], double *depth) {
    double c[3];
    for (int r = 0; r < 3; r++) {
        c[r] = (v->col[0][r] * p.x) + (v->col[1][r] * p.y) + (v->col[2][r] * p.z) + v->col[3][r];
    }
    *depth = 0 - c[2];
    if (!(*depth > v->near_z) || !(*depth < v->far_z)) {
        return 0;
    }
    ui[0] = 960 * ((v->wide * c[0] / *depth) - v->off_x);
    ui[1] = 540 * ((v->high * c[1] / *depth) - v->off_y);
    return isfinite(ui[0]) && isfinite(ui[1]);
}

/* the place in the world a UI point is at this depth: view_project's way back */
static inline ZNVec3 view_place(const View *v, const double ui[2], double depth) {
    const double x = ((ui[0] / 960) + v->off_x) * depth / v->wide;
    const double y = ((ui[1] / 540) + v->off_y) * depth / v->high;
    double out[3];
    for (int a = 0; a < 3; a++) {
        out[a] = (v->col[a][0] * x) + (v->col[a][1] * y) - (v->col[a][2] * depth);
    }
    return zn_v3_add(v->eye, zn_v3(out[0], out[1], out[2]));
}
