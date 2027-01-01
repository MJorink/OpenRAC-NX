// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The 4096-bit integers of net_1EAD5D8.c, as rac3-pal/mp's integers.h: numbers of any length, and how many bits. */
static void number_(uint32_t at, uint32_t bits) {
    for (uint32_t i = 0; i < 128; ++i) {
        const uint32_t left = bits > 32 * i ? bits - 32 * i : 0;
        const uint32_t word = rnd(5) ? static_cast<uint32_t>(next64() >> 16) : rnd(2) ? 0 : ~0u;
        W32(at + 4 * i,
            left >= 32 ? word
            : left     ? (word & ((1u << left) - 1)) | 1u << (left - 1)
                       : 0);
    }
}

static uint32_t length_(uint32_t most) {
    return rnd(8) ? rnd(most + 1) : rnd(2) ? most : 0;
}

static void seed_(uint32_t* a) {
    uint32_t bits[2] = {length_(4096), length_(4096)};

    for (int i = 0; i < 4; ++i) {
        a[i] = 0x01810000u + 0x400 * static_cast<uint32_t>(i);
    }
    if (ENTRY == 0x01EADA78) {
        // Each pass takes time: the modulus is near the number's length. Retail never comes back from a
        // modulus of 0, nor when a subtraction takes several words off: it loses the shifted modulus' top.
        bits[1] = rnd(4) ? bits[0] - rnd(bits[0] < 200 ? bits[0] + 1 : 200) : length_(4096);
        bits[1] = bits[1] ? bits[1] : 1;
    }
    number_(a[0], bits[0]);
    number_(a[1], bits[1]);
    number_(a[2], length_(4096));
    number_(a[3], length_(4096));
    if (ENTRY == 0x01EADA78 && rnd(4) == 0) {  // a power of two, whose subtraction takes a whole word off
        const uint32_t modulus = rnd(2048), top = modulus + 32;
        number_(a[1], 0);
        W32(a[1] + modulus / 32 * 4, 1u << modulus % 32);
        number_(a[0], top - 31);
        W32(a[0] + top / 32 * 4, R32(a[0] + top / 32 * 4) | 1u << top % 32);
    }
}

#define SEED(a) seed_(a)
