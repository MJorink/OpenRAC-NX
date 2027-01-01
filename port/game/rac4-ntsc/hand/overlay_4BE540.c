/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Whether two points are the same to 0.001 on each axis. The matching C reads VU0's flags. In
 * tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

s32 func_L01_004BE540(const vu0_q *a, const vu0_q *b) {
    const f32 *p = (const f32 *)a;
    const f32 *q = (const f32 *)b;
    s32 k;

    for (k = 0; k < 3; k++) {
        if (fabs_asm(q[k] - p[k]) - 0.001f > 0.0f) {
            return 0;
        }
    }

    return 1;
}
