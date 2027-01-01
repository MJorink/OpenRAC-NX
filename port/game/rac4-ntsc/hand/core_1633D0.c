/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The core's second random number (hand-written assembly), in C. */
#include "common.h"

extern u32 D_0021DC80;

/* Steps the seed func_00163408 steps too (the usual linear congruential generator) and returns 31 bits of it. */
s32 func_001633D0(void) {
    D_0021DC80 = D_0021DC80 * 0x3343FD + 0x269EC3;
    return D_0021DC80 & 0x7FFFFFFF;
}
