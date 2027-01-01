/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's material of the last collision, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/game/00445488.c). Up Your Arsenal's func_003D5630 is the same routine. */
#include "common.h"

extern u8 D_00239740[];

/* The low four bits of the last hit's word; -1 when the word is negative or they are all set. */
s32 func_00445488(void) {
    s32 hit = *(s32 *)(D_00239740 + 0x1C);
    s32 material = hit & 0xF;

    if (hit < 0 || material == 0xF) {
        return -1;
    }

    return material;
}
