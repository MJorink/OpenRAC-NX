/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A fast e to the power x, in C (hand-written FPU assembly in the original): x times 2^23 / ln 2, plus
 * 1.0's bits, is an integer whose bits are the result. The 1.0 is added as two halves, in the
 * accumulator. In tables/ps2_float.tsv. */
#include "common.h"

f32 func_00147E20(f32 x) {
    union {
        f32 f;
        s32 i;
    } result;

    result.i = (s32)((532676608.0f + 532676608.0f) + x * 12102203.0f);
    return result.f;
}
