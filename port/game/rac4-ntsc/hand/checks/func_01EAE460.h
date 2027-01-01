// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The stream cipher's state with its table of all bytes shuffled, and some bytes to go through it. */
static void seed_(uint32_t* a) {
    uint8_t table[256];
    a[0] = 0x01810000u;
    a[1] = 0x01811000u + rnd(16);
    a[2] = 1 + rnd(300);
    W32(a[0], rnd(100000));
    W32(a[0] + 4, rnd(256));
    W32(a[0] + 8, rnd(256));
    for (uint32_t i = 0; i < 256; ++i) {
        table[i] = static_cast<uint8_t>(i);
    }
    for (uint32_t i = 255; i > 0; --i) {
        const uint32_t k = rnd(i + 1);
        const uint8_t was = table[i];
        table[i] = table[k];
        table[k] = was;
    }
    for (uint32_t i = 0; i < 256; ++i) {
        W8(a[0] + 12 + i, table[i]);
    }
}

#define SEED(a) seed_(a)
