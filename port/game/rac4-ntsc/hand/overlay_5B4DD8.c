/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The rings of a tube (the beam that func_L00_005B7820 draws), in C: two hand-written VU0 routines, of which the
 * second works with the registers the first leaves. In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

/* What the first leaves: the matrix the rings are placed by, then the cosine and the sine of a ring's step. */
typedef struct {
    vu0_f4 row[4];
    f32 cosine, sine;
} Tube;

static Tube *tube(void) {
    static Tube held;

    return &held;
}

void func_L00_005B4DD8(const vu0_f4 *matrix, f32 cosine, f32 sine) {
    Tube *held = tube();
    s32 i;

    for (i = 0; i < 4; i++) {
        held->row[i] = matrix[i];
    }
    held->cosine = cosine;
    held->sine = sine;
}

static f32 along(f32 base, f32 m0, f32 x, f32 m1, f32 y) {
    return base * 1.0f + m0 * x + m1 * y;
}

/* Writes `count` points of the ring at `depth` along the tube, the first in the direction (x, y): the places to
 * `place` (32 bytes apart), the colour to `tint` (8 apart), and `v` as the second texture coordinate (16 apart). */
void func_L00_005B4E08(s32 count, u32 colour, vu0_f4 *place, s32 *tint, f32 *texture, f32 x, f32 v, f32 y) {
    const Tube *held = tube();
    const vu0_f4 *row = held->row;
    f32 depth = y, across = 0.0f;
    vu0_f4 base;

    base.x = row[2].x * depth + row[3].x * 1.0f;
    base.y = row[2].y * depth + row[3].y * 1.0f;
    base.z = row[2].z * depth + row[3].z * 1.0f;
    base.w = row[2].w * depth + row[3].w * 1.0f;

    do {
        f32 next = held->cosine * x + held->sine * across;

        place->x = along(base.x, row[0].x, x, row[1].x, across);
        place->y = along(base.y, row[0].y, x, row[1].y, across);
        place->z = along(base.z, row[0].z, x, row[1].z, across);
        place->w = along(base.w, row[0].w, x, row[1].w, across);
        *tint = colour;
        texture[1] = v;

        across = (0.0f - held->sine) * x + held->cosine * across;
        x = next;
        place += 2;
        tint += 2;
        texture += 4;
    } while (--count != 0);
}
