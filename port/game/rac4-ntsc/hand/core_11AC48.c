/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* strncat (hand-tuned in the original), in C. The original looks for the end of dst a quadword or
 * doubleword at a time, by dst's alignment, then a byte at a time; only the reads differ. */
#include "common.h"

char *func_0011AC48(char *dst, const char *src, u32 n) {
    char *end = dst;

    while (*end != 0) {
        end++;
    }

    while (n-- != 0 && (*end++ = *src++) != 0) {
        if (n == 0) {
            *end = 0;
        }
    }

    return dst;
}
