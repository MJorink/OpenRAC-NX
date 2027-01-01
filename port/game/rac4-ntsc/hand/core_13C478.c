/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* One of the core's matrix routines (hand-written VU0 assembly), in C. The decompilation has it inside
 * func_0013C410, so it is a unit of its own (hand/units.tsv). */
#include "common.h"

/* Makes m the unit matrix. */
void func_0013C478(void *m) {
    f32 *to = (f32 *)((u32)m & ~15u);
    s32 row, column;

    for (row = 0; row < 4; row++) {
        for (column = 0; column < 4; column++) {
            to[row * 4 + column] = row == column ? 1.0f : 0.0f;
        }
    }
}
