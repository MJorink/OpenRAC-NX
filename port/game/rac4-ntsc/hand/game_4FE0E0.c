/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's bounce of a vector off a plane, in C: hand-written VU0 assembly in the decompilation (ASM_FUNC in
 * src/game/004FE0E0.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

typedef union {
    vu0_q q;
    vu0_f4 v;
} Vector;

/* The vector thrown back by the plane with the normal given (of any length), its w kept; as it is when it already
 * leads away from the plane. */
vu0_q func_004FE0E0(vu0_q vector, vu0_q normal) {
    Vector v, n;
    f32 x, y, z, scale;
    union {
        f32 f;
        s32 i;
    } along;

    v.q = vector;
    n.q = normal;
    scale = 1.0f / __builtin_sqrtf(n.v.x * n.v.x + n.v.y * n.v.y + n.v.z * n.v.z);
    n.v.x = n.v.x * scale;
    n.v.y = n.v.y * scale;
    n.v.z = n.v.z * scale;
    x = 0.0f - v.v.x;
    y = 0.0f - v.v.y;
    z = 0.0f - v.v.z;
    along.f = x * n.v.x + y * n.v.y + z * n.v.z;
    if (along.i < 0) {
        return vector;
    }

    n.v.x = n.v.x * along.f - x;
    n.v.y = n.v.y * along.f - y;
    n.v.z = n.v.z * along.f - z;
    v.v.x = x + (n.v.x + n.v.x);
    v.v.y = y + (n.v.y + n.v.y);
    v.v.z = z + (n.v.z + n.v.z);
    return v.q;
}
