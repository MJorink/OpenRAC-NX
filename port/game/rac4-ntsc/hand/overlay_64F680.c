/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The vector func_L01_0064F278 gives, with the world's tick rate held at MOST or less while it runs. The matching C
 * hands its registers on without naming them and is void; the hover drone keeps the vector. */
#include "vu0.h"
vu0_q func_L01_0064F680(s32 from, s32 to, vu0_q v, s32 most, f32 scale, f32 speed) {
    s32 was = D_0021DF64;
    vu0_q r;

    if (most < was) {
        D_0021DF64 = most;
    }
    r = ((vu0_q (*)(s32, s32, vu0_q, f32, f32))func_L01_0064F278)(from, to, v, scale, speed);
    D_0021DF64 = was;
    return r;
}
