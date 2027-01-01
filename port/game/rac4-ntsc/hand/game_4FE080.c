/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's limit of a vector's length (hand-written VU0 assembly in the decompilation), in C. In "ps2_float". */
#include "common.h"
#include "vu0.h"

typedef union {
    vu0_q q;
    f32 f[4];
} Vector;

/* vec_limit_length: `v` cut to the length `limit` when it is longer; w stays. */
vu0_q func_004FE080(vu0_q v, f32 limit) {
    Vector vector;
    f32 square;

    vector.q = v;
    square = vector.f[0] * vector.f[0] + vector.f[1] * vector.f[1];
    square = square + vector.f[2] * vector.f[2];
    if (limit * limit < square) {
        f32 by = limit / __builtin_sqrtf(square);

        vector.f[0] = vector.f[0] * by;
        vector.f[1] = vector.f[1] * by;
        vector.f[2] = vector.f[2] * by;
    }

    return vector.q;
}
