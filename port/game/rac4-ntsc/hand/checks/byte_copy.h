// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Random bytes to copy, and a small size. */
static void byte_copy(uint32_t* a) {
    a[0] = 0x01500000;
    a[1] = 0x01500400;
    a[2] = rnd(8) ? rnd(100) : -rnd(3);
    for (int k = 0; k < 512; ++k) {
        W8(a[1] + k, rnd(256));
    }
}

#define SEED(a) byte_copy(a)
