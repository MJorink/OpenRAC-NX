/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A shift of the online library's big numbers, in C (hand-written assembly in the original). */
#include "common.h"

#define WORDS 128 /* 4096 bits, the lowest word first */

/* Shifts a number left in place. What is shifted past the top is lost; words above the result's highest
 * are not written, they were 0. */
void func_01EAD840(u32 *number, s32 shift) {
    s32 words = (u32)shift >> 5;
    s32 bits = shift & 31;
    s32 left = WORDS;
    u32 *from = number + WORDS - words;
    u32 *to = number + WORDS;
    u32 high;

    /* The highest word that has bits, of those that stay. */
    do {
        from--;
        left--;
        high = *from;
    } while (high == 0 && left != words);

    if (high != 0) {
        if (left < WORDS - 1) { /* its bits can reach the next word */
            left++;
            from++;
        }
        high = *from;
        to = from + words + 1;
        while (left != words) {
            u32 low = *--from;

            *--to = (u32)((((u64)high << 32) | low) << bits >> 32);
            high = low;
            left--;
        }
    }

    *--to = high << bits;
    while (left != 0) {
        *--to = 0;
        left--;
    }
}
