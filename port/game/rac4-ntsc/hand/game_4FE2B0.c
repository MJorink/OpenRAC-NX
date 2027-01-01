/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A turn part of the way from one quaternion to another, in C (hand-written VU0 assembly in the original).
 * In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

typedef union {
    vu0_q q;
    f32 f[4];
} Quat;

/* The four products summed from x to w. */
static f32 dot(const f32 *a, const f32 *b) {
    f32 x = a[0] * b[0], y = a[1] * b[1], z = a[2] * b[2], w = a[3] * b[3];
    f32 sum = x + y;

    sum = sum + 1.0f * z;
    return sum + 1.0f * w;
}

/* from + (to - from) * part, with `to` turned round when it is the longer way, at length 1. */
vu0_q func_004FE2B0(vu0_q from, vu0_q to, f32 part) {
    Quat a, b;
    union {
        f32 f;
        u32 u;
    } same;
    f32 scale;
    s32 i;

    a.q = from;
    b.q = to;
    same.f = dot(a.f, b.f);
    for (i = 0; i < 4; i++) {
        f32 left = (a.f[i] + 0.0f) - a.f[i] * part;

        b.f[i] = (same.u >> 31) == 0 ? left + b.f[i] * part : left - b.f[i] * part;
    }

    scale = 1.0f / sqrt_asm(fabs_asm(dot(b.f, b.f)));
    for (i = 0; i < 4; i++) {
        b.f[i] = b.f[i] * scale;
    }
    return b.q;
}
