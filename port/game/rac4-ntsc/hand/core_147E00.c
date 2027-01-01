/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's small number and memory routines of the core library, in C: hand-written assembly in the
 * decompilation (ASM_FUNC in src/core/). In tables/ps2_float.tsv. Each is checked against the disc
 * (checks.tsv). */
#include "common.h"

/* Two to the power x, roughly: x * 2^23 + 127 * 2^23, cut to an integer, is the result's bits. The inverse of
 * func_00147DE0. */
f32 func_00147E00(f32 x) {
    union {
        f32 f;
        s32 i;
    } bits;

    bits.i = (s32)(1065353216.0f + x * 8388608.0f);
    return bits.f;
}

/* Copies n bytes, by the largest unit that both addresses are aligned to: quadwords, doublewords or words, then
 * the rest in ever smaller units. n and the addresses are even. A halfword left at the very end is cleared, not
 * copied. Fewer than 16 bytes (at least two), or addresses aligned to nothing larger, go by halfwords. */
void func_001481C0(void *to, void *from, s32 n) {
    u32 d = (u32)to;
    u32 s = (u32)from;
    u32 end = s + n;
    u32 both = d | s;

    if (n < 16 || (both & 3) != 0) {
        do {
            *(u16 *)d = *(u16 *)s;
            d += 2;
            s += 2;
        } while (s != end);
        return;
    }

    if ((both & 15) == 0) {
        while (s != (end & ~15u)) {
            u64 lo = ((u64 *)s)[0];
            u64 hi = ((u64 *)s)[1];

            ((u64 *)d)[0] = lo;
            ((u64 *)d)[1] = hi;
            d += 16;
            s += 16;
        }
    }
    if ((both & 7) == 0) {
        while (s != (end & ~7u)) {
            *(u64 *)d = *(u64 *)s;
            d += 8;
            s += 8;
        }
    }
    while (s != (end & ~3u)) {
        *(u32 *)d = *(u32 *)s;
        d += 4;
        s += 4;
    }
    if (s != end) {
        *(u16 *)d = 0;
    }
}

/* The dot product of two arrays of count floats (three or more). */
f32 func_00148648(f32 *a, f32 *b, s32 count) {
    f32 sum = *a++ * *b++;

    count -= 2;
    do {
        sum = sum + *a++ * *b++;
        count--;
    } while (count > 0);

    return sum + *a * *b;
}
