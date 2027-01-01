/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's two byte copies of the online log-in, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/net/01EB0CA0.c and 01EB2C50.c). */
#include "common.h"

/* Copies `size` bytes, a word at a time (at least one), each word's bytes in reverse. */
void func_01EB0CA0(u8 *to, const u8 *from, s32 size) {
    do {
        u8 word[4];
        s32 i;

        for (i = 0; i < 4; i++) {
            word[i] = from[i];
        }
        for (i = 0; i < 4; i++) {
            to[i] = word[3 - i];
        }
        from += 4;
        to += 4;
        size -= 4;
    } while (size > 0);
}

/* Copies `size` bytes, eight at a time (at least eight). */
void func_01EB2C50(u8 *to, const u8 *from, s32 size) {
    do {
        s32 i;

        for (i = 0; i < 8; i++) {
            to[i] = from[i];
        }
        from += 8;
        to += 8;
        size -= 8;
    } while (size > 0);
}
