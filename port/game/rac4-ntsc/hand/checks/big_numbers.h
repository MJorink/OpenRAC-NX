// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Numbers of 128 words at each pointer, of up to 60 words in use; words of all ones and zeros for the carries. The
 * second argument is a number of bits where it is no pointer. */
static void big_number(uint32_t at) {
    const int words = rnd(8) ? rnd(6) : rnd(61);
    for (int i = 0; i < 128; ++i) {
        const int kind = rnd(5);
        W32(at + 4 * i, i >= words ? 0 : kind == 0 ? 0 : kind == 1 ? 0xFFFFFFFF : (rnd(0x10000) | rnd(0x10000) << 16));
    }
}

static void big_numbers(uint32_t* a) {
    for (int i = 0; i < 4; ++i) {
        if (a[i] >= 0x01000000 && a[i] < 0x02000000) {
            a[i] = 0x01500000 + 0x400 * i;
            big_number(a[i]);
        }
    }
    if (a[1] < 0x01000000 || a[1] >= 0x02000000) {
        a[1] = rnd(3) ? rnd(100) : rnd(4096);
    }
}

#define SEED(a) big_numbers(a)
