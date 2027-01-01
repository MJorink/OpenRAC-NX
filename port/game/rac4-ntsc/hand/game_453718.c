/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A forward copy, in C (hand-written assembly in the original). */
#include "common.h"

/* Copies n bytes in pairs of quadwords, words or bytes, whichever dst, src and n are all multiples
 * of. A pair is read whole before any of it is written, which overlapping blocks can tell. */
void func_00453718(void *dst, void *src, s32 n) {
    u32 d = (u32)dst;
    u32 s = (u32)src;
    u32 end = s + n;
    u32 align = d | s | n;

    if (n == 0) {
        return;
    }

    if ((align & 15) == 0) {
        do {
            u64 a0 = ((u64 *)s)[0], a1 = ((u64 *)s)[1];
            u64 b0 = ((u64 *)s)[2], b1 = ((u64 *)s)[3];

            s += 32;
            ((u64 *)d)[0] = a0;
            ((u64 *)d)[1] = a1;
            if (s == end + 16) {
                return;
            }
            ((u64 *)d)[2] = b0;
            ((u64 *)d)[3] = b1;
            d += 32;
        } while (s != end);
        return;
    }

    if ((align & 3) == 0) {
        do {
            u32 a = ((u32 *)s)[0], b = ((u32 *)s)[1];

            s += 8;
            ((u32 *)d)[0] = a;
            if (s == end + 4) {
                return;
            }
            ((u32 *)d)[1] = b;
            d += 8;
        } while (s != end);
        return;
    }

    do {
        u8 a = ((u8 *)s)[0], b = ((u8 *)s)[1];

        s += 2;
        ((u8 *)d)[0] = a;
        if (s == end + 1) {
            return;
        }
        ((u8 *)d)[1] = b;
        d += 2;
    } while (s != end);
}
