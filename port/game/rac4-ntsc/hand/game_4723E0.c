/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The choice of a moby's lighting volume (hand-written VU0 assembly), in C. In hostgen.json "ps2_float". */
#include "common.h"

typedef struct {
    f32 rows[4][4];
} Matrix;

typedef struct {
    u8 pad00[0x10];
    f32 position[4];
    u8 pad20[0x18];
    u64 light; /* the volume's colour, number and brightness */
} Lit;

extern u8 *D_002213B0;     /* halfwords with each volume's place after them, then the volumes */
extern s32 D_002213B4;     /* how many there are; the first is the one for everywhere else */
extern Matrix *D_002213B8; /* what makes each a cube from -1 to 1 */

#define PAD ((Matrix *)0x70000000)

static s32 in_cube(const Matrix *m, const f32 *p) {
    f32 place[3];
    s32 k;

    for (k = 0; k < 3; k++) {
        place[k] = m->rows[0][k] * p[0] + m->rows[1][k] * p[1] + m->rows[2][k] * p[2] + m->rows[3][k] * 1.0f;
    }
    for (k = 0; k < 3; k++) {
        if (place[k] > 1.0f || place[k] < -1.0f) {
            return 0;
        }
    }
    return 1;
}

/* Lights the moby from the first volume it is in, or as everywhere else. Returns whether it is in one. */
s32 func_004723E0(Lit *moby) {
    const f32 *p = (const f32 *)((u32)moby->position & ~15u);
    s32 others = D_002213B4 - 1;
    u64 number = 0;
    const u8 *volume;
    u64 bright;
    s32 i;

    if (D_002213B8 == 0) {
        return 0;
    }
    for (i = 0; i < others; i++) { /* retail works on a copy in the scratchpad */
        PAD[i] = D_002213B8[i + 1];
    }
    for (i = 0; i < others; i++) {
        if (in_cube(&PAD[i], p)) {
            number = i + 1;
            break;
        }
    }
    volume = D_002213B0 + *(u16 *)(D_002213B0 + number * 2);
    bright = volume[0x4A];
    moby->light = (u64) * (u32 *)(volume + 0x40) << 32 | number << 24 | bright << 8 | bright;
    return number != 0;
}
