/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The end of a heap sort of 16-bit indices (LEVEL_01.REL + 0x036F58). The matching source is the
 * standard library's own templates, down to its iterator traits; this is what they do here. */
#include "ee_helpers.h"

/* Sinks `value` from `hole` in a heap of `count` indices (LEVEL_01.REL + 0x036E20). */
extern void func_L01_00D821A0(unsigned short* heap, int hole, int count, unsigned short value);

/* Takes the largest from the front to the end, until one is left. */
void func_L01_00D822D8(unsigned short* heap, unsigned short* end) {
    while (end - heap > 1) {
        const unsigned short value = *--end;

        *end = *heap;
        func_L01_00D821A0(heap, 0, end - heap, value);
    }
}
