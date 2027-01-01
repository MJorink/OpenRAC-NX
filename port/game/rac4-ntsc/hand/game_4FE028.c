/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's vector helpers around 0x004FE028 (hand-written VU0 assembly), in C: a limit of a
 * vector's length, turns about x and z, and a point in a sphere. In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

typedef union {
    vu0_q q;
    f32 f[4];
    u32 u[4];
} Lanes;

/* The vector with its x and y scaled down to the length `most` where they are longer; z and w stay. */
vu0_q func_004FE028(vu0_q v, f32 most) {
    Lanes out, squared, limit;

    out.q = v;
    squared.f[0] = out.f[0] * out.f[0] + out.f[1] * out.f[1];
    limit.f[0] = most * most;

    if ((s32)limit.u[0] < (s32)squared.u[0]) {
        f32 scale = most / __builtin_sqrtf(squared.f[0]);

        out.f[0] = out.f[0] * scale;
        out.f[1] = out.f[1] * scale;
    }

    return out.q;
}

static void set_row(f32 *row, f32 x, f32 y, f32 z, f32 w) {
    row[0] = x;
    row[1] = y;
    row[2] = z;
    row[3] = w;
}

/* A matrix (four rows) that turns by `angle` about x. */
void func_004FE178(f32 (*m)[4], f32 angle) {
    f32 turn[2]; /* the sine, the cosine */
    s32 vf15;

    vu0_sin_cos(angle, turn, vf15);
    set_row(m[0], 1.0f, 0.0f, 0.0f, 0.0f);
    set_row(m[1], 0.0f, turn[1], turn[0], 0.0f);
    set_row(m[2], 0.0f, -turn[0], turn[1], 0.0f);
    set_row(m[3], 0.0f, 0.0f, 0.0f, 1.0f);
}

/* Three rows that turn by `angle` about z. */
void func_004FE1F0(f32 (*m)[4], f32 angle) {
    f32 turn[2];
    s32 vf15;

    vu0_sin_cos(angle, turn, vf15);
    set_row(m[0], turn[1], turn[0], 0.0f, 0.0f);
    set_row(m[1], -turn[0], turn[1], 0.0f, 0.0f);
    set_row(m[2], 0.0f, 0.0f, 1.0f, 0.0f);
}

/* Whether a point is inside a sphere (its centre, the radius in w). */
s32 func_004FE318(vu0_q point, vu0_q *sphere) {
    Lanes p, s, left;
    f32 x, y, z;

    p.q = point;
    s.q = *sphere;
    x = p.f[0] - s.f[0];
    y = p.f[1] - s.f[1];
    z = p.f[2] - s.f[2];
    left.f[0] = x * x + y * y + z * z - s.f[3] * s.f[3];
    return left.u[0] >> 31;
}
