/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's quadword copies, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/game/004537D0.c and src/game/00453808.c). Loads come before the stores that follow them, so that
 * overlapping buffers come out as on the console. */
#include "common.h"

typedef struct {
    u64 lo, hi;
} Quad;

#define QUAD(at) (*(Quad *)((at) & ~15u))

/* Copies n bytes (a multiple of 16, at least 16) from the start, two quadwords at a time. */
void func_004537D0(void *to, void *from, s32 n) {
    u32 d = (u32)to;
    u32 s = (u32)from;
    u32 end = d + n;

    for (;;) {
        Quad first = QUAD(s);
        Quad second = QUAD(s + 16);

        QUAD(d) = first;
        d += 16;
        if (d == end) {
            return;
        }
        QUAD(d) = second;
        d += 16;
        if (d == end) {
            return;
        }
        s += 32;
    }
}

/* Copies n bytes a quadword at a time (at least one), from the end to the start. */
void func_00453808(void *to, void *from, s32 n) {
    u32 d = (u32)to + n;
    u32 s = (u32)from + n;

    do {
        d -= 16;
        s -= 16;
        n -= 16;
        QUAD(d) = QUAD(s);
    } while (n > 0);
}
