/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A blended pose's transfers to and from the scratchpad (hand-written assembly), in C. Retail starts
 * the toSPR and fromSPR DMA channels and polls them; as in Up Your Arsenal's (rac3-pal/hand/levels_436940.c)
 * the whole copy is made at the start, and there is nothing left to wait for. */
#include "common.h"

/* Copies `quads` quadwords between main memory at `memory` and the scratchpad at `pad`, which wraps. */
static void transfer(u32 memory, u32 quads, u32 pad, s32 toPad) {
    u32 k;

    for (k = 0; k < (quads & 0xFFFF); k++) {
        u64 *there = (u64 *)((memory & 0x01FFFFF0) + 16 * k);
        u64 *here = (u64 *)(0x70000000 + ((pad + 16 * k) & 0x3FF0));
        u64 *to = toPad ? here : there;
        u64 *from = toPad ? there : here;

        to[0] = from[0];
        to[1] = from[1];
    }
}

/* Main memory to the scratchpad. */
void func_004697C0(u32 memory, u32 quads, u32 pad) {
    transfer(memory, quads, pad, 1);
}

/* The scratchpad to main memory. */
void func_00469840(u32 memory, u32 quads, u32 pad) {
    transfer(memory, quads, pad, 0);
}

/* Waits for the second: the copy is already made. */
void func_00469880(void) {
}
