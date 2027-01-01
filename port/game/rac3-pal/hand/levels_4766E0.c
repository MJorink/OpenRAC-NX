/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Up Your Arsenal's distance of two points, whose matching C is void: it leaves the result of the
 * function it calls last in the register, and its callers read it. Returned here. */
#include "common.h"

/* The distance in the plane when the points are less than `r` apart in height, else in space. */
f32 func_L01_004766E0(RisingSmokeVec *a0, RisingSmokeVec *a1, f32 r) {
    RisingSmokeVec a;
    RisingSmokeVec b;

    a.q = a0->q;
    b.q = a1->q;
    if (0.0f < r && __builtin_fabsf(a.f[2] - b.f[2]) < r) {
        return ((f32 (*)(RisingSmokeVec *, RisingSmokeVec *))func_0038CF38)(&a, &b);
    }
    return ((f32 (*)(RisingSmokeVec *, RisingSmokeVec *))func_0038CF00)(&a, &b);
}
