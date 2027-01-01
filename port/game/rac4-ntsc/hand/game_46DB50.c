/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* An attachment's joint numbers, in C (hand-written assembly in the original). */
#include "common.h"

/* Entry `index` of the table at +0x1C of a class: the entry starts with how far its data lies behind
 * its first word. 0 for a negative index. */
u8 *func_0046DB50(s32 index, u8 *model) {
    u8 *table, *entry;

    if (index < 0) {
        return 0;
    }

    table = *(u8 **)(model + 0x1C);
    entry = *(u8 **)(table + index * 4 + 4);
    return entry + 4 + *(u16 *)entry;
}
