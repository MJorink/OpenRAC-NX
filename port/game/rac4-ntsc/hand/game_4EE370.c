/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's shift of a list of 2D points, in C: hand-written MMI assembly in the decompilation (ASM_FUNC in
 * src/game/004EE370.c). */
#include "common.h"

/* Copies count points (at least one), two halfwords each, to the scratchpad with (x, y) added. It goes by four, so
 * up to three points past the last one are copied too. The list may start anywhere. */
void func_004EE370(u8 *points, s32 count, s32 x, s32 y) {
    s16 *to = (s16 *)0x70000000;
    s32 fours = ((u32)(count - 1) >> 2) + 1;
    s32 i;

    for (i = 0; i < fours * 4; i++) {
        to[0] = (points[0] | points[1] << 8) + x;
        to[1] = (points[2] | points[3] << 8) + y;
        points += 4;
        to += 2;
    }
}
