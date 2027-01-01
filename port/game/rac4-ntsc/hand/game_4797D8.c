/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's point at a distance and direction from another, in C: the decompilation's C adds in inline VU0
 * assembly tied to the call's register. In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

extern s32 D_00222010[2];
extern vu0_q func_004FE850(void *, f32, f32, f32);

typedef union {
    vu0_q q;
    vu0_f4 v;
} Vector;

/* Stores func_004FE850's vector for (x, y, z), moved by offset; w is the callee's. */
void func_004797D8(vu0_q *out, vu0_q offset, f32 x, f32 y, f32 z) {
    Vector place, by;

    by.q = offset;
    place.q = func_004FE850(D_00222010, x, y, z);
    place.v.x = place.v.x + by.v.x;
    place.v.y = place.v.y + by.v.y;
    place.v.z = place.v.z + by.v.z;
    *out = place.q;
}
