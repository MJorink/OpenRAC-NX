/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's countdown of an unsigned halfword and the surface of the last collision: hand-written
 * assembly in the decompilation, in C. */
#include "common.h"

/* Counts a halfword down: 1 when it was 0 already (left as it is), 2 when it has just reached 0, else 0. */
s32 func_00453538(u16 *counter) {
    if (*counter == 0) {
        return 1;
    }
    *counter -= 1;
    return *counter == 0 ? 2 : 0;
}

/* The last collision's result; its surface word is at +0x1C. */
extern s32 D_00239740[];

/* The kind of surface the last collision query hit, 0 to 3; -1 when the word is negative (none). */
s32 func_004454B8(void) {
    s32 surface = D_00239740[7];

    return surface < 0 ? -1 : (surface >> 5) & 3;
}
