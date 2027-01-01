/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The tint of a moby inside a fog or light volume (hand-written MMI and VU0 assembly), in C. In
 * tables/ps2_float.tsv. */
#include "common.h"

/* A volume: its matrix takes a point of the world into the box from -1 to 1. A list starts with a
 * record of the same shape, which says how many volumes follow and has the colour outside them. */
typedef struct {
    f32 matrix[4][4];
    u8 colour[4];  /* 0x40 */
    u8 pad44[6];
    u8 kind;       /* 0x4A */
    u8 level;      /* 0x4B: a volume's own; the first record's is the count */
    u8 pad4C[0x14];
} Volume;

typedef struct {
    u8 pad00[0x10];
    f32 position[4];
    u8 pad20[0x18];
    u32 blend;     /* 0x38: the two kinds, the part of the second (0 to 256) and the level, a byte each */
    u8 colour[4];  /* 0x3C */
} Moby;

/* The colour and kinds for a moby in the first volume that holds it, mixed by how far along the
 * volume's x it is. 0 when no volume holds it. */
s32 func_L00_005E5F40(Moby *moby, Volume *list) {
    s32 left = list->level;
    Volume *volume = list;

    while (left-- > 0) {
        f32 at[3];
        s32 k, along, part, level;

        volume++;
        for (k = 0; k < 3; k++) {
            at[k] = volume->matrix[0][k] * moby->position[0] + volume->matrix[1][k] * moby->position[1] +
                    volume->matrix[2][k] * moby->position[2] + volume->matrix[3][k] * 1.0f;
        }
        if (at[0] > 1.0f || at[0] < -1.0f || at[1] > 1.0f || at[1] < -1.0f || at[2] > 1.0f || at[2] < -1.0f) {
            continue;
        }

        along = (s32)((0.5f + at[0] * 0.5f) * 4096.0f);
        part = along >> 4;
        level = along < 0x880 ? moby->blend >> 24 : volume->level;
        for (k = 0; k < 4; k++) {
            moby->colour[k] = (list->colour[k] * (256 - part) + volume->colour[k] * part) >> 8;
        }
        moby->blend = list->kind | (volume->kind << 8) | (part << 16) | (level << 24);
        return 1;
    }

    return 0;
}
