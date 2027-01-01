// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* 512 random bytes at the first pointer and at the second. */
static void key_bytes(uint32_t* a) {
    for (int i = 0; i < 2; ++i) {
        a[i] = 0x01500000 + 0x400 * i;
        for (int k = 0; k < 512; ++k) {
            W8(a[i] + k, rnd(256));
        }
    }
}

#define SEED(a) key_bytes(a)
