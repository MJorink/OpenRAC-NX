/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Two helpers of Bink's decoder of a picture's plane (func_01EA9860), which the matching C writes as
 * instructions of the console. The decoder itself is the matching C. */

/* Eight bytes from any address. */
static inline unsigned long load_unaligned(const void* from) {
    typedef struct {
        unsigned long value;
    } __attribute__((packed)) EightBytes;

    return ((const EightBytes*)from)->value;
}

/* How many bits `value`, a number of 16 bits, needs; 0 for 0. */
static inline unsigned int bit_length(unsigned int value) {
    unsigned int bits = 0;

    for (value &= 0xFFFF; value != 0; value >>= 1) {
        bits++;
    }

    return bits;
}
