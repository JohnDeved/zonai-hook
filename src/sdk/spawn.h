/* Direct requests only. Keep tracked or sleeping actors on their own lifecycle. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

enum {
    CREATE_ARG = 0x98,      /* actor_request_create's argument block */
    CREATE_ROT = 0xc,       /* Matrix33f, row-major */
    CREATE_SCALE = 0x30,    /* float[3] */
    CREATE_LABEL = 0x40,    /* const char * */
    CREATE_IS_SLEEP = 0x48, /* SeqExecuteCreateActor copies IsSleep here (1.4.3, main+0xea8350) */
    CREATE_FLAGS = 0x4c,    /* u8[4] (callers: 1) */
    CREATE_VALID = 0x90,    /* which of position, rotation, scale it has */
    CREATE_HAS_ALL = 7,     /* 1 position, 2 rotation, 4 scale */
    PRIORITY = 1,           /* the queue most callers use */
};

/* The game resolves the ID. The SDK requires a nonempty C string. */
static inline int spawn_name(const char *name) {
    return name && name[0];
}

/* A nearby point in the loaded scene. The caller must check clearance and terrain. */
static inline int spawn_arg(uint8_t *arg, const float *xyz, const float *player) {
    if (!xyz || !player) {
        return 0;
    }
    float distance2 = 0;
    for (int i = 0; i < 3; i++) {
        const float delta = xyz[i] - player[i];
        distance2 += delta * delta;
    }
    if (!isfinite(distance2) || distance2 < 0.25F || distance2 > 25.0F) {
        return 0;
    }
    const float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float scale[3] = {1, 1, 1};
    const uint64_t label = (uint64_t)(uintptr_t)""; /* const char *: none */
    const uint32_t valid = CREATE_HAS_ALL;
    memset(arg, 0, CREATE_ARG);
    memcpy(arg, xyz, 12);
    memcpy(arg + CREATE_ROT, rot, sizeof rot);
    memcpy(arg + CREATE_SCALE, scale, sizeof scale);
    memcpy(arg + CREATE_LABEL, &label, 8);
    arg[CREATE_IS_SLEEP] = 0; /* A direct request has no later wake step. */
    memset(arg + CREATE_FLAGS, 1, 4);
    memcpy(arg + CREATE_VALID, &valid, 4);
    return 1;
}
