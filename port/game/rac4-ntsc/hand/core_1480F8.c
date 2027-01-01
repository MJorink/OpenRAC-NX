/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Clearing memory, in C (hand-written assembly in the original). */
#include "common.h"

/* Clears `count` bytes at `at`; both are even. (What the second argument is for, the routine does not say: it is
 * never looked at.) */
void func_001480F8(u8 *at, s32 unused, s32 count) {
    u16 *p = (u16 *)at;
    u16 *end = (u16 *)(at + count);

    while (p != end) {
        *p++ = 0;
    }
}
